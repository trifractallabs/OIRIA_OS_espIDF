#include "esp_vfs_fat.h"
#include "fs_lwext4.h"
#include "fs_ntfs.h"
#include "fs_manager.h"
#include "fs_usb.h"
#include "os_code/core/com/res_table.h"
#include "fs_probe.h"
#include "esp_log.h"
#include <stdio.h>
#include <string.h>
#include <dirent.h>

static const char* TAG = "fs";

esp_err_t fs_attach(fs_volume_t* vol, sdmmc_card_t* card)
{
    if (!vol || !card) return ESP_ERR_INVALID_ARG;
    memset(vol, 0, sizeof(*vol));
    fs_block_from_sd(&vol->block, card);
    vol->card_state = FS_CARD_READY;
    vol->vol_state = FS_VOL_UNPROBED;
    vol->mounted_index = -1;
    strcpy(vol->mount_point, "/sdcard");
    vol->sector_size = fs_block_sector_size(&vol->block);
    vol->capacity_bytes = fs_block_capacity(&vol->block) * (uint64_t)vol->sector_size;
    ESP_LOGI(TAG, "card ready, %llu bytes", (unsigned long long)vol->capacity_bytes);
    return ESP_OK;
}

esp_err_t fs_read_sectors(fs_volume_t* vol, uint64_t lba, void* buf, size_t count)
{
    if (!vol || vol->card_state != FS_CARD_READY) return ESP_ERR_INVALID_STATE;
    return fs_block_read(&vol->block, lba, buf, count);
}

static void probe_part(fs_volume_t* vol, fs_part_t* p)
{
    uint8_t boot[512];
    if (fs_read_sectors(vol, p->start_lba, boot, 1) != ESP_OK) {
        p->fs = FS_UNKNOWN;
        return;
    }
    p->fs = fs_probe_sector(boot, 512);
    /* ext4 superblock is at +1024; if the first sector was not enough, try again */
    if (p->fs == FS_UNKNOWN) {
        uint8_t two[1024];
        if (fs_read_sectors(vol, p->start_lba, two, 2) == ESP_OK)
            p->fs = fs_probe_sector(two, 1024);
    }
}

esp_err_t fs_scan(fs_volume_t* vol)
{
    if (!vol || vol->card_state != FS_CARD_READY) return ESP_ERR_INVALID_STATE;
    uint8_t sec[512];
    if (fs_read_sectors(vol, 0, sec, 1) != ESP_OK) return ESP_FAIL;

    if (fs_parse_mbr(sec, &vol->table) < 0) {
        vol->table.count = 1;
        vol->table.parts[0].start_lba = 0;
        vol->table.parts[0].sectors = fs_block_capacity(&vol->block);
        probe_part(vol, &vol->table.parts[0]);
        vol->vol_state = FS_VOL_PROBED;
        return ESP_OK;
    }

    if (vol->table.is_gpt) {
        uint8_t hdr[512];
        uint64_t entry_lba = 0;
        uint32_t entry_count = 0, entry_size = 128;
        if (fs_read_sectors(vol, 1, hdr, 1) == ESP_OK &&
            fs_parse_gpt_header(hdr, &entry_lba, &entry_count, &entry_size) == 0) {
            ESP_LOGI(TAG, "GPT entries at LBA %llu count %u size %u",
                     (unsigned long long)entry_lba, entry_count, entry_size);
            /* Read entries in 512-byte chunks. Cap at FS_MAX_PARTS. */
            uint32_t got = 0;
            uint64_t lba = entry_lba;
            while (got < entry_count && vol->table.count < FS_MAX_PARTS) {
                uint8_t chunk[512];
                if (fs_read_sectors(vol, lba, chunk, 1) != ESP_OK) break;
                for (int off = 0; off < 512 && got < entry_count && vol->table.count < FS_MAX_PARTS; off += entry_size) {
                    fs_part_t tmp;
                    if (fs_parse_gpt_entry(chunk + off, &tmp)) {
                        vol->table.parts[vol->table.count] = tmp;
                        probe_part(vol, &vol->table.parts[vol->table.count]);
                        vol->table.count++;
                    }
                    got++;
                }
                lba++;
            }
        }
    } else {
        for (int i = 0; i < vol->table.count; ++i)
            probe_part(vol, &vol->table.parts[i]);
    }

    vol->vol_state = FS_VOL_PROBED;
    return ESP_OK;
}

/* Boot mounts /sdcard before this runs. An open directory means the VFS
   already has the volume. exFAT uses that same mount once the flag is on. */
static int sdcard_is_open(void)
{
    DIR* d = opendir("/sdcard");
    if (!d) return 0;
    closedir(d);
    return 1;
}

