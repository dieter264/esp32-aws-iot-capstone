menu "Resource Manager"

    config APP_RM_LOG_LEVEL
        int "Log level override"
        range -1 5
        default -1
        help
            -1=use APP_GLOBAL_LOG_LEVEL, 0=NONE..5=VERBOSE

endmenu
