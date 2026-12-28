# Filesystem layer

## Real today

- **FAT12/16/32.** Mount and format through `esp_vfs_fat`. POSIX via VFS.
- **Probe.** FAT, exFAT, NTFS, ext4 signatures. No mount required.
- **MBR and GPT.** Full entry walk.
- **ext4.** Inspection path stays. Read/write mount is lwext4 via `fs_lwext4`.
  Mounts at `/ext4/` when a partition probes as ext4. Sector size must be 512.
- **Reformat.** Wipe path formats FAT. Reachable as `/fs reformat`.
  In-place stages the lower half to the upper half. Refuses if the card
  is too small. Preserves raw sectors, not files.
- **USB.** Host MSC is `espressif/usb_host_msc` `~1.1.4`. `fs_usb.c` uses it when the headers are present. A stick has not been proven from this tree. Device-mode MSC is a separate switch.
- **LittleFS.** Mount and format when the component is in the build.
  The 1 MiB `sys` partition mounts at `/sys` from `S_MEDIUM_HW`.
- **Query.** `fs_query` walks a root and filters by name, OFV mode, or tag.
  Fileviewer search accepts `type:` and `tag:`. `/fs query` does the same.
- **Door.** `/fs` is `fs_command` in `fs_cmd.c`. Callers include `fs_manager.h` only. Mount claims `RES_SD`. Eject releases it. File types are `ofv_mode.h`, not `d_sdc.h`.

## Still external

- **exFAT mount.** External. Probe sees the signature. Mount needs
  `FF_FS_EXFAT 1` in the IDF `ffconf.h`. See `exfat_patch.md`.
  FAT, ext4 read/write, and LittleFS are in this tree.
- **Per-file tags.** Type-level tags are real. A tag on one specific file
  is a stub.

## Rules

- No auto-format on the boot path.
- Reformat checks the probed type before it runs.
- Unknown filesystems stay raw.
- `/sys` is for small files. Not media.
