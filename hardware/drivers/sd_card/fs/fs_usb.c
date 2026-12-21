#include "fs_usb.h"
#include "fs_manager.h"
#include "fs_lwext4.h"
#include "fs_ntfs.h"
#include "sdkconfig.h"
#include "esp_log.h"
#include "esp_intr_alloc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include <stdlib.h>
#include <string.h>

static const char* TAG = "fs";

extern esp_err_t sd_unmount(void);
extern esp_err_t sd_remount(void);

/*
 * Why these numbers:
 * wait_ms: enumeration of a stick is under a second. Five seconds is the
 *          bound so a missing stick does not sit on the command task.
 * stacks:  the IDF MSC example uses 4096 for both the host-library task
 *          and the MSC background task.
 * msc_prio: the example's MSC task priority.
 * lib_prio: lower than the MSC task. The mount call blocks, so the
 *           library task still runs.
 * bounce:  USB DMA on the S3 reads internal RAM. 4096 covers a 512-byte
 *          sector and a 4K sector. A larger sector is refused.
 */
typedef struct {
    uint32_t wait_ms;
    uint32_t stack;
    UBaseType_t msc_prio;
    UBaseType_t lib_prio;
} fs_usb_cfg_t;

static const fs_usb_cfg_t s_cfg = {
    .wait_ms = 5000,
    .stack = 4096,
    .msc_prio = 5,
    .lib_prio = 3,
};

#define FS_USB_BOUNCE 4096

static fs_usb_state_t s_usb = FS_USB_IDLE;

/* ---- host MSC -------------------------------------------------------- */

#if __has_include("usb/msc_host.h")
#include "usb/usb_host.h"
#include "usb/msc_host.h"
#define HAS_MSC 1
#else
#define HAS_MSC 0
#endif

#if HAS_MSC && __has_include("usb/msc_host_vfs.h")
#include "usb/msc_host_vfs.h"
#define HAS_MSC_VFS 1
#else
#define HAS_MSC_VFS 0
#endif

typedef struct {
    void*    dev;     /* msc_host_device_handle_t when HAS_MSC */
    uint32_t ss;
    uint32_t count;
    int      alive;
} fs_usb_disk_t;

static fs_usb_disk_t s_disk;

#if HAS_MSC

typedef enum { EV_CONNECT = 1, EV_DISCONNECT = 2 } fs_usb_ev_kind_t;

typedef struct {
    fs_usb_ev_kind_t kind;
    uint8_t addr;
    msc_host_device_handle_t handle;
} fs_usb_ev_t;

static QueueHandle_t s_q;
static SemaphoreHandle_t s_lock;
static volatile int s_lib_stop;
static volatile int s_lib_done;
static volatile int s_all_free;
static StaticSemaphore_t s_lock_buf;

static uint8_t s_bounce[FS_USB_BOUNCE] __attribute__((aligned(4)));

#if HAS_MSC_VFS
static msc_host_vfs_handle_t s_vfs;
#endif
static int s_ext4_ours;
static fs_volume_t s_usb_vol;

static int dma_ok(const void* p)
{
    return p && esp_ptr_dma_capable(p) && (((uintptr_t)p & 3u) == 0);
}

static void msc_read_raw(msc_host_device_handle_t dev, size_t sector,
                         void* data, size_t size, esp_err_t* err)
{
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    *err = msc_host_read_sector(dev, sector, data, size);
#pragma GCC diagnostic pop
}

static void msc_write_raw(msc_host_device_handle_t dev, size_t sector,
                          const void* data, size_t size, esp_err_t* err)
{
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    *err = msc_host_write_sector(dev, sector, data, size);
#pragma GCC diagnostic pop
}

/* Events only. install_device from this callback deadlocks the MSC task. */
static void msc_cb(const msc_host_event_t* event, void* arg)
{
    fs_usb_ev_t ev;
    (void)arg;
    if (!s_q || !event) return;
    memset(&ev, 0, sizeof(ev));
    if (event->event == MSC_DEVICE_CONNECTED) {
        ev.kind = EV_CONNECT;
        ev.addr = event->device.address;
    } else if (event->event == MSC_DEVICE_DISCONNECTED) {
        ev.kind = EV_DISCONNECT;
        ev.handle = event->device.handle;
    } else {
        return;
    }
    xQueueSend(s_q, &ev, 0);
}

