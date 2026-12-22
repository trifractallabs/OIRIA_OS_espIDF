#include "os_code/core/rShell/rshell_appmanager.hpp"
#include "os_code/core/rShell/ext_programs/host/oiria_host.hpp"
#include "esp_log.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include "esp_task_wdt.h"
#include "os_code/core/notification_sys/rs_notif_dispatcher.h"
#include "os_code/core/window_env/MWenv.hpp"
#include "os_code/middle_layer/input/hid_t.h"
#include "os_code/core/rShell/streams/rshell_pump.hpp"
#include "os_code/core/com/remote_cmds.h"
#include "os_code/core/com/res_table.h"
#include "os_code/core/com/wake_sub.h"
#include "os_code/core/com/boot_kind.h"
#include "os_code/core/rShell/ext_programs/app_loader.h"
#include "apps_sleep.h"
#include <sys/stat.h>
#include <errno.h>
#include <unistd.h>
//#include "os_code/middle_layer/input/input_handler.hpp" 
#include "os_code/middle_layer/input/hid_t.h"






static const char* TAG = "AppManager";

/* Set at the end of the constructor. Early boot must not construct
   the manager just to clear a hibernate flag. */
static int s_manager_up;

/* One file per pool, overwritten. A slash in a name must not leave rpool/. */
static void pool_file_rel(const char* name, int index, char* out, size_t n)
{
    char safe[17];
    size_t j = 0;
    if (!name) name = "app";
    for (size_t i = 0; name[i] && j + 1 < sizeof(safe); ++i) {
        unsigned char c = (unsigned char)name[i];
        int ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                 (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        safe[j++] = ok ? (char)c : '_';
    }
    safe[j] = 0;
    if (!safe[0]) {
        safe[0] = 'a'; safe[1] = 'p'; safe[2] = 'p'; safe[3] = 0;
    }
    snprintf(out, n, "rpool/%s_%d", safe, index);
}

static void restore_pools(const std::shared_ptr<AppBase>& app)
{
    const char* name;
    int i = 0;
    if (!app) return;
    name = app->get_app_name();
    for (const auto& pool : app->get_owned_pools()) {
        char rel[64];
        char full[96];
        if (pool && pool->size() > 0) {
            pool_file_rel(name, i, rel, sizeof(rel));
            snprintf(full, sizeof(full), "/sdcard/%s.rpool", rel);
            /* Missing file is normal. load_from_rpool logs that as an error. */
            if (access(full, F_OK) == 0) pool->load_from_rpool(rel);
        }
        i++;
    }
}

/* Proof a package opened: a window with the name, if it did not open one.
   registerWindow is the compositor's door. add_window is not a method. */
static void proof_window(const std::shared_ptr<AppBase>& app, const char* title)
{
    WindowCfg cfg;
    std::shared_ptr<Window> win;
    if (!app || app->get_main_window()) return;
    cfg.win_width = v_env.screen_dim_w ? v_env.screen_dim_w : 240;
    cfg.win_height = v_env.screen_dim_h ? v_env.screen_dim_h : 280;
    cfg.ShowNameAtTopOfWindow = true;
    strncpy(cfg.name, title ? title : "app", sizeof(cfg.name) - 1);
    cfg.name[sizeof(cfg.name) - 1] = 0;
    win = std::make_shared<Window>(cfg, title ? title : "app");
    if (!win) return;
    if (!WindowManager::getInstance().registerWindow(win)) return;
    app->bind_main_window(win);
}

// =======================================================

// Forward declarations
struct InputEvent;

// =======================================================
// Construction / Destruction
// =======================================================
static void resume_from_wake(const char* name, wake_reason_t reason)
{
    if (!name) return;
    appManager& am = appManager::instance();
    if (auto app = am.get_app_by_name(name)) {
        app->resume();
        oiria_caller_push(app.get());
        app->on_wake((int)reason);
        oiria_caller_pop();
        ESP_LOGI(TAG, "resumed '%s' for %d", name, (int)reason);
    } else {
        ESP_LOGI(TAG, "wake %d for '%s', not running", (int)reason, name);
    }
}

appManager::appManager() : ref_wm(WindowManager::getInstance()) {
    ESP_LOGI(TAG, "AppManager initialized");
    notification_system_init();
    wake_set_resume(resume_from_wake);
    s_manager_up = 1;
}

appManager::~appManager() {
    DestroyAllApps();
}

appManager& appManager::instance() {
    static appManager inst;
    return inst;
}

void appManager::start_manager_task() {
    xTaskCreate([](void* p) {
        auto* self = static_cast<appManager*>(p);
        while (true) {
            self->update();
            vTaskDelay(pdMS_TO_TICKS(250));
        }
    }, "AppMgr", 4096, this, 5, &manager_task_);
}

void appManager::update() {
    for (auto it = running_apps.begin(); it != running_apps.end(); ) {
        if (it->second.expired()) {
            it = running_apps.erase(it);
        } else {
            ++it;
        }
    }
}

// =======================================================
// Registration
// =======================================================

void appManager::register_app(const AppManifest& manifest) {
    app_manifests[manifest.name] = manifest;
    ESP_LOGI(TAG, "Registered app: %s", manifest.name.c_str());
    
}

void appManager::register_dynamic_app(const AppManifest& manifest) {
    app_manifests[manifest.name] = manifest;
    ESP_LOGI(TAG, "Registered dynamic app: %s", manifest.name.c_str());
}

bool appManager::unregister_dynamic_app(const std::string& name) {
    auto it = app_manifests.find(name);
    if (it == app_manifests.end()) {
        ESP_LOGW(TAG, "unregister_dynamic_app: not found: %s", name.c_str());
        return false;
    }
    app_manifests.erase(it);
    ESP_LOGI(TAG, "Unregistered dynamic app: %s", name.c_str());
    return true;
}

// =======================================================
// App Lookup
// =======================================================

std::shared_ptr<AppBase> appManager::get_app(const std::string& name) {
    auto it = running_apps.find(name);
    if (it != running_apps.end()) {
        auto app = it->second.lock();
        if (app) return app;
        running_apps.erase(it);  // clean expired
    }
    return nullptr;
}

bool appManager::is_app_running(const std::string& name) {
    return get_app(name) != nullptr;
}

std::shared_ptr<AppBase> appManager::get_app_by_name(const std::string& name) {
    if (auto app = get_app(name)) {
        return app;
    }
    return nullptr;
}
bool appManager::is_app_registered(const std::string& name) const {
    return app_manifests.find(name) != app_manifests.end();
}
// =======================================================
// Open / Launch
// =======================================================

OpenAppResult appManager::open_app(const std::string& name) {
    ESP_LOGI(TAG, "Opening app: %s", name.c_str());

    // If already running, focus it
    if (auto existing = get_app(name)) {
        set_focused_app(existing);
        boot_note_app(name.c_str());
        return {AppOpStatus::Ok, existing};
    }

    // Find manifest
    auto it = app_manifests.find(name);
    if (it == app_manifests.end()) {
        ESP_LOGE(TAG, "App not registered: %s", name.c_str());
        return {AppOpStatus::NotFound, nullptr};
    }

    const AppManifest& manifest = it->second;

    // Build ApplicationConfig from manifest
    ApplicationConfig cfg;
    cfg.capabilities = manifest.capabilities;
    cfg.stack_size_bytes = manifest.stack_size_bytes;
    cfg.priority = manifest.priority;
    cfg.name = manifest.name.c_str();
    cfg.tick_rate_hz = manifest.tick_rate_hz;

    // Create the app using the manifest's factory
    auto app = manifest.create(cfg);
    if (!app) {
        ESP_LOGE(TAG, "Failed to create app: %s", name.c_str());
        return {AppOpStatus::CreateFailed, nullptr};
    }

    // Initialize and start
    app->init();
    if (!app->start_task()) {
        bool pkg = app->is_package();
        ESP_LOGE(TAG, "%s did not start", name.c_str());
        drop_pipes_for(app.get());
        res_release_app(name.c_str());
        /* Drop our reference first. Unload then stops the task and
           unmaps the ELF before the last AppBase destructor. */
        app.reset();
        if (pkg) app_elf_unload(name.c_str());
        return {AppOpStatus::CreateFailed, nullptr};
    }
    restore_pools(app);
    /* Built-in apps open their own window. A package that did not gets one. */
    if (!manifest.is_system_app) proof_window(app, name.c_str());

    // Store in running
    running_apps[name] = app;
    apps.push_back(app);
    set_focused_app(app);
    boot_note_app(name.c_str());

    ESP_LOGI(TAG, "App launched: %s", name.c_str());
    return {AppOpStatus::Ok, app};
}

// =======================================================
// Cleanup
// =======================================================

void appManager::drop_pipes_for(AppBase* app)
{
    if (!app) return;
    for (auto it = active_pipes.begin(); it != active_pipes.end(); ) {
        RshellPipe* pipe = it->get();
        bool hit = false;
        if (pipe && pipe->source_app == app) hit = true;
        if (pipe && !hit) {
            for (const auto& t : pipe->targets) {
                if (t.type == PipeTarget::Type::APP && t.app == app) {
                    hit = true;
                    break;
                }
            }
        }
        if (!hit) {
            ++it;
            continue;
        }
        DataStreamerPump::unregister_pipe(pipe);
        if (pipe->source_app && pipe->source_app->get_app_name()) {
            res_release(pipe->source_app->get_app_name(), RES_PIPE,
                        (int)(uintptr_t)pipe);
        }
        it = active_pipes.erase(it);
    }
}

void appManager::cleanup_old_app(std::shared_ptr<AppBase> old_app) {
    if (!old_app) return;

    /* The pipe holds a raw AppBase*. Drop it before this object goes. */
    drop_pipes_for(old_app.get());

    // Remove from apps vector
    auto it = std::find(apps.begin(), apps.end(), old_app);
    if (it != apps.end()) apps.erase(it);

    // Remove from running_apps
    for (auto it = running_apps.begin(); it != running_apps.end(); ) {
        if (it->second.lock() == old_app) {
            it = running_apps.erase(it);
        } else {
            ++it;
        }
    }

    // Only the focus writers touch the highlight. unfocus no-ops if this isn't it.
    if (focused_app == old_app) {
        unfocus();
    }
    res_release_app(old_app->get_app_name());
    wake_unsubscribe(old_app->get_app_name());
    boot_forget_app(old_app->get_app_name());

    ESP_LOGI(TAG, "Cleaned up old app: %s", old_app->get_app_name());
}

void appManager::DestroyAllApps() {
    unfocus();
    for (auto& pipe : active_pipes) {
        if (!pipe) continue;
        DataStreamerPump::unregister_pipe(pipe.get());
        if (pipe->source_app && pipe->source_app->get_app_name()) {
            res_release(pipe->source_app->get_app_name(), RES_PIPE,
                        (int)(uintptr_t)pipe.get());
        }
    }
    active_pipes.clear();
    for (auto& app : apps) {
        if (!app) continue;
        res_release_app(app->get_app_name());
        app->force_close();
    }
    apps.clear();
    running_apps.clear();
    ESP_LOGI(TAG, "All apps destroyed");
}

void appManager::commit_deep(bool hibernate)
{
    struct Snap {
        std::string name;
        std::vector<std::shared_ptr<DataPool>> pools;
    };
    std::vector<Snap> snap;
    std::vector<const char*> names;
    snap.reserve(apps.size());
    for (const auto& app : apps) {
        Snap s;
        if (!app || !app->get_app_name() || !app->get_app_name()[0]) continue;
        /* A package without SLEEPABLE is not reopened. Firmware apps stay. */
        if (app->is_package() && !app->has_capability(AppCapability::SLEEPABLE)) continue;
        if (app->is_package()) app->pause();
        s.name = app->get_app_name();
        s.pools = app->get_owned_pools();
        snap.push_back(std::move(s));
    }
    if (snap.empty()) {
        /* Nothing running. Do not replace the saved names with an empty list. */
        boot_names_set_flag(hibernate ? 1 : 0);
        return;
    }
    /* The card may be absent. Shutdown still has to finish. */
    if (mkdir("/sdcard/rpool", 0775) != 0 && errno != EEXIST)
        ESP_LOGW(TAG, "rpool dir: %d", errno);
    for (const auto& s : snap) {
        int i = 0;
        for (const auto& pool : s.pools) {
            char rel[64];
            if (pool && pool->size() > 0) {
                pool_file_rel(s.name.c_str(), i, rel, sizeof(rel));
                if (!pool->save_to_rpool(rel))
                    ESP_LOGW(TAG, "pool %s not saved", rel);
            }
            i++;
        }
    }
    names.reserve(snap.size());
    for (const auto& s : snap) names.push_back(s.name.c_str());
    for (const auto& s : snap) force_kill_app(s.name);
    boot_names_commit(names.empty() ? nullptr : names.data(),
                      (int)names.size(), hibernate ? 1 : 0);
}

extern "C" int apps_manager_ready(void)
{
    return s_manager_up;
}

extern "C" void apps_commit_deep(int hibernate)
{
    if (!s_manager_up) {
        boot_names_set_flag(hibernate ? 1 : 0);
        return;
    }
    appManager::instance().commit_deep(hibernate != 0);
}

extern "C" void apps_pause_sleepable(int pause)
{
    if (!s_manager_up) return;
    appManager::instance().pause_sleepable(pause != 0);
}

// =======================================================
// Control
// =======================================================

void appManager::pause_app(const std::string& name) {
    if (auto app = get_app(name)) app->pause();
}

void appManager::pause_sleepable(bool pause)
{
    for (auto& app : apps) {
        if (!app || !app->is_package()) continue;
        if (!app->has_capability(AppCapability::SLEEPABLE)) continue;
        if (pause) app->pause();
        else app->resume();
    }
}

void appManager::resume_app(const std::string& name) {
    if (auto app = get_app(name)) app->resume();
}

void appManager::enter_performance(const std::string& name) {
    if (perf_) return;
    perf_paused_.clear();
    for (auto& app : apps) {
        if (!app || app->is_paused()) continue;
        if (name == app->get_app_name()) continue;
        perf_paused_.push_back(app->get_app_name());
        app->pause();
    }
    perf_ = true;
    ESP_LOGI(TAG, "performance: pinned '%s', paused %u (screen and input stay)",
             name.c_str(), (unsigned)perf_paused_.size());
}

void appManager::leave_performance() {
    if (!perf_) return;
    for (const auto& n : perf_paused_) resume_app(n);
    perf_paused_.clear();
    perf_ = false;
    ESP_LOGI(TAG, "performance: restored");
}

void appManager::kill_app(const std::string& name) {
    if (auto app = get_app(name)) {
        app->stop_task();
        cleanup_old_app(app);   // Remove from containers
    }
}

void appManager::force_kill_app(const std::string& name) {
    if (auto app = get_app(name)) {
        app->force_close();
        cleanup_old_app(app);
    }
}

void appManager::draw_all() {
    for (auto& app : apps) {
        if (!app) continue;
        oiria_caller_push(app.get());
        app->on_draw();
        oiria_caller_pop();
    }
}





// =======================================================
// Focus Management
// =======================================================

void appManager::set_focused_app(std::shared_ptr<AppBase> app) {
    // Null is unfocus. One clear path, one epoch bump.
    if (!app) {
        unfocus();
        return;
    }

    if (focused_app && focused_app != app) {
        if (auto prev_win = focused_app->get_main_window()) {
            prev_win->window_highlighted = false;
            prev_win->dirty = true;
            ESP_LOGD(TAG, "Unhighlighted window for previous app: %s", focused_app->get_app_name());
        }
    }

    focused_app = app;
    ESP_LOGD(TAG, "Focused app: %s", app->get_app_name());

    // Window may not be bound yet. Focus is still recorded; bind_main_window
    // calls on_main_window_bound, which re-enters here once the window exists.
    if (auto win = app->get_main_window()) {
        win->window_highlighted = true;
        win->dirty = true;
        // raise_to_front also puts it above other windows already at the
        // top layer (set_layer + sort alone left their order to the sort).
        ref_wm.raise_to_front(win);
        ESP_LOGD(TAG, "Highlighted + raised window for focused app: %s", app->get_app_name());
    } else {
        ESP_LOGD(TAG, "Focused %s with no window yet", app->get_app_name());
    }
    bump_focus_epoch();
}

void appManager::unfocus() {
    if (!focused_app) return;
    if (auto win = focused_app->get_main_window()) {
        win->window_highlighted = false;
        win->dirty = true;
        ESP_LOGD(TAG, "Unhighlighted window on unfocus: %s", focused_app->get_app_name());
    }
    focused_app.reset();
    bump_focus_epoch();
    ESP_LOGD(TAG, "Focus cleared");
}

void appManager::bump_focus_epoch() {
    focus_epoch_.fetch_add(1, std::memory_order_release);
}

AppOpStatus appManager::focus_app(const std::string& name, bool settle) {
    auto app = get_app(name);
    if (!app) return AppOpStatus::NotFound;
    set_focused_app(app);
    // High-level path only. The primitive does not wait: UpdateAll runs on
    // another task, and waiting inside it would deadlock.
    if (settle && !wait_focus_settled(80)) {
        ESP_LOGW(TAG, "focus_app(%s): compositor did not ack in 80ms", name.c_str());
    }
    return AppOpStatus::Ok;
}

void appManager::on_main_window_bound(AppBase* app) {
    if (!app || !focused_app || focused_app.get() != app) return;
    set_focused_app(focused_app);
}

uint32_t appManager::begin_focus_frame() {
    // Sample before any draw. A focus publish that lands mid-frame is not
    // acked until a later frame that started after the bump.
    const uint32_t sampled = focus_epoch_.load(std::memory_order_acquire);
    TaskHandle_t expected = nullptr;
    TaskHandle_t self = xTaskGetCurrentTaskHandle();
    compositor_task_.compare_exchange_strong(
        expected, self, std::memory_order_release, std::memory_order_relaxed);
    compositor_depth_.fetch_add(1, std::memory_order_release);
    return sampled;
}

void appManager::end_focus_frame(uint32_t sampled_epoch) {
    composited_epoch_.store(sampled_epoch, std::memory_order_release);
    const uint32_t prev = compositor_depth_.fetch_sub(1, std::memory_order_release);
    if (prev == 1) {
        compositor_task_.store(nullptr, std::memory_order_release);
    }
}

bool appManager::wait_focus_settled(uint32_t timeout_ms) {
    // Fail only when THIS task is inside UpdateAll. Another task drawing
    // is the case we are waiting for, not a deadlock.
    const TaskHandle_t owner = compositor_task_.load(std::memory_order_acquire);
    if (owner != nullptr && owner == xTaskGetCurrentTaskHandle()) {
        return false;
    }
    const uint32_t want = focus_epoch_.load(std::memory_order_acquire);
    const TickType_t start = xTaskGetTickCount();
    const TickType_t budget = pdMS_TO_TICKS(timeout_ms == 0 ? 1 : timeout_ms);
    for (;;) {
        const uint32_t seen = composited_epoch_.load(std::memory_order_acquire);
        if (static_cast<int32_t>(seen - want) >= 0) return true;
        if ((xTaskGetTickCount() - start) >= budget) return false;
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

std::shared_ptr<AppBase> appManager::get_focused_app() const {
    return focused_app;
}


void appManager::set_hot_focus(std::shared_ptr<AppBase> app)
{
    hot_focus_ = app;
    onscreen_hid_ = (app != nullptr);
}

void appManager::clear_hot_focus()
{
    hot_focus_.reset();
    onscreen_hid_ = false;
}

std::shared_ptr<AppBase> appManager::get_hot_focus() const
{
    return hot_focus_;
}

void appManager::route_input_to_focused(const InputEvent& ev) {
    if (!focused_app) return;
    /* Firmware apps keep receiving. A package must declare TAKES_INPUT. */
    if (focused_app->is_package() &&
        !focused_app->has_capability(AppCapability::TAKES_INPUT))
        return;
    oiria_caller_push(focused_app.get());
    if (focused_app->is_package())
        oiria::input_note(focused_app.get(), ev);
    focused_app->receive_event_input(&ev);
    oiria_caller_pop();
}

void appManager::close_current_and_open(std::string name) {
    // `name` is by-value — safe after kill_app destroys the previous app / menu.
    if (focused_app) {
        const char* cn = focused_app->get_app_name();
        std::string current_name = cn ? cn : std::string{};
        if (!current_name.empty()) {
            kill_app(current_name);
        } else {
            auto doomed = focused_app;
            unfocus();
            if (doomed) {
                doomed->force_close();
                cleanup_old_app(doomed);
            }
        }
    }
    open_app(name);
}

void appManager::swap_to_app(std::shared_ptr<AppBase> new_app) {
    if (focused_app && focused_app != new_app) {
        focused_app->pause();
    }
    set_focused_app(new_app);
    if (new_app) new_app->resume();
}


std::vector<RegisteredAppInfo> appManager::list_registered_apps() const {
    std::vector<RegisteredAppInfo> out;
    out.reserve(app_manifests.size());
    for (const auto& kv : app_manifests) {
        RegisteredAppInfo info;
        info.name = kv.second.name.empty() ? kv.first : kv.second.name;
        info.display_name = kv.second.display_name.empty()
                                ? info.name
                                : kv.second.display_name;
        info.description = kv.second.description;
        out.push_back(std::move(info));
    }
    std::sort(out.begin(), out.end(),
              [](const RegisteredAppInfo& a, const RegisteredAppInfo& b) {
                  return strcasecmp(a.display_name.c_str(), b.display_name.c_str()) < 0;
              });
    return out;
}
// =======================================================
// Pool Management
// =======================================================

std::shared_ptr<DataPool> appManager::establish_pool(size_t bytes, e_type_storage stype) {
    // One failure mode (alloc). Nullptr is the status.
    return DataPool::create_shared(bytes, stype, "appmanager");
}

AppOpStatus appManager::establish_outlet(std::shared_ptr<AppBase> app, size_t bytes, e_type_storage stype) {
    if (!app) return AppOpStatus::InvalidArg;
    auto pool = app->establish_pool(bytes, stype);
    return pool ? AppOpStatus::Ok : AppOpStatus::CreateFailed;
}

AppOpStatus appManager::establish_inlet(std::shared_ptr<AppBase> app, DataPool* pool, Rshell_pipe_flowType flow) {
    if (!app || !pool) return AppOpStatus::InvalidArg;
    return app->on_inlet_established(pool, flow) ? AppOpStatus::Ok : AppOpStatus::CreateFailed;
}



// =======================================================
// Pipe Management
// =======================================================

static bool emplace_pipe(std::vector<std::unique_ptr<RshellPipe>>& pipes,
                         std::shared_ptr<AppBase> source,
                         const std::vector<PipeTarget>& targets,
                         Rshell_pipe_flowType flow,
                         RshellPipe::Kind kind) {
    if (!source || targets.empty()) return false;

    std::unique_ptr<RshellPipe> pipe;
    switch (kind) {
    case RshellPipe::Kind::InterBuffer:
        pipe = std::make_unique<InterBufferPipe>();
        break;
    case RshellPipe::Kind::InterDevice:
        pipe = std::make_unique<InterDevicePipe>(8);
        break;
    case RshellPipe::Kind::InterProcess:
    default:
        pipe = std::make_unique<InterProcessPipe>();
        break;
    }

    pipe->source_app = source.get();
    pipe->mode = flow;
    pipe->id = "pipe_" + std::to_string(pipes.size());
    for (const auto& t : targets) {
        pipe->add_target(t);
    }

    DataStreamerPump::register_pipe(pipe.get());
    res_claim(source->get_app_name(), RES_PIPE, (int)(uintptr_t)pipe.get());
    ESP_LOGI(TAG, "Pipe %s kind=%d from %s to %zu targets",
             pipe->id.c_str(), (int)kind, source->get_app_name(), targets.size());
    pipes.push_back(std::move(pipe));
    return true;
}

static RshellPipe::Kind kind_for_targets(const std::vector<PipeTarget>& targets,
                                         bool force_ring) {
    if (force_ring) return RshellPipe::Kind::InterBuffer;
    for (const auto& t : targets) {
        if (t.type == PipeTarget::Type::POOL) return RshellPipe::Kind::InterBuffer;
    }
    return RshellPipe::Kind::InterProcess;
}

AppOpStatus appManager::create_pipe(std::shared_ptr<AppBase> source,
    const std::vector<PipeTarget>& targets,
    Rshell_pipe_flowType flow) {
    if (!source || targets.empty()) return AppOpStatus::InvalidArg;
    // Android-style: streaming out must be declared.
    if (!source->require_capability(AppCapability::STREAM_OUT_CAPABLE, "create_pipe")) {
        return AppOpStatus::InvalidArg;
    }
    const bool ok = emplace_pipe(active_pipes, source, targets, flow,
                                 kind_for_targets(targets, false));
    return ok ? AppOpStatus::Ok : AppOpStatus::InvalidArg;
}

AppOpStatus appManager::pipe_to_apps(std::shared_ptr<AppBase> from,
                              const std::vector<std::shared_ptr<AppBase>>& to_apps,
                              Rshell_pipe_flowType flow) {
    std::vector<PipeTarget> targets;
    for (const auto& app : to_apps) {
        if (app) targets.push_back(PipeTarget::from_app(app.get()));
    }
    return create_pipe(from, targets, flow);
}

AppOpStatus appManager::pipe_to_pools(std::shared_ptr<AppBase> from,
                               const std::vector<DataPool*>& to_pools,
                               Rshell_pipe_flowType flow) {
    std::vector<PipeTarget> targets;
    for (auto pool : to_pools) {
        if (pool) targets.push_back(PipeTarget::from_pool(pool));
    }
    return create_pipe(from, targets, flow);
}

AppOpStatus appManager::pipe_to_targets(std::shared_ptr<AppBase> from,
                                 const std::vector<PipeTarget>& targets,
                                 Rshell_pipe_flowType flow) {
    return create_pipe(from, targets, flow);
}

AppOpStatus appManager::pipe_apps(std::shared_ptr<AppBase> from, std::shared_ptr<AppBase> to, Rshell_pipe_flowType flow) {
    std::vector<PipeTarget> targets;
    if (to) targets.push_back(PipeTarget::from_app(to.get()));
    return create_pipe(from, targets, flow);
}

AppOpStatus appManager::connect_pipe(std::shared_ptr<AppBase> source,
                              std::shared_ptr<AppBase> target,
                              bool use_psram_ring) {
    // direct + optional forced ring. create_pipe never forces the ring
    // and uses the caller's flow, so this does not go through it.
    if (!source || !target) return AppOpStatus::InvalidArg;
    std::vector<PipeTarget> targets;
    targets.push_back(PipeTarget::from_app(target.get()));
    const bool ok = emplace_pipe(active_pipes, source, targets, direct,
                                 kind_for_targets(targets, use_psram_ring));
    return ok ? AppOpStatus::Ok : AppOpStatus::InvalidArg;
}

void appManager::force_check_pools() {
    for (auto& app : apps) {
        if (app) {
            for (auto& pool : app->get_owned_pools()) {
                app->force_check_pool(pool.get());
            }
        }
    }
}


// =============================================================================
// Toplethos secondary mode + serial teletype (fused from patches)
// Enable full RS-VM path by defining RSVM_IN_FIRMWARE in the component build.
// =============================================================================

#ifndef RSVM_IN_FIRMWARE
// Stubs so the tree links before rs_vm is wired into CMake.

int appManager::run_toplethos_script(const char* path) {
    if (!path || !path[0]) return -1;
    ESP_LOGW(TAG, "run_toplethos_script(%s): RS-VM not in build (define RSVM_IN_FIRMWARE)", path);
    return -1;
}

int appManager::send_toplethos_uart(uint8_t type, const uint8_t* payload, uint16_t len) {
    (void)type; (void)payload; (void)len;
    ESP_LOGW(TAG, "send_toplethos_uart: RS-VM/UART DOM not in build");
    return -1;
}

bool appManager::toplethos_mode_enabled() const {
    return false;
}

#else  // RSVM_IN_FIRMWARE

#include "os_code/core/rs_vm/vm/rs_vm.hpp"
#include "os_code/core/rs_vm/vm/rs_vm_parse.hpp"
#include "os_code/core/window_env/rs_dom_link.hpp"

extern "C" void rsvm_install_esp_host(rsvm_t* vm);

int appManager::run_toplethos_script(const char* path) {
    if (!path || !path[0]) return -1;
    rsvm_t vm;
    rsvm_init(&vm);
    rsvm_install_esp_host(&vm);
    rsvm_parse_err_t err{};
    rsvm_status_t st = rsvm_eval_file(&vm, path, &err);
    if (st != RSVM_OK) {
        ESP_LOGE(TAG, "toplethos %s: %s L%d", path, err.message, err.line);
        return (int)st;
    }
    return 0;
}

int appManager::send_toplethos_uart(uint8_t type, const uint8_t* payload, uint16_t len) {
    return (int)rs_dom_link_send(type, payload, len);
}

bool appManager::toplethos_mode_enabled() const {
    return true;
}

#endif  // RSVM_IN_FIRMWARE

// ----- Serial terminal (always present; uses run_toplethos_script / feed) -----

void appManager::start_serial_terminal() {
    if (terminal_task_) return;
    isConnectedToSerialMonitor = true;
    BaseType_t ok = xTaskCreate(terminal_task_fn, "terminal", 8192, this, 5, &terminal_task_);
    if (ok != pdPASS) {
        terminal_task_ = nullptr;
        isConnectedToSerialMonitor = false;
        ESP_LOGE(TAG, "terminal task create failed");
        return;
    }
    ESP_LOGI(TAG, "serial terminal started (isConnectedToSerialMonitor=1)");
}

void appManager::stop_serial_terminal() {
    isConnectedToSerialMonitor = false;
    if (terminal_task_) {
        TaskHandle_t t = terminal_task_;
        terminal_task_ = nullptr;
        vTaskDelete(t);
    }
}

int appManager::load_serial_script(const char* path) {
    if (!path || serial_script_busy_) return -1;
    FILE* f = fopen(path, "rb");
    if (!f) {
        ESP_LOGE(TAG, "load_serial_script: cannot open %s", path);
        return -1;
    }
    size_t n = fread(serial_script_buf_, 1, kSerialScriptMax - 1, f);
    fclose(f);
    serial_script_buf_[n] = 0;
    serial_script_len_ = n;
    return feed_serial_source(serial_script_buf_, n);
}

int appManager::feed_serial_source(const char* src, size_t len) {
    if (!src || serial_script_busy_) return -1;
    serial_script_busy_ = true;
    int rc = -1;
#if defined(RSVM_IN_FIRMWARE)
    rsvm_t vm;
    rsvm_init(&vm);
    rsvm_install_esp_host(&vm);
    rsvm_parse_err_t err{};
    char* copy = (char*)malloc(len + 1);
    if (!copy) {
        serial_script_busy_ = false;
        return -1;
    }
    memcpy(copy, src, len);
    copy[len] = 0;
    rsvm_status_t st = rsvm_eval(&vm, copy, &err);
    free(copy);
    if (st != RSVM_OK) {
        ESP_LOGE(TAG, "serial toplethos err L%d: %s", err.line, err.message);
        rc = (int)st;
    } else {
        rc = 0;
    }
#else
    (void)len;
    ESP_LOGW(TAG, "feed_serial_source: RS-VM not in build, %u bytes ignored", (unsigned)len);
    rc = -1;
#endif
    serial_script_busy_ = false;
    return rc;
}

void appManager::terminal_task_fn(void* arg) {
    auto* self = static_cast<appManager*>(arg);
    char line[256];
    size_t li = 0;
    char accum[kSerialScriptMax];
    size_t ai = 0;

    while (self && self->isConnectedToSerialMonitor) {
        uint8_t c = 0;
        bool got = false;
#if defined(RSVM_IN_FIRMWARE) && defined(CONFIG_ESP_CONSOLE_UART_NUM)
        int n = uart_read_bytes((uart_port_t)CONFIG_ESP_CONSOLE_UART_NUM, &c, 1, pdMS_TO_TICKS(50));
        got = (n > 0);
        if (!got) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
#else
        // No UART driver in this TU — idle (host can still call feed_serial_source)
        (void)c;
        (void)got;
        vTaskDelay(pdMS_TO_TICKS(200));
        continue;
#endif
        if (c == '\r') continue;
        if (c != '\n') {
            if (li + 1 < sizeof line) line[li++] = (char)c;
            continue;
        }
        line[li] = 0;
        li = 0;
        if (line[0] == 0) continue;

        // Phone link commands: /bootseq and /sensor
        if (line[0] == '/') {
            remote_handle_line(line);
            continue;
        }
        if (strncmp(line, "run ", 4) == 0) {
            self->load_serial_script(line + 4);
            ai = 0;
            continue;
        }
        if (strcmp(line, ".") == 0) {
            accum[ai] = 0;
            self->feed_serial_source(accum, ai);
            ai = 0;
            continue;
        }
        if (strcmp(line, "clear") == 0) {
            ai = 0;
            continue;
        }

        size_t L = strlen(line);
        if (ai + L + 2 < sizeof accum) {
            memcpy(accum + ai, line, L);
            ai += L;
            accum[ai++] = '\n';
            accum[ai] = 0;
        }
        if (L > 0 && line[L - 1] == ';') {
            self->feed_serial_source(line, L);
            ai = 0;
        }
    }
    vTaskDelete(nullptr);
}
