# The owned-section loader patch is already present in the prepared tree.
function(pxa_configure_wamr_loader target wamr_root)
    get_filename_component(system_root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    target_sources(${target} PRIVATE
        "${system_root}/libpxa/adapters/wamr/pxa_wamr_aot_reader.c")
    target_include_directories(${target} PRIVATE
        "${wamr_root}/core/iwasm/common"
        "${system_root}/libpxa/include"
        "${system_root}/libpxa/adapters/wamr"
        "${system_root}/libpxa/adapters/include")
endfunction()