static esp_err_t record_vfs(fs_volume_t* vol, int index, const char* kind)
{
    vol->access[index] = FS_ACCESS_RW;
    vol->mounted_index = index;
    vol->vol_state = FS_VOL_MOUNTED;
    ESP_LOGI(TAG, "%s part %d mounted at %s", kind, index, vol->mount_point);
    res_claim("storage", RES_SD, 0);
    return ESP_OK;
}

esp_err_t fs_mount_first(fs_volume_t* vol)
{
    if (!vol) return ESP_ERR_INVALID_ARG;
    vol->vol_state = FS_VOL_MOUNTING;
    for (int i = 0; i < vol->table.count; ++i) {
        fs_type_t t = vol->table.parts[i].fs;
        if (t == FS_FAT12 || t == FS_FAT16 || t == FS_FAT32) {
            /* Boot already mounted via esp_vfs_fat. Record it. */
            return record_vfs(vol, i, "FAT");
        }
        if (t == FS_EXFAT) {
            /* Same VFS mount as FAT, once FF_FS_EXFAT is 1.
               Do not mount a second time. */
            if (sdcard_is_open())
                return record_vfs(vol, i, "exFAT");
            vol->access[i] = FS_ACCESS_RAW;
            ESP_LOGW(TAG, "exFAT not on the VFS. scripts/enable_exfat.py sets FF_FS_EXFAT; rebuild fatfs");
        } else if (t == FS_EXT4) {
            if (fs_lwext4_mount(vol, &vol->table.parts[i], 0) == ESP_OK) {
                vol->access[i] = FS_ACCESS_RW;
                vol->mounted_index = i;
                vol->vol_state = FS_VOL_MOUNTED;
                ESP_LOGI(TAG, "ext4 part %d mounted at /ext4/", i);
            } else {
                vol->access[i] = FS_ACCESS_RAW;
            }
        } else if (t == FS_NTFS) {
            if (fs_ntfs_mount(vol, &vol->table.parts[i]) == ESP_OK) {
                vol->access[i] = FS_ACCESS_RO;
                vol->mounted_index = i;
                vol->vol_state = FS_VOL_MOUNTED;
                ESP_LOGI(TAG, "ntfs part %d mounted read-only", i);
            } else {
                vol->access[i] = FS_ACCESS_RAW;
            }
        } else if (t == FS_UNKNOWN) {
            vol->access[i] = FS_ACCESS_RAW;
        }
    }
    if (vol->mounted_index < 0)
        vol->vol_state = FS_VOL_PROBED;
    else
        res_claim("storage", RES_SD, 0);
    return (vol->mounted_index >= 0) ? ESP_OK : ESP_ERR_NOT_FOUND;
}

void fs_print_info(const fs_volume_t* vol)
{
    if (!vol) return;
    ESP_LOGI(TAG, "%s  %llu bytes  %s  state %d",
             vol->block.name, (unsigned long long)vol->capacity_bytes,
             vol->table.is_gpt ? "GPT" : "MBR", vol->vol_state);
    for (int i = 0; i < vol->table.count; ++i) {
        const fs_part_t* p = &vol->table.parts[i];
        ESP_LOGI(TAG, "  [%d] LBA %llu  %llu sect  %s  %s  access %d",
                 i, (unsigned long long)p->start_lba, (unsigned long long)p->sectors,
                 fs_type_name(p->fs), p->name[0] ? p->name : "-", vol->access[i]);
    }
}

int fs_list(const fs_volume_t* vol, char* buf, size_t len)
{
    if (!vol || !buf || len == 0) return 0;
    int n = snprintf(buf, len, "DEVICE: %s\nCAPACITY: %llu\nTABLE: %s\nSTATE: %d\n",
                     vol->block.name, (unsigned long long)vol->capacity_bytes,
                     vol->table.is_gpt ? "GPT" : "MBR", vol->vol_state);
    for (int i = 0; i < vol->table.count && n < (int)len; ++i) {
        const fs_part_t* p = &vol->table.parts[i];
        const char* acc = (vol->access[i] == FS_ACCESS_RW) ? "Read/Write" :
                          (vol->access[i] == FS_ACCESS_RO) ? "Read-only" :
                          (vol->access[i] == FS_ACCESS_RAW) ? "Raw" : "None";
        n += snprintf(buf + n, len - n,
                      "PARTITION %d\n  FS: %s\n  NAME: %s\n  ACCESS: %s\n",
                      i, fs_type_name(p->fs), p->name[0] ? p->name : "-", acc);
    }
    return n;
}

