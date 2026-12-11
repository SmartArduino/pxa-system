cmake_minimum_required(VERSION 3.16)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PxaVersion.cmake")
    project(pxsys_desktop_simulator VERSION ${PXA_RELEASE_NUMERIC} LANGUAGES C)
    if(WIN32 AND MINGW)
        enable_language(CXX ASM RC)
    endif()
    set(PXSYS_DESKTOP_STANDALONE ON)
    include(CTest)
else()
    set(PXSYS_DESKTOP_STANDALONE OFF)
endif()

option(PXSYS_SIMULATOR_NAVIGATION_BAR "Show simulator navigation bars by default" OFF)

if(WIN32)
    # Keep console entry points; SDL initialization is performed by LVGL.
    add_compile_definitions(SDL_MAIN_HANDLED)
    link_libraries(iphlpapi)
endif()

find_package(SDL2 REQUIRED)
find_package(JPEG REQUIRED)
find_package(PNG REQUIRED)
find_package(Freetype REQUIRED)
find_package(CURL REQUIRED)
find_package(Threads REQUIRED)
find_package(Python3 COMPONENTS Interpreter REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(VORBISFILE REQUIRED IMPORTED_TARGET vorbisfile)
pkg_check_modules(OPUSFILE REQUIRED IMPORTED_TARGET opusfile)
pkg_check_modules(OPUS REQUIRED IMPORTED_TARGET opus)
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PxaWamrMetadata.cmake")

set(PXSYS_DESKTOP_TEXT_FONT
    "${CMAKE_CURRENT_LIST_DIR}/../../../../factory/base/system/fonts/noto_sans_cjk_common.ttf"
    CACHE FILEPATH "TTF used for all desktop simulator text")
if(NOT EXISTS "${PXSYS_DESKTOP_TEXT_FONT}")
    message(FATAL_ERROR "Desktop simulator text font is missing: ${PXSYS_DESKTOP_TEXT_FONT}")
endif()

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PxaDesktopLvgl.cmake")
pxsys_prepare_desktop_lvgl("${CMAKE_CURRENT_LIST_DIR}")
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PxaLicensePolicy.cmake")
pxa_restrict_lvgl(lvgl)

target_include_directories(lvgl PUBLIC "${CMAKE_CURRENT_LIST_DIR}")
target_link_libraries(lvgl PUBLIC SDL2::SDL2 Freetype::Freetype)

if(PXSYS_DESKTOP_STANDALONE)
    set(PXSYS_BUILD_SIMULATOR OFF CACHE BOOL "" FORCE)
    set(PXSYS_BUILD_REFERENCE_LVGL ON CACHE BOOL "" FORCE)
    set(PXSYS_BUILD_RENDERER_LVGL ON CACHE BOOL "" FORCE)
    set(PXSYS_BUILD_WAMR_ADAPTER ON CACHE BOOL "" FORCE)
    set(PXA_LVGL_TARGET lvgl CACHE STRING "" FORCE)
    add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../.."
                     "${CMAKE_CURRENT_BINARY_DIR}/pxa-system")
else()
    if(NOT TARGET pxsys::renderer_lvgl)
        add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../../ui/renderers/lvgl"
                         "${CMAKE_CURRENT_BINARY_DIR}/renderer-lvgl")
    endif()
    if(NOT TARGET pxsys::reference_lvgl)
        add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../../ui/reference/lvgl"
                         "${CMAKE_CURRENT_BINARY_DIR}/reference-lvgl")
    endif()
endif()

target_compile_definitions(pxa PUBLIC PXA_AUDIO_MIXER_PACKETS=24)

set(PXSYS_DESKTOP_APP_SOURCE_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../apps/pxa"
    CACHE PATH "PXA application source root used for the built-in simulator catalog")
file(GLOB PXSYS_DESKTOP_APP_MANIFESTS CONFIGURE_DEPENDS
    "${PXSYS_DESKTOP_APP_SOURCE_ROOT}/*/package.json")
set(PXSYS_DESKTOP_CATALOG_DATA
    "${CMAKE_CURRENT_BINARY_DIR}/generated/builtin_catalog_data.h")
