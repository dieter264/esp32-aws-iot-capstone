#include "https_srv_internal.hpp"

namespace app::https
{
    extern const unsigned char SERVER_CERT_START[] asm("_binary_server_crt_start");
    extern const unsigned char SERVER_CERT_END[] asm("_binary_server_crt_end");
    extern const unsigned char SERVER_KEY_START[] asm("_binary_server_key_start");
    extern const unsigned char SERVER_KEY_END[] asm("_binary_server_key_end");

    void apply_log_level()
    {
        esp_log_level_set(
            TAG, app::cmn::resolve_log_level(CONFIG_APP_HTTPS_LOG_LEVEL));
    }

    struct HttpsServer::State
    {
        httpd_handle_t httpsServer = nullptr;

        httpd_uri_t httpUriGetRoot{
            .uri      = "/",
            .method   = HTTP_GET,
            .handler  = uriHandlerGetRoot,
            .user_ctx = nullptr};

        httpd_uri_t httpUriGetLogin{
            .uri      = "/login",
            .method   = HTTP_GET,
            .handler  = uriHandlerGetLogin,
            .user_ctx = nullptr};

        httpd_uri_t httpUriGetCfg{
            .uri      = "/config",
            .method   = HTTP_GET,
            .handler  = uriHandlerGetConfig,
            .user_ctx = nullptr};

        httpd_uri_t httpUriPostCfg{
            .uri      = "/config",
            .method   = HTTP_POST,
            .handler  = uriHandlerPostConfig,
            .user_ctx = nullptr};

        httpd_uri_t httpUriGetStat{
            .uri      = "/status",
            .method   = HTTP_GET,
            .handler  = uriHandlerGetStatus,
            .user_ctx = nullptr};

        httpd_uri_t httpUriPostOtaStart{
            .uri      = "/ota/start",
            .method   = HTTP_POST,
            .handler  = uriHandlerPostOtaStart,
            .user_ctx = nullptr};

        httpd_uri_t httpUriPostRestart{
            .uri      = "/restart",
            .method   = HTTP_POST,
            .handler  = uriHandlerPostRestart,
            .user_ctx = nullptr};

        httpd_uri_t httpUriPostLogout{
            .uri      = "/logout",
            .method   = HTTP_POST,
            .handler  = uriHandlerPostLogout,
            .user_ctx = nullptr};

        httpd_handle_t httpService = nullptr;
    };

    HttpsServer::HttpsServer(app::cfg::ConfigStore &store, app::sm::StateMachine &sm)
        : cfgStore_(store), stateMachine_(sm), state_(std::make_unique<State>())
    {
        state_->httpUriGetLogin.user_ctx     = this;
        state_->httpUriGetCfg.user_ctx       = this;
        state_->httpUriPostCfg.user_ctx      = this;
        state_->httpUriGetStat.user_ctx      = this;
        state_->httpUriPostOtaStart.user_ctx = this;
        state_->httpUriPostRestart.user_ctx  = this;
        state_->httpUriPostLogout.user_ctx   = this;
    }

    HttpsServer::~HttpsServer()
    {
        fini();
    }

    esp_err_t HttpsServer::init()
    {
        if (isInitialized_) return ESP_OK;

        ESP_RETURN_ON_FALSE(cfgStore_.isInitialized(), ESP_ERR_INVALID_STATE,
                            TAG, "Config Store not initialized");

        ESP_RETURN_ON_FALSE(stateMachine_.isInitialized(), ESP_ERR_INVALID_STATE,
                            TAG, "State Machine not initialized");

        httpd_ssl_config_t sslConf = HTTPD_SSL_CONFIG_DEFAULT();
        sslConf.servercert         = SERVER_CERT_START;
        sslConf.servercert_len     = SERVER_CERT_END - SERVER_CERT_START;
        sslConf.prvtkey_pem        = SERVER_KEY_START;
        sslConf.prvtkey_len        = SERVER_KEY_END - SERVER_KEY_START;
        sslConf.port_secure        = CONFIG_APP_HTTPS_SERVER_PORT;

        esp_err_t ret = ESP_FAIL;

        LOGD_CALL(TAG, ret, httpd_ssl_start,
                  (&(state_->httpsServer), &sslConf),
                  "HTTPS Server started");

        if (ESP_OK != ret)
        {
            fini();
            return ret;
        }

        LOGD_CALL(TAG, ret, httpd_register_uri_handler,
                  (state_->httpsServer, &(state_->httpUriGetRoot)),
                  "URI handler 'GET /' registered");

        if (ESP_OK != ret)
        {
            fini();
            return ret;
        }

        LOGD_CALL(TAG, ret, httpd_register_uri_handler,
                  (state_->httpsServer, &(state_->httpUriGetLogin)),
                  "URI handler 'GET /login' registered");

        if (ESP_OK != ret)
        {
            fini();
            return ret;
        }

        LOGD_CALL(TAG, ret, httpd_register_uri_handler,
                  (state_->httpsServer, &(state_->httpUriGetCfg)),
                  "URI handler 'GET /config' registered");

        if (ESP_OK != ret)
        {
            fini();
            return ret;
        }

        LOGD_CALL(TAG, ret, httpd_register_uri_handler,
                  (state_->httpsServer, &(state_->httpUriPostCfg)),
                  "URI handler 'POST /config' registered");

        if (ESP_OK != ret)
        {
            fini();
            return ret;
        }

        LOGD_CALL(TAG, ret, httpd_register_uri_handler,
                  (state_->httpsServer, &(state_->httpUriGetStat)),
                  "URI handler 'GET /status' registered");

        if (ESP_OK != ret)
        {
            fini();
            return ret;
        }

        LOGD_CALL(TAG, ret, httpd_register_uri_handler,
                  (state_->httpsServer, &(state_->httpUriPostOtaStart)),
                  "URI handler 'POST /ota/start' registered");

        if (ESP_OK != ret)
        {
            fini();
            return ret;
        }

        LOGD_CALL(TAG, ret, httpd_register_uri_handler,
                  (state_->httpsServer, &(state_->httpUriPostRestart)),
                  "URI handler 'POST /restart' registered");

        if (ESP_OK != ret)
        {
            fini();
            return ret;
        }

        LOGD_CALL(TAG, ret, httpd_register_uri_handler,
                  (state_->httpsServer, &(state_->httpUriPostLogout)),
                  "URI handler 'POST /logout' registered");

        if (ESP_OK != ret)
        {
            fini();
            return ret;
        }

        LOGD_CALL(TAG, ret, init_mdns_service, (), "mDNS service created");
        if (ESP_OK != ret)
        {
            fini();
            return ret;
        }

        LOGD_CALL(TAG, ret, init_http_service, (), "HTTP service created");
        if (ESP_OK != ret)
        {
            fini();
            return ret;
        }

        isInitialized_ = true;
        ESP_LOGI(TAG, "HTTPS Server initialized");
        return ESP_OK;
    }

