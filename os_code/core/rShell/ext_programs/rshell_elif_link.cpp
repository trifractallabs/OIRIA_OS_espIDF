#include "os_code/core/rShell/ext_programs/rshell_elif_link.hpp"
#include "os_code/core/rShell/rshell_appmanager.hpp"
#include "os_code/core/rShell/ext_programs/host_syms.h"
#include "os_code/core/rShell/ext_programs/app_loader.h"
#include "os_code/core/rShell/ext_programs/elf_imports.h"
#include "os_code/core/rShell/ext_programs/orp.h"
#include "os_code/core/rShell/ext_programs/host/oiria_host.hpp"
#include "os_code/applications/menu/menu_app.hpp"
#include "os_code/middle_layer/input/input_handler.hpp"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <cstring>
#include <cstdlib>
#include <stdio.h>
#include <strings.h>

static const char* TAG = "ElifLoader";

/* The ELF entry has no context pointer. This is the load in progress.
   One load at a time: boot scan is one task. */
struct Offer {
    const char* name = nullptr;
    uint32_t caps = 0;
    std::shared_ptr<AppBase> app;
    int called = 0;
};
static Offer s_offer;

/* A package is plain C. These five pointers are the app. The class is
   AppBase so the rest of the OS does not grow a second app type. */
class PackageApp : public AppBase {
public:
    PackageApp(const ApplicationConfig& cfg, const oiria_app_ops& ops)
        : AppBase(cfg), ops_(ops) {}
    void on_start() override { if (ops_.on_start) ops_.on_start(); }
    void on_stop() override {
        oiria_caller_push(this);
        if (ops_.on_stop) ops_.on_stop();
        oiria_caller_pop();
    }
    void tick_app(uint32_t dt) override { if (ops_.on_tick) ops_.on_tick(dt); }
    void receive_event_input(const void* event) override {
        const InputEvent* ev;
        if (!ops_.on_input || !event) return;
        ev = static_cast<const InputEvent*>(event);
        ops_.on_input(ev->key, static_cast<uint8_t>(ev->action),
                      static_cast<uint8_t>(ev->source_device_type), ev->delta);
    }
    void on_wake(int reason) override { if (ops_.on_wake) ops_.on_wake(reason); }
    void on_pause() override {
        oiria_caller_push(this);
        if (ops_.on_pause) ops_.on_pause();
        oiria_caller_pop();
    }
    void on_resume() override {
        oiria_caller_push(this);
        if (ops_.on_resume) ops_.on_resume();
        oiria_caller_pop();
    }
    void on_stream_data(const DataItem* item) override {
        int n;
        if (!item || !item->payload || item->payload_len < 1) return;
        n = (int)item->payload_len;
        if (n > oiria_host_limits_t::pipe_bytes) n = oiria_host_limits_t::pipe_bytes;
        oiria::stream_store(this, item->payload, n);
        if (!ops_.on_stream) return;
        oiria_caller_push(this);
        ops_.on_stream(item->payload, n);
        oiria_caller_pop();
    }
private:
    oiria_app_ops ops_;
};

extern "C" int oiria_attach(void* create_fn)
{
    ApplicationConfig cfg;
    AppFactoryFunc factory;
    if (!s_offer.name || !create_fn || s_offer.called) return -1;
    factory = (AppFactoryFunc)create_fn;
    cfg.name = s_offer.name;
    cfg.stack_size_bytes = 8192;
    cfg.priority = 5;
    cfg.tick_rate_hz = 10;
    cfg.from_package = true;
    /* The package's bits, including zero. The ELF does not choose them. */
    cfg.capabilities = s_offer.caps;
    s_offer.app = factory(cfg);
    s_offer.called = 1;
    if (!s_offer.app) return -1;
    ESP_LOGI(TAG, "attached %s caps=0x%lx", s_offer.name, (unsigned long)s_offer.caps);
    return 0;
}

