#include "https_srv_internal.hpp"

namespace app::https
{
    esp_err_t uriHandlerGetStatus(httpd_req_t *req)
    {
        if (nullptr == req)
        {
            return ESP_ERR_INVALID_ARG;
        }

        ESP_LOGD(TAG, "GET /status received, content_len=%zu", req->content_len);
        ESP_RETURN_ON_ERROR(checkBasicAuth(req), TAG, "Authorization failed");

        auto *server = static_cast<HttpsServer *>(req->user_ctx);

        app::sm::SystemStatus systemStatus;
        server->getStateMachine().getSnapshot(systemStatus);
        const auto &wifiStatus      = systemStatus.wifi;
        const auto &otaStatus       = systemStatus.ota;
        const auto &mqttStatus      = systemStatus.mqtt;
        const auto &sntpStatus      = systemStatus.sntp;
        const auto &deviceMgrStatus = systemStatus.devices;
        const auto &bme280Status    = systemStatus.bme280;
        const auto &ds18b20Status   = systemStatus.ds18b20;
        const auto &tl136Status     = systemStatus.tl136;

        app::cfg::AppConfig appConfig;
        server->getConfigStore().getSnapshot(appConfig);
        const auto &wifiCfg      = appConfig.wifiMgrSta;
        const auto &otaCfg       = appConfig.otaMgr;
        const auto &mqttCfg      = appConfig.mqttClt;
        const auto &sntpCfg      = appConfig.sntpClt;
        const auto &deviceMgrCfg = appConfig.deviceMgr;
        const auto &bme280Cfg    = appConfig.bme280;
        const auto &ds18b20Cfg   = appConfig.ds18b20;
        const auto &tl136Cfg     = appConfig.tl136;

        const JsonText firmwVersEsc    = app::cfg::FIRMWARE_VERSION;
        const JsonText firmwBuildEsc   = std::string(app::cfg::BUILD_DATE) + " " + app::cfg::BUILD_TIME;
        const JsonText firmwTargetEsc  = app::cfg::IDF_TARGET;
        const JsonText firmwIdfVersEsc = app::cfg::ESP_IDF_VERSION_STR;

        const char *staConnectedStr   = wifiStatus.sta_connected ? "true" : "false";
        const JsonText wifiSsidEsc    = wifiStatus.ssid;
        const char *wifiHasIpStr      = wifiStatus.sta_has_ip ? "true" : "false";
        const JsonText wifiIpEsc      = wifiStatus.sta_ip;
        const JsonText cfgWifiSsidEsc = wifiCfg.ssid;

        const JsonText otaStateEsc     = otaStateToString(otaStatus.state);
        const JsonText otaErrStatusEsc = espErrorToString(otaStatus.error_status);
        const JsonText otaUrlEsc       = otaCfg.url;
        const JsonText otaCertEsc      = otaCfg.server_cert;

        const JsonText mqttStateEsc        = mqttStateToString(mqttStatus.state);
        const JsonText mqttUriEsc          = mqttCfg.uri;
        const JsonText mqttCertEsc         = mqttCfg.broker_cert;
        const char *mqttUseMtlsStr         = mqttCfg.useMTLS ? "true" : "false";
        const JsonText mqttClientIdEsc     = mqttCfg.clientID;
        const std::string mqttTopicPrefix  = std::string("devices/") + mqttCfg.clientID + "/";
        const JsonText mqttBme280TopicEsc  = mqttTopicPrefix + mqttCfg.topicLevelBme280;
        const JsonText mqttDs18b20TopicEsc = mqttTopicPrefix + mqttCfg.topicLevelDs18b20;
        const JsonText mqttTl136TopicEsc   = mqttTopicPrefix + mqttCfg.topicLevelTl136;

        const JsonText sntpStateEsc     = sntpStateToString(sntpStatus.state);
        const char *sntpValidStr        = sntpStatus.is_time_valid ? "true" : "false";
        const JsonText sntpErrStatusEsc = espErrorToString(sntpStatus.error_status);
        const char *sntpEnabledStr      = sntpCfg.sntp_enabled ? "true" : "false";
        const char *sntpDhcpStr         = sntpCfg.server_from_dhcp ? "true" : "false";
        const JsonText sntpServer1Esc   = sntpCfg.static_sntp_server[0];
        const JsonText sntpServer2Esc   = sntpCfg.static_sntp_server[1];

        const char *bme280EnabledStr  = deviceMgrCfg.hasFlag(app::dm::DeviceID::I2C_BME280) ? "true" : "false";
        const char *bme280ActiveStr   = deviceMgrStatus.hasFlag(app::dm::DeviceID::I2C_BME280) ? "true" : "false";
        const char *ds18b20EnabledStr = deviceMgrCfg.hasFlag(app::dm::DeviceID::ONEWIRE_DS18B20) ? "true" : "false";
        const char *ds18b20ActiveStr  = deviceMgrStatus.hasFlag(app::dm::DeviceID::ONEWIRE_DS18B20) ? "true" : "false";
        const char *tl136EnabledStr   = deviceMgrCfg.hasFlag(app::dm::DeviceID::MODBUS_TL136) ? "true" : "false";
        const char *tl136ActiveStr    = deviceMgrStatus.hasFlag(app::dm::DeviceID::MODBUS_TL136) ? "true" : "false";

        const char *bme280ValidStr  = bme280Status.sample_time_valid ? "true" : "false";
        const char *ds18b20ValidStr = ds18b20Status.sample_time_valid ? "true" : "false";
        const char *tl136ValidStr   = tl136Status.sample_time_valid ? "true" : "false";

        static constexpr char STATUS_JSON_FMT[] =
            "{\n"
            "  \"firmware\": {\n"
            "    \"version\": \"%s\",\n"
            "    \"build_date_time\": \"%s\",\n"
            "    \"idf_target\": \"%s\",\n"
            "    \"esp_idf_version\": \"%s\"\n"
            "  },\n"
            "  \"wifi_status\": {\n"
            "    \"sta_connected\": %s,\n"
            "    \"ssid\": \"%s\",\n"
            "    \"last_error\": %" PRIu32 ",\n"
            "    \"sta_has_ip\": %s,\n"
            "    \"sta_ip\": \"%s\",\n"
            "    \"rssi\": %" PRId8 "\n"
            "  },\n"
            "  \"wifi\": {\n"
            "    \"ssid\": \"%s\"\n"
            "  },\n"
            "  \"ota_status\": {\n"
            "    \"state\": \"%s\",\n"
            "    \"error_status\": \"%s\"\n"
            "  },\n"
            "  \"ota\": {\n"
            "    \"url\": \"%s\",\n"
            "    \"server_cert\": \"%s\"\n"
            "  },\n"
            "  \"mqtt_status\": {\n"
            "    \"state\": \"%s\",\n"
            "    \"last_publish_us\": %" PRId64 "\n"
            "  },\n"
            "  \"mqtt\": {\n"
            "    \"uri\": \"%s\",\n"
            "    \"broker_cert\": \"%s\",\n"
            "    \"use_mtls\": %s,\n"
            "    \"qos\": %" PRIu8 ",\n"
            "    \"client_id\": \"%s\",\n"
            "    \"topic_bme280\": \"%s\",\n"
            "    \"topic_ds18b20\": \"%s\",\n"
            "    \"topic_tl136\": \"%s\"\n"
            "  },\n"
            "  \"sntp_status\": {\n"
            "    \"state\": \"%s\",\n"
            "    \"is_time_valid\": %s,\n"
            "    \"last_sync_utc_us\": %" PRIu64 ",\n"
            "    \"error_status\": \"%s\"\n"
            "  },\n"
            "  \"sntp\": {\n"
            "    \"sntp_enabled\": %s,\n"
            "    \"server_from_dhcp\": %s,\n"
            "    \"static_server_1\": \"%s\",\n"
            "    \"static_server_2\": \"%s\"\n"
            "  },\n"
            "  \"devices\": {\n"
            "    \"bme280_enabled\": %s,\n"
            "    \"bme280_active\": %s,\n"
            "    \"ds18b20_enabled\": %s,\n"
            "    \"ds18b20_active\": %s,\n"
            "    \"tl136_enabled\": %s,\n"
            "    \"tl136_active\": %s\n"
            "  },\n"
            "  \"bme280_status\": {\n"
            "    \"temp_degCx100\": %" PRId32 ",\n"
            "    \"press_PaQ24d8\": %" PRIu32 ",\n"
            "    \"hum_RhQ22d10\": %" PRIu32 ",\n"
            "    \"sample_time_utc_us\": %" PRIu64 ",\n"
            "    \"sample_time_valid\": %s,\n"
            "    \"error_status\": %d\n"
            "  },\n"
            "  \"bme280\": {\n"
            "    \"device_address\": %" PRIu16 ",\n"
            "    \"probe_interval_ms\": %" PRIu32 ",\n"
            "    \"osrs_t\": %" PRIu8 ",\n"
            "    \"osrs_p\": %" PRIu8 ",\n"
            "    \"osrs_h\": %" PRIu8 "\n"
            "  },\n"
            "  \"ds18b20_status\": {\n"
            "    \"temp_degCx100\": %" PRId32 ",\n"
            "    \"sample_time_utc_us\": %" PRIu64 ",\n"
            "    \"sample_time_valid\": %s,\n"
            "    \"error_status\": %d\n"
            "  },\n"
            "  \"ds18b20\": {\n"
            "    \"address\": \"0x%016" PRIX64 "\",\n"
            "    \"probe_interval_ms\": %" PRIu32 "\n"
            "  },\n"
            "  \"tl136_status\": {\n"
            "    \"current_mAx100\": %" PRIu16 ",\n"
            "    \"water_level_mm\": %" PRIu16 ",\n"
            "    \"sample_time_utc_us\": %" PRIu64 ",\n"
            "    \"sample_time_valid\": %s,\n"
            "    \"error_status\": %d\n"
            "  },\n"
            "  \"tl136\": {\n"
            "    \"ai_converter_address\": %" PRIu8 ",\n"
            "    \"ai_converter_channel\": %" PRIu8 ",\n"
            "    \"ai_converter_calibration\": %" PRIu16 ",\n"
            "    \"probe_interval_ms\": %" PRIu32 ",\n"
            "    \"full_scale_water_level_mm\": %" PRIu16 "\n"
            "  }\n"
            "}\n";

        int len = snprintf(nullptr, 0, STATUS_JSON_FMT,
                           firmwVersEsc.c_str(),
                           firmwBuildEsc.c_str(),
                           firmwTargetEsc.c_str(),
                           firmwIdfVersEsc.c_str(),
                           staConnectedStr,
                           wifiSsidEsc.c_str(),
                           wifiStatus.last_disconnect_reason,
                           wifiHasIpStr,
                           wifiIpEsc.c_str(),
                           wifiStatus.rssi,
                           cfgWifiSsidEsc.c_str(),
                           otaStateEsc.c_str(),
                           otaErrStatusEsc.c_str(),
                           otaUrlEsc.c_str(),
                           otaCertEsc.c_str(),
                           mqttStateEsc.c_str(),
                           mqttStatus.last_publish_us,
                           mqttUriEsc.c_str(),
                           mqttCertEsc.c_str(),
                           mqttUseMtlsStr,
                           mqttCfg.qos,
                           mqttClientIdEsc.c_str(),
                           mqttBme280TopicEsc.c_str(),
                           mqttDs18b20TopicEsc.c_str(),
                           mqttTl136TopicEsc.c_str(),
                           sntpStateEsc.c_str(),
                           sntpValidStr,
                           sntpStatus.last_sync_utc_us,
                           sntpErrStatusEsc.c_str(),
                           sntpEnabledStr,
                           sntpDhcpStr,
                           sntpServer1Esc.c_str(),
                           sntpServer2Esc.c_str(),
                           bme280EnabledStr,
                           bme280ActiveStr,
                           ds18b20EnabledStr,
                           ds18b20ActiveStr,
                           tl136EnabledStr,
                           tl136ActiveStr,
                           bme280Status.data.temp_degCx100,
                           bme280Status.data.press_PaQ24d8,
                           bme280Status.data.hum_RhQ22d10,
                           bme280Status.sample_time_utc_us,
                           bme280ValidStr,
                           bme280Status.error_status,
                           bme280Cfg.device_address,
                           bme280Cfg.probe_interval_ms,
                           (uint8_t)bme280Cfg.osrs_t,
                           (uint8_t)bme280Cfg.osrs_p,
                           (uint8_t)bme280Cfg.osrs_h,
                           ds18b20Status.data.temp_degCx100,
                           ds18b20Status.sample_time_utc_us,
                           ds18b20ValidStr,
                           ds18b20Status.error_status,
                           ds18b20Cfg.address,
                           ds18b20Cfg.probe_interval_ms,
                           tl136Status.data.current_mAx100,
                           tl136Status.data.water_level_mm,
                           tl136Status.sample_time_utc_us,
                           tl136ValidStr,
                           tl136Status.error_status,
                           tl136Cfg.ai_converter_address,
                           tl136Cfg.ai_converter_channel,
                           tl136Cfg.ai_converter_calibration,
                           tl136Cfg.probe_interval_ms,
                           tl136Cfg.full_scale_water_level_mm);
        if (0 > len)
        {
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                "JSON formatter failed");
            return ESP_FAIL;
        }

