include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PxaSystemSources.cmake")
include("${PXSYS_ROOT}/libpxa/cmake/pxaSources.cmake")
option(PXA_ENABLE_PERMISSIONS "Build permission policy, persistence and prompts" ON)

pxa_collect_sources(PXSYS_LIBPXA_SOURCES "${PXSYS_ROOT}/libpxa")
idf_component_register(
    SRCS
        ${PXSYS_LIBPXA_SOURCES}
        ${PXSYS_CORE_SOURCES}
        ${PXSYS_NATIVE_SOURCES}
        ${PXSYS_PXA_RUNTIME_SOURCES}
        ${PXSYS_STANDARD_SOURCES}
        ${PXSYS_REFERENCE_LAYOUT_SOURCES}
        ${PXSYS_HEADLESS_RENDERER_SOURCES}
    INCLUDE_DIRS
        ${PXSYS_PUBLIC_INCLUDE_DIRS}
        "${PXSYS_ROOT}/libpxa/include"
    PRIV_INCLUDE_DIRS "${PXSYS_ROOT}/libpxa/src")

# Check the resolved build after ESP-IDF's dependency scan, which only discovers
# available components. This also catches legacy path-based component entries.
set(pxsys_split_components
    pxa pxa_system_core pxa_system_native pxa_system_pxa pxa_system_standard
    pxa_system_reference_ui pxa_system_renderer_headless)
set(pxsys_split_module_dirs
    "${PXSYS_ROOT}/system/core"
    "${PXSYS_ROOT}/system/runtimes/native"
    "${PXSYS_ROOT}/system/runtimes/pxa"
    "${PXSYS_ROOT}/system/standard"
    "${PXSYS_ROOT}/ui/renderers/headless")
idf_build_get_property(pxsys_build_components BUILD_COMPONENTS)
foreach(pxsys_component IN LISTS pxsys_build_components)
    if(pxsys_component STREQUAL COMPONENT_NAME OR pxsys_component STREQUAL COMPONENT_ALIAS)
        continue()
    endif()
    string(REGEX REPLACE "^.*::" "" pxsys_component_name "${pxsys_component}")
    idf_component_get_property(pxsys_component_dir "${pxsys_component}" COMPONENT_DIR)
    if(pxsys_component_name IN_LIST pxsys_split_components OR
       pxsys_component_dir IN_LIST pxsys_split_module_dirs)
        message(FATAL_ERROR
            "The pxa-system aggregate ESP-IDF component overlaps '${pxsys_component}'. "
            "Choose the repository root or the split component entries in EXTRA_COMPONENT_DIRS.")
    endif()
endforeach()

target_compile_features(${COMPONENT_LIB} PUBLIC c_std_99)
target_compile_definitions(${COMPONENT_LIB} PUBLIC
    PXA_ENABLE_PERMISSIONS=$<BOOL:${PXA_ENABLE_PERMISSIONS}>)
