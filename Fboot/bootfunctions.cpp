/*
 * bootfunctions.cpp
 *
 * Extracted boot stage functions
 */

 // tusb_hid_example_main.cpp

 #include <stdio.h>
 #include <string.h>
 #include <dirent.h>
 #include <sys/stat.h>
 #include <algorithm>   // for std::clamp, std::max, std::min
 
 #include "freertos/FreeRTOS.h"
 #include "freertos/task.h"
 #include "esp_log.h"
 #include "esp_err.h"
 #include "hal/i2c_types.h"
 #include "esp_vfs_fat.h"
 #include "sdmmc_cmd.h"
#include "hardware/drivers/sd_card/fs/fs_manager.h"
 #include "driver/gpio.h"
 #include "driver/spi_master.h"
 #include "os_code/middle_layer/input/hid_t.h"
 
 #include "hardware/wiring/wiring.h"  // ← your pins!
 #include "hardware/drivers/abstraction_layers/al_scr.h"
 #include "hardware/drivers/lcd/fb/fb_draw.h"
 #include "hardware/drivers/lcd/fb/fb_draw_ptext.hpp"
 #include "hardware/drivers/lcd/st7789v2/st7789v2.h"
 #include "Fboot/bootfunctions.hpp"   // own prototypes (C linkage, so dplbs.c links)
 #include "hardware/drivers/lcd/fonts/font_avr_classics.h"
 
 #include "hardware/drivers/psram_std/psram_std.hpp"
 #include "os_code/core/window_env/MWenv.hpp"
 #include "driver/i2c_master.h"   // ← MUST have this (and esp_driver_i2c in CMakeLists.txt)
 #include "os_code/middle_layer/input/input_handler.hpp"
 #include "soc/gpio_num.h"
 
 #include "os_code/middle_layer/input/input_devs_agg.hpp"
  
  #include "hardware/drivers/generic/button_driver.hpp"
 #include "os_code/middle_layer/input/input_handler.hpp" 	
 #include "hardware/drivers/encoders/ky040_driver.hpp"
 #include "tusb.h"
 #include "class/hid/hid.h"
 #include <memory>
 #include "freertos/FreeRTOS.h"      // ← MUST be the absolute first FreeRTOS include
 #include "freertos/queue.h"
 #include "freertos/task.h"
 
 // Then other includes
 #include "os_code/middle_layer/input/input_devs_agg.hpp"
 #include <cstdio>
 #include "code_stuff/types.h"
 #include "esp_log.h"
 #include "esp_timer.h"
 #include <memory>
 #include "esp_task_wdt.h"
 
 #include "os_code/middle_layer/input/inputProscessorTask/ipt_x.hpp"
 #include "os_code/core/rShell/enviroment/env_vars.h"
 
 
 #include "os_code/core/rShell/rshell_appFramework.hpp"
#include "os_code/core/rShell/rshell_appmanager.hpp"
 
 #include "esp_task_wdt.h"
 #include "esp_system.h"
 #include "esp_cpu.h"
 #include "esp_pm.h"
 
 #include "tusb.h"
 #include "class/hid/hid.h"
 //i don't give a fuck i'll just include every single thing. get fucked retards

#include "boot_ui.h"

static const char* TAG = "BOOT";






//storage and other shit
sdmmc_card_t *card = nullptr;





