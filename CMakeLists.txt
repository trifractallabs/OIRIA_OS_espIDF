# OIRIA watch OS — ESP-IDF *project* (ESP32-S3).
# Clone this repo and run `idf.py build` from HERE.
# Do not nest this tree inside examples/tusb_hid/main/.
cmake_minimum_required(VERSION 3.16)

# FatFs ships with exFAT compiled out. One line in the IDF tree, no Kconfig.
# Also rewrites FF_USE_LABEL: an unset bool is missing from sdkconfig.h, and
# the exFAT dir_read uses that name in a C if. Idempotent.
# See scripts/enable_exfat.py and hardware/drivers/sd_card/fs/exfat_patch.md.
if(DEFINED ENV{IDF_PATH})
    execute_process(
        COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/scripts/enable_exfat.py"
        RESULT_VARIABLE OIRIA_EXFAT_RC
    )
    if(NOT OIRIA_EXFAT_RC EQUAL 0)
        message(WARNING "enable_exfat.py failed (${OIRIA_EXFAT_RC}); exFAT stays off until ffconf.h is patched")
    endif()
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(oiria_os)
