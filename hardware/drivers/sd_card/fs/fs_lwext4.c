#include "fs_lwext4.h"
#include "fs_block.h"
#include "ext4.h"
#include "ext4_blockdev.h"
#include "ext4_errno.h"
#include "esp_log.h"
#include <string.h>

static const char* TAG = "lwext4";

typedef struct {
    fs_blockdev_t* dev;
    uint64_t       part_lba;
    uint32_t       sector;
} oiria_ext4_ctx_t;

static oiria_ext4_ctx_t s_ctx;
static uint8_t s_bbuf[512];
static struct ext4_blockdev_iface s_iface;
static struct ext4_blockdev s_bdev;
static int s_mounted;

static int bd_open(struct ext4_blockdev* bdev) { (void)bdev; return EOK; }
static int bd_close(struct ext4_blockdev* bdev) { (void)bdev; return EOK; }
static int bd_lock(struct ext4_blockdev* bdev) { (void)bdev; return EOK; }
static int bd_unlock(struct ext4_blockdev* bdev) { (void)bdev; return EOK; }

static int bd_bread(struct ext4_blockdev* bdev, void* buf,
                    uint64_t blk_id, uint32_t blk_cnt) {
    oiria_ext4_ctx_t* o = bdev->bdif->p_user;
    /* blk_id is a physical sector counted from the start of the card.
       ext4_blocks_get_direct adds part_offset before this callback.
       Adding part_lba again would write the wrong LBA. */
    if (!o || !o->dev) return EIO;
    return fs_block_read(o->dev, blk_id, buf, blk_cnt) == ESP_OK ? EOK : EIO;
}

static int bd_bwrite(struct ext4_blockdev* bdev, const void* buf,
                     uint64_t blk_id, uint32_t blk_cnt) {
    oiria_ext4_ctx_t* o = bdev->bdif->p_user;
    /* Same rule as bd_bread: blk_id is already absolute. */
    if (!o || !o->dev) return EIO;
    return fs_block_write(o->dev, blk_id, buf, blk_cnt) == ESP_OK ? EOK : EIO;
}

esp_err_t fs_lwext4_mount(fs_volume_t* vol, const fs_part_t* part, int read_only) {
    if (!vol || !part) return ESP_ERR_INVALID_ARG;
    if (s_mounted) return ESP_OK;
    if (vol->sector_size != 512) {
        ESP_LOGE(TAG, "sector %u not 512; refusing", vol->sector_size);
        return ESP_ERR_NOT_SUPPORTED;
    }

    s_ctx.dev = &vol->block;
    s_ctx.part_lba = part->start_lba;
    s_ctx.sector = vol->sector_size;

    memset(&s_iface, 0, sizeof(s_iface));
    s_iface.open = bd_open;
    s_iface.bread = bd_bread;
    s_iface.bwrite = bd_bwrite;
    s_iface.close = bd_close;
    s_iface.lock = bd_lock;
    s_iface.unlock = bd_unlock;
    s_iface.ph_bsize = 512;
    s_iface.ph_bcnt = fs_block_capacity(&vol->block);
    s_iface.ph_bbuf = s_bbuf;
    s_iface.p_user = &s_ctx;

    memset(&s_bdev, 0, sizeof(s_bdev));
    s_bdev.bdif = &s_iface;
    s_bdev.part_offset = part->start_lba * 512ull;
    s_bdev.part_size = part->sectors * 512ull;

    int r = ext4_device_register(&s_bdev, "sd0");
    if (r != EOK) {
        ESP_LOGE(TAG, "register %d", r);
        return ESP_FAIL;
    }
    r = ext4_mount("sd0", "/ext4/", read_only ? true : false);
    if (r != EOK) {
        ESP_LOGE(TAG, "mount %d", r);
        ext4_device_unregister("sd0");
        return ESP_FAIL;
    }
    s_mounted = 1;
    ESP_LOGI(TAG, "mounted /ext4/ %s", read_only ? "ro" : "rw");
    return ESP_OK;
}

esp_err_t fs_lwext4_unmount(void) {
    if (!s_mounted) return ESP_OK;
    int r = ext4_umount("/ext4/");
    ext4_device_unregister("sd0");
    s_mounted = 0;
    return r == EOK ? ESP_OK : ESP_FAIL;
}

int fs_lwext4_mounted(void) { return s_mounted; }
