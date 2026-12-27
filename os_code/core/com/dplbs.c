#include "dplbs.h"
#include "wake_sub.h"
#include "os_conf.h"
#include "boot_role.hpp"
#include "motion_svc.h"
#include "ds3231.h"
#include <stdio.h>
#include "hardware/drivers/sd_card/fs/fs_sys.h"
#include "device_table.h"
#include "hw_report.h"
#include "boot_mode_select.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "esp_pm.h"
#include "boot_ui.h"
#include "boot_splash.h"
#include "hardware/drivers/abstraction_layers/al_scr.h"
#include "fitness.h"

/* Existing stage entry points. Declarations only; definitions stay where they are. */
extern esp_err_t stage_1_encoders(void);
extern esp_err_t boot_stage2andaHalf(void);
extern esp_err_t stage_3_spi_set(bool enable);
extern esp_err_t stage_3_sd_mount(void);
extern esp_err_t load_ulp(void);
extern void      startInputTask(void);
extern void      notification_system_init(void);
extern void      wake_services_init(void);
extern void      hr_metrics_init(void);
extern void      hr_live_init(void);
extern void      hr_profile_init(void);
extern void      ble_link_start(void);
extern void      bootloader_final_app(void);
extern esp_err_t app_scan_installed(void);
extern wake_check_t boot_check_why_awake(void);

#include "os_code/core/rShell/enviroment/env_vars.h"
/* v_env is EnvConfig, declared in env_vars.h */

static const char* TAG = "dplbs";

const char* dplbs_state_name(dplbs_state_t s) {
    switch (s) {
        case DPLBS_S_DEBUG_TERM:     return "debug_term";
        case DPLBS_S_TIME:           return "time";
        case DPLBS_S_ULP:            return "ulp";
        case DPLBS_S_BOOT_REASON:    return "boot_reason";
        case DPLBS_S_EMERGENCY_EXIT: return "emergency_exit";
        case DPLBS_S_LIGHT_HW:       return "light_hw";
        case DPLBS_S_SCREEN:         return "screen";
        case DPLBS_S_TABLE_CHECK:    return "table_check";
        case DPLBS_S_MEDIUM_HW:      return "medium_hw";
        case DPLBS_S_HEAVY_HW:       return "heavy_hw";
        case DPLBS_S_OPTIONAL:       return "optional";
        case DPLBS_S_ROLE_RESOLVE:   return "role_resolve";
        case DPLBS_S_DONE:           return "done";
        case DPLBS_S_RESCUE:         return "rescue";
        default:                     return "?";
    }
}

/* Card and os.conf before the screen and before apps. The role is not
   known until the file has been read, unless the menu or /bootseq
   already chose one. */
static const dplbs_state_t seq_prefix[] = {
    DPLBS_S_DEBUG_TERM,
    DPLBS_S_TIME,
    DPLBS_S_ULP,
    DPLBS_S_BOOT_REASON,
    DPLBS_S_EMERGENCY_EXIT,
    DPLBS_S_LIGHT_HW,
    DPLBS_S_MEDIUM_HW,
};
static const int seq_prefix_n = sizeof(seq_prefix) / sizeof(seq_prefix[0]);

static const dplbs_state_t seq_panel[] = {
    DPLBS_S_SCREEN,
    DPLBS_S_TABLE_CHECK,
    DPLBS_S_ROLE_RESOLVE,
    DPLBS_S_HEAVY_HW,
    DPLBS_S_OPTIONAL,
};
static const int seq_panel_n = sizeof(seq_panel) / sizeof(seq_panel[0]);

/* PUPPET: no panel, no HR/BLE. Table check and app start still run. */
static const dplbs_state_t seq_headless[] = {
    DPLBS_S_TABLE_CHECK,
    DPLBS_S_ROLE_RESOLVE,
    DPLBS_S_OPTIONAL,
};
static const int seq_headless_n = sizeof(seq_headless) / sizeof(seq_headless[0]);

