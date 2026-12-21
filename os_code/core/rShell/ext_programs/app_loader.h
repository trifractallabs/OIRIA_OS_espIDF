#pragma once
/*
 * App loader. One check path for a .orp.
 * app_load_orp reads, checks, loads, and opens. The proof of an open
 * that did not make its own window is a text window.
 * app_scan_installed admits every package and does not open them.
 */
#include "esp_err.h"

esp_err_t app_load_orp(const char* path);

/* Walk /sdcard/apps. A bad package is logged. The rest are still admitted. */
esp_err_t app_scan_installed(void);
