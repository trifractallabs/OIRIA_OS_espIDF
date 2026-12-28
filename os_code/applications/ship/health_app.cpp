#include "app_win.hpp"
#include "fitness.h"
#include "hr_live.h"
#include "hr_metrics.h"
#include "hr_profile.h"
#include "motion_svc.h"
#include "heartrate_sensor.h"
#include <cstdio>
#include <cstring>

/* Today is the number. Right opens the day, which is a range for each
   hour, the chart other watches use. Right again is the live pulse.
   The sensor is optical, so that trace is the pulse wave, not EEG. */

static const fitness_kind_t k_kind[] = {
    FIT_WALK, FIT_RUN, FIT_CYCLE, FIT_STRENGTH
};
static const int k_today = 0;
static const int k_day = 1;
static const int k_live = 2;

class HealthApp : public AppBase {
public:
    explicit HealthApp(const ApplicationConfig& cfg) : AppBase(cfg) {}
    void on_start() override;
    void on_stop() override;
    void tick_app(uint32_t dt) override;
    void receive_event_input(const void* event) override;

private:
    std::shared_ptr<Window> win;
    std::shared_ptr<Canvas> canvas;
    fb_shape_t* bars[24] = {};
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
    int16_t samples[80];
    int kind_i = 0;
    int page = 0;
    int own_trace = 0;
    uint32_t acc = 0;

    void show();
    void end_session();
    void set_page(int next);
    void draw_day(int w);
    void show_row(ui_widget_t* w, int on);
};

void HealthApp::show_row(ui_widget_t* wdg, int on)
{
    if (wdg) wdg->visible = on ? 1 : 0;
}

void HealthApp::draw_day(int width)
{
    uint8_t lo[24];
    uint8_t hi[24];
    int plot_w;
    int i;
    hr_metrics_day(lo, hi);
    plot_w = width - 16;
    if (plot_w < 24) plot_w = 24;
    for (i = 0; i < 24; i++) {
        int a, b, top, bot, bh;
        if (!bars[i]) continue;
        if (hi[i] == 0) {
            bars[i]->shown = false;
            continue;
        }
        a = lo[i] < 40 ? 40 : lo[i];
        b = hi[i] > 180 ? 180 : hi[i];
        if (b < a) b = a;
        top = 64 + (180 - b) * 120 / 140;
        bot = 64 + (180 - a) * 120 / 140;
        bh = bot - top;
        if (bh < 3) bh = 3;
        bars[i]->bounds.x = (uint16_t)(8 + i * plot_w / 24);
        bars[i]->bounds.y = (uint16_t)top;
        bars[i]->bounds.w = (uint16_t)((plot_w / 24) > 2 ? (plot_w / 24) - 1 : 1);
        bars[i]->bounds.h = (uint16_t)bh;
        bars[i]->shown = page == k_day;
    }
}

