cmake_minimum_required(VERSION 3.22)
#   idf.py --preview -C firmware/s31_zero_node -B $PWD/build/s31_zero_node build        (ESP-IDF 6.1)
# The settings it works out are kept in the build folder, as the 4.3" board's are.
if(NOT DEFINED SDKCONFIG)
    set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(s31_zero_node)
