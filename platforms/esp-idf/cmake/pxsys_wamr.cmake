# Configure the WAMR checkout owned by PXA System. Source compatibility
# patches are materialized in the build directory; the submodule stays clean.

get_filename_component(PXSYS_WAMR_ESP_IDF_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
get_filename_component(PXSYS_WAMR_ROOT "${PXSYS_WAMR_ESP_IDF_DIR}/../.." ABSOLUTE)
include("${PXSYS_WAMR_ROOT}/cmake/PxaWamrMetadata.cmake")
set(PXSYS_WAMR_ESP_IDF_COMPAT_HEADER
    "${PXSYS_WAMR_ESP_IDF_DIR}/wamr/wamr_espidf_compat.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PXSYS_WAMR_ESP_IDF_COMPAT_HEADER}")

function(pxsys_replace_wamr_source wamr_component original_source replacement_source)
    get_property(wamr_component_sources TARGET ${wamr_component} PROPERTY SOURCES)
    list(FIND wamr_component_sources "${original_source}" original_source_index)
    if(original_source_index EQUAL -1)
        message(FATAL_ERROR
            "WAMR target does not contain source to replace: ${original_source}")
    endif()
    list(REMOVE_AT wamr_component_sources ${original_source_index})
    set_property(TARGET ${wamr_component} PROPERTY SOURCES "${wamr_component_sources}")
    target_sources(${wamr_component} PRIVATE "${replacement_source}")
endfunction()

function(pxsys_configure_wamr_esp_idf wamr_component)
    if(NOT TARGET ${wamr_component})
        message(FATAL_ERROR "WAMR component target is missing: ${wamr_component}")
    endif()
    if(CONFIG_WAMR_AOT_CODE_IN_PSRAM AND CONFIG_IDF_TARGET_ESP32S31 AND
       CONFIG_ESP_SYSTEM_MEMPROT AND CONFIG_ESP_SYSTEM_MEMPROT_PMP AND
       CONFIG_SPIRAM_PRE_CONFIGURE_MEMORY_PROTECTION)
        message(FATAL_ERROR
            "ESP32-S31 WAMR AOT code uses the dynamic PSRAM heap, but "
            "CONFIG_SPIRAM_PRE_CONFIGURE_MEMORY_PROTECTION locks that heap "
            "non-executable. Disable the PSRAM preconfigured protection or "
            "disable CONFIG_WAMR_AOT_CODE_IN_PSRAM.")
    endif()
    if(NOT EXISTS "${PXSYS_WAMR_ESP_IDF_COMPAT_HEADER}")
        message(FATAL_ERROR
            "PXA System WAMR compatibility header is missing: "
            "${PXSYS_WAMR_ESP_IDF_COMPAT_HEADER}")
    endif()

    idf_component_get_property(wamr_root wamr COMPONENT_DIR)
    if(NOT EXISTS "${wamr_root}/.pxa-source")
        message(FATAL_ERROR "Prepare the WAMR source before registering the ESP-IDF component")
    endif()
    set(relative_memmap_source "core/shared/platform/esp-idf/espidf_memmap.c")
    pxsys_replace_wamr_source(${wamr_component}
        "${wamr_root}/${relative_memmap_source}"
        "${PXSYS_WAMR_ESP_IDF_DIR}/wamr/overrides/espidf_memmap.c")

    target_compile_options(${wamr_component} PRIVATE
        $<$<COMPILE_LANGUAGE:C,CXX>:-include>
        $<$<COMPILE_LANGUAGE:C,CXX>:${PXSYS_WAMR_ESP_IDF_COMPAT_HEADER}>
        $<$<COMPILE_LANGUAGE:C,CXX>:-Wno-error=dangling-pointer>)
    target_link_libraries(${wamr_component} PRIVATE __idf_esp_mm)
    # Pinned-memory selection is also compiled into the Host adapter. Keep
    # AF07 public so memory.grow cannot relocate a registered mapped Surface.
    if(CONFIG_WAMR_LINEAR_MEMORY_RESERVE_MAX)
        target_compile_definitions(${wamr_component} PUBLIC
            WASM_LINEAR_MEMORY_RESERVE_MAX=1)
    endif()
    include("${PXSYS_WAMR_ROOT}/cmake/PxaWamrRuntime.cmake")
    pxa_configure_wamr_runtime(${wamr_component} "${wamr_root}")
endfunction()
