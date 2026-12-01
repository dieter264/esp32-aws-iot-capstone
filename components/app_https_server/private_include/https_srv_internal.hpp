#pragma once

#include <inttypes.h>
#include <string>
#include <variant>
#include "esp_check.h"
#include <esp_https_server.h>
#include "mdns.h"
#include "app/cmn/log.hpp"
#include "app/cfg/config_store.hpp"
#include "app/cfg/firmware.hpp"
#include "app/sm/state_machine.hpp"
#include "app/https/https_server.hpp"

namespace app::https
{
    const char *const TAG = "app_https";

    esp_err_t checkBasicAuth(httpd_req_t *);

    esp_err_t uriHandlerGetRoot(httpd_req_t *);
    esp_err_t uriHandlerGetLogin(httpd_req_t *);
    esp_err_t uriHandlerGetConfig(httpd_req_t *);
    esp_err_t uriHandlerPostConfig(httpd_req_t *);
    esp_err_t uriHandlerGetStatus(httpd_req_t *);
    esp_err_t uriHandlerPostOtaStart(httpd_req_t *);
    esp_err_t uriHandlerPostRestart(httpd_req_t *);
    esp_err_t uriHandlerPostLogout(httpd_req_t *);

    struct ConfigFormData
    {
        bool wifiSsidPresent                  = false;
        char wifiSsid[app::wm::SSID_BUF_SIZE] = {};

        bool wifiPassPresent                  = false;
        char wifiPass[app::wm::PASS_BUF_SIZE] = {};

        bool otaUrlPresent              = false;
        char otaUrl[app::ota::URL_SIZE] = {};

        bool otaServerCertPresent = false;
        std::string otaServerCert = {};

        bool mqttUriPresent               = false;
        char mqttUri[app::mqtt::URI_SIZE] = {};

        bool mqttBrokerCertPresent = false;
        std::string mqttBrokerCert = {};

        bool sntpEnabledPresent = false;
        bool sntpEnabled        = false;

        bool sntpFromDhcpPresent = false;
        bool sntpFromDhcp        = false;

        bool sntpStaticServer1Present                            = false;
        char sntpStaticServer1[app::sntp::SNTP_SERVER_NAME_SIZE] = {};

        bool sntpStaticServer2Present                            = false;
        char sntpStaticServer2[app::sntp::SNTP_SERVER_NAME_SIZE] = {};

        bool bme280EnabledPresent = false;
        bool bme280Enabled        = false;

        bool ds18b20EnabledPresent = false;
        bool ds18b20Enabled        = false;

        bool tl136EnabledPresent = false;
        bool tl136Enabled        = false;

        bool bme280AddrPresent = false;
        uint16_t bme280Addr    = 0;

        bool bme280ProbeIntervalPresent = false;
        uint32_t bme280ProbeIntervalMs  = 0;

        bool bme280OsrsTPresent = false;
        uint8_t bme280OsrsT     = 0;

        bool bme280OsrsPPresent = false;
        uint8_t bme280OsrsP     = 0;

        bool bme280OsrsHPresent = false;
        uint8_t bme280OsrsH     = 0;

        bool ds18b20AddressPresent = false;
        uint64_t ds18b20Address    = 0;

        bool ds18b20ProbeIntervalPresent = false;
        uint32_t ds18b20ProbeIntervalMs  = 0;

        bool tl136AiConverterAddressPresent = false;
        uint8_t tl136AiConverterAddress     = 0;

        bool tl136AiConverterChannelPresent = false;
        uint8_t tl136AiConverterChannel     = 0;

        bool tl136AiConverterCalibrationPresent = false;
        uint16_t tl136AiConverterCalibration    = 0;

        bool tl136ProbeIntervalPresent = false;
        uint32_t tl136ProbeIntervalMs  = 0;

        bool tl136FullScaleWaterLevelPresent = false;
        uint16_t tl136FullScaleWaterLevelMm  = 0;
    };

    esp_err_t readRequestBody(httpd_req_t *, char *buf);
    bool parseUrlEncodedForm(char *body, ConfigFormData &);
    void applyFormToConfig(const ConfigFormData &, app::cfg::AppConfig &);
    const char *otaStateToString(app::ota::OtaState);
    const char *mqttStateToString(app::mqtt::MqttState);
    const char *sntpStateToString(app::sntp::SntpState);

    /**
     * JSON string contents, escaped as needed, without surrounding quotes.
     *
     * Pointer and const-reference inputs are borrowed when no escaping is needed;
     * otherwise the escaped result is owned. Treat these inputs as borrowed:
     * their buffers must remain alive and unchanged while this object, any
     * borrowing copies, or pointers returned by c_str() are used. Copying or
     * moving a borrowing JsonText does not extend the source buffer's lifetime.
     * A const JsonText does not protect its source from modification.
     *
     * A non-const std::string rvalue transfers ownership. To obtain an independent
     * result from an existing string, pass an explicit std::string copy:
     * @code
     * const JsonText borrowed = source;              // Keep source alive and unchanged.
     * const JsonText owned = std::string(source);    // Independent of source afterward.
     * const JsonText moved = std::move(source);      // Transfers ownership from source.
     * @endcode
     * Never pass c_str() from a temporary string: that selects the pointer
     * overload and may leave a dangling borrowed pointer after the statement.
     *
     * All inputs are treated as NUL-terminated text, including std::string inputs;
     * embedded NUL characters terminate the text processed by this class.
     */
    class JsonText
    {
    public:
        /** Borrow NUL-terminated text or own its escaped result; nullptr means empty. */
        JsonText(const char *);

        /** Borrow the string's buffer or own its escaped result; see lifetime rules above. */
        JsonText(const std::string &);

        /** Take ownership of a non-const rvalue; its source may be destroyed afterward. */
        JsonText(std::string &&);

        /**
         * Return NUL-terminated JSON string contents. Owned pointers are valid until
         * this object is destroyed, assigned to, or moved from. Borrowed pointers
         * remain subject to the source buffer's lifetime and invalidation rules.
         */
        const char *c_str() const;

    private:
        std::variant<const char *, std::string> storage_;
        void jsonEscape();
    };

    const char *espErrorToString(int err_t);
}
