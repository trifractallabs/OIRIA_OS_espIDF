#pragma once
/* Phone file sync. USB is /fs expose: the card becomes a drive and
   /sdcard goes down. This is the wireless half, on the BLE notify link.
   One file at a time. 256 KiB. A bigger copy uses expose.
   /fs push <path> <size> then the next writes are the bytes.
   /fs pull <path> notifies "fs: <size>\r\n" and then the bytes.
   A write whose whole payload is "/fs abort" cancels a push. */
#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

void fs_sync_set_out(void (*send)(const void *data, size_t n));
int fs_sync_active(void);
/* 1 if a push was open and this buffer was written or was the abort. */
int fs_sync_take(const uint8_t *data, size_t n);
esp_err_t fs_sync_begin(const char *path, size_t n);
esp_err_t fs_sync_pull(const char *path);
void fs_sync_abort(void);