        auto buf = std::make_unique<char[]>(len + 1);

        snprintf(buf.get(), len + 1, STATUS_JSON_FMT,
                 firmwVersEsc.c_str(),
                 firmwBuildEsc.c_str(),
                 firmwTargetEsc.c_str(),
                 firmwIdfVersEsc.c_str(),
                 staConnectedStr,
                 wifiSsidEsc.c_str(),
                 wifiStatus.last_disconnect_reason,
                 wifiHasIpStr,
                 wifiIpEsc.c_str(),
                 wifiStatus.rssi,
                 cfgWifiSsidEsc.c_str(),
                 otaStateEsc.c_str(),
                 otaErrStatusEsc.c_str(),
                 otaUrlEsc.c_str(),
                 otaCertEsc.c_str(),
                 mqttStateEsc.c_str(),
                 mqttStatus.last_publish_us,
                 mqttUriEsc.c_str(),
                 mqttCertEsc.c_str(),
                 mqttUseMtlsStr,
                 mqttCfg.qos,
                 mqttClientIdEsc.c_str(),
                 mqttBme280TopicEsc.c_str(),
                 mqttDs18b20TopicEsc.c_str(),
                 mqttTl136TopicEsc.c_str(),
                 sntpStateEsc.c_str(),
                 sntpValidStr,
                 sntpStatus.last_sync_utc_us,
                 sntpErrStatusEsc.c_str(),
                 sntpEnabledStr,
                 sntpDhcpStr,
                 sntpServer1Esc.c_str(),
                 sntpServer2Esc.c_str(),
                 bme280EnabledStr,
                 bme280ActiveStr,
                 ds18b20EnabledStr,
                 ds18b20ActiveStr,
                 tl136EnabledStr,
                 tl136ActiveStr,
                 bme280Status.data.temp_degCx100,
                 bme280Status.data.press_PaQ24d8,
                 bme280Status.data.hum_RhQ22d10,
                 bme280Status.sample_time_utc_us,
                 bme280ValidStr,
                 bme280Status.error_status,
                 bme280Cfg.device_address,
                 bme280Cfg.probe_interval_ms,
                 (uint8_t)bme280Cfg.osrs_t,
                 (uint8_t)bme280Cfg.osrs_p,
                 (uint8_t)bme280Cfg.osrs_h,
                 ds18b20Status.data.temp_degCx100,
                 ds18b20Status.sample_time_utc_us,
                 ds18b20ValidStr,
                 ds18b20Status.error_status,
                 ds18b20Cfg.address,
                 ds18b20Cfg.probe_interval_ms,
                 tl136Status.data.current_mAx100,
                 tl136Status.data.water_level_mm,
                 tl136Status.sample_time_utc_us,
                 tl136ValidStr,
                 tl136Status.error_status,
                 tl136Cfg.ai_converter_address,
                 tl136Cfg.ai_converter_channel,
                 tl136Cfg.ai_converter_calibration,
                 tl136Cfg.probe_interval_ms,
                 tl136Cfg.full_scale_water_level_mm);

        httpd_resp_set_type(req, HTTPD_TYPE_JSON);
        return httpd_resp_send(req, buf.get(), len);
    }
}
