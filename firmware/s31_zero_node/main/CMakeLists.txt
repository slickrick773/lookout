# The node link's frames and the Bluetooth records are Skateboard's, from the pinned copy in kit/; which devices are
# due and the pairing are Lookout's own src/: nothing of them is written again here.
set(KIT ${CMAKE_CURRENT_LIST_DIR}/../../../kit)
idf_component_register(SRCS "zero_node.cpp" INCLUDE_DIRS "." ${KIT}/include ${KIT}/platform "../../../src"
                       REQUIRES esp_wifi esp_event esp_netif nvs_flash esp_timer bt app_update mbedtls lwip esp_system esp_driver_tsens)
if(S31_NODE_BUILD)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE S31_NODE_BUILD=${S31_NODE_BUILD})
endif()
# Which commit it was built from, as the 4.3" board's build says it (firmware/s31_43c_manager/main/CMakeLists.txt).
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
target_compile_definitions(${COMPONENT_LIB} PRIVATE LOOKOUT_BUILD="${LOOKOUT_BUILD}")
