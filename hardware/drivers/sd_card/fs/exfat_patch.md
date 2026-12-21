# exFAT enable

ESP-IDF FatFs supports exFAT but hardcodes it off.

`scripts/enable_exfat.py` runs at configure and edits
`$IDF_PATH/components/fatfs/src/ffconf.h`:

1. `#define FF_FS_EXFAT 0` becomes `1`. `FF_LBA64` stays 0.
2. `#define FF_USE_LABEL CONFIG_FATFS_USE_LABEL` becomes 1 only when that
   Kconfig bool is set, else 0.

The second edit is required. With exFAT on, `dir_read` compiles
`if (FF_USE_LABEL && vol)`. A bool left at `n` is not in `sdkconfig.h`,
so the bare name is an undeclared identifier and the fatfs component
fails. `#if FF_USE_LABEL` was fine. The C `if` is not.

Do not hand-edit that file unless the script did not run. A normal
`idf.py build` configures first and applies it. If the tree was already
configured before this script change, `idf.py reconfigure` then `idf.py build`.

No menuconfig option exists for exFAT. After the patch,
`esp_vfs_fat_sdspi_mount` mounts exFAT volumes. Detection already works
without the patch; mount falls back to raw if the flag is off.

License: review Microsoft exFAT terms for your distribution.

December 21, 2026, 15:47 CST
-overall goal: fatfs must compile with FF_FS_EXFAT on and the volume label option off
-what specific changes you performed in this update: enable_exfat.py now writes FF_USE_LABEL as 0 or 1 instead of the raw config name
-why: GCC reported CONFIG_FATFS_USE_LABEL undeclared in dir_read once the exFAT branch was compiled
