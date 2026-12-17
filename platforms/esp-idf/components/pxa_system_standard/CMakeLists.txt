include("${CMAKE_CURRENT_LIST_DIR}/../../../../cmake/PxaSystemSources.cmake")

idf_component_register(
    SRCS ${PXSYS_STANDARD_SOURCES}
    INCLUDE_DIRS "${PXSYS_ROOT}/system/standard/include"
    REQUIRES pxa_system_core pxa_system_native)
