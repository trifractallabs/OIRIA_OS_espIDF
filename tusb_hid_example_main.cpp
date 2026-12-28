// main.cpp  (from tusb_hid_example_main.cpp + os.conf boot load)

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <dirent.h>
#include <sys/stat.h>
#include <algorithm>   // for std::clamp, std::max, std::min
#include "os_code/core/com/boot_role.hpp"
#include "os_code/core/com/os_conf.h"
#include "os_code/core/com/boot_kind.h"
#include "os_code/core/com/device_table.h"
#include "os_code/core/com/dplbs.h"
#include "os_code/core/com/ble_link.h"
#include "os_code/core/com/idle.h"
#include "os_code/core/com/wake_sub.h"
#include "hardware/drivers/heartMonitor/hr_metrics.h"
#include "hardware/drivers/heartMonitor/hr_live.h"
#include "hardware/drivers/heartMonitor/hr_profile.h"
#include "os_code/core/rShell/enviroment/env_vars.h"
#include "os_code/core/window_env/MWenv.hpp"
#include "os_code/core/rShell/rshell_appmanager.hpp"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#include "esp_err.h"
#include "hal/i2c_types.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "os_code/middle_layer/input/hid_t.h"

#include "hardware/wiring/wiring.h"
#include "hardware/drivers/abstraction_layers/al_scr.h"
#include "hardware/drivers/lcd/fb/fb_draw.h"
#include "hardware/drivers/lcd/fb/fb_draw_ptext.hpp"
#include "hardware/drivers/lcd/st7789v2/st7789v2.h"
#include "hardware/drivers/lcd/fonts/font_avr_classics.h"

#include "hardware/drivers/psram_std/psram_std.hpp"
#include "driver/i2c_master.h"
#include "os_code/middle_layer/input/input_handler.hpp"
#include "soc/gpio_num.h"

#include "os_code/middle_layer/input/input_devs_agg.hpp"
#include "hardware/drivers/generic/button_driver.hpp"
#include "hardware/drivers/encoders/ky040_driver.hpp"
#include "tusb.h"
#include "class/hid/hid.h"
#include <memory>

#include "code_stuff/types.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "esp_cpu.h"
#include "esp_pm.h"
#include "nvs_flash.h"
#include "nvs.h"

#include "os_code/middle_layer/input/inputProscessorTask/ipt_x.hpp"
#include "os_code/core/rShell/rshell_appFramework.hpp"

#include "os_code/applications/discord/discord_rpc.h"

#include "app_registerTable.h"

#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "os_code/core/com/rs_autoconnect.hpp"
#include "os_code/core/notification_sys/rs_notif_dispatcher.h"
#include "ulp_riscv.h"
#include "sss/shared_state.h"
#include "Fboot/bootfunctions.hpp"

// =============================================================================
// os.conf — boot-time OS config (see root os.conf / OS_CONF_NOTES.md)
// =============================================================================
// Load order: 1) /sdcard/conf/os.conf  2) embedded blob  3) keep v_env defaults
// Applies into EnvConfig (v_env). bootRole is also written to NVS "rshell"
// so boot_role_resolve() picks it up.
// =============================================================================

//#include "os.conf"
// Known devices (fill in your full list)

typedef struct {
    uint8_t addr;
    const char *name;
    const char *extra;
    int confidence;
} i2c_device_info_t;

static const i2c_device_info_t known_devices[] = {
    {0x3C, "SSD1306 / SH1106 / SSD1315", "0.96\" / 1.3\" OLED (common)", 98},
    // ... add the rest from your earlier list ...
};
#define NUM_KNOWN_DEVICES (sizeof(known_devices) / sizeof(known_devices[0]))
// ────────────────────────────────────────────────
//boot singleton
DeviceManager deviceManager;
QueueHandle_t ProcInputQueTarget = nullptr;

static const char* TAG = "main";

// Remove this old line completely:
// extern RTC_DATA_ATTR SharedState shared_state;

// Replace the old main_snotiync_from_ulp with:







// After other init
esp_err_t load_ulp(void) {
	
	
    extern const uint8_t ulp_main_bin_start[] asm("_binary_ulp_main_bin_start");
    extern const uint8_t ulp_main_bin_end[]   asm("_binary_ulp_main_bin_end");

    ESP_ERROR_CHECK(ulp_riscv_load_binary(ulp_main_bin_start,
        (ulp_main_bin_end - ulp_main_bin_start) / sizeof(uint32_t)));

    ulp_set_wakeup_period(0, 60 * 1000 * 1000);  // every 60 seconds (1 minute)
    ESP_ERROR_CHECK(ulp_riscv_run());

    shared_state_init();
    return ESP_OK;
}








// Encoder callback
/*

static void IRAM_ATTR on_encoder_event(void* ctx, int delta) {
    uintptr_t which = (uintptr_t)ctx;
    if (which == 0) ticks_left += delta;
    else            ticks_right += delta;
    ESP_LOGI(TAG, "%s encoder: %+d", which ? "Right" : "Left", delta);
}*/


static void       task_app_manager(bool sd_mounted);
static void bootloader_final_app(void);



// ────────────────────────────────────────────────

//extern retardtasks to fucking handle this the slur slur slur sahlur way
extern TaskHandle_t core2TaskHandle;




//forward declarations for further bootfuncts
//void register_watch();
//void register_menu();





// Entry point