esp_err_t fs_ext4_read_super(fs_volume_t* vol, const fs_part_t* part, fs_ext4_info_t* out)
{
    if (!vol || !part || !out) return ESP_ERR_INVALID_ARG;
    uint8_t buf[1024];
    if (fs_read_sectors(vol, part->start_lba, buf, 2) != ESP_OK) return ESP_FAIL;
    const uint8_t* sb = buf + 1024;
    memset(out, 0, sizeof(*out));
    out->magic = sb[56] | (sb[57] << 8);
    if (out->magic != 0xEF53) return ESP_ERR_NOT_FOUND;
    out->inode_count = sb[0] | (sb[1]<<8) | (sb[2]<<16) | (sb[3]<<24);
    out->block_count = sb[4] | (sb[5]<<8) | (sb[6]<<16) | (sb[7]<<24);
    out->free_blocks = sb[12] | (sb[13]<<8) | (sb[14]<<16) | (sb[15]<<24);
    out->state = sb[58] | (sb[59] << 8);
    out->feature_compat = sb[92] | (sb[93]<<8) | (sb[94]<<16) | (sb[95]<<24);
    out->feature_incompat = sb[96] | (sb[97]<<8) | (sb[98]<<16) | (sb[99]<<24);
    memcpy(out->label, sb + 120, 16);
    ESP_LOGI(TAG, "ext4 blocks %u free %u state %u label %.16s",
             out->block_count, out->free_blocks, out->state, out->label);
    return ESP_OK;
}

esp_err_t fs_unmount(fs_volume_t* vol)
{
    if (!vol) return ESP_ERR_INVALID_ARG;
    if (vol->vol_state == FS_VOL_MOUNTED && vol->block.ctx) {
        esp_err_t err = esp_vfs_fat_sdcard_unmount(vol->mount_point, vol->block.ctx);
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
            ESP_LOGE(TAG, "unmount failed: %s", esp_err_to_name(err));
            return err;
        }
        /* esp_vfs_fat_sdcard_unmount frees the card. */
        vol->block.ctx = NULL;
    }
    vol->mounted_index = -1;
    vol->vol_state = FS_VOL_UNMOUNTED;
    return ESP_OK;
}

esp_err_t fs_poll(fs_volume_t* vol)
{
    if (!vol || !vol->block.ctx) return ESP_ERR_INVALID_STATE;
    uint8_t sec[512];
    esp_err_t err = fs_block_read(&vol->block, 0, sec, 1);
    if (err == ESP_OK) {
        if (vol->card_state != FS_CARD_READY) {
            vol->card_state = FS_CARD_READY;
            ESP_LOGI(TAG, "card present");
        }
        return ESP_OK;
    }
    if (vol->card_state == FS_CARD_READY) {
        vol->card_state = FS_CARD_REMOVED;
        vol->vol_state = FS_VOL_UNMOUNTED;
        res_release("storage", RES_SD, 0);
        ESP_LOGW(TAG, "card removed");
    }
    return err;
}

esp_err_t fs_mount(fs_volume_t* vol, const char* target)
{
    if (!target || strcmp(target, "sd") == 0 || strcmp(target, "all") == 0) {
        if (!vol) return ESP_ERR_INVALID_ARG;
        if (fs_poll(vol) != ESP_OK) return ESP_ERR_NOT_FOUND;
        return fs_mount_first(vol);
    }
    if (strcmp(target, "usb") == 0)
        return fs_usb_mount();
    ESP_LOGW(TAG, "mount %s not linked", target);
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t fs_expose(void)
{
    if (!fs_usb_device_claim()) return ESP_FAIL;
    res_release("storage", RES_SD, 0);
    return ESP_OK;
}

esp_err_t fs_shutdown(void)
{
    fs_usb_quiesce(0);
    fs_lwext4_unmount();
    fs_volume_t* v = fs_get_last_volume();
    if (v) fs_unmount(v);
    return ESP_OK;
}

esp_err_t fs_eject(fs_volume_t* vol, const char* target)
{
    if (!vol && target && strcmp(target, "usb") != 0) return ESP_ERR_INVALID_ARG;
    if (!target || strcmp(target, "sd") == 0 || strcmp(target, "all") == 0) {
        if (!vol) return ESP_ERR_INVALID_ARG;
        fs_lwext4_unmount();
        fs_unmount(vol);
        vol->card_state = FS_CARD_REMOVED;
        res_release("storage", RES_SD, 0);
        ESP_LOGI(TAG, "ejected sd");
        return ESP_OK;
    }
    if (strcmp(target, "usb") == 0)
        return fs_usb_quiesce(1);
    return ESP_ERR_NOT_SUPPORTED;
}

static fs_volume_t* s_last;
void fs_set_last_volume(fs_volume_t* v) { s_last = v; }
fs_volume_t* fs_get_last_volume(void) { return s_last; }
