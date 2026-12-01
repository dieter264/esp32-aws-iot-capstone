idf_component_register(
    SRCS 
        "mqtt_client.cpp" 
        "mqtt_clt_task.cpp"
        "mqtt_clt_connection.cpp"
    INCLUDE_DIRS
        "include"
    PRIV_INCLUDE_DIRS
        "private_include"
    PRIV_REQUIRES
        esp_event
        esp_netif
        esp_timer
        mqtt
        app_cmn
        app_config_store
        app_state_machine
)

if(CONFIG_APP_MC_USE_MTLS)
    set(CERT_DIR "${CMAKE_CURRENT_LIST_DIR}/certs")
    set(CRT_FILE "${CERT_DIR}/client.crt")
    set(KEY_FILE "${CERT_DIR}/client.key")

    if(NOT EXISTS "${CRT_FILE}" OR NOT EXISTS "${KEY_FILE}")
        message(
            FATAL_ERROR
            "!!! MQTT client cert/key missing !!!"
            "  ${CRT_FILE}"
            "  ${KEY_FILE}"
            "See README for openssl commands."
        )
    endif()

    target_add_binary_data(${COMPONENT_LIB} "${CRT_FILE}" TEXT)
    target_add_binary_data(${COMPONENT_LIB} "${KEY_FILE}" TEXT)
endif()