    void HttpsServer::fini()
    {
        fini_http_service();
        fini_mdns_service();

        if (nullptr != state_->httpsServer)
        {
            httpd_ssl_stop(state_->httpsServer);
            state_->httpsServer = nullptr;
        }

        if (!isInitialized_) return;
        isInitialized_ = false;
        ESP_LOGI(TAG, "HTTPS Server finalized");
    }

    esp_err_t HttpsServer::reset()
    {
        fini();
        ESP_RETURN_ON_ERROR(init(), TAG, "Failed to reset HTTPS Server");

        ESP_LOGI(TAG, "HTTPS Server reset");
        return ESP_OK;
    }

    bool HttpsServer::isInitialized() const
    {
        return isInitialized_;
    }

    app::cfg::ConfigStore &HttpsServer::getConfigStore()
    {
        return cfgStore_;
    }

    app::sm::StateMachine &HttpsServer::getStateMachine()
    {
        return stateMachine_;
    }

    esp_err_t HttpsServer::init_mdns_service()
    {
        const auto len = strlen(CONFIG_APP_HTTPS_MDNS_HOSTNAME);
        configASSERT(1u <= len && 63u >= len);

        LOGD_CALL_RET_ON_ERR(TAG, mdns_init, (),
                             "mDNS initialized");

        const auto hostname = CONFIG_APP_HTTPS_MDNS_HOSTNAME;
        LOGD_CALL_RET_ON_ERR(TAG, mdns_hostname_set,
                             (hostname),
                             "mDNS hostname set to: '%s'", hostname);

        const auto port = CONFIG_APP_HTTPS_SERVER_PORT;
        LOGD_CALL_RET_ON_ERR(TAG, mdns_service_add_for_host,
                             (NULL, "_https", "_tcp", hostname, port, NULL, 0),
                             "mDNS port set to: %" PRIu16, port);

        ESP_LOGI(TAG, "mDNS hostname=%s, service=_https, protocol=_tcp, port=%u",
                 hostname, port);

        return ESP_OK;
    }

    void HttpsServer::fini_mdns_service()
    {
        mdns_free();
        ESP_LOGD(TAG, "mDNS service removed");
    }

    esp_err_t HttpsServer::init_http_service()
    {
        esp_err_t ret = ESP_FAIL;

        httpd_config_t conf   = HTTPD_DEFAULT_CONFIG();
        conf.max_uri_handlers = 1;

        LOGD_CALL(TAG, ret, httpd_start,
                  (&(state_->httpService), &conf),
                  "HTTP Service started");

        if (ESP_OK != ret)
        {
            fini();
            return ret;
        }

        LOGD_CALL(TAG, ret, httpd_register_uri_handler,
                  (state_->httpService, &(state_->httpUriGetRoot)),
                  "HTTP Service: URI handler 'GET /' registered");

        if (ESP_OK != ret)
        {
            fini();
            return ret;
        }

        return ESP_OK;
    }

    void HttpsServer::fini_http_service()
    {
        if (nullptr != state_->httpService)
        {
            httpd_stop(state_->httpService);
            state_->httpService = nullptr;
        }

        ESP_LOGD(TAG, "HTTP service removed");
    }
}
