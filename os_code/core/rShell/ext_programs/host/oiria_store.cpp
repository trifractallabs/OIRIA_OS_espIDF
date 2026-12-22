#include "host/oiria_host.hpp"
/* Syscall boundary. A package does not include the image driver. */
#include "hardware/drivers/image/img.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <stdio.h>
#include <string.h>
#include <dirent.h>

/* File calls block on the card. A spinlock cannot cover them.
   One mutex owns the table and each FILE. */
static StaticSemaphore_t s_file_mtx_buf;
static FILE* s_file[oiria_host_limits_t::files];
static AppBase* s_owner[oiria_host_limits_t::files];

static SemaphoreHandle_t file_mtx(void)
{
    /* First call is from a task. The compiler runs this init once. */
    static SemaphoreHandle_t m = xSemaphoreCreateMutexStatic(&s_file_mtx_buf);
    return m;
}

static void file_lock(void)
{
    xSemaphoreTake(file_mtx(), portMAX_DELAY);
}

static void file_unlock(void)
{
    xSemaphoreGive(file_mtx());
}

namespace oiria {

int path_ok(const char* path, int write)
{
    if (!path || path[0] != '/' || strstr(path, "..")) return 0;
    if (strncmp(path, "/sdcard/", 8) == 0 || strcmp(path, "/sdcard") == 0) return 1;
    if (!write && (strncmp(path, "/sys/", 5) == 0 || strcmp(path, "/sys") == 0)) return 1;
    return 0;
}

void drop_files(AppBase* app)
{
    FILE* close_list[oiria_host_limits_t::files];
    int n = 0;
    if (!app) return;
    file_lock();
    for (int i = 0; i < oiria_host_limits_t::files; ++i) {
        if (s_owner[i] != app || !s_file[i]) continue;
        close_list[n++] = s_file[i];
        s_file[i] = nullptr;
        s_owner[i] = nullptr;
    }
    file_unlock();
    for (int i = 0; i < n; ++i) fclose(close_list[i]);
}

}

extern "C" int oiria_file_open(const char* path, int write)
{
    AppBase* a = oiria::caller();
    FILE* f;
    int slot = -1;
    if (!a || !oiria::need(a, AppCapability::USES_SD_CARD)) return -1;
    if (!oiria::path_ok(path, write)) return -1;
    f = fopen(path, write ? "r+b" : "rb");
    if (!f && write) f = fopen(path, "w+b");
    if (!f) return -1;
    file_lock();
    for (int i = 0; i < oiria_host_limits_t::files; ++i) {
        if (!s_file[i]) { slot = i; break; }
    }
    if (slot >= 0) {
        s_file[slot] = f;
        s_owner[slot] = a;
    }
    file_unlock();
    if (slot < 0) {
        fclose(f);
        return -1;
    }
    return slot;
}

extern "C" int oiria_file_read(int fd, void* buf, int n)
{
    AppBase* a = oiria::caller();
    FILE* f = nullptr;
    int got;
    if (!a || !buf || n < 1 || fd < 0 || fd >= oiria_host_limits_t::files) return -1;
    file_lock();
    if (s_owner[fd] == a) f = s_file[fd];
    if (!f) {
        file_unlock();
        return -1;
    }
    got = (int)fread(buf, 1, (size_t)n, f);
    file_unlock();
    return got;
}

extern "C" int oiria_file_write(int fd, const void* buf, int n)
{
    AppBase* a = oiria::caller();
    FILE* f = nullptr;
    int got;
    if (!a || !oiria::need(a, AppCapability::USES_SD_CARD)) return -1;
    if (!buf || n < 1 || fd < 0 || fd >= oiria_host_limits_t::files) return -1;
    file_lock();
    if (s_owner[fd] == a) f = s_file[fd];
    if (!f) {
        file_unlock();
        return -1;
    }
    got = (int)fwrite(buf, 1, (size_t)n, f);
    file_unlock();
    return got;
}

extern "C" int oiria_file_close(int fd)
{
    AppBase* a = oiria::caller();
    FILE* f = nullptr;
    if (!a || fd < 0 || fd >= oiria_host_limits_t::files) return -1;
    file_lock();
    if (s_owner[fd] == a && s_file[fd]) {
        f = s_file[fd];
        s_file[fd] = nullptr;
        s_owner[fd] = nullptr;
    }
    file_unlock();
    if (!f) return -1;
    fclose(f);
    return 0;
}

extern "C" int oiria_file_list(const char* dir, char* out, int cap)
{
    AppBase* a = oiria::caller();
    DIR* d;
    struct dirent* de;
    int wr = 0;
    if (!a || !oiria::need(a, AppCapability::USES_SD_CARD) || !out || cap < 2) return -1;
    if (!oiria::path_ok(dir, 0)) return -1;
    d = opendir(dir);
    if (!d) return -1;
    out[0] = 0;
    while ((de = readdir(d)) != nullptr) {
        int n;
        if (de->d_name[0] == '.') continue;
        n = snprintf(out + wr, (size_t)cap - (size_t)wr, "%s\n", de->d_name);
        if (n < 0 || n >= cap - wr) break;
        wr += n;
    }
    closedir(d);
    return wr;
}

extern "C" int oiria_image_load(const char* path, uint16_t* dest, int dw, int dh)
{
    AppBase* a = oiria::caller();
    if (!a || !oiria::need(a, AppCapability::USES_SD_CARD)) return -1;
    if (!oiria::path_ok(path, 0) || !dest || dw < 1 || dh < 1) return -1;
    if (dw > oiria_host_limits_t::bitmap_side || dh > oiria_host_limits_t::bitmap_side) return -1;
    return img_load(path, dest, dw, dh) ? 0 : -1;
}