extern "C" int oiria_attach_app(const oiria_app_ops* ops)
{
    ApplicationConfig cfg;
    if (!s_offer.name || !ops || s_offer.called) return -1;
    cfg.name = s_offer.name;
    cfg.stack_size_bytes = 8192;
    cfg.priority = 5;
    cfg.tick_rate_hz = 10;
    cfg.from_package = true;
    cfg.capabilities = s_offer.caps;
    s_offer.app = std::make_shared<PackageApp>(cfg, *ops);
    s_offer.called = 1;
    if (!s_offer.app) return -1;
    ESP_LOGI(TAG, "attached %s caps=0x%lx", s_offer.name, (unsigned long)s_offer.caps);
    return 0;
}

static int ensure_syms(void)
{
    static int ready;
    static const struct esp_elfsym tab[] = {
        ESP_ELFSYM_EXPORT(oiria_attach),
        ESP_ELFSYM_END
    };
    int r;
    if (ready) return 0;
    if (host_syms_register() != 0) return -1;
    r = esp_elf_register_symbol(tab);
    if (r != 0 && r != -EEXIST) {
        ESP_LOGE(TAG, "attach symbol %d", r);
        return r;
    }
    ready = 1;
    return 0;
}

RshellElifLoader& RshellElifLoader::instance() {
    static RshellElifLoader inst;
    return inst;
}

bool RshellElifLoader::read_file(const std::string& path, uint8_t** out, size_t* out_n)
{
    int fd;
    struct stat st;
    uint8_t* buf;
    ssize_t nread;
    if (!out || !out_n) return false;
    *out = nullptr;
    *out_n = 0;
    fd = open(path.c_str(), O_RDONLY);
    if (fd < 0) {
        ESP_LOGE(TAG, "open %s failed", path.c_str());
        return false;
    }
    if (fstat(fd, &st) != 0 || st.st_size <= 0) {
        close(fd);
        return false;
    }
    buf = (uint8_t*)heap_caps_malloc((size_t)st.st_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) buf = (uint8_t*)malloc((size_t)st.st_size);
    if (!buf) {
        close(fd);
        return false;
    }
    nread = read(fd, buf, (size_t)st.st_size);
    close(fd);
    if (nread != st.st_size) {
        free(buf);
        return false;
    }
    *out = buf;
    *out_n = (size_t)st.st_size;
    return true;
}

std::shared_ptr<AppBase> RshellElifLoader::load_image(const void* elf, size_t n,
                                                      const std::string& name,
                                                      uint32_t caps)
{
    auto have = loaded_apps.find(name);
    uint8_t* owned = nullptr;
    const uint8_t* image;
    int rel;
    std::shared_ptr<AppBase> app;
    if (have != loaded_apps.end() && have->second.app) return have->second.app;
    if (!elf || !n || name.empty()) return nullptr;
    if (ensure_syms() != 0) return nullptr;

    /* relocate requires a 4-byte aligned buffer. An ORP slice may not be. */
    if (((uintptr_t)elf & 3) == 0) {
        image = (const uint8_t*)elf;
    } else {
        owned = (uint8_t*)malloc(n);
        if (!owned) return nullptr;
        memcpy(owned, elf, n);
        image = owned;
    }

    if (elf_imports_allowed(image, n) != ESP_OK) {
        free(owned);
        return nullptr;
    }

    LoadedApp slot;
    slot.name = name;
    slot.memory_used = n;
    if (esp_elf_init(&slot.elf) < 0) {
        free(owned);
        return nullptr;
    }
    slot.elf_live = 1;
    rel = esp_elf_relocate(&slot.elf, image, n);
    free(owned);
    if (rel < 0) {
        ESP_LOGE(TAG, "relocate %s: %d", name.c_str(), rel);
        esp_elf_deinit(&slot.elf);
        return nullptr;
    }

    s_offer.name = name.c_str();
    s_offer.caps = caps;
    s_offer.app.reset();
    s_offer.called = 0;
    /* Entry must call oiria_attach and return. The app task starts later. */
    esp_elf_request(&slot.elf, 0, 0, nullptr);
    s_offer.name = nullptr;
    app = s_offer.app;
    s_offer.app.reset();
    if (!s_offer.called || !app) {
        ESP_LOGE(TAG, "%s entry did not call oiria_attach", name.c_str());
        esp_elf_deinit(&slot.elf);
        return nullptr;
    }
    slot.app = app;
    loaded_apps[name] = slot;
    return app;
}

