include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/PxaWamrMetadata.cmake")

# Prepare the source before either CMake or ESP-IDF discovers WAMR's own
# build files and Kconfig. The upstream checkout remains the pinned input.
function(pxa_prepare_wamr_source source output profile)
    get_filename_component(system_root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    set(tool "${system_root}/tools/wamr/prepare_overlay.py")
    if(DEFINED PXA_HOST_SDK_ROOT)
        set(tool "${PXA_HOST_SDK_ROOT}/tools/host-sdk/prepare_wamr_overlay.py")
    endif()
    file(GLOB patches CONFIGURE_DEPENDS
        "${system_root}/tools/wamr/patches/*.patch"
        "${system_root}/platforms/esp-idf/wamr/patches/*.patch")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${tool}" "${system_root}/tools/wamr/prepare_overlay.py"
        "${system_root}/config/wamr.json"
        "${system_root}/tools/wamr/patches/series"
        "${system_root}/platforms/esp-idf/wamr/patches/series" ${patches})
    pxsys_find_python(python)
    execute_process(COMMAND "${python}" "${tool}"
        --source "${source}" --output "${output}" --profile "${profile}"
        --metadata "${system_root}/config/wamr.json"
        RESULT_VARIABLE status ERROR_VARIABLE error OUTPUT_QUIET)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "Cannot prepare PXA WAMR: ${error}")
    endif()
endfunction()
