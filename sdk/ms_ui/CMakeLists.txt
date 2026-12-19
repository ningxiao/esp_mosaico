set(assets "${CMAKE_CURRENT_BINARY_DIR}/generated")
if(NOT CMAKE_SCRIPT_MODE_FILE)
    include(assets.cmake)
    ms_ui_assets("${assets}")
endif()
idf_component_register(SRCS "ms_ui.c" "${assets}/ms_ui_assets.c"
                       INCLUDE_DIRS "include" "${assets}" REQUIRES lvgl)
