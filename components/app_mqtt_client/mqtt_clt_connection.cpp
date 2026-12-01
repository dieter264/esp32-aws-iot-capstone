#include "private_include/mqtt_clt_internal.hpp"

namespace app::mqtt
{
#ifdef CONFIG_APP_MC_USE_MTLS
    extern const unsigned char CLIENT_CERT_START[] asm("_binary_client_crt_start");
    extern const unsigned char CLIENT_CERT_END[] asm("_binary_client_crt_end");
    extern const unsigned char CLIENT_KEY_START[] asm("_binary_client_key_start");
    extern const unsigned char CLIENT_KEY_END[] asm("_binary_client_key_end");
#endif

    esp_err_t MqttClient::State::initEspMqttCfg()
    {
        app::mqtt::MqttClientConfig mqttCltCfg{};
        cfgStore_.getMqttClientConfig(mqttCltCfg);

        constexpr auto clt_id_len = strlen(CONFIG_APP_MC_CLIENT_ID);
        configASSERT((0u < clt_id_len) && (24u > clt_id_len));
        espMqttCfg_.credentials.client_id = CONFIG_APP_MC_CLIENT_ID;

#ifdef CONFIG_APP_MC_USE_MTLS
        auto clientCert    = reinterpret_cast<const char *>(CLIENT_CERT_START);
        auto clientCertLen = static_cast<size_t>(CLIENT_CERT_END - CLIENT_CERT_START);
        auto clientKey     = reinterpret_cast<const char *>(CLIENT_KEY_START);
        auto clientKeyLen  = static_cast<size_t>(CLIENT_KEY_END - CLIENT_KEY_START);

        espMqttCfg_.credentials.authentication.certificate     = clientCert;
        espMqttCfg_.credentials.authentication.certificate_len = clientCertLen;
        espMqttCfg_.credentials.authentication.key             = clientKey;
        espMqttCfg_.credentials.authentication.key_len         = clientKeyLen;
#endif

        espMqttCfg_.network.disable_auto_reconnect = false;
        espMqttCfg_.network.reconnect_timeout_ms   = 10000;

        static const char *TOPIC_FMT = "devices/%s/%s";
        snprintf(bme280Topic_, sizeof(bme280Topic_), TOPIC_FMT,
                 mqttCltCfg.clientID, mqttCltCfg.topicLevelBme280);
        snprintf(ds18b20Topic_, sizeof(ds18b20Topic_), TOPIC_FMT,
                 mqttCltCfg.clientID, mqttCltCfg.topicLevelDs18b20);
        snprintf(tl136Topic_, sizeof(tl136Topic_), TOPIC_FMT,
                 mqttCltCfg.clientID, mqttCltCfg.topicLevelTl136);

        return ESP_OK;
    }

    void MqttClient::State::finiEspMqttCfg()
    {
        espMqttCfg_ = {};
    }

    void MqttClient::State::mqttEventHandler(void *arg, esp_event_base_t,
                                             int32_t eventId, void *eventData)
    {
        auto *mqttClientState = static_cast<MqttClient::State *>(arg);
        mqttClientState->handleMqttEvent(eventId, eventData);
    }

    void MqttClient::State::handleMqttEvent(int32_t eventId, void *eventData)
    {
        ESP_LOGD(TAG, "Received MQTT event id=%d", eventId);

        switch (eventId)
        {
        case MQTT_EVENT_CONNECTED:
        {
            setMqttState(app::mqtt::MqttState::CONNECTED);
        }
        break;

        case MQTT_EVENT_DISCONNECTED:
        {
            setMqttState(app::mqtt::MqttState::DISCONNECTED);
        }
        break;

        case MQTT_EVENT_ERROR:
        {
            setMqttState(app::mqtt::MqttState::ERROR);
        }
        break;

        case MQTT_EVENT_PUBLISHED:
        {
            setMqttState(app::mqtt::MqttState::PUBLISHED);
        }
        break;

        default:
            ESP_LOGD(TAG, "Unhandled MQTT event=%d", eventId);
        }
    }

