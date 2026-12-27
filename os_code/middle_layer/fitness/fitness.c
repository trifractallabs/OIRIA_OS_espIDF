#include "fitness.h"
#include "hr_live.h"
#include "hr_profile.h"
#include "motion_svc.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <string.h>

static const char* TAG = "fitness";

/* States and why they change: see enums_fitness.h.
   The switch in each call only selects. The work is in one function. */

static const fitness_cfg_t s_default = {
    .age_years = 0,
    .hr_rest = 0,
    .hr_max = 0,
    .min_profile_n = 30,      /* a short wear, not one beat */
    .hr_rest_lo = 30,
    .hr_rest_hi = 120,
    .hr_max_lo = 100,
    .hr_max_hi = 220,
    .age_lo = 10,
    .age_hi = 100,
    .tanaka_intercept = 208,  /* Tanaka 2001 */
    .tanaka_slope_x10 = 7,    /* 0.7 bpm per year */
    .vo2_factor_x10 = 153,    /* Uth 2004, 15.3 */
    .met_x10 = 35,            /* 3.5 ml/kg/min */
};

static const char* const s_state_name[FIT_STATE_COUNT] = {
    "idle", "active", "paused", "error"
};
static const char* const s_kind_name[FIT_KIND_COUNT] = {
    "walk", "run", "cycle", "strength", "other"
};
_Static_assert(sizeof s_state_name / sizeof s_state_name[0] == FIT_STATE_COUNT, "state names");
_Static_assert(sizeof s_kind_name / sizeof s_kind_name[0] == FIT_KIND_COUNT, "kind names");

static SemaphoreHandle_t s_mu;
static fitness_cfg_t s_cfg;
static fitness_state_t s_state = FIT_IDLE;
static fitness_kind_t s_kind = FIT_OTHER;
static uint32_t s_steps_acc;
static uint32_t s_steps_base;
static uint32_t s_elapsed_ms;
static int64_t s_since;
static uint8_t s_hr_min, s_hr_max_seen, s_hr_avg, s_hr_last, s_spo2;
static int s_have;

static void lock(void)
{
    if (!s_mu) s_mu = xSemaphoreCreateMutex();
    if (s_mu) xSemaphoreTake(s_mu, portMAX_DELAY);
}

static void unlock(void)
{
    if (s_mu) xSemaphoreGive(s_mu);
}

const char* fitness_state_name(fitness_state_t s)
{
    if ((unsigned)s >= FIT_STATE_COUNT) return "unknown";
    return s_state_name[s];
}

const char* fitness_kind_name(fitness_kind_t k)
{
    if ((unsigned)k >= FIT_KIND_COUNT) return "unknown";
    return s_kind_name[k];
}

esp_err_t fitness_init(void)
{
    lock();
    s_cfg = s_default;
    s_state = FIT_IDLE;
    s_have = 0;
    unlock();
    ESP_LOGI(TAG, "ready");
    return ESP_OK;
}

esp_err_t fitness_set_cfg(const fitness_cfg_t* cfg)
{
    if (!cfg) return ESP_ERR_INVALID_ARG;
    lock();
    s_cfg = *cfg;
    unlock();
    return ESP_OK;
}

void fitness_get_cfg(fitness_cfg_t* out)
{
    if (!out) return;
    lock();
    *out = s_cfg;
    unlock();
}

fitness_state_t fitness_state(void)
{
    return s_state;
}

static uint32_t elapsed_now(void)
{
    int64_t d;
    if (s_state != FIT_ACTIVE) return s_elapsed_ms;
    d = esp_timer_get_time() - s_since;
    if (d < 0) d = 0;
    return s_elapsed_ms + (uint32_t)(d / 1000);
}

static uint32_t steps_now(void)
{
    if (s_state != FIT_ACTIVE) return s_steps_acc;
    return s_steps_acc + (motion_steps() - s_steps_base);
}

static void freeze(void)
{
    int64_t d;
    if (s_state != FIT_ACTIVE) return;
    s_steps_acc = s_steps_acc + (motion_steps() - s_steps_base);
    s_steps_base = motion_steps();
    d = esp_timer_get_time() - s_since;
    if (d < 0) d = 0;
    s_elapsed_ms = s_elapsed_ms + (uint32_t)(d / 1000);
    s_since = esp_timer_get_time();
}