static void lib_task(void* arg)
{
    (void)arg;
    while (!s_lib_stop) {
        uint32_t flags = 0;
        usb_host_lib_handle_events(pdMS_TO_TICKS(200), &flags);
        if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS)
            usb_host_device_free_all();
        if (flags & USB_HOST_LIB_EVENT_FLAGS_ALL_FREE)
            s_all_free = 1;
    }
    /* usb_host_uninstall requires ALL_FREE. Bound the wait. */
    for (int i = 0; i < 25 && !s_all_free; ++i) {
        uint32_t flags = 0;
        usb_host_lib_handle_events(pdMS_TO_TICKS(100), &flags);
        if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS)
            usb_host_device_free_all();
        if (flags & USB_HOST_LIB_EVENT_FLAGS_ALL_FREE)
            s_all_free = 1;
    }
    s_lib_done = 1;
    vTaskDelete(NULL);
}

static void drop_volume_card(void)
{
    fs_volume_t* v = fs_get_last_volume();
    if (!v) return;
    v->block.ctx = NULL;
    v->mounted_index = -1;
    v->vol_state = FS_VOL_UNMOUNTED;
    v->card_state = FS_CARD_REMOVED;
}

static void drain_locked(void)
{
    fs_usb_ev_t ev;
    if (!s_q) return;
    while (xQueueReceive(s_q, &ev, 0) == pdTRUE) {
        if (ev.kind != EV_DISCONNECT) continue;
        s_disk.alive = 0;
        if (s_disk.dev) {
            msc_host_uninstall_device((msc_host_device_handle_t)s_disk.dev);
            s_disk.dev = NULL;
        }
        if (s_usb == FS_USB_HOST_MOUNTED)
            s_usb = FS_USB_HOST_WAIT;
    }
}

static esp_err_t xfer(int write, uint64_t lba, uint8_t* dst, const uint8_t* src, size_t n)
{
    size_t ss, chunk;
    if (!s_disk.alive || !s_disk.dev) return ESP_ERR_INVALID_STATE;
#if HAS_MSC_VFS
    /* The VFS helper and msc_host_read_sector must not run together. */
    if (s_vfs) return ESP_ERR_INVALID_STATE;
#endif
    ss = s_disk.ss;
    if (ss == 0 || ss > FS_USB_BOUNCE || (FS_USB_BOUNCE % ss) != 0)
        return ESP_ERR_NOT_SUPPORTED;
    if (lba > (uint64_t)SIZE_MAX) return ESP_ERR_INVALID_ARG;
    chunk = FS_USB_BOUNCE / ss;
    while (n) {
        size_t c = n < chunk ? n : chunk;
        size_t bytes = c * ss;
        esp_err_t err = ESP_OK;
        void* bounce_or = NULL;
        if (!write && dma_ok(dst)) {
            msc_read_raw((msc_host_device_handle_t)s_disk.dev, (size_t)lba, dst, bytes, &err);
            dst += bytes;
        } else if (write && dma_ok(src)) {
            msc_write_raw((msc_host_device_handle_t)s_disk.dev, (size_t)lba, src, bytes, &err);
            src += bytes;
        } else if (write) {
            memcpy(s_bounce, src, bytes);
            msc_write_raw((msc_host_device_handle_t)s_disk.dev, (size_t)lba, s_bounce, bytes, &err);
            src += bytes;
        } else {
            bounce_or = s_bounce;
            msc_read_raw((msc_host_device_handle_t)s_disk.dev, (size_t)lba, bounce_or, bytes, &err);
            if (err == ESP_OK) memcpy(dst, s_bounce, bytes);
            dst += bytes;
        }
        if (err != ESP_OK) return err;
        lba += c;
        n -= c;
    }
    return ESP_OK;
}

static esp_err_t usb_host_read(fs_blockdev_t* d, uint64_t lba, void* buf, size_t n)
{
    esp_err_t err;
    (void)d;
    if (!buf || !s_lock) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    drain_locked();
    err = xfer(0, lba, buf, NULL, n);
    xSemaphoreGive(s_lock);
    return err;
}

static esp_err_t usb_host_write(fs_blockdev_t* d, uint64_t lba, const void* buf, size_t n)
{
    esp_err_t err;
    (void)d;
    if (!buf || !s_lock) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    drain_locked();
    err = xfer(1, lba, NULL, buf, n);
    xSemaphoreGive(s_lock);
    return err;
}

static uint64_t usb_host_cap(fs_blockdev_t* d)
{
    (void)d;
    return s_disk.alive ? s_disk.count : 0;
}