    void MqttClient::State::startClient()
    {
        if (!mqttEventHandlerRegistered_ || espMqttCltStarted_) return;

        auto ret = esp_mqtt_client_start(espMqttClt_);
        if (ESP_OK != ret)
        {
            ESP_LOGE(TAG, "Failed to start MQTT client: %s", esp_err_to_name(ret));
            setMqttState(app::mqtt::MqttState::ERROR);
            retryStartPending_ = true;
            return;
        }

        retryStartPending_ = false;
        espMqttCltStarted_ = true;
        ESP_LOGD(TAG, "MQTT client started");
        setMqttState(app::mqtt::MqttState::CONNECTING);
    }

    void MqttClient::State::stopClient()
    {
        if (!espMqttCltStarted_ || nullptr == espMqttClt_) return;

        const auto ret = esp_mqtt_client_stop(espMqttClt_);
        if (ESP_OK != ret)
        {
            ESP_LOGE(TAG, "Failed to stop MQTT client: %s", esp_err_to_name(ret));
        }

        espMqttCltStarted_ = false;
        ESP_LOGD(TAG, "MQTT client stopped");
        setMqttState(app::mqtt::MqttState::STOPPED);
    }

    void MqttClient::State::createAndStartClient()
    {
        if (espMqttCltStarted_) return;

        cfgStore_.getMqttClientConfig(lastUsedMqttCltCfg_);
        if (!isAppMqttConfigAvailable(lastUsedMqttCltCfg_))
        {
            app::mqtt::MqttClientStatus mqttStatus{};
            stateMachine_.getMqttStatus(mqttStatus);
            if (app::mqtt::MqttState::NOT_CONFIGURED != mqttStatus.state)
            {
                ESP_LOGI(TAG, "MQTT client not configured");
                setMqttState(app::mqtt::MqttState::NOT_CONFIGURED);
            }

            return;
        }

        espMqttCfg_.broker.address.uri              = lastUsedMqttCltCfg_.uri;
        espMqttCfg_.broker.verification.certificate = lastUsedMqttCltCfg_.broker_cert.c_str();

        espMqttClt_ = esp_mqtt_client_init(&espMqttCfg_);
        if (nullptr == espMqttClt_)
        {
            ESP_LOGE(TAG, "Failed to initialize MQTT client");
            setMqttState(app::mqtt::MqttState::ERROR);
            return;
        }

        auto ret = esp_mqtt_client_register_event(espMqttClt_, MQTT_EVENT_ANY, mqttEventHandler, this);
        if (ESP_OK != ret)
        {
            ESP_LOGE(TAG, "Failed to register MQTT event handler: %s", esp_err_to_name(ret));
            stopAndDestroyClient();
            setMqttState(app::mqtt::MqttState::ERROR);
            return;
        }

        ESP_LOGD(TAG, "MQTT client initialized");
        mqttEventHandlerRegistered_ = true;

        app::wm::WifiStatus wifiStatus{};
        stateMachine_.getWifiStatus(wifiStatus);
        if (wifiStatus.sta_has_ip)
        {
            startClient();
        }
    }

    void MqttClient::State::stopAndDestroyClient()
    {
        if (nullptr == espMqttClt_) return;

        stopClient();

        if (mqttEventHandlerRegistered_)
        {
            auto ret = esp_mqtt_client_unregister_event(espMqttClt_, MQTT_EVENT_ANY, mqttEventHandler);
            if (ESP_OK != ret)
            {
                ESP_LOGE(TAG, "Failed to unregister MQTT event handler: %s", esp_err_to_name(ret));
            }
        }

        auto ret = esp_mqtt_client_destroy(espMqttClt_);
        if (ESP_OK != ret)
        {
            ESP_LOGE(TAG, "Failed to destroy MQTT client");
        }

        mqttEventHandlerRegistered_ = false;
        retryStartPending_          = false;
        lastUsedMqttCltCfg_         = {};
        espMqttClt_                 = nullptr;
        ESP_LOGD(TAG, "MQTT client destroyed");
    }

