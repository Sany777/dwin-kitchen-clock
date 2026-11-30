#include "wifi_dwin.h"
#include "dwin_help.h"

void
set_time_cb(struct timeval *tv)
{
    set_time_tv(tv);
    set_dwin_clock();
    if (esp_sntp_get_sync_interval() < SYNCH_10_HOUR) {
        esp_sntp_set_sync_interval(SYNCH_10_HOUR);
        xEventGroupSetBits(dwin_event_group, BIT_SNTP_WORK);
    }
}

void
set_sntp(dwin_data_t *main_data, uint8_t action)
{
    if (action == INIT_SNTP) {
        if (!esp_sntp_enabled()) {
            esp_sntp_set_time_sync_notification_cb(set_time_cb);
            esp_sntp_set_sync_mode(SNTP_SYNC_MODE_IMMED);
            esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
            esp_sntp_setservername(0, "pool.ntp.org");
            esp_sntp_setservername(1, "time.windows.com");
#if LWIP_DHCP_GET_NTP_SRV
            esp_sntp_servermode_dhcp(0);
#endif
            esp_sntp_set_sync_interval(SYNC_15_MIN);
            esp_sntp_init();
        } else {
            esp_sntp_restart();
        }
    } else if (action == STOP_SNTP && esp_sntp_enabled()) {
        esp_sntp_stop();
        xEventGroupClearBits(dwin_event_group, BIT_SNTP_WORK);
    }
}
