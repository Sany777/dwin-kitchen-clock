#include "wifi_dwin.h"
#include "dwin_timer.h"

#include <assert.h>

const char *WIFI_EVENT = "wifi";
const char *IP_EVENT = "ip";

static struct host_netif {
    wifi_mode_t mode;
} interface;
static wifi_mode_t configured_mode;
static bool allocated;
static bool running;
static bool fail_create;
static bool fail_mode;
static bool fail_config;
static bool fail_start;
static bool fail_stop;
static unsigned int fail_registration;
static unsigned int registration_attempts;
static unsigned int registrations;
static unsigned int starts;
static unsigned int stops;
static unsigned int delays;
static unsigned int fallbacks;
static unsigned int connects;
static unsigned int weather_requests;
static unsigned int sntp_starts;
static bool retry_active;
static bool fail_connect;
static EventBits_t bits;
static dwin_data_t device;
EventGroupHandle_t dwin_event_group = &bits;

static esp_netif_t *create_interface(wifi_mode_t mode)
{
    assert(!allocated && !running && registrations == 0U);
    if (fail_create) {
        return NULL;
    }
    allocated = true;
    interface.mode = mode;
    return &interface;
}

esp_netif_t *esp_netif_create_default_wifi_ap(void)
{
    return create_interface(WIFI_MODE_AP);
}

esp_netif_t *esp_netif_create_default_wifi_sta(void)
{
    return create_interface(WIFI_MODE_STA);
}

void esp_netif_destroy_default_wifi(void *value)
{
    assert(value == &interface && allocated && !running && registrations == 0U);
    allocated = false;
}

esp_err_t esp_event_handler_register(esp_event_base_t base, int32_t event,
                                     esp_event_handler_t callback, void *arg)
{
    assert(allocated && !running && arg == &device);
    assert(base == WIFI_EVENT || (base == IP_EVENT && event == IP_EVENT_STA_GOT_IP));
    assert(callback == (interface.mode == WIFI_MODE_AP ? ap_handler : wifi_sta_handler));
    registration_attempts++;
    if (registration_attempts == fail_registration) {
        return ESP_FAIL;
    }
    registrations++;
    return ESP_OK;
}

esp_err_t esp_event_handler_unregister(esp_event_base_t base, int32_t event, esp_event_handler_t callback)
{
    assert(allocated && !running && registrations > 0U);
    assert(base == WIFI_EVENT || (base == IP_EVENT && event == IP_EVENT_STA_GOT_IP));
    assert(callback == (interface.mode == WIFI_MODE_AP ? ap_handler : wifi_sta_handler));
    registrations--;
    return ESP_OK;
}

esp_err_t esp_wifi_set_mode(wifi_mode_t mode)
{
    assert(allocated && !running && registrations == 4U && interface.mode == mode);
    if (fail_mode) {
        return ESP_FAIL;
    }
    configured_mode = mode;
    return ESP_OK;
}

esp_err_t esp_wifi_set_config(wifi_interface_t wifi_interface, wifi_config_t *config)
{
    assert(allocated && !running && configured_mode == interface.mode && registrations == 4U);
    if (wifi_interface == WIFI_IF_AP) {
        assert(configured_mode == WIFI_MODE_AP && config->ap.ssid_len == strlen(DEVICE_AP_WIFI_SSID));
        assert(config->ap.channel == DEVICE_AP_WIFI_CHANNEL);
    } else {
        assert(configured_mode == WIFI_MODE_STA && wifi_interface == WIFI_IF_STA);
        assert(strcmp((const char *)config->sta.ssid, device.ssid_name) == 0);
        assert(strcmp((const char *)config->sta.password, device.pwd_wifi) == 0);
    }
    return fail_config ? ESP_FAIL : ESP_OK;
}

esp_err_t esp_wifi_start(void)
{
    assert(allocated && !running && registrations == 4U);
    if (fail_start) {
        return ESP_FAIL;
    }
    starts++;
    running = true;
    return ESP_OK;
}

esp_err_t esp_wifi_stop(void)
{
    assert(allocated && running && registrations == 4U);
    if (fail_stop) {
        return ESP_FAIL;
    }
    stops++;
    running = false;
    return ESP_OK;
}

