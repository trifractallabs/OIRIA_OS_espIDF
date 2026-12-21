#include "app_loader.h"
#include "orp.h"
#include "orp_hw.h"
#include "os_code/core/com/device_table.h"
#include "os_code/core/com/comp_table.h"
#include "esp_log.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * One check path. Hardware, then component versions, then elf_loader.
 * A bad file returns. It does not reboot.
 * Scan admits packages and does not open them. Opening every package
 * would ignore shutdown. Hibernate opens its own list after boot.
 * app_load_orp is the door that also opens one file.
 *
 * The ELF entry must call oiria_attach(create_app) and return.
 * The caps in the package are the grant. The entry does not choose them.
 */
static const char* TAG = "appload";

/* One package. A corrupt length must not eat the heap. */
#define ORP_MAX_BYTES (2 * 1024 * 1024)

extern esp_err_t app_elf_prepare(const uint8_t* elf, size_t n, const char* name, uint32_t caps);
extern esp_err_t app_elf_open(const char* name);

/* prereq_off is an offset inside the assets blob. 0 means none.
   Record: u16 count, then 20-byte rows: 16 name bytes, u16 major, u16 minor. */
static esp_err_t check_prereq(const orp_view_t* v)
{
    const uint8_t* p;
    size_t left;
    uint16_t count;
    if (!v->hdr.prereq_off || !v->assets) return ESP_OK;
    if (v->hdr.prereq_off >= v->assets_len) return ESP_ERR_INVALID_SIZE;
    p = v->assets + v->hdr.prereq_off;
    left = v->assets_len - v->hdr.prereq_off;
    if (left < 2) return ESP_ERR_INVALID_SIZE;
    count = (uint16_t)(p[0] | (p[1] << 8));
    p += 2;
    left -= 2;
    for (uint16_t i = 0; i < count; ++i) {
        char name[17];
        uint16_t major, minor;
        esp_err_t e;
        if (left < 20) return ESP_ERR_INVALID_SIZE;
        memcpy(name, p, 16);
        name[16] = 0;
        major = (uint16_t)(p[16] | (p[17] << 8));
        minor = (uint16_t)(p[18] | (p[19] << 8));
        e = comp_require(name, major, minor);
        if (e != ESP_OK) return e;
        p += 20;
        left -= 20;
    }
    return ESP_OK;
}

static esp_err_t admit(uint8_t* buf, size_t n, int open_now)
{
    orp_view_t v;
    dev_request_t reqs[12];
    const char* degraded[12];
    const char* critical[12];
    int nr, nd = 0, nc = 0;
    char name[33];
    esp_err_t e = orp_parse(buf, n, &v);
    if (e != ESP_OK) return e;
    if (!v.elf || !v.elf_len) return ESP_ERR_INVALID_SIZE;

    nr = orp_hw_to_requests(v.hdr.perms.hw, reqs, 12);
    device_table_check_all(reqs, nr, degraded, &nd, critical, &nc, 12);
    for (int i = 0; i < nd; ++i)
        ESP_LOGW(TAG, "%s wants %s, degraded", v.hdr.perms.name, degraded[i]);
    if (nc) {
        for (int i = 0; i < nc; ++i)
            ESP_LOGE(TAG, "%s needs %s, missing", v.hdr.perms.name, critical[i]);
        return ESP_ERR_NOT_SUPPORTED;
    }

    e = check_prereq(&v);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "%s component check failed", v.hdr.perms.name);
        return e;
    }

    memcpy(name, v.hdr.perms.name, 32);
    name[32] = 0;
    e = app_elf_prepare(v.elf, v.elf_len, name[0] ? name : "app", v.hdr.perms.caps);
    if (e != ESP_OK) return e;
    if (!open_now) return ESP_OK;
    return app_elf_open(name[0] ? name : "app");
}

static esp_err_t read_orp(const char* path, uint8_t** out, size_t* out_n)
{
    FILE* f;
    long n;
    uint8_t* buf;
    *out = NULL;
    *out_n = 0;
    f = fopen(path, "rb");
    if (!f) return ESP_ERR_NOT_FOUND;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return ESP_FAIL; }
    n = ftell(f);
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return ESP_FAIL; }
    if (n <= 0 || n > ORP_MAX_BYTES) { fclose(f); return ESP_ERR_INVALID_SIZE; }
    buf = malloc((size_t)n);
    if (!buf) { fclose(f); return ESP_ERR_NO_MEM; }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        fclose(f);
        return ESP_FAIL;
    }
    fclose(f);
    *out = buf;
    *out_n = (size_t)n;
    return ESP_OK;
}

esp_err_t app_load_orp(const char* path)
{
    uint8_t* buf = NULL;
    size_t n = 0;
    esp_err_t e;
    if (!path) return ESP_ERR_INVALID_ARG;
    e = read_orp(path, &buf, &n);
    if (e != ESP_OK) return e;
    e = admit(buf, n, 1);
    free(buf);
    if (e != ESP_OK) ESP_LOGE(TAG, "%s did not start", path);
    return e;
}

static int ends_with_orp(const char* name)
{
    size_t n;
    if (!name) return 0;
    n = strlen(name);
    return n > 4 && strcmp(name + n - 4, ".orp") == 0;
}

static int file_there(const char* path)
{
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

static int path_ok(char* path, size_t cap, const char* fmt, const char* name)
{
    int wr = snprintf(path, cap, fmt, name);
    return wr > 0 && wr < (int)cap;
}

esp_err_t app_scan_installed(void)
{
    DIR* d = opendir("/sdcard/apps");
    struct dirent* de;
    int admitted = 0;
    if (!d) {
        ESP_LOGI(TAG, "no /sdcard/apps");
        return ESP_ERR_NOT_FOUND;
    }
    while ((de = readdir(d)) != NULL) {
        char path[160];
        uint8_t* buf = NULL;
        size_t n = 0;
        esp_err_t e;
        if (de->d_name[0] == '.') continue;
        if (ends_with_orp(de->d_name)) {
            if (!path_ok(path, sizeof(path), "/sdcard/apps/%s", de->d_name)) continue;
        } else {
            char nested[160];
            int wr;
            if (!path_ok(nested, sizeof(nested), "/sdcard/apps/%s", de->d_name)) continue;
            wr = snprintf(path, sizeof(path), "%s/%s.orp", nested, de->d_name);
            if (wr < 0 || wr >= (int)sizeof(path)) continue;
            if (!file_there(path)) {
                wr = snprintf(path, sizeof(path), "%s/app.orp", nested);
                if (wr < 0 || wr >= (int)sizeof(path)) continue;
            }
        }
        if (!file_there(path)) continue;
        e = read_orp(path, &buf, &n);
        if (e == ESP_OK) e = admit(buf, n, 0);
        free(buf);
        if (e == ESP_OK) admitted++;
        else ESP_LOGW(TAG, "%s not admitted (%s)", path, esp_err_to_name(e));
    }
    closedir(d);
    ESP_LOGI(TAG, "admitted %d package%s", admitted, admitted == 1 ? "" : "s");
    return ESP_OK;
}
