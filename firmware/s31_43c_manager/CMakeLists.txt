cmake_minimum_required(VERSION 3.22)
# The whole product, with nothing to ask for:
#
#   idf.py --preview -C firmware/s31_43c_manager -B $PWD/build/s31_43c build
#
# Everything the board does is in it, and nothing of the bench. -DS31_BENCH=1, in a build folder of its own, adds the
# bench's parts (bench/bench.cmake). A part is left out with -D<its name>=0.
set(S31_PARTS S31_PAGES S31_MANAGE S31_RECORD S31_SOUND S31_BLE S31_LOGS S31_SENDS S31_SPECTRUM S31_BURST S31_OTA S31_LEND)
foreach(part ${S31_PARTS})
    if(NOT DEFINED ${part})
        set(${part} 1)
    endif()
endforeach()
# What ESP-IDF is asked for each part, in this order, unless the command says otherwise. The settings it works out
# are kept in the build folder, so that no build's are left beside the source for the next.
if(NOT DEFINED SDKCONFIG_DEFAULTS)
    set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults")
    foreach(pair S31_BLE:ble S31_SPECTRUM:spectrum S31_BURST:burst S31_OTA:ota)
        string(REPLACE ":" ";" pair ${pair})
        list(GET pair 0 part)
        list(GET pair 1 file)
        if(${part})
            list(APPEND SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.${file}")
        endif()
    endforeach()
endif()
if(NOT DEFINED SDKCONFIG)
    set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(s31_43c_manager)