std::shared_ptr<AppBase> RshellElifLoader::load_from_sd(const std::string& path)
{
    uint8_t* buf = nullptr;
    size_t n = 0;
    std::string app_name = path;
    std::shared_ptr<AppBase> app;
    const uint8_t* image;
    size_t image_n;
    uint32_t caps;
    size_t slash;
    size_t dot;
    for (const auto& it : loaded_apps) {
        if (it.second.elf_path == path && it.second.app) return it.second.app;
    }
    if (!read_file(path, &buf, &n)) return nullptr;
    slash = app_name.find_last_of('/');
    if (slash != std::string::npos) app_name = app_name.substr(slash + 1);
    dot = app_name.find_last_of('.');
    if (dot != std::string::npos) app_name = app_name.substr(0, dot);
    image = buf;
    image_n = n;
    /* A raw ELF has no permission block. An ORP grant is the header, including zero. */
    caps = static_cast<uint32_t>(AppCapability::FULLSCREEN) |
           static_cast<uint32_t>(AppCapability::NEEDS_WINDOW);
    if (n >= 4 && memcmp(buf, "ORP1", 4) == 0) {
        orp_view_t v;
        char name[33];
        if (orp_parse(buf, n, &v) != ESP_OK || !v.elf || !v.elf_len) {
            free(buf);
            return nullptr;
        }
        memcpy(name, v.hdr.perms.name, 32);
        name[32] = 0;
        if (name[0]) app_name = name;
        caps = v.hdr.perms.caps;
        image = v.elf;
        image_n = v.elf_len;
    } else {
        ESP_LOGW(TAG, "%s is not an ORP, window caps only", path.c_str());
    }
    app = load_image(image, image_n, app_name, caps);
    free(buf);
    if (app) {
        auto it = loaded_apps.find(app_name);
        if (it != loaded_apps.end()) it->second.elf_path = path;
    }
    return app;
}

std::shared_ptr<AppBase> RshellElifLoader::load_package(const std::string& path,
                                                        const std::string& name,
                                                        uint32_t caps)
{
    uint8_t* buf = nullptr;
    size_t n = 0;
    std::shared_ptr<AppBase> app;
    if (!read_file(path, &buf, &n)) return nullptr;
    app = load_image(buf, n, name, caps);
    free(buf);
    if (app) {
        auto it = loaded_apps.find(name);
        if (it != loaded_apps.end()) it->second.elf_path = path;
    }
    return app;
}

bool RshellElifLoader::unload_app(const std::string& name)
{
    auto it = loaded_apps.find(name);
    if (it == loaded_apps.end()) return false;
    if (it->second.app) {
        it->second.app->stop_task();
        it->second.app.reset();
    }
    appManager::instance().unregister_dynamic_app(name);
    if (it->second.elf_live) {
        esp_elf_deinit(&it->second.elf);
        it->second.elf_live = 0;
    }
    loaded_apps.erase(it);
    return true;
}

bool RshellElifLoader::is_app_loaded(const std::string& name) const
{
    return loaded_apps.find(name) != loaded_apps.end();
}

std::vector<std::string> RshellElifLoader::get_loaded_apps() const
{
    std::vector<std::string> names;
    for (const auto& it : loaded_apps) names.push_back(it.first);
    return names;
}

bool RshellElifLoader::register_loaded_app(const std::string& name,
                                           std::shared_ptr<AppBase> app,
                                           uint32_t caps)
{
    AppManifest manifest;
    if (!app) return false;
    manifest.name = name;
    manifest.display_name = name;
    manifest.description = "Dynamic ELF app";
    manifest.capabilities = caps;
    manifest.stack_size_bytes = 8192;
    manifest.priority = 5;
    manifest.tick_rate_hz = 10;
    /* Open starts this object. It does not construct another. */
    manifest.is_system_app = false;
    manifest.create = [app](const ApplicationConfig& cfg) { (void)cfg; return app; };
    appManager::instance().register_dynamic_app(manifest);
    return true;
}