static void take_hr(void)
{
    hr_live_sample_t one;
    hr_live_stats(&s_hr_min, &s_hr_max_seen, &s_hr_avg);
    s_hr_last = 0;
    s_spo2 = 0;
    if (hr_live_copy(&one, 1) == 1) {
        s_hr_last = one.bpm;
        s_spo2 = one.spo2;
    }
}

static int in_span(unsigned v, unsigned lo, unsigned hi)
{
    return v >= lo && v <= hi;
}

static int rest_hr(uint8_t* out)
{
    hr_profile_t p;
    if (in_span(s_cfg.hr_rest, s_cfg.hr_rest_lo, s_cfg.hr_rest_hi)) {
        *out = s_cfg.hr_rest;
        return 1;
    }
    hr_profile_get(&p);
    if (p.n >= s_cfg.min_profile_n &&
        in_span(p.bpm_mean, s_cfg.hr_rest_lo, s_cfg.hr_rest_hi)) {
        *out = p.bpm_mean;
        return 1;
    }
    return 0;
}

static int max_hr(uint8_t* out)
{
    int h;
    if (in_span(s_cfg.hr_max, s_cfg.hr_max_lo, s_cfg.hr_max_hi)) {
        *out = s_cfg.hr_max;
        return 1;
    }
    if (!in_span(s_cfg.age_years, s_cfg.age_lo, s_cfg.age_hi)) return 0;
    h = (int)s_cfg.tanaka_intercept -
        ((int)s_cfg.tanaka_slope_x10 * (int)s_cfg.age_years) / 10;
    if (h < s_cfg.hr_max_lo) h = s_cfg.hr_max_lo;
    if (h > s_cfg.hr_max_hi) h = s_cfg.hr_max_hi;
    *out = (uint8_t)h;
    return 1;
}

/* Uth: VO2max = 15.3 * HRmax / HRrest.
   Current VO2 walks from one MET up to that max by heart-rate reserve.
   Both stay invalid until the inputs exist. Current VO2 also needs a
   heart rate from this session, which is the optical sensor. */
static void fill_vo2(fitness_snap_t* o)
{
    uint8_t rest = 0, mx = 0;
    int num, den, vo2max_x10;
    o->vo2_valid = 0;
    o->vo2max_valid = 0;
    o->vo2_ml_kg_min = 0;
    o->vo2max_ml_kg_min = 0;
    if (!rest_hr(&rest) || !max_hr(&mx) || mx <= rest) return;
    vo2max_x10 = (int)s_cfg.vo2_factor_x10 * (int)mx / (int)rest;
    o->vo2max_ml_kg_min = (uint8_t)(vo2max_x10 / 10);
    o->vo2max_valid = o->vo2max_ml_kg_min != 0;
    if (!s_hr_last) return;
    num = (int)s_hr_last - (int)rest;
    den = (int)mx - (int)rest;
    if (num < 0) num = 0;
    if (num > den) num = den;
    o->vo2_ml_kg_min = (uint8_t)(((vo2max_x10 - s_cfg.met_x10) * num / den + s_cfg.met_x10) / 10);
    o->vo2_valid = 1;
}

static void fill_snap(fitness_snap_t* o)
{
    memset(o, 0, sizeof(*o));
    o->state = s_state;
    o->kind = s_kind;
    if (s_state == FIT_IDLE && !s_have) return;
    if (s_state == FIT_ERROR) return;
    o->elapsed_ms = elapsed_now();
    o->steps = steps_now();
    if (s_state == FIT_ACTIVE || s_state == FIT_PAUSED) take_hr();
    o->hr_min = s_hr_min;
    o->hr_max_seen = s_hr_max_seen;
    o->hr_avg = s_hr_avg;
    o->hr_last = s_hr_last;
    o->spo2_last = s_spo2;
    fill_vo2(o);
}

void fitness_get(fitness_snap_t* out)
{
    if (!out) return;
    lock();
    fill_snap(out);
    unlock();
}

