#include "host/oiria_host.hpp"
#include "os_code/core/rShell/rshell_appmanager.hpp"
#include "os_code/core/rShell/streams/rshell_pool.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include <cstring>

/* Pools are the app's DataPool list. Pipes are pipe_apps.
   The unread chunk is the package side of on_stream_data. */

static const char* TAG = "oiria";

static StaticSemaphore_t s_link_mtx_buf;

struct StreamSlot {
    AppBase* app;
    int n;
    uint8_t buf[oiria_host_limits_t::pipe_bytes];
};

struct LinkSlot {
    AppBase* app;
    char name[32];
};

static StreamSlot s_stream[oiria_host_limits_t::stream_slots];
static LinkSlot s_link[oiria_host_limits_t::stream_slots];

static SemaphoreHandle_t link_mtx(void)
{
    static SemaphoreHandle_t m = xSemaphoreCreateMutexStatic(&s_link_mtx_buf);
    return m;
}

static void link_lock(void) { xSemaphoreTake(link_mtx(), portMAX_DELAY); }
static void link_unlock(void) { xSemaphoreGive(link_mtx()); }

static int name_ok(const char* name)
{
    size_t n;
    if (!name || !name[0]) return 0;
    n = strlen(name);
    if (n > 31 || strchr(name, '/')) return 0;
    return 1;
}

namespace oiria {

void drop_link(AppBase* app)
{
    int i;
    if (!app) return;
    link_lock();
    for (i = 0; i < oiria_host_limits_t::stream_slots; ++i) {
        if (s_stream[i].app == app) {
            s_stream[i].app = nullptr;
            s_stream[i].n = 0;
        }
        if (s_link[i].app == app) {
            s_link[i].app = nullptr;
            s_link[i].name[0] = 0;
        }
    }
    link_unlock();
}

int stream_store(AppBase* app, const void* buf, int n)
{
    int i;
    int free_i = -1;
    if (!app || !buf || n < 1 || n > oiria_host_limits_t::pipe_bytes) return -1;
    link_lock();
    for (i = 0; i < oiria_host_limits_t::stream_slots; ++i) {
        if (s_stream[i].app == app) {
            memcpy(s_stream[i].buf, buf, (size_t)n);
            s_stream[i].n = n;
            link_unlock();
            return 0;
        }
        if (!s_stream[i].app && free_i < 0) free_i = i;
    }
    if (free_i < 0) {
        link_unlock();
        ESP_LOGW(TAG, "pipe queue full");
        return -1;
    }
    s_stream[free_i].app = app;
    memcpy(s_stream[free_i].buf, buf, (size_t)n);
    s_stream[free_i].n = n;
    link_unlock();
    return 0;
}

}

static DataPool* pool_at(AppBase* app, int id)
{
    const auto& pools = app->get_owned_pools();
    if (id < 0 || id >= (int)pools.size() || !pools[(size_t)id]) return nullptr;
    return pools[(size_t)id].get();
}

extern "C" int oiria_pool_open(int bytes)
{
    AppBase* a = oiria::caller();
    std::shared_ptr<DataPool> pool;
    if (!a || bytes < 1 || bytes > oiria_host_limits_t::pool_bytes) return -1;
    if ((int)a->get_owned_pools().size() >= oiria_host_limits_t::pools) return -1;
    pool = a->establish_pool((size_t)bytes, STORAGE_PSRAM);
    if (!pool) return -1;
    return (int)a->get_owned_pools().size() - 1;
}

extern "C" int oiria_pool_read(int id, void* buf, int n, int offset)
{
    AppBase* a = oiria::caller();
    DataPool* pool;
    int room;
    if (!a || !buf || n < 1 || offset < 0) return -1;
    pool = pool_at(a, id);
    if (!pool) return -1;
    room = (int)pool->size() - offset;
    if (room < 1) return -1;
    if (n > room) n = room;
    if (!pool->copy_to(static_cast<std::byte*>(buf), (size_t)n, (size_t)offset)) return -1;
    return n;
}