    void MqttClient::State::publishLatestBme280Data()
    {
        app::mqtt::MqttClientStatus mqttStatus{};
        stateMachine_.getMqttStatus(mqttStatus);
        if (app::mqtt::MqttState::CONNECTED != mqttStatus.state)
        {
            return;
        }

        app::i2c::bme280::Bme280Status bme280{};
        stateMachine_.getBme280Status(bme280);

        static constexpr char BME280_JSON_FMT[] =
            "{"
            "\"data\":{"
            "\"temp_degCx100\":%" PRId32 ","
            "\"press_PaQ24d8\":%" PRIu32 ","
            "\"hum_RhQ22d10\":%" PRIu32
            "},"
            "\"sample_time_valid\":%s,"
            "\"sample_time_utc_us\":%" PRIu64 ","
            "\"error_status\":\"%s\""
            "}";

        const int payloadLen = snprintf(nullptr, 0,
                                        BME280_JSON_FMT,
                                        bme280.data.temp_degCx100,
                                        bme280.data.press_PaQ24d8,
                                        bme280.data.hum_RhQ22d10,
                                        bme280.sample_time_valid ? "true" : "false",
                                        bme280.sample_time_utc_us,
                                        esp_err_to_name(bme280.error_status));
        if (0 > payloadLen)
        {
            ESP_LOGE(TAG, "BME280 JSON formatter failed");
            return;
        }

        auto payload = std::make_unique<char[]>((size_t)payloadLen + 1U);

        const int writtenLen = snprintf(payload.get(), (size_t)payloadLen + 1U,
                                        BME280_JSON_FMT,
                                        bme280.data.temp_degCx100,
                                        bme280.data.press_PaQ24d8,
                                        bme280.data.hum_RhQ22d10,
                                        bme280.sample_time_valid ? "true" : "false",
                                        bme280.sample_time_utc_us,
                                        esp_err_to_name(bme280.error_status));

        if (writtenLen != payloadLen)
        {
            ESP_LOGE(TAG, "BME280 JSON buffer failed");
            return;
        }

        ESP_LOGI(TAG, "BME280 MQTT payload: %s", payload.get());
        publishLatest(bme280Topic_, payload.get(), payloadLen);
    }

    void MqttClient::State::publishLatestDs18b20Data()
    {
        app::mqtt::MqttClientStatus mqttStatus{};
        stateMachine_.getMqttStatus(mqttStatus);
        if (app::mqtt::MqttState::CONNECTED != mqttStatus.state)
        {
            return;
        }

        app::onewire::ds18b20::Ds18b20Status ds18b20{};
        stateMachine_.getDs18b20Status(ds18b20);

        static constexpr char DS18B20_JSON_FMT[] =
            "{"
            "\"data\":{"
            "\"temp_degCx100\":%" PRId32
            "},"
            "\"sample_time_valid\":%s,"
            "\"sample_time_utc_us\":%" PRIu64 ","
            "\"error_status\":\"%s\""
            "}";

        const int payloadLen = snprintf(nullptr, 0,
                                        DS18B20_JSON_FMT,
                                        ds18b20.data.temp_degCx100,
                                        ds18b20.sample_time_valid ? "true" : "false",
                                        ds18b20.sample_time_utc_us,
                                        esp_err_to_name(ds18b20.error_status));
        if (0 > payloadLen)
        {
            ESP_LOGE(TAG, "DS18B20 JSON formatter failed");
            return;
        }

        auto payload = std::make_unique<char[]>((size_t)payloadLen + 1U);

        const int writtenLen = snprintf(payload.get(), (size_t)payloadLen + 1U,
                                        DS18B20_JSON_FMT,
                                        ds18b20.data.temp_degCx100,
                                        ds18b20.sample_time_valid ? "true" : "false",
                                        ds18b20.sample_time_utc_us,
                                        esp_err_to_name(ds18b20.error_status));

        if (writtenLen != payloadLen)
        {
            ESP_LOGE(TAG, "DS18B20 JSON buffer failed");
            return;
        }

        ESP_LOGI(TAG, "DS18B20 MQTT payload: %s", payload.get());
        publishLatest(ds18b20Topic_, payload.get(), payloadLen);
    }

