#include "esp_tls_crypto.h"
#include "https_srv_internal.hpp"

namespace app::https
{
    extern const unsigned char LOGIN_HTML_START[] asm("_binary_login_html_start");
    extern const unsigned char LOGIN_HTML_END[] asm("_binary_login_html_end");

    static bool validateAuthCreds(httpd_req_t *req, const char *creds)
    {
        auto *httpsServer = static_cast<HttpsServer *>(req->user_ctx);
        app::https::HttpsServerConfig httpsSrvCfg;
        httpsServer->getConfigStore().getHttpsServerConfig(httpsSrvCfg);
        const char *password = httpsSrvCfg.password;

        char buf[sizeof("admin:") - 1 + PASS_BUF_SIZE] = {};
        snprintf(buf, sizeof(buf), "admin:%s", password);

        constexpr size_t offset = sizeof("Basic ") - 1;
        // Base64 uses 4 chars per 3 input bytes; +2 rounds up the group count.
        // The final +1 reserves the NUL terminator.
        constexpr size_t refCredsCap        = 4 * (((sizeof(buf) - 1) + 2) / 3) + 1;
        char refCreds[offset + refCredsCap] = "Basic ";
        size_t olen                         = 0;

        if (0 != esp_crypto_base64_encode((uint8_t *)&refCreds[offset],
                                          refCredsCap, &olen,
                                          (const uint8_t *)buf,
                                          strlen(buf)))
        {
            return false;
        }

        refCreds[offset + olen] = 0;
        return (0 == strcmp(refCreds, creds));
    }

    esp_err_t checkBasicAuth(httpd_req_t *req)
    {
        size_t authCredsCap = httpd_req_get_hdr_value_len(req, "Authorization") + 1;
        if (1 == authCredsCap)
        {
            ESP_LOGD(TAG, "No auth header received");
            httpd_resp_set_hdr(req, "Cache-Control", "no-store");

            const bool isLoginRequest = [req]
            {
                const char *v{};
                size_t l{};
                return (ESP_OK == httpd_req_get_hdr_value_str_ptr(req, "X-ESP32-Login", &v, &l));
            }();

            if (isLoginRequest)
            {
                httpd_resp_set_status(req, "401 Unauthorized");
                httpd_resp_set_hdr(req, "WWW-Authenticate", "Basic realm=\"ESP32 Admin\", charset=\"UTF-8\"");
                httpd_resp_sendstr(req, "Authentication required");
            }
            else
            {
                if (HTTP_GET != req->method)
                {
                    httpd_resp_set_status(req, "400 Bad Request");
                }
                httpd_resp_set_type(req, HTTPD_TYPE_TEXT);
                const char *loginHtml     = reinterpret_cast<const char *>(LOGIN_HTML_START);
                const size_t loginHtmlLen = LOGIN_HTML_END - LOGIN_HTML_START;
                httpd_resp_send(req, loginHtml, loginHtmlLen);
            }

            return ESP_ERR_NOT_ALLOWED;
        }

        auto authCreds = std::make_unique<char[]>(authCredsCap);
        LOGD_CALL_RET_ON_ERR(TAG, httpd_req_get_hdr_value_str,
                             (req, "Authorization", authCreds.get(), authCredsCap),
                             "Authorization value received");

        if (!validateAuthCreds(req, authCreds.get()))
        {
            ESP_LOGD(TAG, "Invalid password");
            httpd_resp_set_status(req, "403 Forbidden");
            httpd_resp_set_hdr(req, "Cache-Control", "no-store");
            httpd_resp_set_type(req, HTTPD_TYPE_TEXT);
            const char *loginHtml     = reinterpret_cast<const char *>(LOGIN_HTML_START);
            const size_t loginHtmlLen = LOGIN_HTML_END - LOGIN_HTML_START;
            httpd_resp_send(req, loginHtml, loginHtmlLen);
            return ESP_ERR_NOT_ALLOWED;
        }

        ESP_LOGD(TAG, "Access authorized");
        return ESP_OK;
    }

    esp_err_t uriHandlerGetRoot(httpd_req_t *req)
    {
        if (nullptr == req)
        {
            return ESP_ERR_INVALID_ARG;
        }

        ESP_LOGD(TAG, "GET / landing page requested");

        static constexpr char PAGE_FMT[] =
            "<!doctype html>\n"
            "<html lang=\"en\">\n"
            "<head>\n"
            "<meta charset=\"utf-8\">\n"
            "<title>ESP32 configuration</title>\n"
            "<meta http-equiv=\"refresh\" content=\"0;url=https://%s.local:%u/config\">\n"
            "</head>\n"
            "<body>\n"
            "<p>Opening the configuration page. "
            "<a href=\"https://%s.local:%u/config\">Open configuration</a></p>\n"
            "</body>\n"
            "</html>\n";

        int len = snprintf(nullptr, 0, PAGE_FMT,
                           CONFIG_APP_HTTPS_MDNS_HOSTNAME, CONFIG_APP_HTTPS_SERVER_PORT,
                           CONFIG_APP_HTTPS_MDNS_HOSTNAME, CONFIG_APP_HTTPS_SERVER_PORT);
        if (0 > len)
        {
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                "Landing page formatter failed");
            return ESP_FAIL;
        }

        auto page = std::make_unique<char[]>(len + 1);

        snprintf(page.get(), len + 1, PAGE_FMT,
                 CONFIG_APP_HTTPS_MDNS_HOSTNAME, CONFIG_APP_HTTPS_SERVER_PORT,
                 CONFIG_APP_HTTPS_MDNS_HOSTNAME, CONFIG_APP_HTTPS_SERVER_PORT);

        httpd_resp_set_status(req, "200 OK");
        httpd_resp_set_type(req, "text/html; charset=utf-8");
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        return httpd_resp_send(req, page.get(), len);
    }

    esp_err_t uriHandlerGetLogin(httpd_req_t *req)
    {
        if (nullptr == req)
        {
            return ESP_ERR_INVALID_ARG;
        }

        ESP_LOGD(TAG, "GET /login received");
        ESP_RETURN_ON_ERROR(checkBasicAuth(req), TAG, "Authorization failed");

        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        return httpd_resp_send(req, nullptr, 0);
    }

    esp_err_t uriHandlerPostLogout(httpd_req_t *req)
    {
        if (nullptr == req)
        {
            return ESP_ERR_INVALID_ARG;
        }

        ESP_LOGD(TAG, "POST /logout received");

        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        httpd_resp_set_hdr(req, "Clear-Site-Data", "\"cookies\"");
        httpd_resp_set_type(req, HTTPD_TYPE_TEXT);

        if (0 == httpd_req_get_hdr_value_len(req, "Authorization"))
        {
            // Ask the browser to send the credentials supplied to XMLHttpRequest.open().
            httpd_resp_set_status(req, "401 Unauthorized");
            httpd_resp_set_hdr(req, "WWW-Authenticate", "Basic realm=\"ESP32 Admin\", charset=\"UTF-8\"");
        }
        else
        {
            // Reject all credentials and end the exchange without another challenge.
            httpd_resp_set_status(req, "403 Forbidden");
        }

        const char *loginHtml     = reinterpret_cast<const char *>(LOGIN_HTML_START);
        const size_t loginHtmlLen = LOGIN_HTML_END - LOGIN_HTML_START;
        return httpd_resp_send(req, loginHtml, loginHtmlLen);
    }
}
