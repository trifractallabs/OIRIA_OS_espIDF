#include "app_win.hpp"
#include "fitness.h"
#include "hr_live.h"
#include "hr_metrics.h"
#include "hr_profile.h"
#include "motion_svc.h"
#include "heartrate_sensor.h"
#include <cstdio>

/* One screen. The number is the latest rate. The line under it is the
   log. Enter starts a walk, run, ride, or strength session, which is
   what keeps the optical sensor on. Back writes the session and turns
   the LED off. */

static const fitness_kind_t k_kind[] = {
    FIT_WALK, FIT_RUN, FIT_CYCLE, FIT_STRENGTH
};

class HealthApp : public AppBase {
public:
    explicit HealthApp(const ApplicationConfig& cfg) : AppBase(cfg) {}
    void on_start() override;
    void on_stop() override;
    void tick_app(uint32_t dt) override;
    void receive_event_input(const void* event) override;

private:
    std::shared_ptr<Window> win;
    ui_widget_t* bpm_w = nullptr;
    ui_widget_t* mid = nullptr;
    ui_widget_t* spark = nullptr;
    ui_widget_t* sess = nullptr;
    ui_widget_t* extra = nullptr;
    ui_widget_t* hint = nullptr;
    char bpm_txt[8];
    char mid_txt[48];
    char sess_txt[56];
    char extra_txt[48];
    char hint_txt[40];
    int16_t samples[24];
    int kind_i = 0;
    uint32_t acc = 0;

    void show();
    void end_session();
};

void HealthApp::show()
{
    fitness_snap_t snap;
    hr_profile_t prof;
    hr_live_sample_t live[24];
    uint8_t recent[24];
    uint8_t spo2 = 0;
    uint8_t bpm = 0;
    int n = 0;
    int i;
    int band;
    unsigned sec;
    const char* band_name = "--";
    fitness_get(&snap);
    hr_profile_get(&prof);
    n = hr_live_copy(live, 24);
    if (n > 0) {
        for (i = 0; i < n; i++) samples[i] = live[i].bpm;
        bpm = live[n - 1].bpm;
        spo2 = live[n - 1].spo2;
    } else {
        n = hr_metrics_recent(recent, 24, &spo2, nullptr);
        for (i = 0; i < 24; i++) samples[i] = i < n ? recent[i] : 0;
        if (n > 0) bpm = recent[n - 1];
    }
    if (snap.hr_last) bpm = snap.hr_last;
    if (snap.spo2_last) spo2 = snap.spo2_last;
    if (bpm && prof.n >= 8) {
        band = hr_profile_bpm_band(bpm);
        band_name = band < 0 ? "low" : band > 0 ? "high" : "normal";
    }
    snprintf(bpm_txt, sizeof bpm_txt, "%u", bpm);
    snprintf(mid_txt, sizeof mid_txt, "spo2 %u   %lu steps",
             spo2, (unsigned long)(snap.state == FIT_IDLE ? motion_steps() : snap.steps));
    sec = snap.elapsed_ms / 1000;
    snprintf(sess_txt, sizeof sess_txt, "%s  %s  %02u:%02u",
             fitness_kind_name(k_kind[kind_i]),
             fitness_state_name(snap.state),
             sec / 60, sec % 60);
    if (snap.vo2_valid)
        snprintf(extra_txt, sizeof extra_txt, "vo2 %u   band %s", snap.vo2_ml_kg_min, band_name);
    else
        snprintf(extra_txt, sizeof extra_txt, "vo2 --   band %s", band_name);
    if (snap.state == FIT_ACTIVE) snprintf(hint_txt, sizeof hint_txt, "enter pauses");
    else if (snap.state == FIT_PAUSED) snprintf(hint_txt, sizeof hint_txt, "enter resumes");
    else snprintf(hint_txt, sizeof hint_txt, "up kind   enter start");
    if (bpm_w) bpm_w->text = bpm_txt;
    if (mid) mid->text = mid_txt;
    if (sess) sess->text = sess_txt;
    if (extra) extra->text = extra_txt;
    if (hint) hint->text = hint_txt;
    if (spark) {
        spark->samples = samples;
        spark->sample_n = n > 1 ? n : 0;
    }
    if (win) win->dirty = true;
}

void HealthApp::end_session()
{
    fitness_state_t st = fitness_state();
    if (st == FIT_ACTIVE || st == FIT_PAUSED) fitness_stop();
    else if (st == FIT_ERROR) fitness_discard();
    max30102_session_rest();
}

void HealthApp::on_start()
{
    ui_widget_t* box;
    int w;
    win = ship_open(this, "health", 2);
    w = win->Currentcfg.win_width ? win->Currentcfg.win_width : 240;
    box = ui_w_box(nullptr, w, win->Currentcfg.win_height);
    bpm_w = ui_w_label(box, bpm_txt);
    mid = ui_w_label(box, mid_txt);
    spark = ui_w_create(UI_W_SPARK, box);
    sess = ui_w_label(box, sess_txt);
    extra = ui_w_label(box, extra_txt);
    hint = ui_w_label(box, hint_txt);
    if (bpm_w) bpm_w->font = UI_FONT_DIGITS;
    ship_label(bpm_w, 16, 28, 200, 28);
    ship_label(mid, 12, 64, w - 24, 16);
    ship_label(spark, 12, 88, w - 24, 48);
    ship_label(sess, 12, 148, w - 24, 16);
    ship_label(extra, 12, 170, w - 24, 16);
    ship_label(hint, 12, 200, w - 24, 16);
    win->root = box;
    show();
}

void HealthApp::on_stop()
{
    end_session();
    bpm_w = mid = spark = sess = extra = hint = nullptr;
    ship_close(win);
}

void HealthApp::tick_app(uint32_t dt)
{
    acc += dt;
    if (fitness_state() == FIT_ACTIVE) max30102_session_pump();
    if (acc < 500) return;
    acc = 0;
    show();
}

void HealthApp::receive_event_input(const void* event)
{
    const InputEvent* ev = static_cast<const InputEvent*>(event);
    fitness_state_t st;
    int n = (int)(sizeof k_kind / sizeof k_kind[0]);
    if (!ev || ev->action != KeyAction::Tap) return;
    st = fitness_state();
    if (ev->key == KEY_UP && (st == FIT_IDLE || st == FIT_ERROR))
        kind_i = (kind_i + n - 1) % n;
    else if (ev->key == KEY_DOWN && (st == FIT_IDLE || st == FIT_ERROR))
        kind_i = (kind_i + 1) % n;
    else if (ev->key == KEY_ENTER) {
        if (st == FIT_IDLE || st == FIT_ERROR) fitness_start(k_kind[kind_i]);
        else if (st == FIT_ACTIVE) fitness_pause();
        else if (st == FIT_PAUSED) fitness_resume();
    } else if (ev->key == KEY_BACK) {
        end_session();
    } else {
        return;
    }
    show();
}

void register_health()
{
    AppManifest m;
    m.name = "HealthApp";
    m.display_name = "Health";
    m.description = "Heart rate, steps, and an exercise session";
    m.capabilities = static_cast<uint32_t>(AppCapability::NEEDS_WINDOW) |
                     static_cast<uint32_t>(AppCapability::TAKES_INPUT) |
                     static_cast<uint32_t>(AppCapability::USES_SENSOR);
    m.stack_size_bytes = 8192;
    m.priority = 4;
    m.tick_rate_hz = 4;
    m.create = [](const ApplicationConfig& cfg) {
        return std::make_shared<HealthApp>(cfg);
    };
    appManager::instance().register_app(m);
}
