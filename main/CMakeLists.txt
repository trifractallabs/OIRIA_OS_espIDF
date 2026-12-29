# ESP-IDF main component. Firmware sources live in the repo root (parent of this file).
# Do not nest this repo inside another example's main/ — clone and idf.py build from the root.

# lwext4 is the submodule at third_party/lwext4 (GPL-2 file, some BSD files).
# CONFIG_USE_DEFAULT_CFG skips include/generated/ext4_config.h, which is not
# generated in this build. CONFIG_DEBUG_PRINTF stays off on the watch.
set(LWEXT4_SRCS
    "../third_party/lwext4/src/ext4.c"
    "../third_party/lwext4/src/ext4_balloc.c"
    "../third_party/lwext4/src/ext4_bcache.c"
    "../third_party/lwext4/src/ext4_bitmap.c"
    "../third_party/lwext4/src/ext4_block_group.c"
    "../third_party/lwext4/src/ext4_blockdev.c"
    "../third_party/lwext4/src/ext4_crc32.c"
    "../third_party/lwext4/src/ext4_debug.c"
    "../third_party/lwext4/src/ext4_dir.c"
    "../third_party/lwext4/src/ext4_dir_idx.c"
    "../third_party/lwext4/src/ext4_extent.c"
    "../third_party/lwext4/src/ext4_fs.c"
    "../third_party/lwext4/src/ext4_hash.c"
    "../third_party/lwext4/src/ext4_ialloc.c"
    "../third_party/lwext4/src/ext4_inode.c"
    "../third_party/lwext4/src/ext4_journal.c"
    "../third_party/lwext4/src/ext4_mbr.c"
    "../third_party/lwext4/src/ext4_mkfs.c"
    "../third_party/lwext4/src/ext4_partition.c"
    "../third_party/lwext4/src/ext4_super.c"
    "../third_party/lwext4/src/ext4_trans.c"
    "../third_party/lwext4/src/ext4_xattr.c"
)

