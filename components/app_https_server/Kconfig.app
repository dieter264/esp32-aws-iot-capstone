menu "HTTPS Server"

    config APP_HTTPS_MDNS_HOSTNAME
        string "mDNS hostname"
        default "esp32-cistern-monitor"
        help
            Hostname that the device will respond to.
            Used for both AP and STA.
            Example: 'esp32-cistern' would resolve to 'esp32-cistern.local'.
            Must be 1..63 chars.

    config APP_HTTPS_SERVER_PORT
        int "HTTPS server listening port"
        range 1 65535
        default 443

    config APP_HTTPS_LOGIN_USER
        string "HTTPS login username"
        default "user"
        help
            SSID of the AP a client can connect to.
            Must be 1..31 chars.

    config APP_HTTPS_LOGIN_PASSWD
        string "HTTPS login password"
        default "password$1"
        help
            Password of the AP a client can connect to.
            Must be 8..63 chars.

    config APP_HTTPS_LOG_LEVEL
        int "Log level override"
        range -1 5
        default -1
        help
            -1=use APP_GLOBAL_LOG_LEVEL, 0=NONE..5=VERBOSE

endmenu
