cmake_minimum_required(VERSION 3.16)

include("${CMAKE_CURRENT_LIST_DIR}/../cmake/PxaVersion.cmake")
project(libpxa VERSION ${PXA_RELEASE_NUMERIC} LANGUAGES C)

include(CMakePackageConfigHelpers)
include(GNUInstallDirs)

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    set(PXA_TOP_LEVEL ON)
else()
    set(PXA_TOP_LEVEL OFF)
endif()
option(PXA_BUILD_TESTS "Build libpxa host tests" ${PXA_TOP_LEVEL})
option(PXA_WARNINGS_AS_ERRORS "Treat libpxa warnings as errors"
       ${PXA_TOP_LEVEL})
option(PXA_BUILD_ADAPTERS "Build Layer 2 POSIX/OpenSSL adapters"
       ${PXA_TOP_LEVEL})
option(PXA_ENABLE_LEGACY_CONTAINER "Accept legacy Container 0.1 installation" OFF)
option(PXA_ENABLE_PERMISSIONS "Build permission policy, persistence and prompts" ON)
if(PXA_BUILD_TESTS)
    find_package(Python3 COMPONENTS Interpreter QUIET)
endif()
set(_PXA_WAMR_DEFAULT_SOURCE_DIR "")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../wamr/CMakeLists.txt")
    set(_PXA_WAMR_DEFAULT_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../wamr")
endif()
set(PXA_WAMR_SOURCE_DIR "${_PXA_WAMR_DEFAULT_SOURCE_DIR}" CACHE PATH
    "Path to a WAMR source tree (built as vmlib) for the WAMR engine adapter")
set(PXA_WASI_SDK_DIR "" CACHE PATH
    "Optional WASI SDK root for the wasi-libc WAMR integration test")
set(PXA_WAMRC "" CACHE FILEPATH
    "Optional wamrc executable for WAMR AOT integration tests")
set(PXA_LVGL_SOURCE_DIR "" CACHE PATH
    "Path to an LVGL source tree for the LVGL canvas adapter")
set(PXA_LVGL_TARGET "" CACHE STRING
    "Existing configured LVGL target to use instead of compiling a source tree")
set(PXA_LZ4_SOURCE_DIR "" CACHE PATH
    "Optional path containing lz4.c and lz4.h; otherwise use system liblz4")
set(_PXA_PACKAGE_TOOLS_DEFAULT_DIR "")
if(EXISTS
   "${CMAKE_CURRENT_SOURCE_DIR}/../tools/package/build_package_manifest.py")
    set(_PXA_PACKAGE_TOOLS_DEFAULT_DIR
        "${CMAKE_CURRENT_SOURCE_DIR}/../tools/package")
endif()
set(PXA_PACKAGE_TOOLS_DIR "${_PXA_PACKAGE_TOOLS_DEFAULT_DIR}" CACHE PATH
    "Optional PXA package-tool directory for container integration tests")

include(cmake/pxaSources.cmake)
pxa_collect_sources(PXA_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}")
add_library(pxa ${PXA_SOURCES})
add_library(pxa::pxa ALIAS pxa)
target_compile_definitions(pxa PUBLIC
    PXA_ENABLE_LEGACY_CONTAINER=$<BOOL:${PXA_ENABLE_LEGACY_CONTAINER}>
    PXA_ENABLE_PERMISSIONS=$<BOOL:${PXA_ENABLE_PERMISSIONS}>)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/PxaLicensePolicy.cmake")
pxa_add_system_license_gate(pxa_license_gate "${CMAKE_CURRENT_LIST_DIR}/..")
add_dependencies(pxa pxa_license_gate)

if(UNIX)
    target_link_libraries(pxa PUBLIC m)
endif()
set_target_properties(pxa PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PXA_HOST_C_ABI}
    WINDOWS_EXPORT_ALL_SYMBOLS ON)

