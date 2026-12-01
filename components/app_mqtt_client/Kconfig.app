menu "MQTT Client"

    config APP_MC_USE_MTLS
        bool "Enable MQTT mutual TLS"
        default n
        help
            Enable certificate-based client authentication for MQTT over TLS.
            When enabled, certs/client.crt and certs/client.key must exist
            in this component's directory. Both files are embedded in the
            firmware and used to authenticate the device to the broker.
            When disabled, no client certificate or private key is required.
            In both modes, the configured broker CA certificate is used
            to verify the broker's identity.

    config APP_MC_QOS
        int "MQTT QoS level"
        range 0 2
        default 0
        help
            MQTT Quality of Service (QoS) levels:
            QoS 0: At Most Once (Fire and Forget)
            QoS 1: At Least Once
            QoS 2: Exactly Once
            Note, that AWS IoT Core supports MQTT QoS 0 and QoS 1 only.

    config APP_MC_CLIENT_ID
        string "MQTT Client ID"
        default "001-esp32s3"
        help
            ID the client advertises to the broker.
            Must be 1..23 chars.

    config APP_MC_TOPIC_LEVEL_BME280
        string "Final MQTT topic level for BME280 sensor"
        default "01-bme280"
        help
            Used to compound topic name like "devices/001-esp32s3/01-bme280".
            Must be 1..32 chars

    config APP_MC_TOPIC_LEVEL_DS18B20
        string "Final MQTT topic level for DS18B20 sensor"
        default "02-ds18b20"
        help
            Used to compound topic name like "devices/001-esp32s3/02-ds18b20".
            Must be 1..32 chars

    config APP_MC_TOPIC_LEVEL_TL136
        string "Final MQTT topic level for TL136 sensor"
        default "03-tl136"
        help
            Used to compound topic name like e.g."devices/001-esp32s3/03-tl136".
            Must be 1..32 chars

    config APP_MC_LOG_LEVEL
        int "Log level override"
        range -1 5
        default -1
        help
            -1=use APP_GLOBAL_LOG_LEVEL, 0=NONE..5=VERBOSE

endmenu