// ────────────────────────────────────────────────
// Original functions moved here
// ────────────────────────────────────────────────

 esp_err_t stage_1_encoders(void)
{
    ESP_LOGI("ENCODERS", "Initializing encoders and buttons...");

    // ========== LEFT ENCODER ==========
    auto left_knob = std::make_unique<KnobDevice>();
    left_knob->props.cw_key = KEY_DOWN;
    left_knob->props.ccw_key = KEY_UP;

    ky040_config_t cfg_left = {
        .clk_pin           = ENCODER0_CLK_PIN,
        .dt_pin            = ENCODER0_DT_PIN,
        .detents_per_rev   = 20,
        .on_twist          = nullptr,
        .user_ctx          = left_knob.get(),
        .use_interrupt     = 0,
        .on_pcnt_interrupt = encoder_isr_notify
    };

    left_knob->initialize(&cfg_left);
    gDeviceManager.addDevice(std::move(left_knob));

    // LEFT BUTTON
    auto left_btn = std::make_unique<ButtonDevice>();
    left_btn->props.press_key = KEY_ENTER;

    button_config_t btn_cfg_left = {
        .pin          = ENCODER0_SW_PIN,
        .active_low   = true,
        .debounce_ms  = 50,
        .on_press     = nullptr,
        .on_release   = nullptr,
        .user_ctx     = left_btn.get()
    };
    left_btn->initialize(&btn_cfg_left);
    gDeviceManager.addDevice(std::move(left_btn));

    // ========== RIGHT ENCODER ==========
    auto right_knob = std::make_unique<KnobDevice>();
    right_knob->props.cw_key = KEY_RIGHT;
    right_knob->props.ccw_key = KEY_LEFT;

    ky040_config_t cfg_right = {
        .clk_pin           = ENCODER1_CLK_PIN,
        .dt_pin            = ENCODER1_DT_PIN,
        .detents_per_rev   = 20,
        .on_twist          = nullptr,
        .user_ctx          = right_knob.get(),
        .use_interrupt     = 0,
        .on_pcnt_interrupt = encoder_isr_notify
    };

    right_knob->initialize(&cfg_right);
    gDeviceManager.addDevice(std::move(right_knob));

    // RIGHT BUTTON
    auto right_btn = std::make_unique<ButtonDevice>();
    right_btn->props.press_key = KEY_BACK;

    button_config_t btn_cfg_right = {
        .pin          = ENCODER1_SW_PIN,
        .active_low   = true,
        .debounce_ms  = 50,
        .on_press     = nullptr,
        .on_release   = nullptr,
        .user_ctx     = right_btn.get()
    };
    right_btn->initialize(&btn_cfg_right);
    gDeviceManager.addDevice(std::move(right_btn));

    ESP_LOGI("ENCODERS", "Encoders and buttons registered successfully");
    return ESP_OK;
}

 esp_err_t stage_2_i2c_scan(void){
	
    constexpr gpio_num_t SCL = GPIO_NUM_8;
    constexpr gpio_num_t SDA = GPIO_NUM_9;

    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_1,
        .sda_io_num = SDA,
        .scl_io_num = SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .intr_priority = 0,
        .trans_queue_depth = 0,
        .flags = {
            .enable_internal_pullup = false,
            .allow_pd = false
        }
    };

    i2c_master_bus_handle_t bus = nullptr;

    esp_err_t ret = i2c_new_master_bus(&bus_cfg, &bus);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "I2C bus creation failed");
        return ret;
    }

    /* Touch. Same bus. Registered as an input device. */
    {
        auto touch = std::make_unique<TouchDevice>();
        if (touch->initialize(bus) == ESP_OK) {
            gDeviceManager.addDevice(std::move(touch));
            ESP_LOGI(TAG, "touch registered");
        }
    }

    // -----------------------------
    // UI INIT
    // -----------------------------
    fb_clear(0x0000);

    /* TODO: unfuck this — boot stays on plain fb_draw_text, not a text block. */
    fb_text_style_t title = fb_text_style(ft_AVR_classic_6x8, 0xF00F);
    title.angle = FB_TEXT_ANGLE_90;
    title.size = 2;
    title.draw_bg = true;
    title.bg_color = 0x0000;
    fb_draw_text(25, 169, "i2c scan", &title);

    // Grid config - 4×4 = 16 circles, one per low nibble (v = 0-F)
    const int spacing_x = 32;
    const int spacing_y = 32;
    const int start_x = 128;
    const int start_y = (64);

    // -----------------------------
    // SCAN SUPERBLOCKS (one n at a time)
    // -----------------------------
    for (uint8_t n = 0; n <= 7; ++n)
    {
        // --- Draw superblock label "0xN-" ---
        char label_str[5] = "0x0-";
        label_str[2] = '0' + n;
        fb_text_style_t label = fb_text_style(ft_AVR_classic_6x8, 0xFFFF);
        label.angle = FB_TEXT_ANGLE_90;
        label.size = 3;
        label.draw_bg = true;
        label.bg_color = 0x0000;
        fb_draw_text(128, 169, label_str, &label);

        // --- Draw fresh 4×4 grid (all gray = pending) ---
        for (int i = 0; i < 16; ++i)
        {
            int row = i / 4;
            int col = i % 4;

            int x = start_x + col * spacing_x;
            int y = start_y + row * spacing_y;

            fb_circle(x, y, 8,
                      shapefillpattern::plain,
                      0x8410, // gray
                      0xFFFF);
        }

        refreshScreen();

        // --- Scan the 16 addresses in this superblock ---
        for (int v = 0; v < 16; ++v)
        {
            uint8_t addr = (n << 4) | v;

            boot_ui_scan_addr(addr);   // live dual-output address

            uint16_t color = 0xF800; // red = no device (default)  (was 0x08F1: a pre-swapped value; colors are host order now, fb_draw.h)

            if (addr >= 0x08 && addr <= 0x77)
            {
                ret = i2c_master_probe(bus, addr, pdMS_TO_TICKS(30));

                if (ret == ESP_OK)
                {
                    color = 0x07E0; // green = device found  (was 0x02FF, same reason)
                    ESP_LOGI(TAG, "✓ Found device at 0x%02X", addr);
                    char line[40];
                    snprintf(line, sizeof(line), "0x%02X  found  OK", addr);
                    boot_ui_device_line(line);
                }
            }
            // else: addresses outside official I2C range stay red (no device)

            // Update only this one circle (live)
            int row = v / 4;
            int col = v % 4;
            int x = start_x + col * spacing_x;
            int y = start_y + row * spacing_y;

            fb_circle(x, y, 16,
                      shapefillpattern::plain,
                      color,
                      0xFFFF);

            refreshScreen(); // ← LIVE UPDATE
			//maybe i should add some moving lines or somethigng to look cool idk
           // vTaskDelay(pdMS_TO_TICKS(8)); // small animation delay
        }

        // After finishing all v for this n, the next iteration will
        // automatically switch to the next superblock (new label + fresh gray grid)
    }

   //i2c_del_master_bus(bus); //oop had this enabled, why did i do that! how silly
	fb_clear(0x0000);
	 refreshScreen();
    boot_ui_stage("[I2C PERIPHERALS]", "scan complete", true);
    ESP_LOGI(TAG, "I2C scan complete");
    return ESP_OK;
}

 esp_err_t boot_stage2andaHalf(void){
    vTaskDelay(10);
    esp_err_t err = framebuffer_alloc();
    vTaskDelay(50);
    return err;
}

 esp_err_t lcd_gpio_set(bool enable)
{
    // DC, RST and backlight are configured by st7789v2_attach() (DC through
    // lcd_spi_io). This only sets the idle levels, or releases the pins.
    if (enable) {
        gpio_config_t io = {
            .pin_bit_mask = (1ULL << LCD_DC) | (1ULL << LCD_RST) | (1ULL << lcd_BL),
            .mode = GPIO_MODE_OUTPUT,
        };
        esp_err_t err = gpio_config(&io);
        if (err != ESP_OK) return err;

        gpio_set_level(LCD_RST, 1);
        gpio_set_level(LCD_DC, 0);
        gpio_set_level(lcd_BL, 1);
    } else {
        gpio_reset_pin(LCD_DC);
        gpio_reset_pin(LCD_RST);
        gpio_reset_pin(lcd_BL);
        gpio_reset_pin(SPI_CS_LCD);
    }
    return ESP_OK;
}

 esp_err_t lcd_spi_set(bool enable)
{
    // The panel driver owns its SPI bus (SPI3), device and DMA staging
    // buffers: see st7789v2_cfg_default for the pins, clock (40 MHz) and
    // transfer size. attach is idempotent, so the early mode-select screen
    // and this stage can both call it.
    return enable ? st7789v2_attach() : st7789v2_detach();
}

 esp_err_t sd_spi_set(bool enable)
{
    if (enable) {
        spi_bus_config_t sd_bus = {
            .mosi_io_num = SD_MOSI,
            .miso_io_num = SD_MISO,
            .sclk_io_num = SD_SCK,
            .max_transfer_sz = 8192,
            .flags = SPICOMMON_BUSFLAG_MASTER,
        };
        ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &sd_bus, SPI_DMA_CH_AUTO));
    } else {
        ESP_ERROR_CHECK(spi_bus_free(SPI2_HOST));
    }
    return ESP_OK;
}

 esp_err_t stage_3_spi_set(bool enable)
{
    if (enable) {
        ESP_ERROR_CHECK(lcd_gpio_set(true));
        ESP_ERROR_CHECK(lcd_spi_set(true));
        ESP_ERROR_CHECK(sd_spi_set(true));
        ESP_LOGI(TAG, "SPI buses ready");
    } else {
        ESP_ERROR_CHECK(sd_spi_set(false));
        ESP_ERROR_CHECK(lcd_spi_set(false));
        ESP_ERROR_CHECK(lcd_gpio_set(false));
        ESP_LOGI(TAG, "SPI buses shut down");
    }
    return ESP_OK;
}

 esp_err_t stage_3_sd_mount(void) {
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.host_id = SPI2_HOST;
    slot.gpio_cs = SPI_CS_SD;

    esp_vfs_fat_mount_config_t mount = {
        .format_if_mount_failed = false,
        .max_files = 5,
        .allocation_unit_size = 16 * 1024,
        .disk_status_check_enable = false,
        .use_one_fat = false,
    };

   
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();

    esp_err_t ret = esp_vfs_fat_sdspi_mount("/sdcard", &host, &slot, &mount, &card);
    if (ret != ESP_OK) {
        card = nullptr;
        ESP_LOGE(TAG, "SD failed: %s (0x%x)", esp_err_to_name(ret), ret);
        return ret;
    }

    ESP_LOGI(TAG, "SD OK");
    sdmmc_card_print_info(stdout, card);
    {
        static fs_volume_t vol;
        if (fs_attach(&vol, card) == ESP_OK && fs_scan(&vol) == ESP_OK) {
            fs_mount_first(&vol);
            fs_print_info(&vol);
            char summary[512];
            fs_set_last_volume(&vol);
            fs_list(&vol, summary, sizeof(summary));
            printf("%s", summary);
            for (int i = 0; i < vol.table.count; ++i) {
                if (vol.table.parts[i].fs == FS_EXT4) {
                    fs_ext4_info_t info;
                    fs_ext4_read_super(&vol, &vol.table.parts[i], &info);
                }
            }
        }
    }
    return ESP_OK;
}