target_compile_features(pxa PUBLIC c_std_99)
target_include_directories(pxa PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_include_directories(pxa PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(pxa PRIVATE -Wall -Wextra -Wpedantic)
    if(PXA_WARNINGS_AS_ERRORS)
        target_compile_options(pxa PRIVATE -Werror)
    endif()
endif()

if(PXA_BUILD_ADAPTERS)
    # Optional codecs are adapters; libpxa itself has no codec dependency.
    add_library(pxa_adapters_image
        adapters/image/pxa_stream_png.c
        adapters/image/vendor/pngle.c
        adapters/image/vendor/miniz.c)
    add_library(pxa::adapters_image ALIAS pxa_adapters_image)
    set_target_properties(pxa_adapters_image PROPERTIES EXPORT_NAME adapters_image)
    target_include_directories(pxa_adapters_image PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/adapters/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/pxa-adapters>)
    target_link_libraries(pxa_adapters_image PUBLIC pxa)
    find_package(JPEG QUIET)
    if(JPEG_FOUND)
        add_library(pxa_adapters_image_posix adapters/posix/pxa_posix_image.c)
        add_library(pxa::adapters_image_posix ALIAS pxa_adapters_image_posix)
        set_target_properties(pxa_adapters_image_posix PROPERTIES EXPORT_NAME adapters_image_posix)
        target_link_libraries(pxa_adapters_image_posix PUBLIC pxa_adapters_image PRIVATE JPEG::JPEG)
    endif()

    find_package(OpenSSL REQUIRED)
    find_package(Threads REQUIRED)

    set(_pxa_lz4_sources)
    set(_pxa_lz4_libraries)
    if(PXA_LZ4_SOURCE_DIR)
        if(NOT EXISTS "${PXA_LZ4_SOURCE_DIR}/lz4.c" OR
           NOT EXISTS "${PXA_LZ4_SOURCE_DIR}/lz4.h")
            message(FATAL_ERROR
                "PXA_LZ4_SOURCE_DIR must contain lz4.c and lz4.h")
        endif()
        list(APPEND _pxa_lz4_sources "${PXA_LZ4_SOURCE_DIR}/lz4.c")
        set(_pxa_lz4_include_dir "${PXA_LZ4_SOURCE_DIR}")
    else()
        find_path(PXA_LZ4_INCLUDE_DIR NAMES lz4.h)
        find_library(PXA_LZ4_LIBRARY NAMES lz4)
        if(NOT PXA_LZ4_INCLUDE_DIR OR NOT PXA_LZ4_LIBRARY)
            message(FATAL_ERROR
                "LZ4 is required for the POSIX installer. Install liblz4 or "
                "set PXA_LZ4_SOURCE_DIR to a directory containing lz4.c/lz4.h")
        endif()
        set(_pxa_lz4_include_dir "${PXA_LZ4_INCLUDE_DIR}")
        list(APPEND _pxa_lz4_libraries
            "$<BUILD_INTERFACE:${PXA_LZ4_LIBRARY}>"
            "$<INSTALL_INTERFACE:lz4>")
    endif()

    add_library(pxa_adapters_openssl adapters/openssl/pxa_openssl.c)
    add_library(pxa::adapters_openssl ALIAS pxa_adapters_openssl)
    set_target_properties(pxa_adapters_openssl PROPERTIES
        EXPORT_NAME adapters_openssl
        VERSION ${PROJECT_VERSION}
        SOVERSION ${PXA_HOST_C_ABI})
    target_compile_features(pxa_adapters_openssl PUBLIC c_std_99)
    target_include_directories(pxa_adapters_openssl PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/adapters/include>
        $<INSTALL_INTERFACE:include/pxa-adapters>)
    target_link_libraries(pxa_adapters_openssl PUBLIC pxa OpenSSL::Crypto)

    add_library(pxa_adapters_posix
        adapters/posix/pxa_posix_clock.c
        adapters/posix/pxa_posix_ime.c
        adapters/posix/pxa_posix_storage_gate.c
        adapters/posix/pxa_posix_asset.c
        adapters/posix/pxa_posix_asset_worker.c
        adapters/posix/pxa_posix_fs.c
        adapters/posix/pxa_scoped_fs.c
        adapters/posix/pxa_file_browser.c
        adapters/posix/pxa_import_destination.c
        adapters/posix/pxa_posix_scheduler_store.c
        adapters/posix/pxa_posix_storage.c
        adapters/posix/pxa_posix_installer.c
        adapters/posix/pxa_posix_install_record.c
        adapters/posix/pxa_posix_app_store.c
        adapters/posix/pxa_posix_app_home.c
        adapters/posix/pxa_posix_volume.c
        ${_pxa_lz4_sources})
    add_library(pxa::adapters_posix ALIAS pxa_adapters_posix)
    if(NOT WIN32)
        target_sources(pxa_adapters_posix PRIVATE adapters/network/pxa_lan_native.c)
    endif()
    set_target_properties(pxa_adapters_posix PROPERTIES
        EXPORT_NAME adapters_posix
        VERSION ${PROJECT_VERSION}
        SOVERSION ${PXA_HOST_C_ABI})
    target_compile_features(pxa_adapters_posix PUBLIC c_std_99)
    target_include_directories(pxa_adapters_posix PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/adapters/include>
        $<INSTALL_INTERFACE:include/pxa-adapters>)
    target_include_directories(pxa_adapters_posix PRIVATE
        ${_pxa_lz4_include_dir})
    target_link_libraries(pxa_adapters_posix PUBLIC pxa_adapters_openssl Threads::Threads
        PRIVATE ${_pxa_lz4_libraries} pxa_adapters_image)

    if(WIN32)
        if(NOT MINGW)
            message(FATAL_ERROR "The Windows desktop Host requires a native MinGW-w64 toolchain")
        endif()
        add_library(pxa_windows_port STATIC adapters/windows/pxa_windows.c)
        target_include_directories(pxa_windows_port PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/adapters/windows>
            $<INSTALL_INTERFACE:include/pxa-windows>)
        target_compile_options(pxa_windows_port INTERFACE -include pxa_windows.h)
        target_compile_definitions(pxa_windows_port PUBLIC _FILE_OFFSET_BITS=64)
        target_link_libraries(pxa_windows_port PUBLIC ntdll ws2_32)
        target_link_libraries(pxa_adapters_posix PUBLIC pxa_windows_port)
        add_executable(pxa_windows_fs_test EXCLUDE_FROM_ALL adapters/tests/windows_fs_test.c)
        target_link_libraries(pxa_windows_fs_test PRIVATE pxa_windows_port)
        target_compile_options(pxa_windows_fs_test PRIVATE -UNDEBUG)
    endif()

    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        foreach(adapter pxa_adapters_openssl pxa_adapters_posix)
            target_compile_options(${adapter} PRIVATE -Wall -Wextra -Wpedantic)
            if(PXA_WARNINGS_AS_ERRORS)
                target_compile_options(${adapter} PRIVATE -Werror)
            endif()
        endforeach()
    endif()

    if(PXA_BUILD_TESTS)
        add_executable(pxa_posix_clock_test adapters/tests/clock_test.c)
        target_link_libraries(pxa_posix_clock_test PRIVATE pxa_adapters_posix)
        add_test(NAME pxa_posix_clock_test COMMAND pxa_posix_clock_test)
        if(Python3_Interpreter_FOUND AND PXA_PACKAGE_TOOLS_DIR)
            add_executable(pxa_asset_worker_test adapters/tests/asset_worker_test.c)
            target_link_libraries(pxa_asset_worker_test PRIVATE pxa_adapters_posix)
            add_test(NAME pxa_asset_worker_test COMMAND ${Python3_EXECUTABLE}
                "${PXA_PACKAGE_TOOLS_DIR}/test_resource_worker.py"
                $<TARGET_FILE:pxa_asset_worker_test>)
            add_executable(pxa_asset_input_test adapters/tests/asset_input_test.c)
            target_link_libraries(pxa_asset_input_test PRIVATE pxa_adapters_posix)
            add_test(NAME pxa_asset_input_test COMMAND ${Python3_EXECUTABLE}
                "${PXA_PACKAGE_TOOLS_DIR}/test_resource_pipeline.py"
                $<TARGET_FILE:pxa_asset_input_test>)
            add_executable(pxa_asset_blob_test adapters/tests/asset_blob_test.c)
            add_executable(pxa_storage_gate_test adapters/tests/storage_gate_test.c)
            target_link_libraries(pxa_storage_gate_test PRIVATE pxa_adapters_posix)
            add_test(NAME pxa_storage_gate_test COMMAND pxa_storage_gate_test)
            add_executable(pxa_asset_stream_test adapters/tests/asset_stream_test.c)
            target_link_libraries(pxa_asset_stream_test PRIVATE pxa_adapters_posix)
            add_test(NAME pxa_asset_stream_test COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/../tools/package/test_resource_stream.py
                $<TARGET_FILE:pxa_asset_stream_test>)
            target_link_libraries(pxa_asset_blob_test PRIVATE pxa_adapters_posix)
            add_test(NAME pxa_asset_blob_test COMMAND ${Python3_EXECUTABLE}
                "${PXA_PACKAGE_TOOLS_DIR}/test_resource_blob.py"
                $<TARGET_FILE:pxa_asset_blob_test>)
        endif()
        add_executable(pxa_ime_preferences_test adapters/tests/ime_preferences_test.c)
        target_link_libraries(pxa_ime_preferences_test PRIVATE pxa_adapters_posix)
        add_test(NAME pxa_ime_preferences_test COMMAND pxa_ime_preferences_test)
        add_executable(pxa_adapters_test adapters/tests/adapters_test.c)
        target_include_directories(pxa_adapters_test PRIVATE
            ${_pxa_lz4_include_dir})
        target_link_libraries(pxa_adapters_test PRIVATE pxa_adapters_posix)
        if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(pxa_adapters_test PRIVATE
                -Wall -Wextra -Wpedantic)
            if(PXA_WARNINGS_AS_ERRORS)
                target_compile_options(pxa_adapters_test PRIVATE -Werror)
            endif()
        endif()
        add_test(NAME pxa_adapters_test COMMAND pxa_adapters_test)
        add_executable(pxa_fat_name_test adapters/tests/fat_name_test.c
            adapters/posix/pxa_scoped_fs.c)
        target_include_directories(pxa_fat_name_test PRIVATE adapters/include)
        target_link_libraries(pxa_fat_name_test PRIVATE pxa)
        if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(pxa_fat_name_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
        endif()
        add_test(NAME pxa_fat_name_test COMMAND pxa_fat_name_test)
        add_executable(pxa_file_import_test adapters/tests/file_import_test.c)
        target_link_libraries(pxa_file_import_test PRIVATE pxa_adapters_posix)
        target_compile_options(pxa_file_import_test PRIVATE -UNDEBUG)
        add_test(NAME pxa_file_import_test COMMAND pxa_file_import_test)
        add_executable(pxa_fs_tree_test adapters/tests/fs_tree_test.c)
        target_link_libraries(pxa_fs_tree_test PRIVATE pxa_adapters_posix)
        if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(pxa_fs_tree_test PRIVATE -Wall -Wextra -Wpedantic)
            if(PXA_WARNINGS_AS_ERRORS)
                target_compile_options(pxa_fs_tree_test PRIVATE -Werror)
            endif()
        endif()
        add_test(NAME pxa_fs_tree_test COMMAND pxa_fs_tree_test)
        add_executable(pxa_install_record_test adapters/tests/install_record_test.c)
        target_link_libraries(pxa_install_record_test PRIVATE pxa_adapters_posix)
        add_test(NAME pxa_install_record_test COMMAND pxa_install_record_test)
        if(Python3_Interpreter_FOUND AND PXA_PACKAGE_TOOLS_DIR)
            foreach(_pxa_package_tool build_package_manifest.py
                    build_publisher_lineage.py build_pxa_container.py)
                if(NOT EXISTS
                   "${PXA_PACKAGE_TOOLS_DIR}/${_pxa_package_tool}")
                    message(FATAL_ERROR
                        "PXA_PACKAGE_TOOLS_DIR is missing ${_pxa_package_tool}")
                endif()
            endforeach()
            add_executable(pxa_container_install_tool
                adapters/tests/container_install_tool.c)
            target_link_libraries(pxa_container_install_tool PRIVATE
                pxa_adapters_posix)
            if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
                target_compile_definitions(pxa_container_install_tool PRIVATE PXA_TEST_WRAP_ALLOC=1)
                target_link_options(pxa_container_install_tool PRIVATE "-Wl,--wrap=malloc" "-Wl,--wrap=realloc")
            endif()
            add_test(NAME pxa_container_tool_test
                COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/adapters/tests/container_tool_test.py
                    $<TARGET_FILE:pxa_container_install_tool>
                    ${PXA_PACKAGE_TOOLS_DIR} $<BOOL:${PXA_ENABLE_LEGACY_CONTAINER}>)
            add_test(NAME pxa_resource_tool_test
                COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/adapters/tests/resource_tool_test.py
                    $<TARGET_FILE:pxa_container_install_tool>
                    ${PXA_PACKAGE_TOOLS_DIR} $<BOOL:${PXA_ENABLE_LEGACY_CONTAINER}>)
        endif()
    endif()
endif()

if(PXA_BUILD_ADAPTERS AND (PXA_LVGL_TARGET OR PXA_LVGL_SOURCE_DIR))
    if(PXA_LVGL_TARGET)
        if(NOT TARGET ${PXA_LVGL_TARGET})
            message(FATAL_ERROR
                "PXA_LVGL_TARGET does not name an existing CMake target")
        endif()
        set(_pxa_lvgl_target ${PXA_LVGL_TARGET})
    else()
        message(STATUS
            "No PXA_LVGL_TARGET supplied; compiling the LVGL source-tree fallback")
        file(GLOB_RECURSE _pxa_lvgl_sources CONFIGURE_DEPENDS
            "${PXA_LVGL_SOURCE_DIR}/src/*.c")
        list(FILTER _pxa_lvgl_sources EXCLUDE REGEX "/test/|/tests/")
        add_library(pxa_lvgl STATIC ${_pxa_lvgl_sources})
        target_include_directories(pxa_lvgl PUBLIC
            ${PXA_LVGL_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/adapters/tests)
        target_compile_definitions(pxa_lvgl PUBLIC
            LV_CONF_PATH="${CMAKE_CURRENT_SOURCE_DIR}/adapters/tests/lv_conf_test.h")
        set(_pxa_lvgl_target pxa_lvgl)
    endif()

    add_library(pxa_adapters_lvgl
        adapters/lvgl/pxa_lvgl_ui.c
        adapters/lvgl/pxa_lvgl_file_picker.c
        adapters/lvgl/pxa_lvgl_ui_symbols.c
        adapters/lvgl/pxa_lvgl_image.c
        adapters/lvgl/pxa_lvgl_gif.c
        adapters/lvgl/pxa_lvgl_gif_native.c
        adapters/lvgl/pxa_lvgl_ime.c
        adapters/lvgl/pxa_lvgl_ime_builtin.c)
    add_library(pxa::adapters_lvgl ALIAS pxa_adapters_lvgl)
    include("${CMAKE_CURRENT_LIST_DIR}/../cmake/PxaBuiltinIme.cmake")
    pxa_configure_builtin_ime(pxa_adapters_lvgl)
    set_target_properties(pxa_adapters_lvgl PROPERTIES
        EXPORT_NAME adapters_lvgl
        VERSION ${PROJECT_VERSION}
        SOVERSION ${PXA_HOST_C_ABI})
    target_compile_features(pxa_adapters_lvgl PUBLIC c_std_99)
    target_include_directories(pxa_adapters_lvgl PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/adapters/include>
        $<INSTALL_INTERFACE:include/pxa-adapters>)
    target_link_libraries(pxa_adapters_lvgl PUBLIC pxa pxa_adapters_image)
    target_link_libraries(pxa_adapters_lvgl PRIVATE
        $<BUILD_INTERFACE:${_pxa_lvgl_target}>)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(pxa_adapters_lvgl PRIVATE
            -Wall -Wextra -Wpedantic)
        if(PXA_WARNINGS_AS_ERRORS)
            target_compile_options(pxa_adapters_lvgl PRIVATE -Werror)
        endif()
    endif()

    if(PXA_BUILD_TESTS)
        add_executable(pxa_file_picker_test adapters/tests/file_picker_test.c)
        target_link_libraries(pxa_file_picker_test PRIVATE pxa_adapters_lvgl ${_pxa_lvgl_target})
        target_compile_options(pxa_file_picker_test PRIVATE -UNDEBUG)
        add_test(NAME pxa_file_picker_test COMMAND pxa_file_picker_test)
        add_executable(pxa_lvgl_ui_test
            adapters/tests/lvgl_ui_test.c)
        target_link_libraries(pxa_lvgl_ui_test PRIVATE
            pxa_adapters_lvgl ${_pxa_lvgl_target})
        if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(pxa_lvgl_ui_test PRIVATE
                -Wall -Wextra -Wpedantic)
            if(PXA_WARNINGS_AS_ERRORS)
                target_compile_options(pxa_lvgl_ui_test PRIVATE -Werror)
            endif()
        endif()
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
            target_link_options(pxa_lvgl_ui_test PRIVATE "-Wl,--wrap=lv_snapshot_take"
                "-Wl,--wrap=lv_snapshot_take_to_draw_buf")
            target_compile_definitions(pxa_lvgl_ui_test PRIVATE PXA_TEST_WRAP_SNAPSHOT=1)
        endif()
        add_test(NAME pxa_lvgl_ui_test
                 COMMAND pxa_lvgl_ui_test)
        add_executable(pxa_lvgl_canvas_test adapters/tests/lvgl_canvas_test.c)
        target_link_libraries(pxa_lvgl_canvas_test PRIVATE pxa_adapters_lvgl ${_pxa_lvgl_target})
        if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(pxa_lvgl_canvas_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
        endif()
        add_test(NAME pxa_lvgl_canvas_test COMMAND pxa_lvgl_canvas_test)
        # Same fixtures with indexing compiled out: measure the original parser
        # without charging failed optional index allocations to the baseline.
        add_executable(pxa_lvgl_canvas_reference
            adapters/tests/lvgl_canvas_test.c adapters/lvgl/pxa_lvgl_ui.c)
        target_compile_definitions(pxa_lvgl_canvas_reference PRIVATE
            PXA_LVGL_CANVAS_INDEX=0 PXA_CANVAS_TEST_REFERENCE_ONLY=1)
        target_link_libraries(pxa_lvgl_canvas_reference PRIVATE pxa_adapters_lvgl ${_pxa_lvgl_target})
        if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(pxa_lvgl_canvas_reference PRIVATE -Wall -Wextra -Wpedantic -Werror)
        endif()

    endif()
endif()

if(PXA_BUILD_ADAPTERS AND PXA_WAMR_SOURCE_DIR)
    if(WIN32)
        set(WAMR_BUILD_PLATFORM windows)
        # Windows AOT uses explicit bounds/stack checks (see aot-targets.json).
        # Avoid upstream's unpinned Zycore fetch for hardware fault decoding.
        set(WAMR_DISABLE_HW_BOUND_CHECK 1)
    endif()
    set(WAMR_BUILD_INTERP 1)
    set(WAMR_BUILD_AOT 1)
    set(WAMR_BUILD_JIT 0)
    set(WAMR_BUILD_LIBC_BUILTIN 1)
    set(WAMR_BUILD_LIBC_WASI 1)
    set(WAMR_BUILD_LIBC_UVWASI 0)
    set(WAMR_BUILD_LIBC_EMCC 0)
    set(WAMR_BUILD_THREAD_MGR 0)
    set(WAMR_BUILD_SHARED_MEMORY 0)
    set(WAMR_BUILD_SIMD 0)
    include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/PxaWamrSource.cmake")
    set(_pxa_wamr_runtime_source "${CMAKE_CURRENT_BINARY_DIR}/pxa-wamr-source/wamr")
    pxa_prepare_wamr_source("${PXA_WAMR_SOURCE_DIR}" "${_pxa_wamr_runtime_source}" runtime)
    add_subdirectory("${_pxa_wamr_runtime_source}"
        "${CMAKE_CURRENT_BINARY_DIR}/wamr" EXCLUDE_FROM_ALL)
    if(WIN32)
        # The pinned upstream root CMake file adds Unix libdl unconditionally.
        foreach(_property LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
            get_target_property(_wamr_links vmlib ${_property})
            list(REMOVE_ITEM _wamr_links -ldl)
            list(TRANSFORM _wamr_links REPLACE "^-lWs2_32$" "-lws2_32")
            set_property(TARGET vmlib PROPERTY ${_property} "${_wamr_links}")
        endforeach()
    endif()
    include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/PxaWamrRuntime.cmake")
    if(WIN32)
        target_link_libraries(vmlib PUBLIC pathcch bcrypt)
    endif()
    pxa_configure_wamr_runtime(vmlib "${_pxa_wamr_runtime_source}")
    if(WIN32)
        get_target_property(_wamr_sources vmlib SOURCES)
        set(_windows_mmap_found FALSE)
        foreach(_source IN LISTS _wamr_sources)
            if(_source MATCHES "/core/shared/platform/windows/win_memmap\\.c$")
                list(REMOVE_ITEM _wamr_sources "${_source}")
                set(_windows_mmap_found TRUE)
            endif()
        endforeach()
        if(NOT _windows_mmap_found)
            message(FATAL_ERROR "Pinned WAMR Windows memory mapper is missing")
        endif()
        set_property(TARGET vmlib PROPERTY SOURCES "${_wamr_sources}")
        target_sources(vmlib PRIVATE adapters/windows/pxa_windows_mmap.c)
        target_include_directories(vmlib PRIVATE
            "${_pxa_wamr_runtime_source}/core/shared/platform/windows")
        add_executable(pxa_windows_memory_test EXCLUDE_FROM_ALL
            adapters/tests/windows_memory_test.c)
        target_link_libraries(pxa_windows_memory_test PRIVATE vmlib)
        target_include_directories(pxa_windows_memory_test PRIVATE
            $<TARGET_PROPERTY:vmlib,INCLUDE_DIRECTORIES>)
        target_compile_options(pxa_windows_memory_test PRIVATE -UNDEBUG)
    endif()
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        # WAMR's interpreter uses computed jumps and installs its own signal
        # handlers, which are incompatible with sanitizer instrumentation;
        # keep the third-party library unsanitized and cover the adapter and
        # tests instead.
        target_compile_options(vmlib PRIVATE -fno-sanitize=all)
    endif()

    add_library(pxa_adapters_wamr adapters/wamr/pxa_wamr_engine.c
        adapters/wamr/pxa_wamr_file_reader.c)
    add_library(pxa::adapters_wamr ALIAS pxa_adapters_wamr)
    set_target_properties(pxa_adapters_wamr PROPERTIES
        EXPORT_NAME adapters_wamr
        VERSION ${PROJECT_VERSION}
        SOVERSION ${PXA_HOST_C_ABI})
    target_compile_features(pxa_adapters_wamr PUBLIC c_std_99)
    target_include_directories(pxa_adapters_wamr PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/adapters/include>
        $<INSTALL_INTERFACE:include/pxa-adapters>)
    target_link_libraries(pxa_adapters_wamr PUBLIC pxa vmlib)
    if(WIN32)
        target_link_libraries(pxa_adapters_wamr PUBLIC pxa_windows_port)
    endif()
    target_compile_definitions(pxa_adapters_wamr PRIVATE PXA_WAMR_LIBC_WASI=1
        WASM_ENABLE_AOT=$<BOOL:${WAMR_BUILD_AOT}>)
    if(WAMR_BUILD_ALLOC_WITH_USER_DATA EQUAL 1)
        target_compile_definitions(pxa_adapters_wamr PRIVATE
            WASM_MEM_ALLOC_WITH_USER_DATA=1)
    endif()
    if(WAMR_BUILD_ALLOC_WITH_USAGE EQUAL 1)
        target_compile_definitions(pxa_adapters_wamr PRIVATE
            WASM_MEM_ALLOC_WITH_USAGE=1)
    endif()
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(pxa_adapters_wamr PRIVATE
            -Wall -Wextra -Wpedantic)
        if(PXA_WARNINGS_AS_ERRORS)
            target_compile_options(pxa_adapters_wamr PRIVATE -Werror)
        endif()
    endif()

    if(PXA_BUILD_TESTS)
        find_program(PXA_WASM_CLANG clang)
        get_filename_component(PXA_GUEST_SDK_DEFAULT
            "${CMAKE_CURRENT_SOURCE_DIR}/../sdk/guest-c/include"
            ABSOLUTE)
        set(PXA_GUEST_SDK_INCLUDE "${PXA_GUEST_SDK_DEFAULT}" CACHE PATH
            "PXA Guest SDK include directory" FORCE)
        if(PXA_WASM_CLANG AND EXISTS "${PXA_GUEST_SDK_INCLUDE}/pxa.h")
            function(pxa_build_guest name source)
                set(output "${CMAKE_CURRENT_BINARY_DIR}/${name}.wasm")
                add_custom_command(
                    OUTPUT ${output}
                    COMMAND ${PXA_WASM_CLANG} --target=wasm32 -O2 -nostdlib
                            -ffreestanding -Wall -Wextra -Werror
                            -I${PXA_GUEST_SDK_INCLUDE}
                            -Wl,--no-entry
                            -Wl,--export=pxa_app_start
                            -Wl,--export=pxa_app_on_event
                            -Wl,--export=pxa_app_stop
                            -Wl,--export=__heap_base
                            -Wl,--export=__data_end
                            ${ARGN} -o ${output} ${source}
                    DEPENDS ${source}
                            "${PXA_GUEST_SDK_INCLUDE}/pxa.h"
                            "${PXA_GUEST_SDK_INCLUDE}/pxa_audio.h"
                            "${PXA_GUEST_SDK_INCLUDE}/pxa_audio_psg.h"
                            "${PXA_GUEST_SDK_INCLUDE}/pxa_canvas.h"
                            "${PXA_GUEST_SDK_INCLUDE}/pxa_net.h"
                            "${PXA_GUEST_SDK_INCLUDE}/pxa_core.h"
                            "${PXA_GUEST_SDK_INCLUDE}/pxa_ipc.h"
                            "${PXA_GUEST_SDK_INCLUDE}/pxa_storage.h"
                    COMMENT "Compiling PXA test guest ${name} (wasm32)")
                add_custom_target(${name} DEPENDS ${output})
                set(${name}_WASM "${output}" PARENT_SCOPE)
            endfunction()
            pxa_build_guest(wamr_guest
                ${CMAKE_CURRENT_SOURCE_DIR}/adapters/tests/wamr_guest.c)
            pxa_build_guest(wamr_v1_guest
                ${CMAKE_CURRENT_SOURCE_DIR}/adapters/tests/wamr_v1_guest.c)
            pxa_build_guest(wamr_wasi_import_guest
                ${CMAKE_CURRENT_SOURCE_DIR}/adapters/tests/wamr_wasi_import_guest.c)
            pxa_build_guest(wamr_wasi_system_guest
                ${CMAKE_CURRENT_SOURCE_DIR}/adapters/tests/wamr_wasi_system_guest.c)
            pxa_build_guest(wamr_env_import_guest
                ${CMAKE_CURRENT_SOURCE_DIR}/adapters/tests/wamr_env_import_guest.c)
            if(PXA_WASI_SDK_DIR AND
               EXISTS "${PXA_WASI_SDK_DIR}/bin/clang" AND
               EXISTS "${PXA_WASI_SDK_DIR}/share/wasi-sysroot")
                set(wamr_wasi_libc_guest_WASM
                    "${CMAKE_CURRENT_BINARY_DIR}/wamr_wasi_libc_guest.wasm")
                add_custom_command(
                    OUTPUT ${wamr_wasi_libc_guest_WASM}
                    COMMAND "${PXA_WASI_SDK_DIR}/bin/clang"
                            --target=wasm32-wasip1
                            --sysroot=${PXA_WASI_SDK_DIR}/share/wasi-sysroot
                            -O2 -mexec-model=reactor
                            -I${PXA_GUEST_SDK_INCLUDE}
                            -I${CMAKE_CURRENT_SOURCE_DIR}/adapters/tests/wasi_libc_guest
                            -Wl,--export=pxa_app_start
                            -Wl,--export=pxa_app_on_event
                            -Wl,--export=pxa_app_stop
                            -o ${wamr_wasi_libc_guest_WASM}
                            ${CMAKE_CURRENT_SOURCE_DIR}/adapters/tests/wasi_libc_guest/main.c
                            ${CMAKE_CURRENT_SOURCE_DIR}/adapters/tests/wasi_libc_guest/arithmetic.c
                    DEPENDS
                        ${CMAKE_CURRENT_SOURCE_DIR}/adapters/tests/wasi_libc_guest/main.c
                        ${CMAKE_CURRENT_SOURCE_DIR}/adapters/tests/wasi_libc_guest/arithmetic.c
                    COMMENT "Compiling PXA wasi-libc integration guest")
                add_custom_target(wamr_wasi_libc_guest
                    DEPENDS ${wamr_wasi_libc_guest_WASM})
                if(PXA_WAMRC AND EXISTS "${PXA_WAMRC}")
                    set(wamr_wasi_libc_guest_AOT
                        "${CMAKE_CURRENT_BINARY_DIR}/wamr_wasi_libc_guest.aot")
                    add_custom_command(
                        OUTPUT ${wamr_wasi_libc_guest_AOT}
                        COMMAND "${PXA_WAMRC}" --target=x86_64
                                -o ${wamr_wasi_libc_guest_AOT}
                                ${wamr_wasi_libc_guest_WASM}
                        DEPENDS ${wamr_wasi_libc_guest_WASM}
                        COMMENT "Compiling PXA wasi-libc integration AOT")
                    add_custom_target(wamr_wasi_libc_guest_aot
                        DEPENDS ${wamr_wasi_libc_guest_AOT})
                endif()
            endif()
            add_executable(pxa_wamr_engine_test
                adapters/tests/wamr_engine_test.c)
            pxa_build_guest(event_port_guest ${CMAKE_CURRENT_SOURCE_DIR}/adapters/tests/event_port_guest.c
                -Wl,--max-memory=1048576)
            add_executable(pxa_event_port_engine_test adapters/tests/event_port_engine_test.c)
            target_link_libraries(pxa_event_port_engine_test PRIVATE pxa_adapters_wamr)
            target_compile_definitions(pxa_event_port_engine_test PRIVATE
                PXA_EVENT_PORT_GUEST_DIR="${CMAKE_CURRENT_BINARY_DIR}")
            add_dependencies(pxa_event_port_engine_test event_port_guest)
            add_test(NAME pxa_event_port_engine_test COMMAND pxa_event_port_engine_test)
            if(PXA_WAMRC AND EXISTS "${PXA_WAMRC}")
                set(event_port_aot "${CMAKE_CURRENT_BINARY_DIR}/event_port_guest.aot")
                add_custom_command(OUTPUT ${event_port_aot}
                    COMMAND "${PXA_WAMRC}" --target=x86_64 --bounds-checks=1
                        -o ${event_port_aot} ${event_port_guest_WASM}
                    DEPENDS ${event_port_guest_WASM})
                add_custom_target(event_port_guest_aot DEPENDS ${event_port_aot})
                add_dependencies(pxa_event_port_engine_test event_port_guest_aot)
                add_test(NAME pxa_event_port_aot_test
                    COMMAND pxa_event_port_engine_test event_port_guest.aot)
                pxa_build_guest(wamr_aot_data_guest
                    ${CMAKE_CURRENT_SOURCE_DIR}/adapters/tests/wamr_aot_data_guest.c
                    -Wl,--max-memory=1048576)
                set(wamr_aot_data_AOT "${CMAKE_CURRENT_BINARY_DIR}/wamr_aot_data_guest.aot")
                add_custom_command(OUTPUT ${wamr_aot_data_AOT}
                    COMMAND "${PXA_WAMRC}" --target=x86_64 --stack-bounds-checks=1
                            -o ${wamr_aot_data_AOT}
                            ${wamr_aot_data_guest_WASM}
                    DEPENDS ${wamr_aot_data_guest_WASM})
                add_custom_target(wamr_aot_data_guest_aot DEPENDS ${wamr_aot_data_AOT})
                add_dependencies(pxa_wamr_engine_test wamr_aot_data_guest_aot)
                target_compile_definitions(pxa_wamr_engine_test PRIVATE
                    PXA_WAMR_TEST_AOT_DATA_PATH="${wamr_aot_data_AOT}"
                    PXA_WAMR_TEST_AOT_DATA_WASM_PATH="${wamr_aot_data_guest_WASM}")
                foreach(reader_test pxa_wamr_aot_reader_test pxa_wamr_reserved_reader_test)
                    add_executable(${reader_test} adapters/tests/wamr_aot_reader_test.c)
                    target_link_libraries(${reader_test} PRIVATE pxa_adapters_wamr)
                    if(reader_test STREQUAL "pxa_wamr_reserved_reader_test")
                        target_sources(${reader_test} PRIVATE adapters/wamr/pxa_wamr_aot_reader.c)
                        target_compile_definitions(${reader_test} PRIVATE PXA_WAMR_TEST_LOAD_MEMORY=1)
                        target_include_directories(${reader_test} PRIVATE
                            $<TARGET_PROPERTY:vmlib,INCLUDE_DIRECTORIES>)
                        target_compile_definitions(${reader_test} PRIVATE
                            $<TARGET_PROPERTY:vmlib,COMPILE_DEFINITIONS>)
                    endif()
                    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
                        target_link_options(${reader_test} PRIVATE
                            -Wl,--wrap=os_mmap -Wl,--wrap=os_munmap)
                        target_compile_definitions(${reader_test} PRIVATE PXA_TEST_WRAP_MMAP=1)
                    endif()
                    target_compile_definitions(${reader_test} PRIVATE
                        PXA_WAMR_TEST_AOT_DATA_PATH="${wamr_aot_data_AOT}")
                    add_dependencies(${reader_test} wamr_aot_data_guest_aot)
                    add_test(NAME ${reader_test} COMMAND ${reader_test})
                endforeach()
            endif()
            target_link_libraries(pxa_wamr_engine_test PRIVATE
                pxa_adapters_posix pxa_adapters_wamr)
            target_compile_definitions(pxa_wamr_engine_test PRIVATE
                PXA_WAMR_TEST_GUEST_PATH="${wamr_guest_WASM}"
                PXA_WAMR_TEST_V1_PATH="${wamr_v1_guest_WASM}"
                PXA_WAMR_TEST_WASI_IMPORT_PATH="${wamr_wasi_import_guest_WASM}"
                PXA_WAMR_TEST_WASI_SYSTEM_PATH="${wamr_wasi_system_guest_WASM}"
                PXA_WAMR_TEST_ENV_IMPORT_PATH="${wamr_env_import_guest_WASM}")
            add_dependencies(pxa_wamr_engine_test wamr_guest wamr_v1_guest
                wamr_wasi_import_guest wamr_wasi_system_guest
                wamr_env_import_guest)
            if(TARGET wamr_wasi_libc_guest)
                target_compile_definitions(pxa_wamr_engine_test PRIVATE
                    PXA_WAMR_TEST_WASI_LIBC_PATH="${wamr_wasi_libc_guest_WASM}")
                add_dependencies(pxa_wamr_engine_test wamr_wasi_libc_guest)
            endif()
            if(TARGET wamr_wasi_libc_guest_aot)
                target_compile_definitions(pxa_wamr_engine_test PRIVATE
                    PXA_WAMR_TEST_WASI_LIBC_AOT_PATH="${wamr_wasi_libc_guest_AOT}")
                add_dependencies(pxa_wamr_engine_test
                    wamr_wasi_libc_guest_aot)
            endif()
            if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
                target_compile_options(pxa_wamr_engine_test PRIVATE
                    -Wall -Wextra -Wpedantic)
                if(PXA_WARNINGS_AS_ERRORS)
                    target_compile_options(pxa_wamr_engine_test PRIVATE -Werror)
                endif()
            endif()
            add_test(NAME pxa_wamr_engine_test
                     COMMAND pxa_wamr_engine_test)
            add_test(NAME pxa_wamr_reader_engine_test COMMAND pxa_wamr_engine_test)
            set_tests_properties(pxa_wamr_reader_engine_test PROPERTIES
                ENVIRONMENT "PXA_TEST_ARTIFACT_READER=1")
        endif()
    endif()
endif()

if(PXA_BUILD_ADAPTERS AND PXA_WAMR_SOURCE_DIR AND
   (PXA_LVGL_TARGET OR PXA_LVGL_SOURCE_DIR))
    if(PXA_BUILD_TESTS)
        find_program(PXA_WASM_CLANG clang)
        get_filename_component(PXA_GUEST_SDK_DEFAULT
            "${CMAKE_CURRENT_SOURCE_DIR}/../sdk/guest-c/include"
            ABSOLUTE)
        set(PXA_GUEST_SDK_INCLUDE "${PXA_GUEST_SDK_DEFAULT}" CACHE PATH
            "PXA Guest SDK include directory" FORCE)
        if(PXA_WASM_CLANG AND EXISTS "${PXA_GUEST_SDK_INCLUDE}/pxa.h")
            function(pxa_build_guest name source)
                set(output "${CMAKE_CURRENT_BINARY_DIR}/${name}.wasm")
                add_custom_command(
                    OUTPUT ${output}
                    COMMAND ${PXA_WASM_CLANG} --target=wasm32 -O2 -nostdlib
                            -ffreestanding -Wall -Wextra -Werror
                            -I${PXA_GUEST_SDK_INCLUDE}
                            -Wl,--no-entry
                            -Wl,--export=pxa_app_start
                            -Wl,--export=pxa_app_on_event
                            -Wl,--export=pxa_app_stop
                            -Wl,--export=__heap_base
                            -Wl,--export=__data_end
                            -o ${output} ${source}
                    DEPENDS ${source}
                            "${PXA_GUEST_SDK_INCLUDE}/pxa.h"
                            "${PXA_GUEST_SDK_INCLUDE}/pxa_canvas.h"
                            "${PXA_GUEST_SDK_INCLUDE}/pxa_net.h"
                            "${PXA_GUEST_SDK_INCLUDE}/pxa_core.h"
                            "${PXA_GUEST_SDK_INCLUDE}/pxa_ipc.h"
                            "${PXA_GUEST_SDK_INCLUDE}/pxa_storage.h"
                    COMMENT "Compiling PXA test guest ${name} (wasm32)")
                add_custom_target(${name} DEPENDS ${output})
                set(${name}_WASM "${output}" PARENT_SCOPE)
            endfunction()
            pxa_build_guest(ipc_provider_guest
                ${CMAKE_CURRENT_SOURCE_DIR}/adapters/tests/ipc_provider_guest.c)
            pxa_build_guest(ipc_caller_guest
                ${CMAKE_CURRENT_SOURCE_DIR}/adapters/tests/ipc_caller_guest.c)
            add_executable(pxa_ipc_engine_test
                adapters/tests/ipc_engine_test.c)
            target_link_libraries(pxa_ipc_engine_test PRIVATE
                pxa_adapters_wamr pxa_adapters_posix)
            target_compile_definitions(pxa_ipc_engine_test PRIVATE
                PXA_IPC_PROVIDER_GUEST_PATH="${ipc_provider_guest_WASM}"
                PXA_IPC_CALLER_GUEST_PATH="${ipc_caller_guest_WASM}")
            add_dependencies(pxa_ipc_engine_test ipc_provider_guest
                             ipc_caller_guest)
            if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
                target_compile_options(pxa_ipc_engine_test PRIVATE
                    -Wall -Wextra -Wpedantic)
                if(PXA_WARNINGS_AS_ERRORS)
                    target_compile_options(pxa_ipc_engine_test PRIVATE -Werror)
                endif()
            endif()
            add_test(NAME pxa_ipc_engine_test
                     COMMAND pxa_ipc_engine_test)

            pxa_build_guest(sensor_guest
                ${CMAKE_CURRENT_SOURCE_DIR}/adapters/tests/sensor_guest.c)
            add_executable(pxa_sensor_engine_test
                adapters/tests/sensor_engine_test.c)
            target_link_libraries(pxa_sensor_engine_test PRIVATE
                pxa_adapters_wamr pxa_adapters_posix)
            target_compile_definitions(pxa_sensor_engine_test PRIVATE
                PXA_SENSOR_TEST_GUEST_PATH="${sensor_guest_WASM}")
            add_dependencies(pxa_sensor_engine_test sensor_guest)
            if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
                target_compile_options(pxa_sensor_engine_test PRIVATE
                    -Wall -Wextra -Wpedantic)
                if(PXA_WARNINGS_AS_ERRORS)
                    target_compile_options(pxa_sensor_engine_test PRIVATE -Werror)
                endif()
            endif()
            add_test(NAME pxa_sensor_engine_test
                     COMMAND pxa_sensor_engine_test)

            pxa_build_guest(scheduler_guest
                ${CMAKE_CURRENT_SOURCE_DIR}/adapters/tests/scheduler_guest.c)
            add_executable(pxa_scheduler_engine_test
                adapters/tests/scheduler_engine_test.c)
            target_link_libraries(pxa_scheduler_engine_test PRIVATE
                pxa_adapters_wamr pxa_adapters_posix)
            target_compile_definitions(pxa_scheduler_engine_test PRIVATE
                PXA_SCHEDULER_TEST_GUEST_PATH="${scheduler_guest_WASM}")
            add_dependencies(pxa_scheduler_engine_test scheduler_guest)
            if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
                target_compile_options(pxa_scheduler_engine_test PRIVATE
                    -Wall -Wextra -Wpedantic)
                if(PXA_WARNINGS_AS_ERRORS)
                    target_compile_options(pxa_scheduler_engine_test PRIVATE -Werror)
                endif()
            endif()
            add_test(NAME pxa_scheduler_engine_test
                     COMMAND pxa_scheduler_engine_test)

            pxa_build_guest(net_audio_guest
                ${CMAKE_CURRENT_SOURCE_DIR}/adapters/tests/net_audio_guest.c)
            add_executable(pxa_net_audio_engine_test
                adapters/tests/net_audio_engine_test.c)
            target_link_libraries(pxa_net_audio_engine_test PRIVATE
                pxa_adapters_wamr pxa_adapters_posix)
            target_compile_definitions(pxa_net_audio_engine_test PRIVATE
                PXA_NET_AUDIO_TEST_GUEST_PATH="${net_audio_guest_WASM}")
            add_dependencies(pxa_net_audio_engine_test net_audio_guest)
            if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
                target_compile_options(pxa_net_audio_engine_test PRIVATE
                    -Wall -Wextra -Wpedantic)
                if(PXA_WARNINGS_AS_ERRORS)
                    target_compile_options(pxa_net_audio_engine_test PRIVATE -Werror)
                endif()
            endif()
            add_test(NAME pxa_net_audio_engine_test
                     COMMAND pxa_net_audio_engine_test)

        endif()
    endif()
endif()

if(PXA_BUILD_TESTS)
    enable_testing()
    if(UNIX)
        add_executable(pxa_wamr_file_reader_test adapters/tests/wamr_file_reader_test.c)
        target_include_directories(pxa_wamr_file_reader_test PRIVATE include adapters/include)
        add_test(NAME pxa_wamr_file_reader_test COMMAND pxa_wamr_file_reader_test)
    endif()
    add_executable(pxa_guest_video_test tests/guest_video_test.c)
    target_include_directories(pxa_guest_video_test PRIVATE ../sdk/guest-c/include)
    target_compile_options(pxa_guest_video_test PRIVATE -UNDEBUG -Wno-attributes -Wall -Wextra -Werror)
    add_test(NAME pxa_guest_video_test COMMAND pxa_guest_video_test)
    add_executable(pxa_video_service_test tests/video_service_test.c)
    target_link_libraries(pxa_video_service_test PRIVATE pxa)
    target_compile_options(pxa_video_service_test PRIVATE -UNDEBUG -Wall -Wextra -Werror)
    add_test(NAME pxa_video_service_test COMMAND pxa_video_service_test)
    if(PXA_ENABLE_PERMISSIONS)
        add_executable(pxa_bluetooth_service_test tests/bluetooth_service_test.c)
        target_link_libraries(pxa_bluetooth_service_test PRIVATE pxa)
        if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(pxa_bluetooth_service_test PRIVATE -UNDEBUG -Wall -Wextra -Werror)
        endif()
        add_test(NAME pxa_bluetooth_service_test COMMAND pxa_bluetooth_service_test)
    endif()
    add_executable(pxa_haptics_service_test tests/haptics_service_test.c)
    target_link_libraries(pxa_haptics_service_test PRIVATE pxa)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(pxa_haptics_service_test PRIVATE -UNDEBUG -Wall -Wextra -Werror)
    endif()
    add_test(NAME pxa_haptics_service_test COMMAND pxa_haptics_service_test)
    add_executable(pxa_install_plan_test tests/install_plan_test.c)
    target_link_libraries(pxa_install_plan_test PRIVATE pxa)
    add_test(NAME pxa_install_plan_test COMMAND pxa_install_plan_test)
    add_executable(pxa_install_transfer_test tests/install_transfer_test.c)
    target_link_libraries(pxa_install_transfer_test PRIVATE pxa)
    add_test(NAME pxa_install_transfer_test COMMAND pxa_install_transfer_test)
    add_executable(pxa_asset_read_test tests/asset_read_test.c)
    target_link_libraries(pxa_asset_read_test PRIVATE pxa)
    add_test(NAME pxa_asset_read_test COMMAND pxa_asset_read_test)

    add_executable(pxa_guest_image_set_test tests/guest_image_set_test.c)
    target_include_directories(pxa_guest_image_set_test PRIVATE ../sdk/guest-c/include)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(pxa_guest_image_set_test PRIVATE -Wno-attributes -Wall -Wextra -Werror)
    endif()
    add_test(NAME pxa_guest_image_set_test COMMAND pxa_guest_image_set_test)
    add_executable(pxa_guest_image_input_limits_test tests/guest_image_input_limits_test.c)
    target_include_directories(pxa_guest_image_input_limits_test PRIVATE ../sdk/guest-c/include)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(pxa_guest_image_input_limits_test PRIVATE -Wno-attributes -Wall -Wextra -Werror)
    endif()
    add_test(NAME pxa_guest_image_input_limits_test COMMAND pxa_guest_image_input_limits_test)
    add_executable(pxa_image_service_test tests/image_service_test.c)
    target_link_libraries(pxa_image_service_test PRIVATE pxa)
    add_test(NAME pxa_image_service_test COMMAND pxa_image_service_test)
    add_executable(pxa_image_input_limits_test tests/image_input_limits_test.c)
    target_link_libraries(pxa_image_input_limits_test PRIVATE pxa)
    add_test(NAME pxa_image_input_limits_test COMMAND pxa_image_input_limits_test)
    add_executable(pxa_image_hd_test tests/image_hd_test.c)
    target_link_libraries(pxa_image_hd_test PRIVATE pxa)
    add_test(NAME pxa_image_hd_test COMMAND pxa_image_hd_test)
    add_executable(pxa_assets_service_test tests/assets_service_test.c)
    target_include_directories(pxa_assets_service_test PRIVATE ../sdk/guest-c/include)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(pxa_assets_service_test PRIVATE -Wno-attributes)
    endif()
    target_link_libraries(pxa_assets_service_test PRIVATE pxa)
    add_test(NAME pxa_assets_service_test COMMAND pxa_assets_service_test)
    if(Python3_Interpreter_FOUND AND TARGET pxa_adapters_image)
        add_executable(pxa_png_asset_test tests/png_asset_test.c)
        target_link_libraries(pxa_png_asset_test PRIVATE pxa_adapters_image)
        add_test(NAME pxa_png_asset_test COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_png_asset.py $<TARGET_FILE:pxa_png_asset_test>)
    endif()
    if(Python3_Interpreter_FOUND AND TARGET pxa_adapters_image_posix AND TARGET pxa_adapters_lvgl)
        # Optional microbenchmark; never linked into a product or run as a
        # timing assertion in CI. Input generation lives in tests/.
        add_executable(pxa_image_input_bench EXCLUDE_FROM_ALL tests/image_input_bench.c)
        target_link_libraries(pxa_image_input_bench PRIVATE pxa_adapters_image_posix)
        add_executable(pxa_image_decode_test tests/image_decode_test.c)
        target_link_libraries(pxa_image_decode_test PRIVATE pxa_adapters_image_posix pxa_adapters_lvgl ${_pxa_lvgl_target})
        add_test(NAME pxa_image_decode_test COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_image_decode.py
            $<TARGET_FILE:pxa_image_decode_test>)
    endif()
    if(Python3_Interpreter_FOUND AND TARGET pxa_adapters_lvgl)
        add_executable(pxa_gif_decode_test tests/gif_decode_test.c)
        target_link_libraries(pxa_gif_decode_test PRIVATE pxa_adapters_lvgl ${_pxa_lvgl_target})
        add_test(NAME pxa_gif_decode_test COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_gif_decode.py
            $<TARGET_FILE:pxa_gif_decode_test>)
        set_tests_properties(pxa_gif_decode_test PROPERTIES SKIP_RETURN_CODE 77)
    endif()

    add_executable(pxa_asset_scene_test tests/asset_scene_test.c)
    target_include_directories(pxa_asset_scene_test PRIVATE ../sdk/guest-c/include)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(pxa_asset_scene_test PRIVATE -Wno-attributes)
    endif()
    add_test(NAME pxa_asset_scene_test COMMAND pxa_asset_scene_test)

    add_executable(pxa_asset_cache_test tests/asset_cache_test.c)
    if(UNIX)
        find_package(Threads REQUIRED)
        add_executable(pxa_resource_budget_test tests/resource_budget_test.c)
        target_compile_features(pxa_resource_budget_test PRIVATE c_std_11)
        target_link_libraries(pxa_resource_budget_test PRIVATE pxa Threads::Threads)
        add_test(NAME pxa_resource_budget_test COMMAND pxa_resource_budget_test)
    endif()
    target_link_libraries(pxa_asset_cache_test PRIVATE pxa)
    add_test(NAME pxa_asset_cache_test COMMAND pxa_asset_cache_test)
    add_executable(pxa_asset_catalog_test tests/asset_catalog_test.c)
    target_link_libraries(pxa_asset_catalog_test PRIVATE pxa)
    add_test(NAME pxa_asset_catalog_test COMMAND pxa_asset_catalog_test)
    if(Python3_Interpreter_FOUND AND PXA_PACKAGE_TOOLS_DIR)
        add_test(NAME pxa_resource_compiler_test COMMAND ${Python3_EXECUTABLE}
            "${PXA_PACKAGE_TOOLS_DIR}/test_compile_resources.py")
    endif()
    add_executable(pxa_raster_assets_test tests/raster_assets_test.c)
    target_link_libraries(pxa_raster_assets_test PRIVATE pxa)
    add_test(NAME pxa_raster_assets_test COMMAND pxa_raster_assets_test)
    add_executable(pxa_audio_mixer_test tests/audio_mixer_test.c)
    target_link_libraries(pxa_audio_mixer_test PRIVATE pxa)
    add_test(NAME pxa_audio_mixer_test COMMAND pxa_audio_mixer_test)
    add_executable(pxa_audio_mix_test tests/audio_mix_test.c)
    target_link_libraries(pxa_audio_mix_test PRIVATE pxa)
    add_test(NAME pxa_audio_mix_test COMMAND pxa_audio_mix_test)
    add_executable(pxa_audio_psg_test tests/audio_psg_test.c)
    target_link_libraries(pxa_audio_psg_test PRIVATE pxa)
    add_test(NAME pxa_audio_psg_test COMMAND pxa_audio_psg_test)
    add_executable(pxa_audio_buffer_test tests/audio_buffer_test.c)
    target_link_libraries(pxa_audio_buffer_test PRIVATE pxa)
    add_test(NAME pxa_audio_buffer_test COMMAND pxa_audio_buffer_test)

    add_executable(pxa_audio_playback_test tests/audio_playback_test.c)
    target_link_libraries(pxa_audio_playback_test PRIVATE pxa)
    add_test(NAME pxa_audio_playback_test COMMAND pxa_audio_playback_test)
    add_executable(pxa_audio_notification_test tests/audio_notification_test.c)
    target_include_directories(pxa_audio_notification_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(pxa_audio_notification_test PRIVATE pxa)
    add_test(NAME pxa_audio_notification_test COMMAND pxa_audio_notification_test)
    add_executable(pxa_api_compile_test tests/api_compile_test.c)
    target_link_libraries(pxa_api_compile_test PRIVATE pxa)
    add_test(NAME pxa_api_compile_test COMMAND pxa_api_compile_test)

    add_executable(pxa_core_test tests/core_test.c)
    target_link_libraries(pxa_core_test PRIVATE pxa)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(pxa_core_test PRIVATE
            -Wall -Wextra -Wpedantic)
        if(PXA_WARNINGS_AS_ERRORS)
            target_compile_options(pxa_core_test PRIVATE -Werror)
        endif()
    endif()
    if(PXA_ENABLE_PERMISSIONS)
        # This suite deliberately checks deny/revoke/prompt policy semantics.
        add_test(NAME pxa_core_test COMMAND pxa_core_test)
    else()
        add_executable(pxa_permission_allow_all_test tests/permission_allow_all_test.c)
        target_link_libraries(pxa_permission_allow_all_test PRIVATE pxa)
        if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(pxa_permission_allow_all_test PRIVATE -UNDEBUG -Wall -Wextra -Werror)
        endif()
        add_test(NAME pxa_permission_allow_all_test COMMAND pxa_permission_allow_all_test)
    endif()
    add_executable(pxa_tween_test tests/tween_test.c)
    target_link_libraries(pxa_tween_test PRIVATE pxa)
    add_test(NAME pxa_tween_test COMMAND pxa_tween_test)
    add_executable(pxa_display_rotation_test tests/display_rotation_test.c)
    target_link_libraries(pxa_display_rotation_test PRIVATE pxa)
    add_test(NAME pxa_display_rotation_test COMMAND pxa_display_rotation_test)
    if(UNIX)
        add_executable(pxa_scoped_fs_test tests/scoped_fs_test.c
            adapters/posix/pxa_scoped_fs.c)
        target_include_directories(pxa_scoped_fs_test PRIVATE adapters/include)
        target_link_libraries(pxa_scoped_fs_test PRIVATE pxa)
        target_compile_options(pxa_scoped_fs_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
        add_test(NAME pxa_scoped_fs_test COMMAND pxa_scoped_fs_test)
    endif()

    if(UNIX)
        find_package(Threads REQUIRED)
        add_executable(pxa_lan_native_test tests/lan_native_test.c adapters/network/pxa_lan_native.c)
        target_link_libraries(pxa_lan_native_test PRIVATE pxa Threads::Threads)
        add_test(NAME pxa_lan_native_test COMMAND pxa_lan_native_test)
        set_tests_properties(pxa_lan_native_test PROPERTIES TIMEOUT 30)
        find_package(Python3 COMPONENTS Interpreter QUIET)
        if(Python3_Interpreter_FOUND)
            add_test(NAME pxa_lan_mdns_wire_test COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/lan_mdns_wire_test.py" $<TARGET_FILE:pxa_lan_native_test>)
            set_tests_properties(pxa_lan_mdns_wire_test PROPERTIES TIMEOUT 20)
            add_test(NAME pxa_lan_mdns_probe_test COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/lan_mdns_probe_test.py" $<TARGET_FILE:pxa_lan_native_test>)
            set_tests_properties(pxa_lan_mdns_probe_test PROPERTIES TIMEOUT 40)
        endif()
    endif()
    add_executable(pxa_socket_stream_test tests/socket_stream_test.c)
    target_link_libraries(pxa_socket_stream_test PRIVATE pxa)
    add_test(NAME pxa_socket_stream_test COMMAND pxa_socket_stream_test)
    add_executable(pxa_http_stream_test tests/http_stream_test.c)
    target_link_libraries(pxa_http_stream_test PRIVATE pxa)
    add_test(NAME pxa_http_stream_test COMMAND pxa_http_stream_test)

    add_executable(pxa_handle64_test tests/handle64_test.c)
    target_include_directories(pxa_handle64_test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(pxa_handle64_test PRIVATE pxa)
    add_test(NAME pxa_handle64_test COMMAND pxa_handle64_test)

    add_executable(pxa_surface_test tests/surface_test.c)
    target_link_libraries(pxa_surface_test PRIVATE pxa)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(pxa_surface_test PRIVATE
            -Wall -Wextra -Wpedantic)
        if(PXA_WARNINGS_AS_ERRORS)
            target_compile_options(pxa_surface_test PRIVATE -Werror)
        endif()
    endif()
    add_test(NAME pxa_surface_test COMMAND pxa_surface_test)

    add_executable(pxa_game_render_test tests/game_render_test.c)
    target_include_directories(pxa_game_render_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(pxa_game_render_test PRIVATE pxa)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(pxa_game_render_test PRIVATE
            -Wall -Wextra -Wpedantic)
        if(PXA_WARNINGS_AS_ERRORS)
            target_compile_options(pxa_game_render_test PRIVATE -Werror)
        endif()
    endif()
    add_test(NAME pxa_game_render_test COMMAND pxa_game_render_test)
    add_executable(pxa_game_render_compute_test tests/game_render_compute_test.c)
    target_link_libraries(pxa_game_render_compute_test PRIVATE pxa)
    if(NOT MSVC)
        target_compile_options(pxa_game_render_compute_test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME pxa_game_render_compute_test COMMAND pxa_game_render_compute_test)
    add_executable(pxa_priority_tiles_test tests/priority_tiles_test.c)
    target_link_libraries(pxa_priority_tiles_test PRIVATE pxa)
    find_package(Threads QUIET)
    if(Threads_FOUND)
        target_link_libraries(pxa_priority_tiles_test PRIVATE Threads::Threads)
        target_compile_definitions(pxa_priority_tiles_test PRIVATE PXA_TILE_TEST_THREADS=1)
    endif()
    if(NOT MSVC)
        target_compile_options(pxa_priority_tiles_test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME pxa_priority_tiles_test COMMAND pxa_priority_tiles_test)

    add_executable(pxa_ime_test tests/ime_test.c)
    target_link_libraries(pxa_ime_test PRIVATE pxa)
    if(NOT MSVC)
        target_compile_options(pxa_ime_test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME pxa_ime_test COMMAND pxa_ime_test)

    add_executable(pxa_log_test tests/log_test.c)
    target_link_libraries(pxa_log_test PRIVATE pxa)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(pxa_log_test PRIVATE
            -Wall -Wextra -Wpedantic)
        if(PXA_WARNINGS_AS_ERRORS)
            target_compile_options(pxa_log_test PRIVATE -Werror)
        endif()
    endif()
    add_test(NAME pxa_log_test COMMAND pxa_log_test)

    add_executable(pxa_raster_test tests/raster_test.c)
    target_link_libraries(pxa_raster_test PRIVATE pxa)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(pxa_raster_test PRIVATE
            -Wall -Wextra -Wpedantic)
        if(PXA_WARNINGS_AS_ERRORS)
            target_compile_options(pxa_raster_test PRIVATE -Werror)
        endif()
    endif()
    add_test(NAME pxa_raster_test COMMAND pxa_raster_test)

    add_executable(pxa_raster_span_test tests/raster_span_test.c)
    target_link_libraries(pxa_raster_span_test PRIVATE pxa)
    add_test(NAME pxa_raster_span_test COMMAND pxa_raster_span_test)

    add_executable(pxa_ui_test tests/ui_test.c)
    target_include_directories(pxa_ui_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(pxa_ui_test PRIVATE pxa)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(pxa_ui_test PRIVATE
            -Wall -Wextra -Wpedantic)
        if(PXA_WARNINGS_AS_ERRORS)
            target_compile_options(pxa_ui_test PRIVATE -Werror)
        endif()
    endif()
    add_test(NAME pxa_ui_test COMMAND pxa_ui_test)

    add_executable(pxa_package_test tests/package_test.c)
    target_link_libraries(pxa_package_test PRIVATE pxa)
    target_compile_definitions(pxa_package_test PRIVATE
        PXA_TEST_GOLDEN_PATH="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/package-vectors.json"
    )
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(pxa_package_test PRIVATE
            -Wall -Wextra -Wpedantic)
        if(PXA_WARNINGS_AS_ERRORS)
            target_compile_options(pxa_package_test PRIVATE -Werror)
        endif()
    endif()
    add_test(NAME pxa_package_test COMMAND pxa_package_test)

    if(Python3_Interpreter_FOUND)
        if(NOT CMAKE_CROSSCOMPILING)
            add_test(
                NAME pxa_generated_wire_vectors_test
                COMMAND ${Python3_EXECUTABLE}
                        ${CMAKE_CURRENT_SOURCE_DIR}/../spec/draft/tools/test_wire_codecs.py
                        ${CMAKE_C_COMPILER})
        endif()
        add_test(
            NAME pxa_ui_vectors_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/ui_vectors_test.py
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/ui-vectors.json)
    endif()

    # Assertions contain test operations, not just checks. Every test must
    # retain them in Release builds as well as Debug builds.
    include(cmake/pxaTestAssertions.cmake)
    pxa_enable_test_assertions("${CMAKE_CURRENT_SOURCE_DIR}")
endif()

install(TARGETS pxa EXPORT pxaTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES README.md ABI.md ARCHITECTURE.md AUDIT.md LICENSE
    DESTINATION "${CMAKE_INSTALL_DOCDIR}")

if(PXA_BUILD_ADAPTERS)
    set(_pxa_adapter_targets pxa_adapters_openssl pxa_adapters_posix pxa_adapters_image)
    if(TARGET pxa_windows_port)
        list(APPEND _pxa_adapter_targets pxa_windows_port)
        install(FILES adapters/windows/pxa_windows.h DESTINATION include/pxa-windows)
    endif()
    if(TARGET pxa_adapters_image_posix)
        list(APPEND _pxa_adapter_targets pxa_adapters_image_posix)
    endif()
    install(TARGETS ${_pxa_adapter_targets}
        EXPORT pxaAdaptersTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    install(DIRECTORY adapters/include/
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/pxa-adapters)
    install(EXPORT pxaAdaptersTargets
        FILE pxaAdaptersTargets.cmake
        NAMESPACE pxa::
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/pxa")
endif()

configure_package_config_file(
    cmake/pxaConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/pxaConfig.cmake"
    INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/pxa")
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/pxaConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMinorVersion)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/pxaConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/pxaConfigVersion.cmake"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/pxa")
install(EXPORT pxaTargets
    FILE pxaTargets.cmake
    NAMESPACE pxa::
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/pxa")