static esp_err_t begin(fitness_kind_t kind)
{
    esp_err_t err;
    hr_live_state_t hs;
    if ((unsigned)kind >= FIT_KIND_COUNT) return ESP_ERR_INVALID_ARG;
    hs = hr_live_state();
    if (hs != HR_LIVE_IDLE && hs != HR_LIVE_ERROR) return ESP_ERR_INVALID_STATE;
    err = hr_live_start();
    if (err != ESP_OK) {
        s_state = FIT_ERROR;
        ESP_LOGE(TAG, "heart rate session did not start");
        return err;
    }
    s_kind = kind;
    s_steps_acc = 0;
    s_steps_base = motion_steps();
    s_elapsed_ms = 0;
    s_since = esp_timer_get_time();
    s_hr_min = s_hr_max_seen = s_hr_avg = s_hr_last = s_spo2 = 0;
    s_have = 0;
    s_state = FIT_ACTIVE;
    ESP_LOGI(TAG, "start %s", fitness_kind_name(kind));
    return ESP_OK;
}

static esp_err_t do_pause(void)
{
    esp_err_t err;
    if (s_state != FIT_ACTIVE) return ESP_ERR_INVALID_STATE;
    freeze();
    err = hr_live_pause();
    if (err != ESP_OK) return err;
    s_state = FIT_PAUSED;
    return ESP_OK;
}

static esp_err_t do_resume(void)
{
    esp_err_t err;
    if (s_state != FIT_PAUSED) return ESP_ERR_INVALID_STATE;
    err = hr_live_resume();
    if (err != ESP_OK) return err;
    s_steps_base = motion_steps();
    s_since = esp_timer_get_time();
    s_state = FIT_ACTIVE;
    return ESP_OK;
}

static esp_err_t do_stop(void)
{
    esp_err_t err;
    if (s_state != FIT_ACTIVE && s_state != FIT_PAUSED) return ESP_ERR_INVALID_STATE;
    freeze();
    take_hr();
    err = hr_live_stop();
    s_have = 1;
    s_state = FIT_IDLE;
    if (err == ESP_ERR_NOT_FOUND) err = ESP_OK; /* no card: totals still stand */
    ESP_LOGI(TAG, "stop steps=%u ms=%u", (unsigned)s_steps_acc, (unsigned)s_elapsed_ms);
    return err;
}

static esp_err_t do_discard(void)
{
    if (s_state != FIT_ACTIVE && s_state != FIT_PAUSED && s_state != FIT_ERROR)
        return ESP_ERR_INVALID_STATE;
    if (s_state != FIT_ERROR) hr_live_discard();
    s_steps_acc = 0;
    s_elapsed_ms = 0;
    s_hr_min = s_hr_max_seen = s_hr_avg = s_hr_last = s_spo2 = 0;
    s_have = 0;
    s_state = FIT_IDLE;
    return ESP_OK;
}

esp_err_t fitness_start(fitness_kind_t kind)
{
    esp_err_t err;
    lock();
    switch (s_state) {
    case FIT_IDLE:
    case FIT_ERROR:
        err = begin(kind);
        break;
    default:
        ESP_LOGE(TAG, "start in %s", fitness_state_name(s_state));
        err = ESP_ERR_INVALID_STATE;
        break;
    }
    unlock();
    return err;
}

esp_err_t fitness_pause(void)
{
    esp_err_t err;
    lock();
    switch (s_state) {
    case FIT_ACTIVE:
        err = do_pause();
        break;
    default:
        ESP_LOGE(TAG, "pause in %s", fitness_state_name(s_state));
        err = ESP_ERR_INVALID_STATE;
        break;
    }
    unlock();
    return err;
}

esp_err_t fitness_resume(void)
{
    esp_err_t err;
    lock();
    switch (s_state) {
    case FIT_PAUSED:
        err = do_resume();
        break;
    default:
        ESP_LOGE(TAG, "resume in %s", fitness_state_name(s_state));
        err = ESP_ERR_INVALID_STATE;
        break;
    }
    unlock();
    return err;
}

esp_err_t fitness_stop(void)
{
    esp_err_t err;
    lock();
    switch (s_state) {
    case FIT_ACTIVE:
    case FIT_PAUSED:
        err = do_stop();
        break;
    default:
        ESP_LOGE(TAG, "stop in %s", fitness_state_name(s_state));
        err = ESP_ERR_INVALID_STATE;
        break;
    }
    unlock();
    return err;
}

esp_err_t fitness_discard(void)
{
    esp_err_t err;
    lock();
    switch (s_state) {
    case FIT_ACTIVE:
    case FIT_PAUSED:
    case FIT_ERROR:
        err = do_discard();
        break;
    default:
        ESP_LOGE(TAG, "discard in %s", fitness_state_name(s_state));
        err = ESP_ERR_INVALID_STATE;
        break;
    }
    unlock();
    return err;
}
