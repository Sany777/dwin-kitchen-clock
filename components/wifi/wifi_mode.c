#include "wifi_dwin.h"

#include "dwin_timer.h"
#include "string_utils.h"

typedef struct {
    esp_event_base_t base;
    int32_t event;
    esp_event_handler_t callback;
} wifi_mode_event_t;

typedef struct {
    esp_netif_t *interface;
    wifi_mode_t mode;
    bool started;
} wifi_mode_state_t;

static wifi_mode_state_t state;

enum { MODE_EVENT_COUNT = 4 };

static void get_mode_events(wifi_mode_t mode, wifi_mode_event_t events[MODE_EVENT_COUNT])
{
    if (mode == WIFI_MODE_AP) {
        events[0] = (wifi_mode_event_t){WIFI_EVENT, WIFI_EVENT_AP_STACONNECTED, ap_handler};
        events[1] = (wifi_mode_event_t){WIFI_EVENT, WIFI_EVENT_AP_STADISCONNECTED, ap_handler};
        events[2] = (wifi_mode_event_t){WIFI_EVENT, WIFI_EVENT_AP_START, ap_handler};
        events[3] = (wifi_mode_event_t){WIFI_EVENT, WIFI_EVENT_AP_STOP, ap_handler};
    } else {
        events[0] = (wifi_mode_event_t){WIFI_EVENT, WIFI_EVENT_STA_START, wifi_sta_handler};
        events[1] = (wifi_mode_event_t){IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_sta_handler};
        events[2] = (wifi_mode_event_t){WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, wifi_sta_handler};
        events[3] = (wifi_mode_event_t){WIFI_EVENT, WIFI_EVENT_STA_STOP, wifi_sta_handler};
    }
}

static void unregister_mode_events(const wifi_mode_event_t *events, size_t registered)
{
    while (registered > 0U) {
        registered--;
        const wifi_mode_event_t *entry = &events[registered];
        (void)esp_event_handler_unregister(entry->base, entry->event, entry->callback);
    }
}

static esp_err_t register_mode_events(dwin_data_t *data, const wifi_mode_event_t *events)
{
    for (size_t i = 0U; i < MODE_EVENT_COUNT; i++) {
        const wifi_mode_event_t *entry = &events[i];
        const esp_err_t result = esp_event_handler_register(entry->base, entry->event, entry->callback, data);
        if (result != ESP_OK) {
            unregister_mode_events(events, i);
            return result;
        }
    }
    return ESP_OK;
}

static esp_err_t stop_wifi_mode(void)
{
    if (!state.started) {
        return ESP_OK;
    }
    const esp_err_t result = esp_wifi_stop();
    if (result != ESP_OK) {
        return result;
    }

    wifi_mode_event_t events[MODE_EVENT_COUNT];
    get_mode_events(state.mode, events);
    unregister_mode_events(events, MODE_EVENT_COUNT);
    esp_netif_destroy_default_wifi(state.interface);
    state = (wifi_mode_state_t){0};
    dwin_timer_remove_periodic_event(RECONNECT_STA);
    xEventGroupClearBits(dwin_event_group, BIT_CON_STA_OK);
    return ESP_OK;
}

static esp_err_t start_wifi_mode(dwin_data_t *data, wifi_mode_t mode, wifi_config_t *config)
{
    const bool wait_for_sta_stop = mode == WIFI_MODE_AP && state.started && state.mode == WIFI_MODE_STA;
    esp_err_t result = stop_wifi_mode();
    if (result != ESP_OK) {
        return result;
    }
    if (wait_for_sta_stop) {
        vTaskDelay(pdMS_TO_TICKS(400));
    }

    esp_netif_t *interface = mode == WIFI_MODE_AP ? esp_netif_create_default_wifi_ap()
                                                 : esp_netif_create_default_wifi_sta();
    if (interface == NULL) {
        return ESP_ERR_NO_MEM;
    }

    wifi_mode_event_t events[MODE_EVENT_COUNT];
    get_mode_events(mode, events);
    result = register_mode_events(data, events);
    if (result == ESP_OK) {
        result = esp_wifi_set_mode(mode);
        if (result == ESP_OK) {
            const wifi_interface_t wifi_interface = mode == WIFI_MODE_AP ? WIFI_IF_AP : WIFI_IF_STA;
            result = esp_wifi_set_config(wifi_interface, config);
        }
        if (result == ESP_OK) {
            result = esp_wifi_start();
        }
        if (result != ESP_OK) {
            unregister_mode_events(events, MODE_EVENT_COUNT);
        }
    }
    if (result != ESP_OK) {
        esp_netif_destroy_default_wifi(interface);
        return result;
    }

    state = (wifi_mode_state_t){.interface = interface, .mode = mode, .started = true};
    return ESP_OK;
}