esp_err_t esp_wifi_connect(void)
{
    assert(running && configured_mode == WIFI_MODE_STA);
    connects++;
    return fail_connect ? ESP_FAIL : ESP_OK;
}

EventBits_t xEventGroupSetBits(EventGroupHandle_t group, EventBits_t set)
{
    assert(group == dwin_event_group);
    bits |= set;
    return bits;
}

EventBits_t xEventGroupGetBits(EventGroupHandle_t group)
{
    assert(group == dwin_event_group);
    return bits;
}

EventBits_t xEventGroupClearBits(EventGroupHandle_t group, EventBits_t clear)
{
    assert(group == dwin_event_group);
    const EventBits_t old = bits;
    bits &= ~clear;
    return old;
}

void vTaskDelay(TickType_t ticks)
{
    assert(ticks == pdMS_TO_TICKS(400));
    delays++;
}

void dwin_timer_set_new_command(uint8_t command)
{
    if (command == STATION_JOINE) return;
    if (command == MAIN_SCREEN) {
        fallbacks++;
    } else if (command == GET_WEATHER) {
        weather_requests++;
    } else {
        assert(command == INIT_SNTP);
        sntp_starts++;
    }
}

esp_err_t dwin_timer_set_periodic_event(uint8_t command, size_t seconds, int mode)
{
    assert(command == RECONNECT_STA && seconds == STA_RECONNECT_DELAY_SEC && mode == RELOAD_COUNT);
    retry_active = true;
    return ESP_OK;
}

void dwin_timer_remove_periodic_event(uint8_t command)
{
    assert(command == RECONNECT_STA);
    retry_active = false;
}

const char *esp_err_to_name(esp_err_t result)
{
    (void)result;
    return "simulated SDK failure";
}

void espnow_devices_init(void)
{
}

static unsigned int ap_renders;
static int32_t ap_command;
static uint8_t ap_mac[SIZE_MAC];

void show_screen_for(uint8_t screen, int32_t command, const void *payload, size_t size)
{
    assert(screen == SERVER_SCREEN && payload != NULL && size == SIZE_MAC);
    ap_renders++;
    ap_command = command;
    memcpy(ap_mac, payload, size);
}

static void test_ap_client_events(void)
{
    const wifi_event_ap_staconnected_t join = {.mac = {1, 2, 3, 4, 5, 6}};
    const wifi_event_ap_stadisconnected_t leave = {.mac = {7, 8, 9, 10, 11, 12}};
    ap_handler(&device, WIFI_EVENT, WIFI_EVENT_AP_STACONNECTED, (void *)&join);
    assert(ap_renders == 1U && ap_command == STATION_JOINE);
    assert(memcmp(ap_mac, join.mac, SIZE_MAC) == 0);
    ap_handler(&device, WIFI_EVENT, WIFI_EVENT_AP_STADISCONNECTED, NULL);
    assert(ap_renders == 1U);
    ap_handler(&device, WIFI_EVENT, WIFI_EVENT_AP_STADISCONNECTED, (void *)&leave);
    assert(ap_renders == 2U && ap_command == STATION_LEAVE);
    assert(memcmp(ap_mac, leave.mac, SIZE_MAC) == 0);
}