add_custom_command(
    OUTPUT "${PXSYS_DESKTOP_CATALOG_DATA}"
    COMMAND ${Python3_EXECUTABLE}
            "${CMAKE_CURRENT_LIST_DIR}/generate_builtin_catalog.py"
            --apps "${PXSYS_DESKTOP_APP_SOURCE_ROOT}"
            --allow-empty
            --output "${PXSYS_DESKTOP_CATALOG_DATA}"
    DEPENDS
        "${CMAKE_CURRENT_LIST_DIR}/generate_builtin_catalog.py"
        ${PXSYS_DESKTOP_APP_MANIFESTS}
    VERBATIM)

add_executable(pxsys_desktop_simulator
    main.c builtin_catalog.c simulator_runtime.c product_runner.c desktop_net.c
    pxadb_control.c package_store.c "${PXSYS_DESKTOP_CATALOG_DATA}")
target_compile_features(pxsys_desktop_simulator PRIVATE c_std_99)
pxsys_apply_wamr_metadata(pxsys_desktop_simulator)
target_include_directories(pxsys_desktop_simulator PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_definitions(pxsys_desktop_simulator PRIVATE
    PXSYS_PRODUCT_RUNNER_LIBRARY
    PXSYS_SIMULATOR_NAVIGATION_BAR=$<BOOL:${PXSYS_SIMULATOR_NAVIGATION_BAR}>
    PXSYS_DESKTOP_APP_SOURCE_ROOT="${PXSYS_DESKTOP_APP_SOURCE_ROOT}"
    PXSYS_DESKTOP_TEXT_FONT="${PXSYS_DESKTOP_TEXT_FONT}")
target_link_libraries(pxsys_desktop_simulator PRIVATE
    pxsys::standard pxsys::pxa pxsys::renderer_lvgl pxsys::reference_lvgl
    pxa_adapters_openssl pxa_adapters_posix pxa_adapters_lvgl
    pxa_adapters_wamr lvgl SDL2::SDL2 PNG::PNG CURL::libcurl Threads::Threads
    PkgConfig::VORBISFILE PkgConfig::OPUSFILE PkgConfig::OPUS m)

add_executable(pxsys_product_simulator product_runner.c desktop_net.c
    pxadb_control.c)
target_compile_features(pxsys_product_simulator PRIVATE c_std_99)
pxsys_apply_wamr_metadata(pxsys_product_simulator)
target_compile_definitions(pxsys_product_simulator PRIVATE
    PXSYS_SIMULATOR_NAVIGATION_BAR=$<BOOL:${PXSYS_SIMULATOR_NAVIGATION_BAR}>
    PXSYS_DESKTOP_TEXT_FONT="${PXSYS_DESKTOP_TEXT_FONT}")
target_link_libraries(pxsys_product_simulator PRIVATE
    pxsys::core pxa::pxa pxa_adapters_openssl pxa_adapters_posix pxa_adapters_lvgl
    pxa_adapters_wamr lvgl SDL2::SDL2 PNG::PNG CURL::libcurl Threads::Threads
    PkgConfig::VORBISFILE PkgConfig::OPUSFILE PkgConfig::OPUS m)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(pxsys_product_simulator PRIVATE
        -Wall -Wextra -Wpedantic)
endif()

add_executable(pxsys_package_installer package_installer.c package_store.c)
target_compile_features(pxsys_package_installer PRIVATE c_std_99)
if(WIN32)
    foreach(_product pxsys_desktop_simulator pxsys_product_simulator pxsys_package_installer)
        target_sources(${_product} PRIVATE ../../libpxa/adapters/windows/pxa_utf8.rc)
        target_include_directories(${_product} PRIVATE ../../libpxa/adapters/windows)
    endforeach()
endif()
target_link_libraries(pxsys_package_installer PRIVATE
    pxa::pxa pxa_adapters_openssl pxa_adapters_posix)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(pxsys_package_installer PRIVATE
        -Wall -Wextra -Wpedantic)
endif()
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(pxsys_desktop_simulator PRIVATE
        -Wall -Wextra -Wpedantic)
    if(PXSYS_WARNINGS_AS_ERRORS)
        target_compile_options(pxsys_desktop_simulator PRIVATE -Werror)
    endif()
endif()

if(PXSYS_BUILD_TESTS OR BUILD_TESTING)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(pxsys_launcher_benchmark EXCLUDE_FROM_ALL
            ../../ui/reference/tests/launcher_benchmark.c)
        target_link_libraries(pxsys_launcher_benchmark PRIVATE
            pxsys::reference_lvgl SDL2::SDL2)
        target_include_directories(pxsys_launcher_benchmark PRIVATE
            ../../libpxa/adapters/include)
        target_compile_definitions(pxsys_launcher_benchmark PRIVATE
            $<TARGET_PROPERTY:pxa_system_reference_lvgl,COMPILE_DEFINITIONS>)
    endif()
    add_executable(pxsys_desktop_controller_test tests/controller_test.c)
    target_link_libraries(pxsys_desktop_controller_test PRIVATE pxa::pxa SDL2::SDL2)
    if(NOT MSVC)
        target_compile_options(pxsys_desktop_controller_test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME pxsys_desktop_controller_test COMMAND pxsys_desktop_controller_test)
    set_tests_properties(pxsys_desktop_controller_test PROPERTIES
        ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")
    add_executable(pxsys_desktop_media_root_test tests/media_root_test.c)
    target_link_libraries(pxsys_desktop_media_root_test PRIVATE
        pxa::pxa pxa_adapters_posix pxa_adapters_openssl)
    if(NOT MSVC)
        target_compile_options(pxsys_desktop_media_root_test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME pxsys_desktop_media_root_test COMMAND pxsys_desktop_media_root_test)
    add_executable(pxsys_volume_key_input_test tests/volume_key_input_test.c)
    target_link_libraries(pxsys_volume_key_input_test PRIVATE SDL2::SDL2)
    if(NOT MSVC)
        target_compile_options(pxsys_volume_key_input_test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME pxsys_volume_key_input_test COMMAND pxsys_volume_key_input_test)
    add_executable(pxsys_png_writer_test tests/png_writer_test.c)
    target_link_libraries(pxsys_png_writer_test PRIVATE PNG::PNG)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(pxsys_png_writer_test PRIVATE -Wall -Wextra -Werror)
    endif()
    add_test(NAME pxsys_png_writer_test COMMAND pxsys_png_writer_test)
    add_executable(pxsys_desktop_package_store_test tests/package_store_test.c package_store.c)
    target_link_libraries(pxsys_desktop_package_store_test PRIVATE pxa::pxa)
    if(NOT MSVC)
        target_compile_options(pxsys_desktop_package_store_test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME pxsys_desktop_package_store_test COMMAND pxsys_desktop_package_store_test)
    add_executable(pxsys_desktop_socket_test tests/socket_test.c)
    target_link_libraries(pxsys_desktop_socket_test PRIVATE pxa::pxa CURL::libcurl Threads::Threads)
    add_executable(pxsys_desktop_net_headers_test tests/net_headers_test.c)
    target_compile_features(pxsys_desktop_net_headers_test PRIVATE c_std_99)
    target_link_libraries(pxsys_desktop_net_headers_test PRIVATE
        pxa::pxa CURL::libcurl)
    if(NOT MSVC)
        target_compile_options(pxsys_desktop_net_headers_test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME pxsys_desktop_net_headers_test
        COMMAND pxsys_desktop_net_headers_test)
    add_executable(pxsys_desktop_http_stream_test tests/http_stream_test.c)
    target_link_libraries(pxsys_desktop_http_stream_test PRIVATE
        pxa::pxa CURL::libcurl Threads::Threads)
    target_compile_options(pxsys_desktop_http_stream_test PRIVATE -UNDEBUG)
    add_test(NAME pxsys_desktop_http_stream_test COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_LIST_DIR}/tests/http_fixture.py
        $<TARGET_FILE:pxsys_desktop_http_stream_test>)
    find_program(PXSYS_GUEST_CLANG clang)
    find_program(PXSYS_TEST_TIMEOUT timeout)
    if(PXSYS_GUEST_CLANG AND PXSYS_TEST_TIMEOUT)
        add_test(NAME pxsys_desktop_launch_outcome
            COMMAND bash
                "${CMAKE_CURRENT_LIST_DIR}/../../tools/package/test_launch_outcome.sh"
                $<TARGET_FILE:pxsys_desktop_simulator>
                $<TARGET_FILE:pxsys_package_installer>)
        set_tests_properties(pxsys_desktop_launch_outcome PROPERTIES TIMEOUT 300)
        add_test(NAME pxsys_product_core2_pressure
            COMMAND bash
                "${CMAKE_CURRENT_LIST_DIR}/../../tools/package/test_core2_smoke.sh"
                $<TARGET_FILE:pxsys_product_simulator>)
        set_tests_properties(pxsys_product_core2_pressure PROPERTIES
            TIMEOUT 300)
        add_test(NAME pxsys_product_core2_ipc
            COMMAND bash
                "${CMAKE_CURRENT_LIST_DIR}/../../tools/package/test_core2_ipc_smoke.sh"
                $<TARGET_FILE:pxsys_product_simulator>)
        set_tests_properties(pxsys_product_core2_ipc PROPERTIES
            TIMEOUT 300)
    endif()
    add_test(NAME pxsys_desktop_simulator_smoke
             COMMAND pxsys_desktop_simulator --smoke-test)
    set_tests_properties(pxsys_desktop_simulator_smoke PROPERTIES
        ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")
    add_test(NAME pxsys_desktop_simulator_self_test
             COMMAND pxsys_desktop_simulator --self-test)
    set_tests_properties(pxsys_desktop_simulator_self_test PROPERTIES
        ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")

    function(pxsys_add_desktop_visual_test name width height)
        add_test(NAME "pxsys_desktop_visual_${name}"
            COMMAND ${Python3_EXECUTABLE}
                    "${CMAKE_CURRENT_LIST_DIR}/test_visual.py"
                    --simulator $<TARGET_FILE:pxsys_desktop_simulator>
                    --width ${width} --height ${height} -- ${ARGN})
    endfunction()
    pxsys_add_desktop_visual_test(compact_light_en 296 240
        --profile compact --light --locale en-US)
    pxsys_add_desktop_visual_test(compact_dark_zh 296 240
        --profile compact --dark --locale zh-CN
        --time 07:05 --battery 18 --network none --permission deny
        --storage-bytes 4096)
    pxsys_add_desktop_visual_test(phone_light_en 390 844
        --profile phone --light --locale en-US)
    pxsys_add_desktop_visual_test(phone_dark_zh 390 844
        --profile phone --dark --locale zh-CN)
    pxsys_add_desktop_visual_test(round_light_en 454 454
        --profile round --light --locale en-US)
    pxsys_add_desktop_visual_test(round_custom_zh 454 454
        --profile round --custom-theme --locale zh-CN)
endif()

# These targets exercise the actual product backend, including in normal
# simulator build trees. Keep dependency configuration identical to the runner.
add_executable(pxsys_system_gestures_test tests/system_gestures_test.c)
target_include_directories(pxsys_system_gestures_test PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../../libpxa/adapters/include")
target_link_libraries(pxsys_system_gestures_test PRIVATE
    pxsys::standard pxsys::reference_lvgl pxsys::renderer_lvgl pxa::pxa lvgl)
if(PXSYS_BUILD_TESTS OR BUILD_TESTING)
    add_test(NAME pxsys_system_gestures_test COMMAND pxsys_system_gestures_test)
else()
    set_target_properties(pxsys_system_gestures_test PROPERTIES EXCLUDE_FROM_ALL TRUE)
endif()

foreach(_test ime audio audio_sdk audio_app i18n_app sdk_patterns declarative_ui cpp_service_safety raster resource_app voxel_resources resource_budget ui_images store_images weather_images)
    if(_test STREQUAL "ime")
        set(_source tests/ime_app_test.c)
    elseif(_test STREQUAL "audio")
        set(_source tests/audio_backend_test.c)
    elseif(_test STREQUAL "audio_sdk")
        set(_source tests/audio_sdk_test.c)
    elseif(_test STREQUAL "audio_app")
        set(_source tests/audio_app_test.c)
    elseif(_test STREQUAL "i18n_app")
        set(_source tests/i18n_app_test.c)
    elseif(_test STREQUAL "sdk_patterns")
        set(_source tests/sdk_patterns_test.c)
    elseif(_test STREQUAL "declarative_ui")
        set(_source tests/declarative_ui_test.c)
    elseif(_test STREQUAL "cpp_service_safety")
        set(_source ../../sdk/guest-cpp/examples/service-safety/validation/host_probe.c)
    elseif(_test STREQUAL "resource_budget")
        set(_source tests/resource_budget_test.c)
    elseif(_test STREQUAL "resource_app")
        set(_source tests/resource_app_test.c)
    elseif(_test STREQUAL "voxel_resources")
        set(_source tests/voxel_resource_test.c)
    elseif(_test STREQUAL "store_images")
        set(_source tests/store_image_capture_test.c)
    elseif(_test STREQUAL "weather_images")
        set(_source tests/weather_image_capture_test.c)
    elseif(_test STREQUAL "ui_images")
        set(_source tests/ui_image_capture_test.c)
    else()
        set(_source tests/raster_backend_test.c)
    endif()
    add_executable(pxsys_${_test}_test ${_source} desktop_net.c pxadb_control.c)
    if(_test STREQUAL "ime")
        add_dependencies(pxsys_ime_test pxsys_package_installer)
    endif()
    if(NOT PXSYS_BUILD_TESTS AND NOT BUILD_TESTING)
        set_target_properties(pxsys_${_test}_test PROPERTIES EXCLUDE_FROM_ALL TRUE)
    endif()
    pxsys_apply_wamr_metadata(pxsys_${_test}_test)
    target_compile_definitions(pxsys_${_test}_test PRIVATE
        PXSYS_DESKTOP_TEXT_FONT="${PXSYS_DESKTOP_TEXT_FONT}")
    if(_test STREQUAL "cpp_service_safety")
        target_compile_definitions(pxsys_${_test}_test PRIVATE
            PXA_PRODUCT_RUNNER="${CMAKE_CURRENT_LIST_DIR}/product_runner.c")
    endif()
    target_link_libraries(pxsys_${_test}_test PRIVATE
        pxsys::core pxa::pxa pxa_adapters_openssl pxa_adapters_posix pxa_adapters_lvgl
        pxa_adapters_wamr lvgl SDL2::SDL2 PNG::PNG CURL::libcurl Threads::Threads
        PkgConfig::VORBISFILE PkgConfig::OPUSFILE PkgConfig::OPUS m)
    target_link_libraries(pxsys_${_test}_test PRIVATE pxa_adapters_image_posix)
    if(PXSYS_BUILD_TESTS OR BUILD_TESTING)
        if(_test STREQUAL "ime" AND PXA_TEST_IME_PACKAGE AND PXA_TEST_IME_SIGNING_KEY)
            add_test(NAME pxsys_ime_app_test COMMAND bash
                "${CMAKE_CURRENT_LIST_DIR}/../../tools/package/test_cpp_ime_app.sh"
                $<TARGET_FILE:pxsys_ime_test> "${PXA_TEST_IME_PACKAGE}" "${PXA_TEST_IME_SIGNING_KEY}")
            # Includes a cold C++/AOT build, 14 display profiles, and all six
            # rejected-installation variants. Each profile retains its own 15 s
            # assertion; allow the complete matrix to finish before CTest kills it.
            set_tests_properties(pxsys_ime_app_test PROPERTIES TIMEOUT 900)
        elseif(_test STREQUAL "audio")
            add_test(NAME pxsys_audio_test COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_LIST_DIR}/../../tools/package/test_audio_backend.py"
                $<TARGET_FILE:pxsys_audio_test>
                "${CMAKE_CURRENT_LIST_DIR}/tests/audio-assets")
        elseif(_test STREQUAL "audio_sdk")
            add_test(NAME pxsys_audio_sdk_test COMMAND bash
                "${CMAKE_CURRENT_LIST_DIR}/../../tools/package/test_cpp_audio.sh"
                $<TARGET_FILE:pxsys_audio_sdk_test>)
            set_tests_properties(pxsys_audio_sdk_test PROPERTIES TIMEOUT 300)
        elseif(_test STREQUAL "i18n_app")
            add_test(NAME pxsys_i18n_app_test COMMAND bash
                "${CMAKE_CURRENT_LIST_DIR}/../../tools/package/test_cpp_i18n_app.sh"
                $<TARGET_FILE:pxsys_i18n_app_test>)
            set_tests_properties(pxsys_i18n_app_test PROPERTIES TIMEOUT 300)
        elseif(_test STREQUAL "sdk_patterns")
            add_test(NAME pxsys_sdk_patterns_test COMMAND bash
                "${CMAKE_CURRENT_LIST_DIR}/../../tools/package/test_cpp_sdk_patterns.sh"
                $<TARGET_FILE:pxsys_sdk_patterns_test>)
            set_tests_properties(pxsys_sdk_patterns_test PROPERTIES TIMEOUT 300)
        elseif(_test STREQUAL "declarative_ui")
            add_test(NAME pxsys_declarative_ui_test COMMAND bash
                "${CMAKE_CURRENT_LIST_DIR}/../../tools/package/test_cpp_declarative_ui.sh"
                $<TARGET_FILE:pxsys_declarative_ui_test>)
            set_tests_properties(pxsys_declarative_ui_test PROPERTIES TIMEOUT 300)
        elseif(_test STREQUAL "cpp_service_safety")
            add_test(NAME pxsys_cpp_service_safety_test COMMAND bash
                "${CMAKE_CURRENT_LIST_DIR}/../../tools/package/test_cpp_service_safety.sh"
                "${CMAKE_CURRENT_BINARY_DIR}")
            set_tests_properties(pxsys_cpp_service_safety_test PROPERTIES TIMEOUT 420)
        elseif(_test STREQUAL "resource_budget")
            add_test(NAME pxsys_resource_budget_test COMMAND pxsys_resource_budget_test)
        elseif(_test STREQUAL "resource_app")
            add_test(NAME pxsys_resource_app_test COMMAND bash
                "${CMAKE_CURRENT_LIST_DIR}/../../tools/package/test_resource_app.sh"
                $<TARGET_FILE:pxsys_resource_app_test>)
            set_tests_properties(pxsys_resource_app_test PROPERTIES TIMEOUT 300)
        elseif(_test STREQUAL "raster")
            add_test(NAME pxsys_raster_test COMMAND pxsys_raster_test)
        endif()
    endif()
endforeach()

set(PXSYS_RASTER_BASELINE_SOURCE "" CACHE FILEPATH
    "Saved product_runner.c used for the pre-refactor raster benchmark")
set(PXSYS_RASTER_BASELINE_KERNEL "" CACHE FILEPATH
    "Saved raster.c including the pre-refactor validator, for baseline timing")
add_executable(pxsys_app_matrix_test EXCLUDE_FROM_ALL
    tests/app_matrix_test.c desktop_net.c pxadb_control.c)
pxsys_apply_wamr_metadata(pxsys_app_matrix_test)
target_compile_definitions(pxsys_app_matrix_test PRIVATE
    PXSYS_DESKTOP_TEXT_FONT="${PXSYS_DESKTOP_TEXT_FONT}")
target_link_libraries(pxsys_app_matrix_test PRIVATE
    pxsys::core pxa::pxa pxa_adapters_openssl pxa_adapters_posix pxa_adapters_lvgl
    pxa_adapters_image_posix
    pxa_adapters_wamr lvgl SDL2::SDL2 PNG::PNG CURL::libcurl Threads::Threads
    PkgConfig::VORBISFILE PkgConfig::OPUSFILE PkgConfig::OPUS m)
if(PXSYS_BUILD_TESTS OR BUILD_TESTING)
    set_target_properties(pxsys_app_matrix_test PROPERTIES EXCLUDE_FROM_ALL FALSE)
    add_test(NAME pxsys_embedded_main_loop_test COMMAND bash
        "${CMAKE_CURRENT_LIST_DIR}/../../tools/package/test_embedded_main_loop.sh"
        $<TARGET_FILE:pxsys_app_matrix_test>)
    set_tests_properties(pxsys_embedded_main_loop_test PROPERTIES TIMEOUT 120)
endif()
foreach(_bench current baseline)
    if(_bench STREQUAL "baseline" AND NOT PXSYS_RASTER_BASELINE_SOURCE)
        continue()
    endif()
    add_executable(pxsys_raster_bench_${_bench} EXCLUDE_FROM_ALL
        tests/raster_benchmark.c desktop_net.c pxadb_control.c)
    pxsys_apply_wamr_metadata(pxsys_raster_bench_${_bench})
    target_include_directories(pxsys_raster_bench_${_bench} PRIVATE
        "${CMAKE_CURRENT_LIST_DIR}")
    target_compile_definitions(pxsys_raster_bench_${_bench} PRIVATE
        PXSYS_DESKTOP_TEXT_FONT="${PXSYS_DESKTOP_TEXT_FONT}")
    if(_bench STREQUAL "baseline")
        target_compile_definitions(pxsys_raster_bench_${_bench} PRIVATE
            PXA_BENCH_RUNNER="${PXSYS_RASTER_BASELINE_SOURCE}")
        if(PXSYS_RASTER_BASELINE_KERNEL)
            # Override the archive's raster object so dependency collection
            # and other validator changes are measured only in the new path.
            target_sources(pxsys_raster_bench_${_bench} PRIVATE
                "${PXSYS_RASTER_BASELINE_KERNEL}")
        endif()
    endif()
    target_link_libraries(pxsys_raster_bench_${_bench} PRIVATE
        pxsys::core pxa::pxa pxa_adapters_openssl pxa_adapters_posix pxa_adapters_lvgl
        pxa_adapters_wamr lvgl SDL2::SDL2 PNG::PNG CURL::libcurl Threads::Threads
        PkgConfig::VORBISFILE PkgConfig::OPUSFILE PkgConfig::OPUS m)
    target_link_libraries(pxsys_raster_bench_${_bench} PRIVATE pxa_adapters_image_posix)
endforeach()

target_link_libraries(pxsys_product_simulator PRIVATE pxa_adapters_image_posix)
target_link_libraries(pxsys_desktop_simulator PRIVATE pxa_adapters_image_posix)

# Optional native Host composition supplied by the embedding workspace.
set(PXSYS_DESKTOP_HOST_EXTENSIONS_DIR "" CACHE PATH "Native Host extension provider")
if(PXSYS_DESKTOP_HOST_EXTENSIONS_DIR)
    set(PXSYS_DESKTOP_HOST_EXTENSION_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
    add_subdirectory("${PXSYS_DESKTOP_HOST_EXTENSIONS_DIR}" host-extensions)
    if(NOT TARGET pxsys_desktop_host_extensions)
        message(FATAL_ERROR "Host extension provider must define pxsys_desktop_host_extensions")
    endif()
    foreach(product pxsys_desktop_simulator pxsys_product_simulator)
        target_link_libraries(${product} PRIVATE pxsys_desktop_host_extensions)
        target_compile_definitions(${product} PRIVATE PXSYS_DESKTOP_HOST_EXTENSIONS=1)
    endforeach()
endif()

# Consumers embedding desktop_net.c need the same native provider as the
# product runner. The POSIX adapter owns its implementation once for all users.
if(NOT WIN32)
    foreach(_pxa_lan_target pxsys_desktop_socket_test pxsys_desktop_net_headers_test pxsys_desktop_http_stream_test)
        if(TARGET ${_pxa_lan_target})
            target_link_libraries(${_pxa_lan_target} PRIVATE pxa::adapters_posix)
        endif()
    endforeach()
endif()
