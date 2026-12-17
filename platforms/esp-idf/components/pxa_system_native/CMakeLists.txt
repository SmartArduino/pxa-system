include("${CMAKE_CURRENT_LIST_DIR}/../../../../cmake/PxaSystemSources.cmake")

idf_component_register(
    SRCS ${PXSYS_NATIVE_SOURCES}
    INCLUDE_DIRS "${PXSYS_ROOT}/system/runtimes/native/include"
    REQUIRES pxa_system_core)
