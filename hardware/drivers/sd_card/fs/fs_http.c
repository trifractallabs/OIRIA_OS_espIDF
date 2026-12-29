#include "fs_http.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "sdkconfig.h"
#if CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
#include "esp_crt_bundle.h"
#endif
#include <stdio.h>

static const char* TAG = "fs_http";

esp_err_t fs_http_get_n(const char* url, const char* dest_path, int max_bytes) {
    if (!url || !dest_path) return ESP_ERR_INVALID_ARG;
    FILE* f = fopen(dest_path, "wb");
    if (!f) {
        ESP_LOGE(TAG, "cannot open %s", dest_path);
        return ESP_FAIL;
    }
    esp_http_client_config_t cfg = {
        .url = url,
        .timeout_ms = 15000,
        .user_agent = "Oiria",
    };
#if CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
    cfg.crt_bundle_attach = esp_crt_bundle_attach;
#endif
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) { fclose(f); return ESP_FAIL; }
    esp_err_t err = esp_http_client_open(c, 0);
    if (err != ESP_OK) {
        esp_http_client_cleanup(c);
        fclose(f);
        return err;
    }
    int total = 0;
    char buf[1024];
    int n;
    while ((n = esp_http_client_read(c, buf, sizeof(buf))) > 0) {
        int wr = n;
        if (max_bytes > 0 && total + wr > max_bytes) wr = max_bytes - total;
        if (wr > 0) fwrite(buf, 1, wr, f);
        total += wr;
        if (max_bytes > 0 && total >= max_bytes) break;
    }
    esp_http_client_close(c);
    esp_http_client_cleanup(c);
    fclose(f);
    ESP_LOGI(TAG, "got %d bytes to %s", total, dest_path);
    return total > 0 ? ESP_OK : ESP_FAIL;
}

esp_err_t fs_http_get(const char* url, const char* dest_path) {
    return fs_http_get_n(url, dest_path, 0);
}