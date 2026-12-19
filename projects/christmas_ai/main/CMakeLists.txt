set(han_source "${CMAKE_CURRENT_BINARY_DIR}/snow_han.c")
set(hud_source "${CMAKE_CURRENT_BINARY_DIR}/snow_hud.c")
set(han_otf "${PROJECT_DIR}/managed_components/lvgl__lvgl/scripts/built_in_font/SourceHanSansSC-Normal.otf")
set(font_converter "${PROJECT_DIR}/../../node_modules/.bin/lv_font_conv")
if(NOT CMAKE_SCRIPT_MODE_FILE)
    set_source_files_properties("${han_source}" "${hud_source}" PROPERTIES GENERATED TRUE)
endif()
idf_component_register(
    SRCS "main.c" "video.c" "sound.c" "../core/theater.c" "../core/score.c"
         "../core/jiangnan.c" "../core/countdown.c" "${han_source}" "${hud_source}"
    INCLUDE_DIRS "../core" "."
    EMBED_TXTFILES "font-license.txt"
    PRIV_REQUIRES esp-mosaico-bsp ms_ui ms_direct esp_iris esp_mosaico_app_recovery
        nvs_flash esp_driver_jpeg esp_partition esp_timer esp_driver_gpio lvgl)
target_add_binary_data(${COMPONENT_LIB} "${PROJECT_DIR}/../../artifacts/media/jiangnan.rgb565" BINARY ALIGN 16)
if(EXISTS "${PROJECT_DIR}/usb-session.defaults")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE MS_SESSION_USB=1)
    if(PROJECT_DIR MATCHES "/\\.tools/session(-preview)?/projects/christmas_ai$")
        target_compile_definitions(${COMPONENT_LIB} PRIVATE MS_THEATRE_DIAGNOSTICS=1)
        if(MS_RIVER_PROBE AND PROJECT_DIR MATCHES "/session-preview/projects/christmas_ai$")
            target_compile_definitions(${COMPONENT_LIB} PRIVATE MS_RIVER_PROBE=1)
        endif()
    elseif(PROJECT_DIR MATCHES "/\\.tools/daily/projects/christmas_ai$")
        target_compile_definitions(${COMPONENT_LIB} PRIVATE MS_DEVICE_VAULT=1)
    endif()
endif()
add_custom_command(
    OUTPUT "${han_source}" "${hud_source}"
    COMMAND "${PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/font.py" "${font_converter}" "${han_otf}" "${han_source}" "${hud_source}"
    DEPENDS "font.py" "main.c" "pin_panel.h" "playback_meter.h" "../core/countdown.c" "${han_otf}" "${PROJECT_DIR}/../../package-lock.json"
    VERBATIM)

# Keep the storage-oriented build flags for the rest of the application.
set_source_files_properties("video.c" "../core/jiangnan.c" PROPERTIES COMPILE_OPTIONS "-O3")