idf_component_register(
    SRCS
        "../tusb_hid_example_main.cpp"
        "../os_code/core/com/rs_autoconnect.cpp"
        "../os_code/core/com/boot_mode_select.c"
        "../os_code/core/com/remote_cmds.c"
        "../os_code/core/com/ble_link.c"
        "../code_stuff/helperfunctions.cpp"
        "../code_stuff/types.c"
        "../code_stuff/precomputed_math/gfx_raster_i16.c"
        "../hardware/drivers/devices_i2c/i2cHelpers.c"
        "../hardware/drivers/devices_i2c/i2c_bus.c"
        "../hardware/drivers/accel/bma400_driver.c"
        "../hardware/drivers/accel/motion_svc.c"
        "../hardware/drivers/power/charge_policy.c"
        "../hardware/drivers/audio/audio.c"
        "../os_code/core/rShell/ext_programs/orp.c"
        "../os_code/core/rShell/ext_programs/app_loader.c"
        "../os_code/core/rShell/ext_programs/elf_imports.c"
        "../os_code/core/rShell/ext_programs/host_syms.c"
        "../os_code/core/rShell/ext_programs/app_fetch.c"
        "../os_code/yapSys/yap_frame.c"
        "../os_code/yapSys/yap_backend.cpp"
        "../os_code/core/com/hw_report.c"
        "../os_code/core/com/boot_ui.c"
        "../os_code/core/com/boot_splash.c"   # boot logo splash
        "../hardware/drivers/rtc/ds3231.c"
        "../hardware/drivers/mag/ist8310.c"
        "../hardware/drivers/nfc/pn532.c"
        "../hardware/drivers/lora/lora1262.c"
        "../hardware/drivers/rtc/ds3231_test.c"
        "../hardware/drivers/mag/ist8310_test.c"
        "../hardware/drivers/nfc/pn532_test.c"
        "../hardware/drivers/lora/lora1262_test.c"
        "../hardware/drivers/accel/bma400_test.c"
        "../hardware/drivers/accel/motion_test.c"
        "../hardware/drivers/heartMonitor/heartrate_test.c"
        "../hardware/drivers/touch/cst816_test.c"
        "../hardware/drivers/sensor_tests.c"
        "../hardware/drivers/encoders/encoder_probe.c"
        "../hardware/drivers/generic/button_probe.c"
        "../hardware/drivers/generic/usb_ser_probe.c"
        "../hardware/drivers/touch/cst816.c"
        "../hardware/drivers/touch/touch_get.cpp"
        "../hardware/drivers/heartMonitor/heartrate_sensor.c"
        "../hardware/drivers/heartMonitor/hr_metrics.c"
        "../hardware/drivers/heartMonitor/hr_live.c"
        "../hardware/drivers/heartMonitor/hr_profile.c"
        "../os_code/middle_layer/fitness/fitness.c"
        "../os_code/applications/discord/discord_rpc.cpp"
        "../os_code/applications/menu/menu_app.cpp"
        "../os_code/applications/face/face_app.cpp"
        "../os_code/applications/ship/watch_app.cpp"
        "../os_code/applications/ship/files_app.cpp"
        "../os_code/applications/ship/browser_app.cpp"
        "../os_code/applications/ship/games_app.cpp"
        "../os_code/applications/ship/tools_app.cpp"
        "../os_code/applications/settings/settings_app.cpp"
        "../os_code/applications/ship/phone_app.cpp"
        "../os_code/applications/ship/health_app.cpp"
        "../os_code/applications/ship/register_ship.cpp"
        "../hardware/drivers/lcd/fonts/font_basic_types.c"
        "../hardware/drivers/abstraction_layers/al_scr.c"
        "../hardware/drivers/lcd/fb/fb_core.c"
        "../hardware/drivers/lcd/fb/fb_draw.c"
        "../hardware/drivers/lcd/fb/fb_text.c"           # public text calls
        "../hardware/drivers/lcd/fb/fb_text_shape.c"     # string -> items
        "../hardware/drivers/lcd/fb/fb_text_layout.c"    # items -> lines
        "../hardware/drivers/lcd/fb/fb_text_raster.c"    # glyph modes, pixels
        "../hardware/drivers/lcd/fb/fb_block.c"          # text block codec
        "../hardware/drivers/lcd/fb/fb_oml.cpp"          # OML parser (host and device)
        "../hardware/drivers/lcd/lcd_spi_io/lcd_spi_io.c"
        "../hardware/drivers/lcd/st7789v2/st7789v2.c"
        # SSD1351 panel driver: ported to the fb/lcd_spi_io structure, not
        # wired into al_scr and not tested on hardware. Uncomment to build it.
        # "../hardware/drivers/lcd/ssd1351/ssd1351Driver.c"
        "../hardware/drivers/image/img.cpp"
        "../third_party/PNGdec/src/PNGdec.cpp"
        "../third_party/AnimatedGIF/src/AnimatedGIF.cpp"
        "../hardware/drivers/lcd/fb/lcd_color.c"
        "../os_code/core/window_env/ui/ui_font.c"
        "../os_code/core/window_env/ui/ui_widgets.cpp"
        "../os_code/core/window_env/ui/ui_widget.cpp"
        "../os_code/core/window_env/text_node.cpp"
        "../os_code/middle_layer/input/touch/touch_interact.cpp"
        "../os_code/core/screenshot/screenshot.cpp"
        "../os_code/core/window_env/icons/icon_draw.cpp"
        "../hardware/drivers/lcd/fb/fb_draw_ptext.cpp"
        "../hardware/drivers/lcd/crt_rca_mono/crt_rm.c"
        # font_avr_classics.c and font_digits.c are the source tables of the
        # blitmap fonts below (desktop/blitmap_legacy/extract_legacy_fonts.py);
        # nothing reads them at run time.
        # "../hardware/drivers/lcd/fonts/font_avr_classics.c"
        # "../hardware/drivers/lcd/fonts/font_digits.c"
        # blitmap format and fonts (hardware/drivers/lcd/fonts/blitmaps/make_fonts.sh)
        "../hardware/drivers/lcd/blitmap/blitmap.c"
        "../hardware/drivers/lcd/fonts/blitmaps/bm_avr_classic_6x8.c"
        "../hardware/drivers/lcd/fonts/blitmaps/bm_avr_classic_8x16.c"
        "../hardware/drivers/lcd/fonts/blitmaps/bm_digits_8x8.c"
        "../hardware/drivers/lcd/fonts/blitmaps/bm_mono_10x16.c"
        "../hardware/drivers/lcd/fonts/blitmaps/bm_dejavu_mono_12.c"
        "../hardware/drivers/lcd/fonts/blitmaps/bm_dejavu_mono_16.c"
        "../hardware/drivers/lcd/fonts/blitmaps/bm_ter_8x16.c"
        "../hardware/drivers/lcd/fonts/blitmaps/bm_micro_sp_5x9.c"
        # vector fonts: SVG-path sources rasterized to blitmap fonts at run
        # time through nanosvg (hardware/drivers/lcd/vfont/vfont_notes.md)
        "../hardware/drivers/lcd/vfont/vfont.c"
        "../hardware/drivers/lcd/fonts/vector/vf_display.c"
        "../hardware/drivers/encoders/ky040_driver.cpp"
        "../hardware/drivers/generic/button_driver.cpp"
        "../os_code/middle_layer/input/input_handler.cpp"
        "../os_code/middle_layer/input/inputProscessorTask/ipt_x.cpp"
        "../hardware/drivers/sd_card/d_sdc.c"
        "../hardware/drivers/sd_card/ofv_lut.c"
                "../hardware/drivers/sd_card/fs/fs_block.c"
                "../hardware/drivers/sd_card/fs/fs_usb.c"
                "../hardware/drivers/sd_card/fs/fs_ext4.c"
        "../hardware/drivers/sd_card/fs/fs_ntfs.c"
        "../hardware/drivers/sd_card/fs/fs_api.c"
        "../hardware/drivers/sd_card/fs/fs_lwext4.c"
        ${LWEXT4_SRCS}
        "../hardware/drivers/sd_card/fs/fs_probe.c"
        "../hardware/drivers/sd_card/fs/fs_partition.c"
        "../hardware/drivers/sd_card/fs/fs_manager.c"
        "../hardware/drivers/sd_card/fs/fs_cmd.c"
        "../hardware/drivers/sd_card/fs/fs_sync.c"
        "../hardware/drivers/sd_card/fs/fs_reformat.c"
        "../hardware/drivers/sd_card/fs/fs_littlefs.c"
        "../hardware/drivers/sd_card/fs/fs_sys.c"
        "../hardware/drivers/sd_card/fs/fs_query.c"
        "../hardware/drivers/sd_card/fs/fs_http.c"
        "../os_code/core/rShell/enviroment/env_vars.c"
        "../os_code/core/window_env/MWenv.cpp"
        "../os_code/core/window_env/Canvas.cpp"
        "../os_code/core/window_env/PsramBackgroundTile.cpp"
        "../os_code/core/window_env/wenv_background.cpp"
        "../os_code/core/window_env/wenv_rect.cpp"
        "../os_code/core/window_env/wenv_compose.cpp"
        "../os_code/core/window_env/wenv_rotate.cpp"
        "../os_code/core/window_env/wenv_bg_presets.cpp"
        "../os_code/core/window_env/AnimWorld.cpp"
        "../os_code/core/rShell/rshell_appFramework.cpp"
        "../os_code/core/rShell/ext_programs/host/oiria_caller.cpp"
        "../os_code/core/rShell/ext_programs/host/oiria_window.cpp"
        "../os_code/core/rShell/ext_programs/host/oiria_input.cpp"
        "../os_code/core/rShell/ext_programs/host/oiria_sensor.cpp"
        "../os_code/core/rShell/ext_programs/host/oiria_store.cpp"
        "../os_code/core/rShell/ext_programs/host/oiria_res.cpp"
        "../os_code/core/rShell/ext_programs/host/oiria_link.cpp"
        "../os_code/core/rShell/rshell_appmanager.cpp"
        "../os_code/core/rShell/ext_programs/rshell_elif_link.cpp"
        "../os_code/core/rs_vm/vm/rs_vm.cpp"
        "../os_code/core/rs_vm/vm/rs_vm_parse.cpp"
        "../os_code/core/rs_vm/vm/rs_vm_nseq.cpp"
        "../os_code/core/rs_vm/vm/rs_vm_host_esp.cpp"
        "../os_code/core/rs_vm/vm/rs_vm_host_siggen.cpp"
        "../os_code/core/rs_vm/debugger/rs_dbg.cpp"
        "../os_code/core/rs_vm/vm_modules/vm_mdl_immut/vm_mdl_immut.cpp"
        "../os_code/core/rs_vm/vm_modules/vm_mdl_thread/vm_mdl_thread.cpp"
        "../os_code/core/rs_vm/vm_modules/vm_mdl_property/vm_mdl_property.cpp"
        "../os_code/core/rs_vm/vm_modules/vm_mdl_flowmap/vm_mdl_flowmap.cpp"
        "../os_code/core/rs_vm/vm_modules/vm_mdl_shell/vm_mdl_shell.cpp"
        "../os_code/core/rShell/streams/rshell_pool.cpp"
        "../os_code/core/rShell/streams/rshell_pipe.cpp"
        "../os_code/core/rShell/streams/rshell_filter.cpp"
        "../os_code/core/rShell/streams/rshell_streamdefs.c"
        "../os_code/core/rShell/streams/rshell_pump.cpp"
        "../os_code/core/com/boot_role.c"
        "../os_code/core/com/os_conf.c"
        "../os_code/core/com/device_table.c"
        "../os_code/core/com/comp_table.c"
        "../os_code/core/com/hw_config.c"
        "../os_code/core/com/dplbs.c"
        "../os_code/core/com/res_table.c"
        "../os_code/core/com/wake_sub.c"
        "../os_code/core/com/boot_kind.c"
        "../os_code/core/com/wake_services.c"
        "../os_code/core/com/wake_sleep.c"
        "../os_code/core/com/idle.c"
        "../os_code/core/com/hardware_auto_regtable.c"
        "../os_code/core/com/rs_collective_uart.c"
        "../os_code/core/com/rs_toplethos_httpd.cpp"
        "../os_code/core/window_env/rs_dom_link.cpp"
        "../os_code/core/window_env/mwenv_dom.cpp"
        "../os_code/core/notification_sys/rs_notif_dispatcher.c"
        "../Fboot/bootfunctions.cpp"
        "../sss/shared_state.c"
        # Applications other than the menu are out of the build:
        # os_code/applications/_deprecated/README.md. discord_rpc.cpp above is a
        # service the boot code calls. menu_app.cpp is the launcher.
        "../code_stuff/signal_gen/siggen_wavetable.cpp"
        "../code_stuff/signal_gen/siggen_ledc.cpp"
        "../code_stuff/signal_gen/siggen_i2s_pdm.cpp"
        "../code_stuff/signal_gen/siggen_ctrl.cpp"
        "../code_stuff/signal_gen/siggen_adc_cal.cpp"
        "../code_stuff/signal_gen/sig_protocol.cpp"
        "../code_stuff/signal_gen/sig_insn.cpp"
        "../code_stuff/signal_gen/siggen_play.cpp"
        EMBED_TXTFILES
        "../os_code/core/com/autoconnect.conf"
        "../os.conf"
    INCLUDE_DIRS
        "../."
        "../os_code/core/com"
        "../code_stuff"
        "../code_stuff/signal_gen"
        "../code_stuff/precomputed_math"
        "../hardware/drivers/devices_i2c"
        "../hardware/drivers/accel"
        "../hardware/drivers/touch"
        "../hardware/drivers/heartMonitor"
        "../os_code/middle_layer/fitness"
        "../hardware/drivers/lcd/fonts"
        "../hardware/drivers/lcd/st7789v2"
        "../hardware/drivers/lcd/fb"
        "../hardware/drivers/lcd/lcd_spi_io"
        "../os_code/core/window_env/ui"
        "../hardware/drivers/abstraction_layers"
        "../hardware/drivers/encoders"
        "../hardware/drivers/generic"
        "../os_code/middle_layer/input"
        "../os_code/middle_layer/input/inputProscessorTask"
        "../os_code/core/rShell"
        "../os_code/core/rShell/ext_programs"
        "../os_code/core/rShell/enviroment"
        "../os_code/core/window_env"
        "../os_code/core/rs_vm"
        "../os_code/core/rs_vm/vm"
        "../hardware/wiring"
        "../hardware/drivers/sd_card"
        "../hardware/drivers/sd_card/fs"
        "../hardware/drivers/psram_std"
        "../os_code/core/notification_sys"
        "../Fboot"
        "../third_party/lwext4/include"
        "../third_party/simplewebp"
        "../sss"
    PRIV_REQUIRES
        nvs_flash
        esp_driver_gpio
        driver
        log
        esp_netif
        esp_wifi
        esp_event
        fatfs
        sdmmc
        freertos
        tinyusb
        esp_http_server
        esp_psram
        esp_timer
        esp_driver_i2c
        esp_http_client
        esp_adc
        esp_lcd
    REQUIRES
        ulp
        nanosvg   # components/nanosvg (third_party/nanosvg, compiled once)
        esp_driver_pcnt
        esp_timer
        freertos
        driver
        vfs
        elf_loader
        # IDF USB host library (usb/usb_host.h). Name is the component directory.
        usb
        # Managed component directory is namespace__name.
        espressif__usb_host_msc
        joltwallet__littlefs
)