    void MqttClient::State::publishLatestTl136Data()
    {
        app::mqtt::MqttClientStatus mqttStatus{};
        stateMachine_.getMqttStatus(mqttStatus);
        if (app::mqtt::MqttState::CONNECTED != mqttStatus.state)
        {
            return;
        }

        app::modbus::tl136::Tl136Status tl136{};
        stateMachine_.getTl136Status(tl136);

        static constexpr char TL136_JSON_FMT[] =
            "{"
            "\"data\":{"
            "\"current_mAx100\":%" PRIu16 ","
            "\"water_level_mm\":%" PRIu16
            "},"
            "\"sample_time_valid\":%s,"
            "\"sample_time_utc_us\":%" PRIu64 ","
            "\"error_status\":\"%s\""
            "}";

        const int payloadLen = snprintf(nullptr, 0,
                                        TL136_JSON_FMT,
                                        tl136.data.current_mAx100,
                                        tl136.data.water_level_mm,
                                        tl136.sample_time_valid ? "true" : "false",
                                        tl136.sample_time_utc_us,
                                        esp_err_to_name(tl136.error_status));
        if (0 > payloadLen)
        {
            ESP_LOGE(TAG, "TL136 JSON formatter failed");
            return;
        }

        auto payload = std::make_unique<char[]>((size_t)payloadLen + 1U);

        const int writtenLen = snprintf(payload.get(), (size_t)payloadLen + 1U,
                                        TL136_JSON_FMT,
                                        tl136.data.current_mAx100,
                                        tl136.data.water_level_mm,
                                        tl136.sample_time_valid ? "true" : "false",
                                        tl136.sample_time_utc_us,
                                        esp_err_to_name(tl136.error_status));

        if (writtenLen != payloadLen)
        {
            ESP_LOGE(TAG, "TL136 JSON buffer failed");
            return;
        }

        ESP_LOGI(TAG, "TL136 MQTT payload: %s", payload.get());
        publishLatest(tl136Topic_, payload.get(), payloadLen);
    }

    void MqttClient::State::publishLatest(const char *topic,
                                          const char *payload,
                                          int payloadLen)
    {
        app::mqtt::MqttClientConfig mqttCltCfg{};
        cfgStore_.getMqttClientConfig(mqttCltCfg);

        auto ret = esp_mqtt_client_publish(espMqttClt_,
                                           topic,
                                           payload,
                                           payloadLen,
                                           mqttCltCfg.qos,
                                           0);
        if (0 > ret)
        {
            ESP_LOGW(TAG, "Failed to publish data of '%s'", topic);
            return;
        }

        setMqttState(app::mqtt::MqttState::PUBLISHED);
    }

    bool MqttClient::State::isAppMqttConfigAvailable(const MqttClientConfig &cfg)
    {
        return ('\0' != cfg.uri[0]) && (!cfg.broker_cert.empty());
    }

    void MqttClient::State::setMqttState(MqttState state)
    {
        stateMachine_.updateMqttStatus(
            [state](auto &mqttCltStatus)
            {
                if (app::mqtt::MqttState::PUBLISHED == state)
                {
                    mqttCltStatus.last_publish_us = esp_timer_get_time();
                }
                else
                {
                    mqttCltStatus.state = state;
                }
            });
    }
}