extern "C" int oiria_pool_write(int id, const void* buf, int n, int offset)
{
    AppBase* a = oiria::caller();
    DataPool* pool;
    int room;
    if (!a || !buf || n < 1 || offset < 0) return -1;
    pool = pool_at(a, id);
    if (!pool) return -1;
    room = (int)pool->size() - offset;
    if (room < 1) return -1;
    if (n > room) n = room;
    if (!pool->copy_from(static_cast<const std::byte*>(buf), (size_t)n, (size_t)offset)) return -1;
    return n;
}

extern "C" int oiria_pipe_link(const char* name)
{
    AppBase* a = oiria::caller();
    std::shared_ptr<AppBase> self;
    std::shared_ptr<AppBase> other;
    int i;
    int free_i = -1;
    if (!a || !name_ok(name)) return -1;
    if (!oiria::need(a, AppCapability::STREAM_OUT_CAPABLE)) return -1;
    self = appManager::instance().get_app_by_name(a->get_app_name());
    other = appManager::instance().get_app_by_name(name);
    if (!self || !other || self.get() == other.get()) return -1;
    if (!other->require_capability(AppCapability::STREAM_IN_CAPABLE, "pipe")) return -1;
    link_lock();
    for (i = 0; i < oiria_host_limits_t::stream_slots; ++i) {
        if (s_link[i].app == a) {
            int same = strcmp(s_link[i].name, name) == 0;
            link_unlock();
            return same ? 0 : -1;
        }
        if (!s_link[i].app && free_i < 0) free_i = i;
    }
    if (free_i < 0) {
        link_unlock();
        ESP_LOGW(TAG, "pipe link table full");
        return -1;
    }
    s_link[free_i].app = a;
    memcpy(s_link[free_i].name, name, strlen(name) + 1);
    link_unlock();
    if (appManager::instance().pipe_apps(self, other, direct) != AppOpStatus::Ok) {
        link_lock();
        if (s_link[free_i].app == a) {
            s_link[free_i].app = nullptr;
            s_link[free_i].name[0] = 0;
        }
        link_unlock();
        return -1;
    }
    return 0;
}

extern "C" int oiria_pipe_write(const void* buf, int n)
{
    AppBase* a = oiria::caller();
    char name[32];
    std::shared_ptr<AppBase> other;
    DataItem item;
    int i;
    int found = 0;
    if (!a || !buf || n < 1 || n > oiria_host_limits_t::pipe_bytes) return -1;
    if (!oiria::need(a, AppCapability::STREAM_OUT_CAPABLE)) return -1;
    link_lock();
    for (i = 0; i < oiria_host_limits_t::stream_slots; ++i) {
        if (s_link[i].app != a) continue;
        memcpy(name, s_link[i].name, sizeof(name));
        found = 1;
        break;
    }
    link_unlock();
    if (!found) return -1;
    other = appManager::instance().get_app_by_name(name);
    if (!other || !other->has_capability(AppCapability::STREAM_IN_CAPABLE)) return -1;
    memset(&item, 0, sizeof(item));
    item.source_type = SOURCE_DATA_GENERATOR_TASK;
    item.payload = (uint8_t*)buf;
    item.payload_len = (size_t)n;
    oiria_caller_push(other.get());
    other->on_stream_data(&item);
    oiria_caller_pop();
    return n;
}

extern "C" int oiria_pipe_read(void* buf, int n)
{
    AppBase* a = oiria::caller();
    int i;
    int got = 0;
    if (!a || !buf || n < 1) return -1;
    if (!oiria::need(a, AppCapability::STREAM_IN_CAPABLE)) return -1;
    link_lock();
    for (i = 0; i < oiria_host_limits_t::stream_slots; ++i) {
        if (s_stream[i].app != a || s_stream[i].n < 1) continue;
        if (n > s_stream[i].n) n = s_stream[i].n;
        memcpy(buf, s_stream[i].buf, (size_t)n);
        s_stream[i].n = 0;
        got = n;
        break;
    }
    link_unlock();
    return got;
}
