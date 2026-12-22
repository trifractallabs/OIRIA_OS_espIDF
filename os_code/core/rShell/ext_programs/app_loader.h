#pragma once
/*
 * App loader. One check path for a .orp.
 * app_load_orp reads, checks, loads, and opens. The proof of an open
 * that did not make its own window is a text window.
 * app_scan_installed admits every package and does not open them.
 */
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t app_load_orp(const char* path);

/* Walk /sdcard/apps. A bad package is logged. The rest are still admitted. */
esp_err_t app_scan_installed(void);

/* 1 after the app manager constructor. /app must not construct it. */
int apps_manager_ready(void);

/* /app list | /app open <name> | /app load <path> */
int app_command(const char* line, char* out, size_t cap);

/* Drop a prepared package. Safe if the name was never loaded. */
void app_elf_unload(const char* name);

#ifdef __cplusplus
}
#endif
