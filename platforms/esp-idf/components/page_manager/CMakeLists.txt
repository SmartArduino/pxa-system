include("${CMAKE_CURRENT_LIST_DIR}/../../../../cmake/PxaSystemSources.cmake")

idf_component_register(
    SRCS ${PXSYS_LVGL_PAGE_MANAGER_SOURCES}
    INCLUDE_DIRS "${PXSYS_ROOT}/ui/backends/lvgl/page_manager/include"
    REQUIRES lvgl)
