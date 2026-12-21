/*
 * LittleFS on the internal "sys" partition. Not the SD card.
 * The card is SPI. CONFIG_LITTLEFS_SDMMC_SUPPORT does not apply.
 *
 * esp_vfs_littlefs_unregister takes the partition label, not the VFS
 * path. joltwallet/littlefs 1.23 does that. The mount stores the label.
 *
 * partitions.csv subtype is "spiffs". The mount passes label "sys".
 * The component looks up the label. Do not change the subtype: a
 * flashed table would no longer match. Nothing here formats the
 * partition. A blank "sys" partition stays unmounted until it is
 * formatted on purpose.
 */
#include "fs_littlefs.h"
#include "esp_log.h"
#include <string.h>

static const char* TAG = "fs";

#if __has_include("esp_littlefs.h")
#include "esp_littlefs.h"
#define HAS_LITTLEFS 1
#else
#define HAS_LITTLEFS 0
#endif

/* Label of the mount that succeeded. Empty when nothing is mounted. */
static char s_label[17];

esp_err_t fs_littlefs_mount(const char* base, const char* partition_label)
{
#if HAS_LITTLEFS
    if (!base || !partition_label || !partition_label[0]) return ESP_ERR_INVALID_ARG;
    esp_vfs_littlefs_conf_t conf = {
        .base_path = base,
        .partition_label = partition_label,
        .format_if_mount_failed = false,
        .dont_mount = false,
    };
    esp_err_t err = esp_vfs_littlefs_register(&conf);
    if (err == ESP_OK) {
        strncpy(s_label, partition_label, sizeof(s_label) - 1);
        s_label[sizeof(s_label) - 1] = 0;
        ESP_LOGI(TAG, "littlefs mounted at %s label %s", base, s_label);
    } else {
        ESP_LOGE(TAG, "littlefs mount failed: %s", esp_err_to_name(err));
    }
    return err;
#else
    (void)base; (void)partition_label;
    ESP_LOGW(TAG, "littlefs component not present");
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

esp_err_t fs_littlefs_unmount(const char* base)
{
#if HAS_LITTLEFS
    (void)base;
    if (!s_label[0]) return ESP_ERR_INVALID_STATE;
    esp_err_t err = esp_vfs_littlefs_unregister(s_label);
    if (err == ESP_OK) s_label[0] = 0;
    return err;
#else
    (void)base;
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

esp_err_t fs_littlefs_format(const char* partition_label)
{
#if HAS_LITTLEFS
    return esp_littlefs_format(partition_label);
#else
    (void)partition_label;
    return ESP_ERR_NOT_SUPPORTED;
#endif
}
