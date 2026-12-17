include("${CMAKE_CURRENT_LIST_DIR}/../../../../cmake/PxaSystemSources.cmake")

idf_component_register(
    SRCS ${PXSYS_PXA_RUNTIME_SOURCES}
    INCLUDE_DIRS "${PXSYS_ROOT}/system/runtimes/pxa/include"
    REQUIRES pxa pxa_system_core)