static uint32_t usb_host_ss(fs_blockdev_t* d)
{
    (void)d;
    return s_disk.ss ? s_disk.ss : 512;
}

static esp_err_t usb_host_flush(fs_blockdev_t* d)
{
    (void)d;
    return ESP_OK;
}

static const fs_block_ops_t usb_host_ops = {
    .read = usb_host_read,
    .write = usb_host_write,
    .flush = usb_host_flush,
    .capacity_sectors = usb_host_cap,
    .sector_size = usb_host_ss,
};

static esp_err_t host_fail(esp_err_t err)
{
    s_lib_stop = 1;
    for (int i = 0; i < 50 && !s_lib_done; ++i)
        vTaskDelay(pdMS_TO_TICKS(20));
    if (s_lib_done) usb_host_uninstall();
    else ESP_LOGE(TAG, "usb lib task did not stop");
    s_usb = FS_USB_IDLE;
    return err;
}

static esp_err_t host_bringup(void)
{
    usb_host_config_t host_cfg;
    msc_host_driver_config_t msc_cfg;
    esp_err_t err;

    if (s_usb == FS_USB_HOST_WAIT || s_usb == FS_USB_HOST_MOUNTED)
        return ESP_OK;
    if (!s_lock)
        s_lock = xSemaphoreCreateMutexStatic(&s_lock_buf);
    if (!s_q)
        s_q = xQueueCreate(4, sizeof(fs_usb_ev_t));
    if (!s_lock || !s_q) return ESP_ERR_NO_MEM;

    s_usb = FS_USB_HOST_STARTING;
    s_lib_stop = 0;
    s_lib_done = 0;
    s_all_free = 0;

    memset(&host_cfg, 0, sizeof(host_cfg));
    host_cfg.intr_flags = ESP_INTR_FLAG_LEVEL1;
    err = usb_host_install(&host_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "usb_host_install %s", esp_err_to_name(err));
        s_usb = FS_USB_IDLE;
        return err;
    }
    if (xTaskCreate(lib_task, "usb_lib", s_cfg.stack, NULL, s_cfg.lib_prio, NULL) != pdPASS) {
        usb_host_uninstall();
        s_usb = FS_USB_IDLE;
        return ESP_ERR_NO_MEM;
    }

    memset(&msc_cfg, 0, sizeof(msc_cfg));
    msc_cfg.create_backround_task = true;
    msc_cfg.task_priority = s_cfg.msc_prio;
    msc_cfg.stack_size = s_cfg.stack;
    msc_cfg.core_id = tskNO_AFFINITY;
    msc_cfg.callback = msc_cb;
    err = msc_host_install(&msc_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "msc_host_install %s", esp_err_to_name(err));
        return host_fail(err);
    }
    s_usb = FS_USB_HOST_WAIT;
    return ESP_OK;
}

static esp_err_t host_take(void)
{
    TickType_t deadline;
    msc_host_device_info_t info;
    msc_host_device_handle_t dev = NULL;
    esp_err_t err;

    if (s_disk.alive && s_disk.dev) {
        s_usb = FS_USB_HOST_MOUNTED;
        return ESP_OK;
    }
    deadline = xTaskGetTickCount() + pdMS_TO_TICKS(s_cfg.wait_ms);
    for (;;) {
        fs_usb_ev_t ev;
        TickType_t now = xTaskGetTickCount();
        if (now >= deadline) {
            ESP_LOGW(TAG, "no MSC stick in %u ms", (unsigned)s_cfg.wait_ms);
            return ESP_ERR_TIMEOUT;
        }
        if (xQueueReceive(s_q, &ev, deadline - now) != pdTRUE)
            return ESP_ERR_TIMEOUT;
        if (ev.kind != EV_CONNECT) continue;
        err = msc_host_install_device(ev.addr, &dev);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "install_device %s", esp_err_to_name(err));
            return err;
        }
        break;
    }
    err = msc_host_get_device_info(dev, &info);
    if (err != ESP_OK || info.sector_size == 0) {
        msc_host_uninstall_device(dev);
        return err != ESP_OK ? err : ESP_ERR_INVALID_SIZE;
    }
    s_disk.dev = dev;
    s_disk.ss = info.sector_size;
    s_disk.count = info.sector_count;
    s_disk.alive = 1;
    s_usb = FS_USB_HOST_MOUNTED;
    ESP_LOGI(TAG, "usb stick %u sectors x %u", (unsigned)info.sector_count,
             (unsigned)info.sector_size);
    return ESP_OK;
}

