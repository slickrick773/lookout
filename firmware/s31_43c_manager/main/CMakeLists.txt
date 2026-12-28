# The screen, the touch reader and the node link's frames are Skateboard's, from the pinned copy in kit/;
# the page is Lookout's own src/manager_page.h. Nothing of them is written again here.
# -DKIT=<a Skateboard checkout> builds against that one, to try a change there before the pin is moved.
if(NOT DEFINED KIT)
    set(KIT ${CMAKE_CURRENT_LIST_DIR}/../../../kit)
endif()
idf_component_register(
    SRCS "manager.cpp" ${KIT}/src/core.cpp ${KIT}/src/presentation.cpp ${KIT}/src/views.cpp ${KIT}/src/catalog_views.cpp
         ${KIT}/src/canvas.cpp ${KIT}/src/font5x7.cpp ${KIT}/src/skateboard.cpp
    INCLUDE_DIRS "." ${KIT}/include ${KIT}/backends ${KIT}/platform "../../../src"
    REQUIRES esp_lcd esp_driver_ledc esp_driver_i2c esp_driver_gpio esp_driver_sdmmc sdmmc fatfs vfs esp_psram esp_timer esp_wifi esp_event esp_netif nvs_flash esp_driver_i2s bt lwip mbedtls esp-tls esp_rom esp_driver_uart ieee802154 esp_hal_wdt)
# ABOUT's VERSION, as the handheld's build says it (tools/build_version.py): the number in VERSION.txt, the
# commit, and a plus sign when the tree had changes not committed. Worked out when the build is configured.
set(LOOKOUT_ROOT ${CMAKE_CURRENT_LIST_DIR}/../../..)
set(LOOKOUT_BUILD "UNKNOWN")
execute_process(COMMAND git -C ${LOOKOUT_ROOT} rev-parse --short=7 HEAD OUTPUT_VARIABLE BUILD_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE BUILD_COMMIT_FAILED ERROR_QUIET)
execute_process(COMMAND git -C ${LOOKOUT_ROOT} status --porcelain --untracked-files=no OUTPUT_VARIABLE BUILD_DIRTY OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT BUILD_COMMIT_FAILED AND EXISTS ${LOOKOUT_ROOT}/VERSION.txt)
    file(READ ${LOOKOUT_ROOT}/VERSION.txt BUILD_NUMBER)
    string(STRIP "${BUILD_NUMBER}" BUILD_NUMBER)
    string(TOUPPER "${BUILD_COMMIT}" BUILD_COMMIT)
    set(LOOKOUT_BUILD "${BUILD_NUMBER}-${BUILD_COMMIT}")
    if(BUILD_DIRTY)
        string(APPEND LOOKOUT_BUILD "+")
    endif()
endif()
message(STATUS "lookout build: ${LOOKOUT_BUILD}")
target_compile_definitions(${COMPONENT_LIB} PRIVATE LOOKOUT_BUILD="${LOOKOUT_BUILD}")
# The kit is written to the desk compiler's warnings; ESP-IDF's stricter set is not its own.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-error -Wno-misleading-indentation -Wno-format -Wno-extra)
# The parts, all in unless the command says =0 (../CMakeLists.txt), each with the file it is written in:
#   S31_PAGES     Lookout's own pages, the lists fed by what nodes hand over, the map as DRIVE's body; RADAR, and FIND on this
#                 board's own radio (manager_radar_run.h, manager_radio_run.h)
#   S31_MANAGE    answers every node's Hello itself; with the pages, UPDATE on NODES (manager_update_run.h) and FRAMES/S on CHANNELS
#   S31_RECORD    keeps a drive on its card; with the pages, CAPTURE; and takes the card's small files by the cable (manager_cardput_run.h)
#   S31_SOUND     the pages' tones on the speaker, by Espressif's esp_codec_dev (idf_component.yml)
#   S31_BLE       listens for Bluetooth itself, and the phone link (sdkconfig.ble)
#   S31_LOGS      the scan journal, coverage, nodes and channels files (manager_logs_run.h)
#   S31_SENDS     FILES, UPLOAD sends a drive to the services (manager_upload_run.h)
#   S31_SPECTRUM  the 802.15.4 receiver, and the energy page where the bursts could not begin (manager_spectrum_run.h, sdkconfig.spectrum)
#   S31_BURST     SPECTRUM as the handheld's own page, swept from bursts of raw samples (manager_burst_run.h, sdkconfig.burst). It keeps
#                 127 KB of internal memory out of the heap for the radio
#   S31_OTA       takes a new image of its own firmware (manager_ota_run.h, sdkconfig.ota, partitions_ota.csv). Every image is refused
#                 while src/board_update_key.h is the placeholder
#   S31_LEND      FIND on a 5 GHz target and SPECTRUM's 5 GHz, through a node lent for it (manager_lend_run.h): build 27 or later
# And their figures: S31_SOUND_PEAK (to 32767), S31_SOUND_CHIP_VOLUME (to 100), S31_BLE_WINDOW (to 256, of each 160 ms),
# S31_SPECTRUM_READINGS (1 to 4), S31_BURST_PER_S (1 to 100), S31_BURST_SWEEPS_PER_S (1 to 10), S31_BURST_GAIN (1 to 71: held there,
# steered unless asked for).
if(S31_OTA)
    idf_component_get_property(ota_lib app_update COMPONENT_LIB)
    idf_component_get_property(partition_lib esp_partition COMPONENT_LIB)
    target_link_libraries(${COMPONENT_LIB} PRIVATE ${ota_lib} ${partition_lib})
endif()
foreach(option S31_PAGES S31_MANAGE S31_RECORD S31_SOUND S31_BLE S31_LOGS S31_SENDS S31_SPECTRUM S31_BURST S31_OTA S31_LEND
        S31_SOUND_PEAK S31_SOUND_CHIP_VOLUME S31_BLE_WINDOW S31_SPECTRUM_READINGS S31_BURST_PER_S S31_BURST_SWEEPS_PER_S S31_BURST_GAIN)
    if(${option})
        target_compile_definitions(${COMPONENT_LIB} PRIVATE ${option}=${${option}})
    endif()
endforeach()
# The handheld's SPECTRUM page drawn 800 across (src/spectrum_terrain.h).
if(S31_BURST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE LOOKOUT_SPECTRUM_WIDE=800 LOOKOUT_SPECTRUM_HIGH=160)
endif()
# The bench's parts are in a folder of their own, and a setting of theirs without the switch stops the build.
if(S31_BENCH)
    include(${CMAKE_CURRENT_LIST_DIR}/../bench/bench.cmake)
elseif(NOT CMAKE_SCRIPT_MODE_FILE)
    foreach(option S31_MADE_UP_MAP S31_CARD_BENCH S31_FOLLOW S31_PLACE_BENCH S31_WATCH S31_WATCH_AIR S31_BLE_BENCH S31_MEMSTEPS S31_MEMSTEPS_FLOOR)
        if(${option})
            message(FATAL_ERROR "${option} is the bench's: ask for it with -DS31_BENCH=1, in a build folder of its own")
        endif()
    endforeach()
endif()
