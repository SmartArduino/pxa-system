set(consumer "${SYSTEM_BUILD_DIR}/installed-package-test")
if(TEST_CONFIG)
    set(config --config "${TEST_CONFIG}")
endif()

function(run)
    execute_process(COMMAND ${ARGV} RESULT_VARIABLE status)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "Installed CMake package test failed: ${ARGV}")
    endif()
endfunction()

run("${CMAKE_COMMAND}" --install "${SYSTEM_BUILD_DIR}"
    --prefix "${consumer}/prefix" ${config})
run("${CMAKE_COMMAND}" -S "${CMAKE_CURRENT_LIST_DIR}/installed_package"
    -B "${consumer}/build" "-DCMAKE_PREFIX_PATH=${consumer}/prefix")
run("${CMAKE_COMMAND}" --build "${consumer}/build" ${config})