static esp_err_t mount_vfs(void)
{
#if HAS_MSC_VFS
    esp_vfs_fat_mount_config_t mnt = {
        .format_if_mount_failed = false, /* do not format a stick we did not create */
        .max_files = 4,
        .allocation_unit_size = 4096,
    };
    esp_err_t err = msc_host_vfs_register((msc_host_device_handle_t)s_disk.dev,
                                          "/usb", &mnt, &s_vfs);
    if (err != ESP_OK) {
        if (s_vfs) msc_host_vfs_unregister(s_vfs);
        s_vfs = NULL;
        ESP_LOGE(TAG, "usb fat mount %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "usb FAT at /usb");
    return ESP_OK;
#else
    ESP_LOGW(TAG, "msc_host_vfs.h not in this component; stick stays a block device");
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

static void unmount_fs(void)
{
#if HAS_MSC_VFS
    if (s_vfs) {
        msc_host_vfs_unregister(s_vfs);
        s_vfs = NULL;
    }
#endif
    if (s_ext4_ours) {
        fs_lwext4_unmount();
        s_ext4_ours = 0;
    }
}

static esp_err_t mount_probed(void)
{
    int fat = 0, ext4 = -1, ntfs = -1;
    esp_err_t err;

    memset(&s_usb_vol, 0, sizeof(s_usb_vol));
    fs_block_from_usb_host(&s_usb_vol.block, s_disk.dev);
    s_usb_vol.card_state = FS_CARD_READY;
    s_usb_vol.sector_size = s_disk.ss;
    s_usb_vol.capacity_bytes = (uint64_t)s_disk.count * s_disk.ss;
    s_usb_vol.mounted_index = -1;
    memcpy(s_usb_vol.mount_point, "/usb", 5);
    err = fs_scan(&s_usb_vol);
    if (err != ESP_OK) return err;

    for (int i = 0; i < s_usb_vol.table.count; ++i) {
        fs_type_t t = s_usb_vol.table.parts[i].fs;
        if (t == FS_FAT12 || t == FS_FAT16 || t == FS_FAT32 || t == FS_EXFAT)
            fat = 1;
        else if (t == FS_EXT4 && ext4 < 0)
            ext4 = i;
        else if (t == FS_NTFS && ntfs < 0)
            ntfs = i;
    }
    if (fat) return mount_vfs();
    if (ext4 >= 0) {
        if (fs_lwext4_mounted()) {
            ESP_LOGW(TAG, "ext4 already mounted; usb stick left as a block device");
            return ESP_ERR_INVALID_STATE;
        }
        err = fs_lwext4_mount(&s_usb_vol, &s_usb_vol.table.parts[ext4], 0);
        if (err == ESP_OK) s_ext4_ours = 1;
        return err;
    }
    if (ntfs >= 0)
        return fs_ntfs_mount(&s_usb_vol, &s_usb_vol.table.parts[ntfs]);
    ESP_LOGW(TAG, "usb stick has no FAT, ext4, or ntfs");
    return ESP_ERR_NOT_FOUND;
}

static esp_err_t host_stop(void)
{
    unmount_fs();
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
    s_disk.alive = 0;
    if (s_disk.dev) {
        msc_host_uninstall_device((msc_host_device_handle_t)s_disk.dev);
        s_disk.dev = NULL;
    }
    if (s_lock) xSemaphoreGive(s_lock);
    if (s_usb == FS_USB_IDLE) return ESP_OK;
    msc_host_uninstall();
    s_lib_stop = 1;
    for (int i = 0; i < 50 && !s_lib_done; ++i)
        vTaskDelay(pdMS_TO_TICKS(20));
    if (s_lib_done) {
        esp_err_t err = usb_host_uninstall();
        if (err != ESP_OK)
            ESP_LOGE(TAG, "usb_host_uninstall %s", esp_err_to_name(err));
    } else {
        ESP_LOGE(TAG, "usb lib task did not stop; host left installed");
    }
    s_usb = FS_USB_IDLE;
    return ESP_OK;
}

#else /* !HAS_MSC */

static esp_err_t usb_host_read(fs_blockdev_t* d, uint64_t lba, void* buf, size_t n)
{
    (void)d; (void)lba; (void)buf; (void)n;
    return ESP_ERR_NOT_SUPPORTED;
}
static esp_err_t usb_host_write(fs_blockdev_t* d, uint64_t lba, const void* buf, size_t n)
{
    (void)d; (void)lba; (void)buf; (void)n;
    return ESP_ERR_NOT_SUPPORTED;
}
static uint64_t usb_host_cap(fs_blockdev_t* d) { (void)d; return 0; }
static uint32_t usb_host_ss(fs_blockdev_t* d) { (void)d; return 512; }
static esp_err_t usb_host_flush(fs_blockdev_t* d) { (void)d; return ESP_OK; }

static const fs_block_ops_t usb_host_ops = {
    .read = usb_host_read,
    .write = usb_host_write,
    .flush = usb_host_flush,
    .capacity_sectors = usb_host_cap,
    .sector_size = usb_host_ss,
};

static void drop_volume_card(void) {}

#endif /* HAS_MSC */

void fs_block_from_usb_host(fs_blockdev_t* out, void* msc_handle)
{
    if (!out) return;
#if HAS_MSC
    if (msc_handle) s_disk.dev = msc_handle;
    out->ctx = &s_disk;
#else
    (void)msc_handle;
    out->ctx = NULL;
#endif
    out->ops = &usb_host_ops;
    out->name = "usb0";
}

esp_err_t fs_usb_mount(void)
{
#if !HAS_MSC
    ESP_LOGW(TAG, "usb host MSC component not in this build");
    return ESP_ERR_NOT_SUPPORTED;
#else
    esp_err_t err;
    if (s_lock) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        drain_locked();
        xSemaphoreGive(s_lock);
    }
    switch (s_usb) {
    case FS_USB_DEVICE_EXPOSED:
        ESP_LOGW(TAG, "host refused; card is exposed to the PC");
        return ESP_ERR_INVALID_STATE;
    case FS_USB_HOST_MOUNTED:
        if (s_ext4_ours || fs_ntfs_mounted()) return ESP_OK;
#if HAS_MSC_VFS
        if (s_vfs) return ESP_OK;
#endif
        return mount_probed();
    case FS_USB_IDLE:
    case FS_USB_HOST_STARTING:
    case FS_USB_HOST_WAIT:
        err = host_bringup();
        if (err != ESP_OK) return err;
        err = host_take();
        if (err != ESP_OK) return err;
        return mount_probed();
    default:
        ESP_LOGE(TAG, "usb state %d", (int)s_usb);
        return ESP_ERR_INVALID_STATE;
    }
#endif
}

/* ---- device MSC (PC sees the SD card) -------------------------------- */

#if __has_include("tinyusb_msc.h") && defined(CONFIG_TINYUSB_MSC_ENABLED)
#include "sdkconfig.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "tinyusb_msc.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "driver/sdspi_host.h"
#include "driver/sdmmc_host.h"
#include "sdmmc_cmd.h"
#include "hardware/wiring/wiring.h"
#define HAS_DEV_MSC 1

extern esp_err_t sd_unmount(void);
extern esp_err_t sd_remount(void);

static tinyusb_msc_storage_handle_t s_storage;
static sdmmc_card_t* s_dev_card;
static sdspi_dev_handle_t s_dev_slot;
static int s_tusb_up;

enum { ITF_NUM_MSC = 0, ITF_NUM_TOTAL = 1 };
#define EP_MSC_OUT 0x01
#define EP_MSC_IN  0x81
#define FS_USB_DESC_LEN (TUD_CONFIG_DESC_LEN + TUD_MSC_DESC_LEN)

static tusb_desc_device_t s_dev_desc = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = TUSB_CLASS_MISC,
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = 0x303A,
    .idProduct = 0x4002,
    .bcdDevice = 0x100,
    .iManufacturer = 0x01,
    .iProduct = 0x02,
    .iSerialNumber = 0x03,
    .bNumConfigurations = 0x01
};

static uint8_t const s_fs_cfg[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, FS_USB_DESC_LEN, 0, 100),
    TUD_MSC_DESCRIPTOR(ITF_NUM_MSC, 0, EP_MSC_OUT, EP_MSC_IN, 64),
};