extern "C" void app_main(void) {
    ESP_LOGI(TAG, "===== ESP32-S3 Boot =====");

    // NVS must be up before the early path can write boot_role.
    esp_err_t nvs_err = nvs_flash_init();
    if (nvs_err == ESP_ERR_NVS_NO_FREE_PAGES || nvs_err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    // Device table: probe known drivers, mark critical failures.
    bool rescue = false;
    device_table_boot(&rescue);
    device_table_dump();
    if (rescue) {
        ESP_LOGW(TAG, "critical device missing — debug/rescue mode");
        // Later: check other subsystems for rescue options.
    }

    // Always start as master (SOLO). Do not honor NVS / headless yet.
    // Early path can override via menu or /bootseq before we demote.
    v_env.headless = false;
    boot_on_wake(0);
    boot_role_t early_role = boot_mode_select_if_held();
    ESP_LOGI(TAG, "early (still master until resolve) → %s", boot_role_name(early_role));


    // Early PM from compile defaults; os.conf may reconfigure after load.
    esp_pm_config_t pm_config = {
        .max_freq_mhz = v_env.cpuMhzMax,
        .min_freq_mhz = v_env.cpuMhzMin,
        .light_sleep_enable = false
    };
    esp_pm_configure(&pm_config);

    ProcInputQueTarget = xQueueCreate(32, sizeof(InputEvent));
    if (ProcInputQueTarget == nullptr) {
        ESP_LOGE(TAG, "Failed to create input queue");
    } else {
        ESP_LOGI(TAG, "Input queue created");
    }

    startInputTask();

    /* dplbs: ordered state machine. All former stage calls live inside states.
       Early path (NVS, device table, wake, mode select, input) stays above. */
    dplbs_ctx_t bctx = {};
    bctx.rescue = rescue;
    dplbs_state_t end = dplbs_run(early_role, &bctx);
    ESP_LOGI(TAG, "dplbs finished: %s", dplbs_state_name(end));
    if (boot_wants_restore()) {
        int n = boot_app_count();
        ESP_LOGI(TAG, "hibernate restore, %d app%s", n, n == 1 ? "" : "s");
        for (int i = 0; i < n; ++i) {
            const char* name = boot_app_name(i);
            if (name && name[0])
                appManager::instance().open_app(name);
        }
        boot_clear_hibernate();
    }
}



// ────────────────────────────────────────────────
// Stage definitions (now after prototypes and app_main)









//we are following a create-consume architecture for this (my idea, not the llm)
TaskHandle_t core1TaskHandle = NULL;
//moved core 2 task handle into the window enviroment but please trust me it exists


void core1_createData(void* pv) {
	esp_task_wdt_add(NULL); 
	// This task is the compositor: the only one that paints. UpdateAll from
	// any other task just asks it for a frame.
	WindowManager::getInstance().bind_compositor_task();

    /* Phase of the frame cap. A late frame moves this to "now" instead of
       bursting to catch up. */
    TickType_t frame_wake = xTaskGetTickCount();

    while (1) {
		
        // Draw to framebuffer (which points to BACK buffer)
        update_display_time(&v_env.displayTime);
        esp_task_wdt_reset(); 
        //WindowManager::getInstance().UpdateAll(0,1,1,1); //no, this is bad why did we do this twice
        // Use false for repositioning when in fullscreen
        
        //=================render and shit====================
        
        
        if(!(v_env.headless)){ //if NOT headless, do this shit
        //drawing frame segment
WindowManager::getInstance().UpdateAll(false, true, true, true);
        esp_task_wdt_reset(); 
        // After drawing, swap so this frame becomes the FRONT buffer
    
	// make what we just drew the new front buffer:
	// Hand the frame to the push task: copies the dirty rects into the front
	// buffer and wakes core2_push. Waits only if the previous push is still
	// on the wire. (Replaces framebuffer_swap() + xTaskNotifyGive.)
	{
	    esp_err_t perr = screen_present();
	    if (perr != ESP_OK) ESP_LOGW(TAG, "present: %s", esp_err_to_name(perr));
	}
	g_display_dirty = true;
		//if (core2TaskHandle) {  		 xTaskNotifyGive(core2TaskHandle);		} //why tf this here twice?
        esp_task_wdt_reset();

        {
            auto focused = appManager::instance().get_focused_app();
            int menu = !focused;
            if (focused) {
                const char* n = focused->get_app_name();
                if (n && strcmp(n, "menu") == 0) menu = 1;
            }
            if (menu && idle_ms() >= 5u * 60u * 1000u && wake_sleep_if_idle() == ESP_OK)
                wake_after_light();
        }

        } // "so no head?"====================================

        /* Cap, not a nap after the work. A 10 ms frame used to be followed
           by a full 22 ms sleep (1000/fpsTarget). Sleep only the remainder,
           and skip it when the frame already ran long.
           vTaskDelayUntil yields core 1 for whatever else is pinned there.
           That is not the input system. input_task is pinned to core 0 and
           already polls while the push task blocks in the DMA wait. Sampling
           the devices from here as well would race DeviceManager.
           Core-1 work that should happen once a frame goes above this wait;
           the wait then takes whatever budget is left. */
        {
            uint16_t fps = v_env.UseFrameThrottle
                ? v_env.framethrottle_target
                : v_env.fpsTarget;
            if (fps < 1) fps = 1;
            TickType_t period = pdMS_TO_TICKS(1000u / fps);
            if (period < 1) period = 1;
            TickType_t now = xTaskGetTickCount();
            if ((TickType_t)(now - frame_wake) >= period) frame_wake = now;
            else vTaskDelayUntil(&frame_wake, period);
        }
        //====================================
    }//while
    
    
}//end task


//we might havea to
extern "C" void rs_dom_link_start_listen(void);




extern  const char* kTestSsid;
extern  const char* kTestPass;
extern  const char* kDefaultWebhook;
extern  const char* kDefaultMsg;

// ---------------------------------------------------------------------------
// Discord webhook test (inline in main for now)
// ---------------------------------------------------------------------------




static bool ensure_wifi(void) {
    ESP_LOGI(TAG, "wifi: preparing STA (ssid='%s')", kTestSsid);

    rs_ac_table_t tab{};
    rs_ac_set_test_wifi(&tab, kTestSsid, kTestPass);
    rs_ac_sync_to_env(&tab);

    ESP_LOGI(TAG, "wifi: connecting (timeout 15s, WPA2/WPA3)...");
    int64_t t0 = esp_timer_get_time();
    bool ok = rs_ac_wifi_connect(&tab, 25000);
    int64_t ms = (esp_timer_get_time() - t0) / 1000;

    if (ok) {
        ESP_LOGI(TAG, "wifi: CONNECTED ssid='%s' in %lld ms", kTestSsid, (long long)ms);
    } else {
        ESP_LOGW(TAG, "wifi: FAILED ssid='%s' after %lld ms — POST may still work if already online",
                 kTestSsid, (long long)ms);
    }
    return ok;
}






//handles some boot stuff and will also update sensors (not input, it's got it's own task)



static void bootloader_final_app() {
    vTaskDelay(pdMS_TO_TICKS(50));

    // Role is resolved only after the early rescue window.
    // Until this line we have been running as master (SOLO).
    // Now we may demote to PUPPET / switch to TYRANT.
    const boot_role_t role = boot_role_resolve();
    v_env.headless = !boot_has_display(role);
    ESP_LOGI(TAG, "switching from master to resolved role %s", boot_role_name(role));

    ESP_LOGI(TAG, "=== final boot role: %s (headless=%d) ===",
             boot_role_name(role), (int)v_env.headless);
    const os_conf_extras_t* conf = os_conf_get();
    ESP_LOGI(TAG, "os.conf extras: power=%d remote=%d rc_proto=%d uart_link=%d fps=%u",
             (int)conf->power_mode,
             (int)conf->is_remote_control,
             (int)conf->rc_proto,
             (int)conf->uart_link,
             (unsigned)v_env.fpsTarget);

    if (boot_has_display(role)) {
        if (screen_get_driver() != &onboard_screen_driver ||
            st7789v2_state() != DEV_SM_READY) {
            // dplbs SCREEN stage normally did this already; a second reset
            // would blank the boot log for nothing.
            ESP_ERROR_CHECK_WITHOUT_ABORT(screen_set_driver(&onboard_screen_driver));
            vTaskDelay(pdMS_TO_TICKS(50));
            ESP_LOGI(TAG, "LCD init");
            ESP_ERROR_CHECK_WITHOUT_ABORT(screen_init());
            vTaskDelay(pdMS_TO_TICKS(100));
        }
        fb_clear(0x0000);
        fb_text_style_t boot_st = fb_text_style(ft_AVR_classic_6x8, 0xFFFF);
        boot_st.angle = FB_TEXT_ANGLE_90;
        boot_st.size = 2;
        boot_st.draw_bg = true;
        boot_st.bg_color = 0x0000;
        fb_draw_text(20, 80, "booting", &boot_st);
        vTaskDelay(pdMS_TO_TICKS(50));
        refreshScreen();   // sends in this task: the push task is not running yet
        vTaskDelay(pdMS_TO_TICKS(50));
        fb_clear(0x0000);

        auto& wm = WindowManager::getInstance();
        (void)wm;
        ESP_LOGI(TAG, "WindowManager ready");

        launchTHESTUPIDMOTHERFUCKINGPEICEOFSHITDISPLAYPUSHTASKFUCKYOU();
    } else {
        ESP_LOGI(TAG, "headless: skip LCD / WindowManager display path");
        (void)WindowManager::getInstance();
    }

    esp_task_wdt_config_t wdt_config = {
        .timeout_ms = 10000,
        .idle_core_mask = (1 << 0) | (1 << 1),
        .trigger_panic = true
    };
    esp_task_wdt_reconfigure(&wdt_config);

    xTaskCreatePinnedToCore(core1_createData, "core1", 8192, NULL, 5, &core1TaskHandle, 1);

    /* Collective UART: everyone listens. Puppet evals VM blobs/streams;
     * tyrant still receives DOM frames on the same RX task. */
    rs_dom_link_start_listen();
    ESP_LOGI(TAG, "collective UART listen (blob / start-end sequence)");

    auto& manager = appManager::instance();
    manager.start_manager_task();
    vTaskDelay(pdMS_TO_TICKS(8));

    v_env.CurrentHIDTarget = (HIDTarget)HIDTarget::toTaskAndDebug;

    Register_appTable();

    extern void register_menu();
    extern void register_face();
    extern void register_shipped();
    register_menu();
    register_face();
    register_shipped();

    if (boot_runs_apps_locally(role)) {
        /* The list is the registry. Packages were admitted during dplbs. */
        if (!manager.open_app("MenuApp"))
            ESP_LOGE(TAG, "menu did not start");
    } else {
        ESP_LOGI(TAG, "tyrant: waiting for puppet DOM (no local app)");
    }

    send_discord_rpc_msg("THEY GLOW YOU SHINE");

    vTaskDelay(pdMS_TO_TICKS(8));
    vTaskDelete(NULL);
}



//you need to kill yourself NOW,bootloader, your life is as useless as a summer ant.......
/*
you serve ONE purpose
⣿⣿⣿⣿⣿⣿⣿⣿⣿⠏⠄⠄⠄⠄⠄⠄⠄⠄⠙⢿⣿⣿⣿⣿⣿⣿⣿⣿⣿⣿
⣿⣿⣿⣿⣿⣿⣿⣿⣿⠄⠄⢀⣀⣀⣀⡀⠄⢀⣠⡔⣿⣿⣿⣿⣿⣿⣿⣿⣿⣿
⣿⣿⣿⣿⣿⣿⣿⣿⣿⣰⢿⣿⣿⣿⣿⣿⣿⣷⡆⢠⣿⣿⣿⣿⣿⣿⣿⣿⣿⣿
⣿⣿⣿⣿⣿⣿⣿⣿⣿⡏⣻⣟⣿⣿⡿⣟⣛⣿⡃⢸⣿⣿⣿⣿⣿⣿⣿⣿⣿⣿
⣿⣿⣿⣿⣿⣿⣿⣿⣧⣿⣾⣿⣷⣿⣷⣿⣿⣿⣷⣽⣹⣿⣿⣿⣿⣿⣿⣿⣿⣿
⣿⣿⣿⣿⣿⣿⣿⣿⡟⣟⣿⣿⠺⣟⣻⣿⣿⣿⡏⣿⣿⣿⣿⣿⣿⣿⣿⣿⣿⣿
⣿⣿⣿⣿⣿⣿⣿⣿⣿⢿⡝⠻⠵⠿⠿⢿⣿⣿⢳⣿⣿⣿⣿⣿⣿⣿⣿⣿⣿⣿
⣿⣿⣿⣿⣿⣿⣿⣿⣿⣯⣧⠈⣛⣛⣿⣿⡿⣡⣞⣿⣿⣿⣿⣿⣿⣿⣿⣿⣿⣿
⣿⣿⣿⣿⣿⣿⣿⣿⣿⣿⡧⠄⠙⠛⠛⢁⣴⣿⣿⣷⣿⢿⣿⣿⣿⣿⣿⣿⣿⣿
⣿⣿⣿⣿⣿⣿⡿⠟⠉⠄⠄⢠⠄⣀⣠⣾⣿⣿⡿⠟⠁⠄⠈⠛⢿⣿⣿⣿⣿⣿
⣿⣿⣿⣿⡟⠉⠄⠄⢀⠠⠐⠒⠐⠾⠿⢟⠋⠁⠄⢀⣀⠠⠐⠄⠂⠈⠻⢿⣿⣿
⣿⣿⣿⠋⠁⠄⢀⡈⠄⠄⠄⠄⠄⠄⠄⠄⠁⠒⠉⠄⢠⣶⠄⠄⠄⠄⠄⠈⠫⢿
⣿⣿⡟⠄⢔⠆⡀⠄⠈⢀⠄⠄⠄⠄⠄⠄⠄⢄⡀⠄⠈⡐⢠⠒⠄⠄⠄⠄⢀⣂
⣿⣿⠁⡀⠄⠄⢇⠄⠄⢈⠆⠄⠄⢀⠔⠉⠁⠉⠉⠣⣖⠉⡂⡔⠂⠄⢀⠔⠁⠄
⣿⡿⠄⠄⠄⠄⢰⠹⣗⣺⠤⠄⠰⡎⠄⠄⠄⠄⠄⠄⠘⢯⡶⢟⡠⠰⠄⠄⠄⠄
*/

/*while (1) {
	
    update_display_time(&v_env.displayTime);
    WindowManager::getInstance().UpdateAll(0,1,1,1);
    //fb_clear(0xB1C8);
    
    esp_task_wdt_reset();//reset between creating the data and pushing to the screen, because each step is a heavy blocking task for this core
    //this may need to have substantial changes in the future for stability
    vTaskDelay(pdMS_TO_TICKS(1));
    refreshScreen();
    
	
    vTaskDelayUntil(&lastWakeTime, targetTicks);
}*/




//to-do add boot time counter and multi thread this
