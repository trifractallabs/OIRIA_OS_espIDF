December 21, 2026, 15:13 CST
-overall goal: make the 16MB tree compile past the errors from the last laptop build
-what specific changes you performed in this update:
  tusb_hid_example_main.cpp: appManager::instance(), not getInstance(). WindowManager::getInstance() is unchanged.
  main/CMakeLists.txt: INCLUDE_DIRS gains ../hardware/drivers/sd_card/fs so boot_mode_select.c can include fs_manager.h.
  ulp/ulp_main.c: RTC_DATA_ATTR stays on the externs in ulp_main.h only. A second use gets a new __COUNTER__ section and the compiler drops the definition.
  hardware/drivers/accel/bma400_driver.c: clamp the shake threshold as a float, then cast to uint8_t. thres > 255 was always false.
  os_code/core/com/os_conf.c: embedded os.conf size check compares element addresses, not the two arrays.
-why: those were the hard errors and the warnings that are in this tree. JPEGDEC warnings are inside bitbank2__jpegdec and were not patched. The filesystem WIP is not in this commit.