static char const* s_strs[] = {
    (const char[]){0x09, 0x04},
    "OIRIA",
    "OIRIA SD",
    "oiria",
    "SD",
};

static esp_err_t card_reopen(sdmmc_card_t** out)
{
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    sdspi_dev_handle_t handle = 0;
    sdmmc_card_t* c;
    esp_err_t err;

    /* SPI2 stays up after sd_unmount. remove_device does not free the bus. */
    slot.host_id = SPI2_HOST;
    slot.gpio_cs = SPI_CS_SD;
    err = sdspi_host_init_device(&slot, &handle);
    if (err != ESP_OK) return err;
    host.slot = handle;
    c = calloc(1, sizeof(*c));
    if (!c) {
        sdspi_host_remove_device(handle);
        return ESP_ERR_NO_MEM;
    }
    err = sdmmc_card_init(&host, c);
    if (err != ESP_OK) {
        sdspi_host_remove_device(handle);
        free(c);
        return err;
    }
    s_dev_slot = handle;
    *out = c;
    return ESP_OK;
}

static void card_close(void)
{
    if (s_dev_slot) {
        sdspi_host_remove_device(s_dev_slot);
        s_dev_slot = 0;
    }
    free(s_dev_card);
    s_dev_card = NULL;
}

static void device_stack_down(void)
{
    if (s_tusb_up) {
        tinyusb_driver_uninstall();
        s_tusb_up = 0;
    }
    if (s_storage) {
        tinyusb_msc_delete_storage(s_storage);
        s_storage = NULL;
    }
    card_close();
}