static void run_state(dplbs_state_t s, dplbs_ctx_t* ctx) {
    ESP_LOGI(TAG, "state %s", dplbs_state_name(s));
    switch (s) {
        case DPLBS_S_DEBUG_TERM:
            /* Serial rescue is already listening from boot_mode_select.
               Ensure it is noted. No removal. */
            ESP_LOGI(TAG, "serial rescue ready (UART0 115200, /bootseq)");
            boot_ui_stage("[DEBUG TERM]", "serial rescue ready", true);
            break;

        case DPLBS_S_TIME:
            if (ds3231_probe(NULL) == ESP_OK) {
                ds3231_time_t tm;
                if (ds3231_read_time(&tm) == ESP_OK)
                    ESP_LOGI(TAG, "rtc %04u-%02u-%02u %02u:%02u:%02u",
                             tm.year, tm.month, tm.day, tm.hour, tm.min, tm.sec);
            } else {
                ESP_LOGI(TAG, "no rtc, uptime baseline");
            }
            boot_ui_stage("[SYSTEM CONFIG]", "CPU / RTC baseline", true);
            break;

        case DPLBS_S_ULP:
            load_ulp();
            boot_ui_stage("[ULP]", "loaded", true);
            break;

        case DPLBS_S_BOOT_REASON: {
            wake_check_t why = boot_check_why_awake();
            ctx->wake_primary  = (int)why.primary;
            ctx->wake_reasons  = why.reasons;
            ctx->force_wake    = why.force_wake;
            ctx->ulp_raw       = why.ulp_raw;
            ctx->stay_awake    = why.force_wake;
            ESP_LOGI(TAG, "wake primary=%d reasons=0x%lx force=%d stay_awake=%d",
                     ctx->wake_primary, (unsigned long)ctx->wake_reasons,
                     ctx->force_wake, ctx->stay_awake);

            /* Clear ULP force tag after we have consumed it, so next boot
               does not see a stale shake/force. Weak: safe if ULP not linked. */
            {
                extern uint8_t ulp_force_tag __attribute__((weak));
                if (&ulp_force_tag && ulp_force_tag) {
                    ESP_LOGI(TAG, "clearing ulp_force_tag 0x%02x", ulp_force_tag);
                    ulp_force_tag = 0;
                }
            }

            /* Feed a one-line note into the log that later states and
               /sss readers can key off. Notification system is not up yet
               (it starts in MEDIUM); the stored ctx is the handoff. */
            if (ctx->force_wake) {
                ESP_LOGW(TAG, "force_wake: stay awake until reason handled");
            }
            wake_dispatch(&why);
            boot_ui_stage("[BOOT REASON]", "wake captured", true);
            break;
        }

        case DPLBS_S_EMERGENCY_EXIT:
            /* Menu-held and /bootseq already ran in early path.
               If user requested rescue, flag is set by caller. */
            if (ctx->rescue) {
                ESP_LOGW(TAG, "emergency exit requested");
            }
            boot_ui_stage("[EMERGENCY]", ctx->rescue ? "rescue" : "continue", !ctx->rescue);
            break;

        case DPLBS_S_LIGHT_HW:
            /* Buses and light devices. Existing stages. */
            {
                esp_pm_config_t pm = {
                    .max_freq_mhz = v_env.cpuMhzMax,
                    .min_freq_mhz = v_env.cpuMhzMin,
                    .light_sleep_enable = false
                };
                esp_pm_configure(&pm);
            }
            /* Input queue + task are started by caller before dplbs_run,
               or we note they must be. Encoders and I2C here. */
            stage_1_encoders();
            boot_stage2andaHalf();
            stage_3_spi_set(true);
            boot_ui_stage("[BOOT: SPI STAGE]", "encoders + SPI", true);
            break;

        case DPLBS_S_SCREEN:
            /* Init first. The probe cannot succeed before this. */
            {
                esp_err_t serr = screen_set_driver(&onboard_screen_driver);
                if (serr == ESP_OK) serr = screen_init();
                if (serr != ESP_OK) ESP_LOGE(TAG, "screen: %s", esp_err_to_name(serr));
                boot_ui_begin();
                /* Splash holds, then the boot log takes the panel. */
                if (serr == ESP_OK && boot_splash_show() != ESP_OK)
                    ESP_LOGE(TAG, "boot splash not shown");
                boot_ui_stage("[SCREEN]", "panel up", serr == ESP_OK);
            }
            break;

        case DPLBS_S_TABLE_CHECK: {
            const char* degraded[16];
            const char* critical[16];
            int nd = 0, nc = 0;
            device_table_reprobe();
            device_table_check_full(degraded, &nd, critical, &nc, 16);
            for (int i = 0; i < nd; ++i)
                ESP_LOGW(TAG, "degraded: %s", degraded[i]);
            for (int i = 0; i < nc; ++i)
                ESP_LOGE(TAG, "critical: %s", critical[i]);
            if (nc) ctx->rescue = true;
            device_table_dump();
            hw_report();
            boot_ui_stage("[TABLE CHECK]", "expected hardware", !ctx->rescue);
            break;
        }

        case DPLBS_S_MEDIUM_HW:
            fs_sys_mount();
            stage_3_sd_mount();
            os_conf_load("/sdcard/conf/os.conf");
            os_conf_apply_power();
            notification_system_init();
            boot_ui_stage("[MICROSD CARD]", "mounted / conf loaded", true);
            break;

        case DPLBS_S_HEAVY_HW:
            hr_metrics_init();
            motion_start();
            hr_live_init();
            hr_profile_init();
            fitness_init();
            ble_link_start();
            boot_ui_stage("[HEAVY HW]", "sensors + BLE", true);
            break;

        case DPLBS_S_OPTIONAL: {
            FILE* f = fopen("/sys/lastboot.txt", "w");
            if (!f) f = fopen("/sdcard/lastboot.txt", "w");
            if (f) {
                fprintf(f, "wake=%d reasons=0x%lx force=%d\n",
                        ctx->wake_primary, (unsigned long)ctx->wake_reasons, ctx->force_wake);
                fclose(f);
            }
            ESP_LOGI(TAG, "optional checks");
            wake_services_init();
            /* Admitted, not started. A bad package is logged. Boot does not stop.
               Hibernate opens its names after this sequence. */
            app_scan_installed();
            boot_ui_stage("[OPTIONAL]", "apps admitted", true);
            break;
        }

        case DPLBS_S_ROLE_RESOLVE:
            if (!ctx->rescue) {
                boot_ui_stage("[BOOTING WINDOW ENV]", "role resolved", true);
                bootloader_final_app();
            } else {
                boot_ui_stage("[RESCUE]", "skipping apps", false);
                ESP_LOGW(TAG, "rescue set — skipping app start");
            }
            break;

        default:
            break;
    }
}

dplbs_state_t dplbs_run(boot_role_t role, dplbs_ctx_t* ctx) {
    const dplbs_state_t* tail;
    int ntail;
    int i;
    if (!ctx) return DPLBS_S_DONE;
    ctx->early_role = role;

    for (i = 0; i < seq_prefix_n; ++i) {
        ctx->state = seq_prefix[i];
        run_state(seq_prefix[i], ctx);
    }

    /* File is loaded. This is the role the rest of the boot uses. */
    role = boot_role_resolve();
    ctx->early_role = role;
    if (boot_has_display(role)) {
        tail = seq_panel;
        ntail = seq_panel_n;
    } else {
        tail = seq_headless;
        ntail = seq_headless_n;
    }
    for (i = 0; i < ntail; ++i) {
        ctx->state = tail[i];
        run_state(tail[i], ctx);
    }
    ctx->state = ctx->rescue ? DPLBS_S_RESCUE : DPLBS_S_DONE;
    return ctx->state;
}
