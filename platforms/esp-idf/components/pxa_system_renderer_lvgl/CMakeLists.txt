include("${CMAKE_CURRENT_LIST_DIR}/../../../../cmake/PxaSystemSources.cmake")

idf_component_register(
    SRCS ${PXSYS_LVGL_RENDERER_SOURCES}
    INCLUDE_DIRS "${PXSYS_ROOT}/ui/renderers/lvgl/include"
    REQUIRES pxa_system_core lvgl)
