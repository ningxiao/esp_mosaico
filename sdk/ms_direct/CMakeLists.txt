if(EXISTS "${PROJECT_DIR}/usb-session.defaults")
    set(session_source ms_session_usb.c)
    set(session_requires esp_iris)
    if(PROJECT_DIR MATCHES "/\\.tools/daily/projects/christmas_ai$")
        list(APPEND session_source ms_vault.c)
        list(APPEND session_requires nvs_flash)
        set(device_vault ON)
    endif()
endif()
idf_component_register(
    SRCS "ms_station.c" "ms_client.c" "ms_wire.c" "ms_https.c" "ms_keypad.c" ${session_source}
    INCLUDE_DIRS "include"
    REQUIRES esp_common
    PRIV_REQUIRES app_config esp_wifi esp_event esp_netif esp_timer esp_http_client mbedtls ${session_requires})
if(session_source)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE MS_SESSION_USB=1)
endif()
if(device_vault)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE MS_DEVICE_VAULT=1)
endif()