static bool device_start(void)
{
    tinyusb_msc_storage_config_t cfg;
    tinyusb_config_t tusb;
    esp_err_t err;

    err = sd_unmount();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "sd unmount before expose failed: %s", esp_err_to_name(err));
        return false;
    }
    drop_volume_card();
    err = card_reopen(&s_dev_card);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "sd reinit for MSC failed: %s", esp_err_to_name(err));
        sd_remount();
        return false;
    }

    memset(&cfg, 0, sizeof(cfg));
    cfg.mount_point = TINYUSB_MSC_STORAGE_MOUNT_USB;
    cfg.fat_fs.base_path = NULL;
    cfg.fat_fs.config.max_files = 5;
    cfg.fat_fs.format_flags = 0; /* do not format the card */
    cfg.medium.card = s_dev_card;
    err = tinyusb_msc_new_storage_sdmmc(&cfg, &s_storage);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "msc storage %s", esp_err_to_name(err));
        card_close();
        sd_remount();
        return false;
    }

    tusb = TINYUSB_DEFAULT_CONFIG();
    tusb.descriptor.device = &s_dev_desc;
    tusb.descriptor.full_speed_config = s_fs_cfg;
    tusb.descriptor.string = s_strs;
    tusb.descriptor.string_count = sizeof(s_strs) / sizeof(s_strs[0]);
    err = tinyusb_driver_install(&tusb);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "tinyusb install %s", esp_err_to_name(err));
        device_stack_down();
        sd_remount();
        return false;
    }
    s_tusb_up = 1;
    s_usb = FS_USB_DEVICE_EXPOSED;
    ESP_LOGI(TAG, "SD exposed on USB. Local /sdcard is down.");
    return true;
}

#else
#define HAS_DEV_MSC 0
#endif

bool fs_usb_device_claim(void)
{
    switch (s_usb) {
    case FS_USB_IDLE:
#if HAS_DEV_MSC
        return device_start();
#else
        ESP_LOGW(TAG, "device MSC needs CONFIG_TINYUSB_MSC_ENABLED and tinyusb_msc.h");
        return false;
#endif
    default:
        ESP_LOGW(TAG, "device MSC refused, usb state %d", (int)s_usb);
        return false;
    }
}

void fs_usb_device_release(void)
{
#if HAS_DEV_MSC
    if (s_usb != FS_USB_DEVICE_EXPOSED) return;
    device_stack_down();
    s_usb = FS_USB_IDLE;
    ESP_LOGI(TAG, "USB device MSC released");
#else
    if (s_usb == FS_USB_DEVICE_EXPOSED) s_usb = FS_USB_IDLE;
#endif
}

esp_err_t fs_usb_quiesce(int restore_card)
{
#if HAS_MSC
    if (s_usb == FS_USB_HOST_STARTING || s_usb == FS_USB_HOST_WAIT ||
        s_usb == FS_USB_HOST_MOUNTED) {
        return host_stop();
    }
#endif
    if (s_usb == FS_USB_DEVICE_EXPOSED) {
        fs_usb_device_release();
        if (restore_card) {
            esp_err_t err = sd_remount();
            if (err != ESP_OK)
                ESP_LOGE(TAG, "sd remount after expose failed: %s", esp_err_to_name(err));
            return err;
        }
    }
    return ESP_OK;
}

fs_usb_state_t fs_usb_state(void) { return s_usb; }