/* The registry calls this. The weak stub always said absent, so a package
   that named the card never loaded. MEDIUM mounts before TABLE_CHECK. */
extern "C" esp_err_t probe_sd(void* ctx)
{
    (void)ctx;
    if (!card) return ESP_ERR_NOT_FOUND;
    return ESP_OK;
}

// ────────────────────────────────────────────────
// New De-init / Re-init functions
// ────────────────────────────────────────────────

esp_err_t stage_3_spi_deinit(void)
{
    return stage_3_spi_set(false);
}

esp_err_t sd_unmount(void)
{
    if (!card) return ESP_OK;
    esp_err_t ret = esp_vfs_fat_sdcard_unmount("/sdcard", card);
    if (ret == ESP_OK) {
        /* unmount_card_core frees this pointer. Leave it null. */
        card = nullptr;
        ESP_LOGI(TAG, "SD unmounted successfully");
    } else {
        ESP_LOGE(TAG, "SD unmount failed: %s", esp_err_to_name(ret));
    }
    return ret;
}

esp_err_t sd_remount(void)
{
    esp_err_t ret = sd_unmount();  // This now takes no args
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Unmount failed, continuing anyway");
    }
    vTaskDelay(pdMS_TO_TICKS(100));  // Give time for cleanup
    return stage_3_sd_mount();
}

esp_err_t lcd_deinit(void)
{
    // Bus first, then the pins (the old order reset the pins under a live device).
    esp_err_t err = lcd_spi_set(false);
    esp_err_t gerr = lcd_gpio_set(false);
    ESP_LOGI(TAG, "LCD deinitialized");
    return err != ESP_OK ? err : gerr;
}

esp_err_t lcd_reinit(void)
{
    esp_err_t err = lcd_deinit();
    if (err != ESP_OK) ESP_LOGW(TAG, "LCD deinit: %s", esp_err_to_name(err));
    vTaskDelay(pdMS_TO_TICKS(50));
    err = lcd_gpio_set(true);
    if (err == ESP_OK) err = lcd_spi_set(true);
    if (err == ESP_OK) err = st7789v2_init();
    if (err == ESP_OK) fb_mark_all_dirty();   // GRAM was cleared: resend everything
    ESP_LOGI(TAG, "LCD reinitialized: %s", esp_err_to_name(err));
    return err;
}