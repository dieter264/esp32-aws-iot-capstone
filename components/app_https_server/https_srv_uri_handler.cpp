#include "https_srv_internal.hpp"

namespace app::https
{
    extern const unsigned char CONFIG_HTML_START[] asm("_binary_config_html_start");
    extern const unsigned char CONFIG_HTML_END[] asm("_binary_config_html_end");

    esp_err_t uriHandlerGetConfig(httpd_req_t *req)
    {
        if (nullptr == req)
        {
            return ESP_ERR_INVALID_ARG;
        }

        ESP_LOGD(TAG, "GET /config received, content_len=%zu", req->content_len);
        ESP_RETURN_ON_ERROR(checkBasicAuth(req), TAG, "Authorization failed");

        httpd_resp_set_type(req, HTTPD_TYPE_TEXT);
        const char *configHtml     = reinterpret_cast<const char *>(CONFIG_HTML_START);
        const size_t configHtmlLen = CONFIG_HTML_END - CONFIG_HTML_START;
        return httpd_resp_send(req, configHtml, configHtmlLen);
    }

    esp_err_t uriHandlerPostConfig(httpd_req_t *req)
    {
        if (nullptr == req)
        {
            return ESP_ERR_INVALID_ARG;
        }

        ESP_LOGD(TAG, "POST /config received, content_len=%zu", req->content_len);
        ESP_RETURN_ON_ERROR(checkBasicAuth(req), TAG, "Authorization failed");

        if (req->content_len > 8192)
        {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                                "Invalid content length");
            return ESP_FAIL;
        }

        auto body = std::make_unique<char[]>(req->content_len + 1U);
        if (ESP_OK != readRequestBody(req, body.get()))
        {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                                "Body read failed");
            return ESP_FAIL;
        }

        ConfigFormData form;
        if (!parseUrlEncodedForm(body.get(), form))
        {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                                "Form parse failed");
            return ESP_FAIL;
        }

        auto *server = static_cast<HttpsServer *>(req->user_ctx);
        app::cfg::AppConfig appCfg;
        server->getConfigStore().getSnapshot(appCfg);

        applyFormToConfig(form, appCfg);

        if (ESP_OK != server->getConfigStore().update(appCfg))
        {
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                "Config update failed");
            return ESP_FAIL;
        }

        auto &stateMachine = server->getStateMachine();
        if (ESP_OK != stateMachine.postEvent(app::sm::APP_EVENT,
                                             app::sm::APP_EVENT_CONFIG_UPDATE))
        {
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                "Posting event 'config update' failed");
            return ESP_FAIL;
        }

        httpd_resp_set_status(req, "303 See Other");
        httpd_resp_set_hdr(req, "Location", "/config");
        return httpd_resp_send(req, nullptr, 0);
    }

    esp_err_t uriHandlerPostOtaStart(httpd_req_t *req)
    {
        if (nullptr == req)
        {
            return ESP_ERR_INVALID_ARG;
        }

        ESP_LOGD(TAG, "POST /ota/start received, content_len=%zu", req->content_len);
        ESP_RETURN_ON_ERROR(checkBasicAuth(req), TAG, "Authorization failed");

        if (req->content_len > 4096)
        {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                                "Invalid content length");
            return ESP_FAIL;
        }

        auto body = std::make_unique<char[]>(req->content_len + 1U);
        if (ESP_OK != readRequestBody(req, body.get()))
        {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                                "Body read failed");
            return ESP_FAIL;
        }

        ConfigFormData form;
        if (!parseUrlEncodedForm(body.get(), form))
        {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                                "Form parse failed");
            return ESP_FAIL;
        }

        auto &server       = *static_cast<HttpsServer *>(req->user_ctx);
        auto &cfgStore     = server.getConfigStore();
        auto &stateMachine = server.getStateMachine();

        app::cfg::AppConfig appCfg;
        cfgStore.getSnapshot(appCfg);
        const auto &otaCfg = appCfg.otaMgr;

        applyFormToConfig(form, appCfg);

        if ('\0' == otaCfg.url[0])
        {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "OTA URL missing");
            return ESP_FAIL;
        }

        if (otaCfg.server_cert.empty())
        {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                                "OTA server certificate missing");
            return ESP_FAIL;
        }

        if (app::ota::SERVER_CERT_SIZE <= otaCfg.server_cert.size())
        {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                                "OTA server certificate too large");
            return ESP_FAIL;
        }

        if (ESP_OK != cfgStore.update(appCfg))
        {
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                "Config update failed");
            return ESP_FAIL;
        }

        if (ESP_OK != stateMachine.postEvent(app::sm::APP_EVENT,
                                             app::sm::APP_EVENT_CONFIG_UPDATE))
        {
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                "Posting event 'config update' failed");
            return ESP_FAIL;
        }

        if (ESP_OK != stateMachine.postEvent(app::sm::APP_EVENT,
                                             app::sm::APP_EVENT_OTA_REQUEST))
        {
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                "Posting event 'OTA requested' failed");
            return ESP_FAIL;
        }

        httpd_resp_set_status(req, "202 Accepted");
        httpd_resp_set_type(req, HTTPD_TYPE_JSON);
        return httpd_resp_sendstr(req, R"({"message":"OTA requested"})");
    }

    esp_err_t uriHandlerPostRestart(httpd_req_t *req)
    {
        if (nullptr == req)
        {
            return ESP_ERR_INVALID_ARG;
        }

        ESP_LOGD(TAG, "POST /restart received, content_len=%zu", req->content_len);
        ESP_RETURN_ON_ERROR(checkBasicAuth(req), TAG, "Authorization failed");

        auto &server       = *static_cast<HttpsServer *>(req->user_ctx);
        auto &stateMachine = server.getStateMachine();

        if (ESP_OK != stateMachine.postEvent(app::sm::APP_EVENT,
                                             app::sm::APP_EVENT_RESTART_REQUEST))
        {
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                "Posting event 'Restart requested' failed");
            return ESP_FAIL;
        }

        httpd_resp_set_status(req, "202 Accepted");
        httpd_resp_set_type(req, HTTPD_TYPE_JSON);
        return httpd_resp_sendstr(req, R"({"message":"Restart requested"})");
    }
}