static void test_router_returns(void)
{
    assert(!running && !retry_active);
    device.cur_value.usd_sale = 1.0f;
    bits = BIT_SOUNDS_ALLOW | BIT_SNTP_ALLOW | BIT_WEATHER_PENDING;
    set_wifi(&device, START_STA);
    assert(running);
    wifi_sta_handler(&device, WIFI_EVENT, WIFI_EVENT_STA_START, NULL);
    wifi_sta_handler(&device, IP_EVENT, IP_EVENT_STA_GOT_IP, NULL);
    assert((bits & BIT_CON_STA_OK) != 0U && !retry_active);
    assert(weather_requests == 1U && sntp_starts == 1U);

    wifi_event_sta_disconnected_t lost = {.reason = WIFI_REASON_NO_AP_FOUND};
    unsigned int before = connects;
    for (unsigned int i = 0U; i < RETRY_CONNECT_APSTA; i++) {
        wifi_sta_handler(&device, WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, &lost);
        assert((bits & BIT_CON_STA_OK) == 0U && !retry_active);
    }
    assert(connects == before + RETRY_CONNECT_APSTA);
    wifi_sta_handler(&device, WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, &lost);
    assert(retry_active && (bits & BIT_SSID_FOUND) == 0U);

    before = connects;
    fail_connect = true;
    set_wifi(&device, RECONNECT_STA);
    assert(retry_active && connects == before + 1U);
    fail_connect = false;
    set_wifi(&device, RECONNECT_STA);
    assert(retry_active && connects == before + 2U);

    wifi_sta_handler(&device, IP_EVENT, IP_EVENT_STA_GOT_IP, NULL);
    assert(!retry_active && (bits & BIT_CON_STA_OK) != 0U);
    assert(weather_requests == 2U && sntp_starts == 2U);
    set_wifi(&device, RECONNECT_STA);
    assert(connects == before + 2U);

    bits |= BIT_DENIED_STA;
    set_wifi(&device, INIT_AP);
    assert(running && configured_mode == WIFI_MODE_AP && !retry_active);
    set_wifi(&device, RECONNECT_STA);
    assert(connects == before + 2U);
    set_wifi(&device, CLOSE_CUR_CON);
}

static void test_connect_error_on_start(void)
{
    bits = 0U;
    set_wifi(&device, START_STA);
    fail_connect = true;
    wifi_sta_handler(&device, WIFI_EVENT, WIFI_EVENT_STA_START, NULL);
    assert(retry_active && (bits & BIT_CON_STA_OK) == 0U);
    fail_connect = false;
    set_wifi(&device, CLOSE_CUR_CON);
    assert(!retry_active && !running);
}

int main(void)
{
    test_ap_client_events();
    strcpy(device.ssid_name, "example");
    strcpy(device.pwd_wifi, "example-password");
    bits = BIT_DENIED_STA;
    set_wifi(&device, START_STA);
    assert(starts == 0U && !allocated);
    bits = 0U;

    fail_registration = 2U;
    set_wifi(&device, START_STA);
    assert(!allocated && registrations == 0U && starts == 0U);
    fail_create = true;
    set_wifi(&device, START_STA);
    assert(!allocated && registrations == 0U);
    fail_create = false;

    fail_mode = true;
    set_wifi(&device, START_STA);
    assert(!allocated && registrations == 0U && starts == 0U);
    fail_mode = false;
    set_wifi(&device, START_STA);
    assert(running && starts == 1U && configured_mode == WIFI_MODE_STA);

    bits = BIT_CON_STA_OK | BIT_DENIED_STA | BIT_WEATHER_PENDING;
    fail_stop = true;
    set_wifi(&device, INIT_AP);
    assert(running && registrations == 4U && stops == 0U && delays == 0U && fallbacks == 1U);
    assert((bits & BIT_CON_STA_OK) != 0U);
    fail_stop = false;

    fail_config = true;
    set_wifi(&device, INIT_AP);
    assert(!running && !allocated && registrations == 0U && stops == 1U && delays == 1U);
    assert((bits & BIT_CON_STA_OK) == 0U && (bits & BIT_WEATHER_PENDING) != 0U);
    fail_config = false;

    fail_start = true;
    set_wifi(&device, INIT_AP);
    assert(!allocated && registrations == 0U && fallbacks == 3U);
    fail_start = false;
    set_wifi(&device, INIT_AP);
    set_wifi(&device, INIT_AP);
    assert(running && starts == 2U && configured_mode == WIFI_MODE_AP);

    bits &= ~BIT_DENIED_STA;
    set_wifi(&device, START_STA);
    assert(running && starts == 3U && stops == 2U && configured_mode == WIFI_MODE_STA);
    set_wifi(&device, CLOSE_CUR_CON);
    set_wifi(&device, CLOSE_CUR_CON);
    assert(!allocated && !running && registrations == 0U && stops == 3U);
    test_router_returns();
    test_connect_error_on_start();
    return 0;
}
