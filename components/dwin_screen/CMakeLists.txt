idf_component_register(SRCS "dwin_drivers.c" "dwin_help.c" "dwin_memory.c"
                            "dwin_uart_phy.c" "dwin_uart_tx.c" "parser.c" "show_data.c"
                       INCLUDE_DIRS "includes"
                       REQUIRES core driver esp_timer esp_wifi)
