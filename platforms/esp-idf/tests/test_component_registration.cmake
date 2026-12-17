execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${CMAKE_CURRENT_LIST_DIR}/component_registration"
        -B "${TEST_BUILD_DIR}/components"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Component registration failed:\n${output}\n${error}")
endif()

foreach(overlap IN ITEMS pxa_system_core core pxa)
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -S "${CMAKE_CURRENT_LIST_DIR}/component_registration"
            -B "${TEST_BUILD_DIR}/overlap-${overlap}" "-DOVERLAP=${overlap}"
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(result EQUAL 0 OR NOT error MATCHES "component overlaps '${overlap}'")
        message(FATAL_ERROR "Expected aggregate conflict for ${overlap}:\n${output}\n${error}")
    endif()
endforeach()