target_compile_definitions(${COMPONENT_LIB} PRIVATE RSVM_IN_FIRMWARE=1)

set_source_files_properties(${LWEXT4_SRCS} PROPERTIES
    COMPILE_DEFINITIONS "CONFIG_USE_DEFAULT_CFG=1;CONFIG_DEBUG_PRINTF=0"
)

target_compile_options(${COMPONENT_LIB} PRIVATE
    -Wno-unused
    -fexceptions
    -Wno-missing-field-initializers
    -Wno-error=missing-field-initializers
    -Wno-format-truncation
    -Wno-error=reorder
    -Wno-error=array-compare
)

target_add_binary_data(${COMPONENT_LIB} "../os.conf" TEXT)

# sdkconfig currently has CONFIG_ULP_COPROC_ENABLED off. Embedding anyway
# makes IDF compile ulp_main.c as FSM ULP with the Xtensa compiler, which
# cannot find ulp_riscv.h. Only embed when RISC-V ULP is actually on.
if(CONFIG_ULP_COPROC_ENABLED)
    set(ulp_app_name ulp_main)
    set(ulp_sources "../ulp/ulp_main.c")
    set(ulp_exp_dep_srcs
        "../tusb_hid_example_main.cpp"
        "../sss/shared_state.h"
        "../sss/shared_state.c"
        "../ulp/ulp_main.h"
    )
    ulp_embed_binary(${ulp_app_name} "${ulp_sources}" "${ulp_exp_dep_srcs}")
endif()

# Regenerate the immutable hardware registration table from hrs_*.h anywhere
# under hardware/ or components/ before the component compiles. The target
# always runs (no OUTPUT), so a new or edited hrs_*.h in any subfolder is
# picked up without reconfiguring. The script rewrites the outputs only when
# their contents change, so an unchanged registry does not rebuild.
set(HW_REG_SCRIPT "${CMAKE_CURRENT_LIST_DIR}/../scripts/gen_hw_regtable.py")
set(HW_REG_OUT    "${CMAKE_CURRENT_LIST_DIR}/../os_code/core/com/hardware_auto_regtable.c")
add_custom_target(hw_regtable
    COMMAND python3 ${HW_REG_SCRIPT}
    BYPRODUCTS ${HW_REG_OUT}
    COMMENT "Regenerating hardware_auto_regtable from hrs_*.h"
    VERBATIM
)
add_dependencies(${COMPONENT_LIB} hw_regtable)

target_compile_definitions(${COMPONENT_LIB} PRIVATE
    CONFIG_USE_DEFAULT_CFG=1
    CONFIG_BLOCK_DEV_CACHE_SIZE=16
)
