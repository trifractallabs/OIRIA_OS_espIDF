#include "fs_sync.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <errno.h>
#include <unistd.h>

static const char *TAG = "fs_sync";

/* One package, a font, or a config. A card image goes over USB expose. */
#define SYNC_MAX (256 * 1024)

static SemaphoreHandle_t s_mu;
static FILE *s_out;
static size_t s_left;
static char s_path[160];
static void (*s_send)(const void *, size_t);

static void lock(void)
{
    if (!s_mu) s_mu = xSemaphoreCreateMutex();
    if (s_mu) xSemaphoreTake(s_mu, portMAX_DELAY);
}

static void unlock(void)
{
    if (s_mu) xSemaphoreGive(s_mu);
}

static int path_ok(const char *path)
{
    size_t n;
    if (!path) return 0;
    n = strlen(path);
    if (n < 9 || n >= 160) return 0;
    if (strncmp(path, "/sdcard/", 8) != 0) return 0;
    if (strstr(path, "..")) return 0;
    return 1;
}

static int path_ok(const char *path)
{
    size_t n;
    if (!path) return 0;
    n = strlen(path);
    if (n < 9 || n >= 160) return 0;
    if (strncmp(path, "/sdcard/", 8) != 0) return 0;
    if (strstr(path, "..")) return 0;
    return 1;
}

static int copy_path(char *dst, const char *path)
{
    size_t n = 0;
    if (!path) return 0;
    while (path[n] && path[n] != '\r' && path[n] != '\n' && n + 1 < 160) {
        dst[n] = path[n];
        n++;
    }
    while (n && dst[n - 1] == ' ') n--;
    dst[n] = 0;
    return path_ok(dst);
}

static void ensure_dirs(const char *path)
{
    char tmp[160];
    size_t i;
    memcpy(tmp, path, strlen(path) + 1);
    for (i = 1; tmp[i]; i++) {
        if (tmp[i] != '/') continue;
        tmp[i] = 0;
        if (strcmp(tmp, "/sdcard") != 0) mkdir(tmp, 0775);
        tmp[i] = '/';
    }
}

static void send(const char *s)
{
    if (s_send && s) s_send(s, strlen(s));
}

static void drop_partial(void)
{
    if (s_out) {
        fclose(s_out);
        s_out = NULL;
    }
    s_left = 0;
    if (s_path[0]) {
        unlink(s_path);
        s_path[0] = 0;
    }
}

static int abort_packet(const uint8_t *data, size_t n)
{
    while (n && (data[n - 1] == '\r' || data[n - 1] == '\n' || data[n - 1] == 0))
        n--;
    return n == 9 && memcmp(data, "/fs abort", 9) == 0;
}

void fs_sync_set_out(void (*fn)(const void *, size_t))
{
    s_send = fn;
}

int fs_sync_active(void)
{
    return s_out != NULL;
}

void fs_sync_abort(void)
{
    lock();
    if (s_out) {
        drop_partial();
        ESP_LOGW(TAG, "push aborted");
        send("fs: aborted\r\n");
    }
    unlock();
}

esp_err_t fs_sync_begin(const char *path, size_t n)
{
    char clean[160];
    FILE *f;
    if (!copy_path(clean, path)) return ESP_ERR_INVALID_ARG;
    if (n > SYNC_MAX) return ESP_ERR_INVALID_SIZE;
    lock();
    if (s_out) drop_partial();
    ensure_dirs(clean);
    f = fopen(clean, "wb");
    if (!f) {
        unlock();
        ESP_LOGE(TAG, "open %s: %d", clean, errno);
        return ESP_FAIL;
    }
    memcpy(s_path, clean, strlen(clean) + 1);
    s_out = f;
    s_left = n;
    if (n == 0) {
        fclose(s_out);
        s_out = NULL;
        s_path[0] = 0;
    }
    unlock();
    ESP_LOGI(TAG, "push %s %u", clean, (unsigned)n);
    return ESP_OK;
}

int fs_sync_take(const uint8_t *data, size_t n)
{
    size_t take;
    size_t wr;
    if (!s_out || !data) return 0;
    if (abort_packet(data, n)) {
        fs_sync_abort();
        return 1;
    }
    lock();
    if (!s_out) {
        unlock();
        return 0;
    }
    take = n > s_left ? s_left : n;
    wr = fwrite(data, 1, take, s_out);
    if (wr != take) {
        drop_partial();
        unlock();
        send("fs: push failed\r\n");
        return 1;
    }
    s_left -= take;
    if (s_left == 0) {
        fclose(s_out);
        s_out = NULL;
        s_path[0] = 0;
        unlock();
        send("fs: done\r\n");
        return 1;
    }
    unlock();
    return 1;
}

esp_err_t fs_sync_pull(const char *path)
{
    char clean[160];
    FILE *f;
    struct stat st;
    char hdr[32];
    uint8_t buf[180];
    size_t left;
    if (!copy_path(clean, path)) return ESP_ERR_INVALID_ARG;
    if (!s_send) return ESP_ERR_NOT_SUPPORTED;
    if (stat(clean, &st) != 0 || st.st_size < 0) return ESP_ERR_NOT_FOUND;
    if ((size_t)st.st_size > SYNC_MAX) return ESP_ERR_INVALID_SIZE;
    f = fopen(clean, "rb");
    if (!f) return ESP_FAIL;
    snprintf(hdr, sizeof(hdr), "fs: %u\r\n", (unsigned)st.st_size);
    s_send(hdr, strlen(hdr));
    left = (size_t)st.st_size;
    while (left) {
        size_t n = left > sizeof(buf) ? sizeof(buf) : left;
        size_t got = fread(buf, 1, n, f);
        if (got != n) {
            fclose(f);
            return ESP_FAIL;
        }
        s_send(buf, got);
        left -= got;
    }
    fclose(f);
    ESP_LOGI(TAG, "pull %s %u", clean, (unsigned)st.st_size);
    return ESP_OK;
}
