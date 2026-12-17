include("${CMAKE_CURRENT_LIST_DIR}/../../../../cmake/PxaSystemSources.cmake")

idf_component_register(
    SRCS ${PXSYS_CORE_SOURCES}
    INCLUDE_DIRS "${PXSYS_ROOT}/system/core/include")