void HealthApp::set_page(int next)
{
    if (next < k_today) next = k_live;
    if (next > k_live) next = k_today;
    if (page == k_live && next != k_live && own_trace && fitness_state() == FIT_IDLE) {
        hr_live_discard();
        max30102_session_rest();
        own_trace = 0;
    }
    page = next;
    if (page == k_live && !own_trace) {
        hr_live_state_t hs = hr_live_state();
        if (hs == HR_LIVE_IDLE || hs == HR_LIVE_ERROR) {
            if (hr_live_start() == ESP_OK) own_trace = 1;
        }
    }
}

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
    int width;
    unsigned sec;
    const char* band_name = "--";
    width = win && win->Currentcfg.win_width ? win->Currentcfg.win_width : 240;
    fitness_get(&snap);
    hr_profile_get(&prof);
    if (page == k_live) {
        n = max30102_trace(samples, 80);
        bpm = 0;
    }
    if (n <= 0) {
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
    } else if (page == k_live) {
        int got = hr_metrics_recent(recent, 1, &spo2, nullptr);
        if (got > 0) bpm = recent[0];
    }
    if (page != k_live && snap.hr_last) bpm = snap.hr_last;
    if (snap.spo2_last) spo2 = snap.spo2_last;
    if (bpm && prof.n >= 8) {
        band = hr_profile_bpm_band(bpm);
        band_name = band < 0 ? "low" : band > 0 ? "high" : "normal";
    }
    snprintf(bpm_txt, sizeof bpm_txt, "%u", bpm);
    if (page == k_day)
        snprintf(mid_txt, sizeof mid_txt, "today   each hour");
    else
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
    if (page == k_live) snprintf(hint_txt, sizeof hint_txt, "live pulse");
    else if (page == k_day) snprintf(hint_txt, sizeof hint_txt, "0          12          24");
    else if (snap.state == FIT_ACTIVE) snprintf(hint_txt, sizeof hint_txt, "enter pauses");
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
        if (page == k_live) {
            spark->y = 72;
            spark->h = 120;
            spark->w = (int16_t)(width - 24);
        } else {
            spark->y = 88;
            spark->h = 48;
            spark->w = (int16_t)(width - 24);
        }
    }
    show_row(bpm_w, page != k_day);
    show_row(mid, 1);
    show_row(spark, page != k_day);
    show_row(sess, page == k_today);
    show_row(extra, page == k_today);
    show_row(hint, 1);
    draw_day(width);
    if (win) win->dirty = true;
}

void HealthApp::end_session()
{
    fitness_state_t st = fitness_state();
    if (st == FIT_ACTIVE || st == FIT_PAUSED) fitness_stop();
    else if (st == FIT_ERROR) fitness_discard();
    if (own_trace) {
        hr_live_discard();
        own_trace = 0;
    }
    max30102_session_rest();
}

void HealthApp::on_start()
{
    ui_widget_t* box;
    CanvasCfg cfg;
    s_bounds_16u b;
    int w, h, i;
    win = ship_open(this, "health", 2);
    w = win->Currentcfg.win_width ? win->Currentcfg.win_width : 240;
    h = win->Currentcfg.win_height ? win->Currentcfg.win_height : 280;
    box = ui_w_box(nullptr, w, h);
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
    cfg.x = 0;
    cfg.y = 0;
    cfg.width = w;
    cfg.height = h;
    cfg.borderless = true;
    cfg.DrawBG = false;
    canvas = win->AddCanvas(cfg);
    b.x = 0;
    b.y = 0;
    b.w = 2;
    b.h = 2;
    if (canvas) {
        for (i = 0; i < 24; i++) {
            bars[i] = canvas->AddShape(SHAPE_RECT, b, 0x07E0, 1);
            if (bars[i]) bars[i]->shown = false;
        }
    }
    win->root = box;
    show();
}

void HealthApp::on_stop()
{
    end_session();
    bpm_w = mid = spark = sess = extra = hint = nullptr;
    canvas.reset();
    ship_close(win);
}

void HealthApp::tick_app(uint32_t dt)
{
    acc += dt;
    if (page != k_live && fitness_state() == FIT_ACTIVE) max30102_session_pump();
    if (page == k_live) {
        show();
        return;
    }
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
    if (ev->key == KEY_RIGHT) set_page(page + 1);
    else if (ev->key == KEY_LEFT) set_page(page - 1);
    else if (ev->key == KEY_UP && page == k_today && (st == FIT_IDLE || st == FIT_ERROR))
        kind_i = (kind_i + n - 1) % n;
    else if (ev->key == KEY_DOWN && page == k_today && (st == FIT_IDLE || st == FIT_ERROR))
        kind_i = (kind_i + 1) % n;
    else if (ev->key == KEY_ENTER && page == k_today) {
        if (own_trace) {
            hr_live_discard();
            own_trace = 0;
        }
        if (st == FIT_IDLE || st == FIT_ERROR) fitness_start(k_kind[kind_i]);
        else if (st == FIT_ACTIVE) fitness_pause();
        else if (st == FIT_PAUSED) fitness_resume();
    } else if (ev->key == KEY_BACK) {
        if (page != k_today) set_page(k_today);
        else end_session();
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
    m.description = "Today, the day chart, and a live pulse";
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