static esp_err_t start_ap(dwin_data_t *data)
{
    if (state.started && state.mode == WIFI_MODE_AP) {
        return ESP_OK;
    }

    wifi_config_t config = {0};
    config.ap.max_connection = MAX_STA_CONN;
    config.ap.authmode = WIFI_AUTH_WPA_WPA2_PSK;
    config.ap.channel = DEVICE_AP_WIFI_CHANNEL;
    config.ap.ssid_len = (uint8_t)copy_text_field((char *)config.ap.ssid, sizeof(config.ap.ssid),
                                                 DEVICE_AP_WIFI_SSID, sizeof(DEVICE_AP_WIFI_SSID));
    (void)copy_bounded_string((char *)config.ap.password, sizeof(config.ap.password),
                              DEVICE_AP_WIFI_PASSWORD, sizeof(DEVICE_AP_WIFI_PASSWORD));
    return start_wifi_mode(data, WIFI_MODE_AP, &config);
}

static esp_err_t start_sta(dwin_data_t *data)
{
    if ((xEventGroupGetBits(dwin_event_group) & BIT_DENIED_STA) != 0U) {
        return ESP_OK;
    }

    wifi_config_t config = {0};
    (void)copy_text_field((char *)config.sta.ssid, sizeof(config.sta.ssid),
                          data->ssid_name, sizeof(data->ssid_name));
    (void)copy_bounded_string((char *)config.sta.password, sizeof(config.sta.password),
                              data->pwd_wifi, sizeof(data->pwd_wifi));
    config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    return start_wifi_mode(data, WIFI_MODE_STA, &config);
}

void wifi_schedule_sta_retry(void)
{
    if ((xEventGroupGetBits(dwin_event_group) & (BIT_DENIED_STA | BIT_CON_STA_OK)) != 0U) {
        return;
    }
    const esp_err_t result = dwin_timer_set_periodic_event(RECONNECT_STA, STA_RECONNECT_DELAY_SEC, RELOAD_COUNT);
    if (result != ESP_OK) {
        ESP_LOGW("WiFi", "Could not schedule station retry: %s", esp_err_to_name(result));
    }
}

static esp_err_t reconnect_sta(dwin_data_t *data)
{
    if ((xEventGroupGetBits(dwin_event_group) & (BIT_DENIED_STA | BIT_CON_STA_OK)) != 0U ||
        (state.started && state.mode != WIFI_MODE_STA)) {
        return ESP_OK;
    }
    if (!state.started) {
        return start_sta(data);
    }
    return esp_wifi_connect();
}

void set_wifi(dwin_data_t *data, uint8_t action)
{
    esp_err_t result = ESP_OK;
    switch (action) {
    case INIT_AP:
        result = start_ap(data);
        if (result != ESP_OK) {
            dwin_timer_set_new_command(MAIN_SCREEN);
        } else {
            dwin_timer_remove_periodic_event(RECONNECT_STA);
        }
        break;
    case START_STA:
        result = start_sta(data);
        break;
    case RECONNECT_STA:
        result = reconnect_sta(data);
        break;
    case CLOSE_CUR_CON:
        result = stop_wifi_mode();
        if (result == ESP_OK) {
            dwin_timer_remove_periodic_event(RECONNECT_STA);
        }
        break;
    default:
        break;
    }
    if (result != ESP_OK) {
        if (action == START_STA) {
            wifi_schedule_sta_retry();
        }
        ESP_LOGE("WiFi", "Mode command 0x%02x failed: %s", (unsigned)action, esp_err_to_name(result));
    }
}