extern "C" esp_err_t app_elf_prepare(const uint8_t* elf, size_t n,
                                     const char* name, uint32_t caps)
{
    std::shared_ptr<AppBase> app;
    if (!elf || !n || !name || !name[0]) return ESP_ERR_INVALID_ARG;
    if (RshellElifLoader::instance().is_app_loaded(name)) return ESP_OK;
    app = RshellElifLoader::instance().load_image(elf, n, name, caps);
    if (!app) return ESP_FAIL;
    if (!RshellElifLoader::instance().register_loaded_app(name, app, caps)) {
        RshellElifLoader::instance().unload_app(name);
        return ESP_FAIL;
    }
    return ESP_OK;
}

extern "C" esp_err_t app_elf_open(const char* name)
{
    OpenAppResult opened;
    if (!name || !name[0]) return ESP_ERR_INVALID_ARG;
    opened = appManager::instance().open_app(name);
    if (opened.status != AppOpStatus::Ok || !opened.app) {
        menu_fail("did not start");
        return ESP_FAIL;
    }
    return ESP_OK;
}

extern "C" void app_elf_unload(const char* name)
{
    if (!name || !name[0]) return;
    RshellElifLoader::instance().unload_app(name);
}

static void copy_arg(char* dst, size_t cap, const char* src)
{
    size_t n = 0;
    if (!dst || !cap) return;
    if (!src) src = "";
    while (src[n] && src[n] != '\r' && src[n] != '\n' && n + 1 < cap) {
        dst[n] = src[n];
        n++;
    }
    while (n && (dst[n - 1] == ' ' || dst[n - 1] == '\t')) n--;
    dst[n] = 0;
}

extern "C" int app_command(const char* line, char* out, size_t cap)
{
    const char* p;
    char arg[160];
    if (!line || !out || cap < 16) return -1;
    if (strncasecmp(line, "/app", 4) != 0) return -1;
    p = line + 4;
    while (*p == ' ') p++;
    if (!apps_manager_ready()) {
        snprintf(out, cap, "err: app manager not up\r\n");
        return 0;
    }
    int list = strncasecmp(p, "list", 4) == 0 &&
               (p[4] == 0 || p[4] == ' ' || p[4] == '\r' || p[4] == '\n');
    if (*p == 0 || list) {
        auto apps = appManager::instance().list_registered_apps();
        int wr = snprintf(out, cap, "apps %u\r\n", (unsigned)apps.size());
        if (wr < 0 || (size_t)wr >= cap) return 0;
        for (const auto& a : apps) {
            int n = snprintf(out + wr, cap - (size_t)wr, "%s\r\n", a.name.c_str());
            if (n < 0 || (size_t)n >= cap - (size_t)wr) break;
            wr += n;
        }
        return 0;
    }
    if (strncasecmp(p, "open ", 5) == 0) {
        esp_err_t e;
        copy_arg(arg, sizeof(arg), p + 5);
        if (!arg[0]) {
            snprintf(out, cap, "err: /app open <name>\r\n");
            return 0;
        }
        e = app_elf_open(arg);
        snprintf(out, cap, e == ESP_OK ? "ok open %s\r\n" : "err: open %s\r\n", arg);
        return 0;
    }
    if (strncasecmp(p, "load ", 5) == 0) {
        esp_err_t e;
        copy_arg(arg, sizeof(arg), p + 5);
        if (!arg[0]) {
            snprintf(out, cap, "err: /app load <path>\r\n");
            return 0;
        }
        e = app_load_orp(arg);
        snprintf(out, cap, e == ESP_OK ? "ok load %s\r\n" : "err: load %s (%s)\r\n",
                 arg, esp_err_to_name(e));
        return 0;
    }
    snprintf(out, cap, "err: /app list|open <name>|load <path>\r\n");
    return 0;
}
