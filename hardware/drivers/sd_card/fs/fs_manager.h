/*
 * Storage manager. Card and volume state machines, probe, mount.
 */
#pragma once
#include "esp_err.h"
#include "sdmmc_cmd.h"
#include "fs_partition.h"
#include "fs_block.h"

typedef enum {
    FS_CARD_ABSENT = 0,
    FS_CARD_INIT,
    FS_CARD_READY,
    FS_CARD_REMOVED
} fs_card_state_t;

typedef enum {
    FS_VOL_UNPROBED = 0,
    FS_VOL_PROBED,
    FS_VOL_MOUNTING,
    FS_VOL_MOUNTED,
    FS_VOL_UNMOUNTED,
    FS_VOL_ERROR
} fs_vol_state_t;

typedef enum {
    FS_ACCESS_NONE = 0,
    FS_ACCESS_RW,
    FS_ACCESS_RO,
    FS_ACCESS_RAW
} fs_access_t;

typedef struct {
    fs_blockdev_t block;
    fs_card_state_t card_state;
    fs_vol_state_t  vol_state;
    uint64_t capacity_bytes;
    uint32_t sector_size;
    fs_part_table_t table;
    fs_access_t access[FS_MAX_PARTS];
    char mount_point[16];
    int mounted_index;
} fs_volume_t;

esp_err_t fs_attach(fs_volume_t* vol, sdmmc_card_t* card);
esp_err_t fs_scan(fs_volume_t* vol);
esp_err_t fs_mount_first(fs_volume_t* vol);
esp_err_t fs_read_sectors(fs_volume_t* vol, uint64_t lba, void* buf, size_t count);
void      fs_print_info(const fs_volume_t* vol);
/* Human-readable summary for rshell / serial. Writes into buf. */
int       fs_list(const fs_volume_t* vol, char* buf, size_t len);
esp_err_t fs_unmount(fs_volume_t* vol);

/* ext4 superblock fields (offset 1024). Read-only inspection. */
typedef struct {
    uint32_t block_count;
    uint32_t free_blocks;
    uint32_t inode_count;
    uint16_t magic;
    uint16_t state;         /* 1 clean, 2 errors */
    uint32_t feature_compat;
    uint32_t feature_incompat;
    char     label[16];
} fs_ext4_info_t;

esp_err_t fs_ext4_read_super(fs_volume_t* vol, const fs_part_t* part, fs_ext4_info_t* out);

void fs_set_last_volume(fs_volume_t* v);
fs_volume_t* fs_get_last_volume(void);

/* /fs ... from the serial or BLE command path. Writes the reply into out.
   Returns 1 if the line was a filesystem command. Backends stay in here. */
int fs_command(const char* line, char* out, size_t cap);


/* Lightweight presence check. Call from apps or a 15s timer. */
esp_err_t fs_poll(fs_volume_t* vol);

/* Mount or eject. target is "sd", "usb", or "all". */
esp_err_t fs_mount(fs_volume_t* vol, const char* target);
esp_err_t fs_eject(fs_volume_t* vol, const char* target);

/* Give the SD card to a PC over USB. Local /sdcard comes down. */
esp_err_t fs_expose(void);

esp_err_t fs_shutdown(void);
