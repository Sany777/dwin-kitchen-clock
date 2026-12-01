#include "wifi_dwin.h"
#include "dwin_timer.h"
#include "dwin_help.h"
#include "espnow_devices.h"

void
ap_handler(void *main_data, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    (void)main_data;
    if (event_base != WIFI_EVENT) {
        return;
    }
    if (event_id == WIFI_EVENT_AP_STOP) {
        if ((xEventGroupGetBits(dwin_event_group) & BIT_DENIED_STA) != 0U) {
            dwin_timer_set_new_command(MAIN_SCREEN);
        }
    } else if (event_id == WIFI_EVENT_AP_STACONNECTED) {
        if (event_data == NULL) {
            return;
        }
        wifi_event_ap_staconnected_t *event = (wifi_event_ap_staconnected_t *)event_data;
        show_screen_for(SERVER_SCREEN, STATION_JOINE, event->mac, SIZE_MAC);
        dwin_timer_set_new_command(STATION_JOINE);
    } else if (event_id == WIFI_EVENT_AP_STADISCONNECTED && event_data != NULL) {
        const wifi_event_ap_stadisconnected_t *event = event_data;
        show_screen_for(SERVER_SCREEN, STATION_LEAVE, event->mac, SIZE_MAC);
    }
}

void
wifi_sta_handler(void *data, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    static int retry_num;
    EventBits_t xEventGroup = xEventGroupGetBits(dwin_event_group);

    if (!(xEventGroup & BIT_DENIED_STA)) {
        if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
            retry_num = 0;
            espnow_devices_init();
            if (esp_wifi_connect() != ESP_OK) {
                retry_num = RETRY_CONNECT_APSTA;
                wifi_schedule_sta_retry();
            }
        } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_STOP) {
            retry_num = RETRY_CONNECT_APSTA;
            dwin_timer_remove_periodic_event(RECONNECT_STA);
            xEventGroupClearBits(dwin_event_group, BIT_CON_STA_OK);
        } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
            xEventGroupClearBits(dwin_event_group, BIT_CON_STA_OK);
            if (retry_num < RETRY_CONNECT_APSTA) {
                retry_num++;
                if (esp_wifi_connect() == ESP_OK) {
                    return;
                }
            }
            retry_num = RETRY_CONNECT_APSTA;
            xEventGroupClearBits(dwin_event_group, BIT_PROCESS);
            const wifi_event_sta_disconnected_t *disconnected = event_data;
            if (disconnected == NULL || disconnected->reason == WIFI_REASON_NO_AP_FOUND ||
                disconnected->reason == WIFI_REASON_HANDSHAKE_TIMEOUT) {
                xEventGroupClearBits(dwin_event_group, BIT_SSID_FOUND);
            } else {
                xEventGroupSetBits(dwin_event_group, BIT_SSID_FOUND);
            }
            wifi_schedule_sta_retry();
        } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
            dwin_data_t *main_data = (dwin_data_t *)data;
            retry_num              = 0;
            xEventGroupSetBits(dwin_event_group, BIT_CON_STA_OK | BIT_SSID_FOUND);
            dwin_timer_remove_periodic_event(RECONNECT_STA);
            const EventBits_t station_state = xEventGroupClearBits(dwin_event_group, BIT_PROCESS);
            if (!(station_state & BIT_WEATHER_OK) || (station_state & BIT_WEATHER_PENDING)) {
                dwin_timer_set_new_command(GET_WEATHER);
            }
            if (usd_Sale == DWIN_NO_DATA)
                dwin_timer_set_periodic_event(UPDATE_CURRENCY, 10, RELOAD_COUNT);
            if (xEventGroup & BIT_SNTP_ALLOW && !(xEventGroup & BIT_IS_TIME)) {
                dwin_timer_set_new_command(INIT_SNTP);
            }
        }
    } else {
        xEventGroupClearBits(dwin_event_group, BIT_CON_STA_OK);
    }
}
