# The IDF component and the host simulator must compile the same generated files.
function(ms_ui_assets dest)
    set(ui_root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
    find_program(MS_UI_NODE NAMES node REQUIRED)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${ui_root}/theme.js" "${ui_root}/generate.cjs")
    execute_process(COMMAND "${MS_UI_NODE}" "${ui_root}/generate.cjs" "${dest}"
                    RESULT_VARIABLE status)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "Cannot generate ms_ui assets. Run make tools at the repository root.")
    endif()
endfunction()
