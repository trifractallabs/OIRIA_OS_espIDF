#pragma once
/*
 * HTTP GET to a file. One function. aria2 is not here.
 */
#include "esp_err.h"

esp_err_t fs_http_get(const char* url, const char* dest_path);
/* Same, but stop after max_bytes. Zero means no cap. */
esp_err_t fs_http_get_n(const char* url, const char* dest_path, int max_bytes);
