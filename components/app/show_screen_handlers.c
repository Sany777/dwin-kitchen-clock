#include "show_screen_handlers.h"
#include "dwin_drivers.h"
#include "dashboard_utils.h"
#include "dwin_help.h"
#include "esp_app_desc.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "espnow_devices.h"
#include "freshness_utils.h"
#include "parser.h"
#include "show_data.h"
#include "wifi_dwin.h"
#include <stdarg.h>

static const uint8_t FONT_BODY = 2;
static const uint8_t FONT_LARGE = 3;
static const uint8_t FONT_CLOCK = 6;

#define SIZE_USED_COLORS 10
const uint16_t USED_COLORS[SIZE_USED_COLORS] = {
    WHITE, CYAN, SKY, GREY, VIOLET, LEMON, RED, GREEN, AQUA, ORANGE};

static const char *COLOR_NAME[SIZE_USED_COLORS] = {
    "WHITE", "CYAN", "SKY", "GREY", "VIOLET",
    "LEMON", "RED",  "GREEN", "AQUA", "ORANGE"};

static const char *WEEK_DAY[SIZE_WEEK] = {
    "Monday", "Tuesday", "Wednesday", "Thursday",
    "Friday", "Saturday", "Sunday"};

static const char *ITEM_COLOR_NAME[COLOR_INTERFACE_NUMBER] = {
    "Clock", "Desc", "Info"};

static bool is_light_theme(void) {
  return (xEventGroupGetBits(dwin_event_group) & BIT_LIGHT_THEME) != 0;
}

static uint16_t adapt_color(uint16_t color) {
  if (!is_light_theme()) {
    return color;
  }
  switch (color) {
  case WHITE:
    return INK;
  case GREY:
    return SLATE_DARK;
  case GREEN:
  case LEMON:
    return GREEN_DARK;
  case RED:
    return RED_DARK;
  case ORANGE:
  case YELLOW:
    return AMBER_DARK;
  case CYAN:
  case SKY:
  case AQUA:
    return TEAL_DARK;
  case VIOLET:
    return VIOLET_DARK;
  case BLUE:
    return BLUE_DARK;
  default:
    return color;
  }
}

static void print_at(uint16_t x, uint16_t y, uint16_t color, uint8_t font,
                     const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  dwin_vprintf_at(y, x, adapt_color(color), font, fmt, args);
  va_end(args);
}

static const char *currency_trend_arrow(currency_state_t state) {
  switch (state) {
  case GO_UP:
    return "^";
  case GO_DOWN:
    return "v";
  default:
    return "=";
  }
}

static uint16_t currency_trend_color(currency_state_t state) {
  switch (state) {
  case GO_UP:
    return GREEN;
  case GO_DOWN:
    return RED;
  default:
    return GREY;
  }
}

void show_info_handler(const dwin_data_t *main_data, int32_t state,
                       void *event_data) {
  uint8_t mac[8];
  uint16_t y = 52;
  print_at(18, y, color_INFO, FONT_BODY, "Target: %s", CONFIG_IDF_TARGET);
  y += 22;
  if (esp_read_mac(mac, ESP_MAC_WIFI_STA) == ESP_OK) {
    print_at(18, y, color_INFO, FONT_BODY, "STA MAC: " MACSTR, MAC2STR(mac));
    y += 22;
  }
  if (esp_read_mac(mac, ESP_MAC_BT) == ESP_OK) {
    print_at(18, y, color_INFO, FONT_BODY, "BT  MAC: " MACSTR, MAC2STR(mac));
    y += 22;
  }
  print_at(18, y, color_DESC, FONT_BODY, "AP: %s / %s", DEVICE_AP_WIFI_SSID,
           DEVICE_AP_WIFI_PASSWORD);
  y += 22;
  print_at(18, y, color_DESC, FONT_BODY, "URL: %s:%u", DEVICE_AP_IP,
           DEVICE_AP_SERVER_PORT);
  y += 26;

  esp_chip_info_t chip_info;
  uint32_t flash_size = 0;
  esp_chip_info(&chip_info);
  esp_flash_get_size(NULL, &flash_size);
  print_at(18, y, color_INFO, FONT_BODY, "%s rev %d.%d | %uMB | heap %luB",
           CONFIG_IDF_TARGET, chip_info.revision / 100,
           chip_info.revision % 100,
           (unsigned)(flash_size / (1024U * 1024U)),
           (unsigned long)esp_get_minimum_free_heap_size());
  y += 24;

  const esp_app_desc_t *app_desc = esp_app_get_description();
  if (app_desc != NULL) {
    print_at(18, y, color_DESC, FONT_BODY, "FW %s (%s)", app_desc->version,
             app_desc->date);
  }
}

void show_screen_ap(const dwin_data_t *main_data, int32_t state,
                    void *event_data) {
  print_at(26, 62, color_INFO, 1U, "Wi-Fi SSID : %s",
           DEVICE_AP_WIFI_SSID);
  print_at(26, 92, color_INFO, 1U, "Password   : %s",
           DEVICE_AP_WIFI_PASSWORD);
  print_at(26, 122, color_DESC, 1U, "Open URL   : %s:%u",
           DEVICE_AP_IP, DEVICE_AP_SERVER_PORT);

  if ((state == STATION_JOINE || state == STATION_LEAVE) && event_data != NULL) {
    const uint8_t *mac = (const uint8_t *)event_data;
    const char *action =
        (state == STATION_JOINE) ? "Connected" : "Disconnected";
    print_at(26, 168, state == STATION_JOINE ? GREEN : ORANGE, 1U,
             "%s: " MACSTR, action, MAC2STR(mac));
  } else {
    print_at(26, 168, color_DESC, 1U, "Waiting for client...");
  }
}

void show_screen_ssid(const dwin_data_t *main_data, int32_t command,
                      void *event_data) {
  if (command != UPDATE_DATA_COMPLETE || event_data == NULL) {
    return;
  }
  wifi_scan_view_t view;
  memcpy(&view, event_data, sizeof(view));
  if (view.count == 0U || view.records == NULL) {
    print_at(20, 74, color_DESC, FONT_BODY, "No WiFi network found");
    return;
  }

  for (uint8_t row = 0; row < view.count; row++) {
    const wifi_ap_record_t *record = &view.records[row];
    const uint16_t y = 65 + (uint16_t)row * 18;
    print_at(14, y, GET_COLOR_AREA(row), 1U, "%2u %-32.32s %-5.5s %3u %.7s",
             (unsigned int)view.first + row + 1U, record->ssid,
             parser_get_rssi_description(record->rssi), (unsigned int)record->primary,
             parser_get_auth_mode(record->authmode));
  }
}

void show_screen_settings(const dwin_data_t *main_data, int32_t id,
                          void *event_data) {
  EventBits_t xEventGroup = xEventGroupGetBits(dwin_event_group);
  uint16_t status_color = COLOR_DISABLE;
  const char *status_text = "SSID not found";
  if (xEventGroup & BIT_PROCESS) {
    status_color = COLOR_ENABLE;
    status_text = "Connecting...";
  } else if (xEventGroup & BIT_CON_STA_OK) {
    status_color = (xEventGroup & BIT_WEATHER_OK) ? GREEN : ORANGE;
    status_text = (xEventGroup & BIT_WEATHER_OK)            ? "WiFi & Weather OK"
                  : (xEventGroup & BIT_RESPONSE_400_SERVER) ? "WiFi OK, bad API key"
                                                            : "WiFi OK, no weather";
  } else if (xEventGroup & BIT_SSID_FOUND) {
    status_color = RED;
    status_text = "Wrong WiFi password";
  }
  print_at(16, 44, status_color, FONT_BODY, "%s", status_text);

  print_at(20, 70, GET_COLOR_AREA(AREA_SSID), 1U, "SSID : %s",
           name_SSID);

  const uint16_t api_color =
      (xEventGroup & BIT_WRONG_API_KEY) ? RED : GET_COLOR_AREA(AREA_API);
  char masked_password[MAX_STR_LEN + 1U];
  const char *visible_password = "********";
  if (area_SCREEN == AREA_PASSWORD) {
    if ((xEventGroup & BIT_SECURITY) != 0U) {
      const size_t length = strnlen(pwd_WIFI, MAX_STR_LEN);
      memset(masked_password, '*', length);
      masked_password[length] = '\0';
      visible_password = masked_password;
    } else {
      visible_password = pwd_WIFI;
    }
  }
  print_at(20, 93, GET_COLOR_AREA(AREA_PASSWORD), 1U, "Pass : %.48s", visible_password);

  print_at(20, 116, GET_COLOR_AREA(AREA_CITY), 1U, "City : %s",
           name_CITY);
  print_at(20, 139, api_color, 1U, "API  : %s",
           area_SCREEN == AREA_API ? api_KEY : "********");
}

void show_screen_notify(const dwin_data_t *main_data, int32_t cur_day,
                        void *event_data) {
  for (uint8_t day = 0; day < SIZE_WEEK; day++) {
    const uint16_t y = 51 + (uint16_t)day * 31;
    const bool active = IS_DAY_ACTIVE(day);
    print_at(18, y, cur_day == day ? COLOR_ENABLE : COLOR_DISABLE, FONT_BODY,
             "%.3s", WEEK_DAY[day]);
    print_at(104, y, active ? GREEN : GREY, FONT_BODY, "%s",
             active ? "ON" : "OFF");
  }

  print_at(176, 49, IS_DAY_ACTIVE(cur_day) ? COLOR_ENABLE : COLOR_DISABLE,
           FONT_BODY, "%s", WEEK_DAY[cur_day]);

  for (int notif = 0; notif < NOTIF_PER_DAY; notif++) {
    const uint16_t y = 76 + (uint16_t)notif * 25;
    const uint8_t area_h = (uint8_t)(notif * 2);
    const uint8_t area_m = (uint8_t)(notif * 2 + 1);
    const bool active = IS_NOTIF_ACTIVE(notif, cur_day);
    print_at(186, y, GET_COLOR_AREA(area_h), FONT_BODY, "%2.2d",
             VALUE_NOTIF_HOUR(notif, cur_day));
    print_at(262, y, GET_COLOR_AREA(area_m), FONT_BODY, "%2.2d",
             VALUE_NOTIF_MIN(notif, cur_day));
    print_at(356, y, active ? GREEN : GREY, FONT_BODY, "%s",
             active ? "ON" : "OFF");
  }
}

void show_color_screen_handler(const dwin_data_t *main_data, int32_t id,
                               void *event_data) {
  for (int i = 0; i < COLOR_INTERFACE_NUMBER; i++) {
    const uint16_t x = 22 + (uint16_t)i * 154;
    print_at(x, 50, GET_COLOR(colors_INTERFACE[i]), FONT_BODY, "%s%s%s",
             area_SCREEN == i ? "[" : " ", ITEM_COLOR_NAME[i],
             area_SCREEN == i ? "]" : "");
  }

  for (int idx = 0; idx < SIZE_USED_COLORS; idx++) {
    const uint16_t col = (uint16_t)(idx / 5);
    const uint16_t row = (uint16_t)(idx % 5);
    const uint16_t x = 28 + col * 224;
    const uint16_t y = 90 + row * 24;
    const bool selected =
        GET_COLOR(idx) == GET_COLOR(colors_INTERFACE[area_SCREEN]);
    print_at(x, y, GET_COLOR(idx), FONT_BODY, "%-6s %s", COLOR_NAME[idx],
             selected ? "<--" : "");
  }

  print_at(24, 232, WHITE, 1U, "Text palette: %s",
           is_light_theme() ? "Light" : "Dark ");
}

void show_screen_state(const dwin_data_t *main_data, int32_t id,
                       void *event_data) {
  EventBits_t xEventGroup = xEventGroupGetBits(dwin_event_group);
  espnow_device_info_t devices[MAX_SLAVE_DEVICES] = {0};
  const size_t device_count =
      espnow_devices_snapshot(devices, MAX_SLAVE_DEVICES);
  const int64_t now_us = esp_timer_get_time();

  print_at(16, 48, color_DESC, FONT_BODY, "ESP-NOW devices:");
  for (size_t i = 0; i < MAX_SLAVE_DEVICES; i++) {
    const uint16_t y = 70 + (uint16_t)i * 18;
    if (i < device_count) {
      const int64_t age_sec = (now_us - devices[i].last_seen_us) / 1000000;
      print_at(16, y, color_INFO, FONT_BODY, "%02X:%02X:%02X %ddBm %llds",
               devices[i].mac[3], devices[i].mac[4], devices[i].mac[5],
               devices[i].rssi, (long long)age_sec);
    } else if (device_count == 0 && i == 0) {
      print_at(16, y, GREY, FONT_BODY, "No ESP-NOW packets");
    } else {
      print_at(16, y, GREY, FONT_BODY, "                       ");
    }
  }

  print_at(16, 152, (xEventGroup & BIT_CON_STA_OK) ? GREEN : RED, FONT_BODY,
           "WiFi: %s",
           (xEventGroup & BIT_CON_STA_OK) ? "OK"
           : (xEventGroup & BIT_SSID_FOUND) ? "bad pass"
                                            : "no SSID");
  print_at(16, 174, (xEventGroup & BIT_WEATHER_OK) ? GREEN : ORANGE, FONT_BODY,
           "Weather: %s",
           (xEventGroup & BIT_WEATHER_OK) ? "OK"
           : ((xEventGroup & BIT_RESPONSE_400_SERVER) &&
              (xEventGroup & BIT_CON_STA_OK))
               ? "bad key"
               : "offline");
  print_at(16, 194,
           (xEventGroup & BIT_SNTP_ALLOW)
               ? ((xEventGroup & BIT_SNTP_WORK) ? GREEN : ORANGE)
               : GREY,
           FONT_BODY, "SNTP: %s",
           (xEventGroup & BIT_SNTP_ALLOW)
               ? ((xEventGroup & BIT_SNTP_WORK) ? "OK" : "wait")
               : "off");

  print_at(356, 68, (xEventGroup & BIT_SECURITY) ? GREEN : GREY, FONT_BODY,
           "%s", (xEventGroup & BIT_SECURITY) ? "ON" : "OFF");
  print_at(356, 126, (xEventGroup & BIT_SOUNDS_ALLOW) ? GREEN : GREY, FONT_BODY,
           "%s", (xEventGroup & BIT_SOUNDS_ALLOW) ? "ON" : "OFF");
  print_at(356, 184, (xEventGroup & BIT_SNTP_ALLOW) ? GREEN : GREY, FONT_BODY,
           "%s", (xEventGroup & BIT_SNTP_ALLOW) ? "ON" : "OFF");
}

void show_clock_handler(const dwin_data_t *main_data, int32_t offset_time,
                        void *event_data) {
  EventBits_t xEventGroup = xEventGroupGetBits(dwin_event_group);
  struct tm *cur_time = (struct tm *)event_data;

  print_at(24, 51, WHITE, FONT_BODY, "%s",
           (xEventGroup & BIT_SNTP_ALLOW) ? "SNTP" : "Manual");
  print_at(134, 51,
           (xEventGroup & BIT_SNTP_WORK) ? GREEN
           : (xEventGroup & BIT_IS_TIME) ? color_DESC
                                         : ORANGE,
           FONT_BODY, "%s",
           (xEventGroup & BIT_SNTP_WORK) ? "Sync OK"
           : (xEventGroup & BIT_IS_TIME) ? "Local"
                                         : "No time");
  print_at(380, 51, color_INFO, FONT_BODY, "%+3d", (int)offset_time);

  print_at(78, 98, GET_COLOR_AREA(AREA_YEAR), FONT_BODY, "%4d",
           1900 + cur_time->tm_year);
  print_at(238, 98, GET_COLOR_AREA(AREA_MONTH), FONT_BODY, "%2.2d",
           cur_time->tm_mon);
  print_at(394, 98, GET_COLOR_AREA(AREA_DAY), FONT_BODY, "%2.2d",
           cur_time->tm_mday);
  print_at(78, 136, GET_COLOR_AREA(AREA_HOUR), FONT_BODY, "%2.2d",
           cur_time->tm_hour);
  print_at(238, 136, GET_COLOR_AREA(AREA_MIN), FONT_BODY, "%2.2d",
           cur_time->tm_min);
  print_at(394, 136, GET_COLOR_AREA(AREA_SEC), FONT_BODY, "%2.2d",
           cur_time->tm_sec);
}

static void print_data_age(uint16_t x, uint16_t y, const char *label,
                           int64_t updated_at_us, int64_t now_us, bool fresh, uint16_t color)
{
  char text[36];
  int64_t minutes;
  if (!dashboard_data_age_minutes(updated_at_us, now_us, &minutes)) {
    snprintf(text, sizeof(text), "%s: no data", label);
  } else if (minutes < 60) {
    snprintf(text, sizeof(text), "%s: %lldm%s", label, (long long)minutes,
             fresh ? "" : " expired");
  } else {
    snprintf(text, sizeof(text), "%s: %lldh%s", label, (long long)(minutes / 60),
             fresh ? "" : " expired");
  }
  print_at(x, y, fresh ? color : GREY, 1U, "%-25.25s", text);
}

static bool show_agenda_events(const dwin_data_t *main_data, const struct tm *local_time)
{
  agenda_event_t events[2];
  const size_t count = agenda_upcoming(main_data->agenda_text, local_time, events);
  if (count == 0U) {
    return false;
  }
  const unsigned int current_minute = (unsigned int)(local_time->tm_hour * 60 + local_time->tm_min);
  char line[24];
  for (size_t i = 0U; i < 2U; i++) {
    line[0] = '\0';
    if (i < count) {
      const char tomorrow = current_minute + events[i].minutes_until >= 1440U ? '+' : ' ';
      snprintf(line, sizeof(line), "%c%02u:%02u %.8s", tomorrow, events[i].hour, events[i].minute, events[i].title);
    }
    print_at(334, (uint16_t)(205U + 11U * i), color_INFO, 1U, "%-16.16s", line);
  }
  return true;
}

static void show_next_panel_event(const dwin_data_t *main_data, const struct tm *local_time, int64_t now_us)
{
  char text[32] = "No reminders";
  unsigned int minutes;
  const bool clock_valid = (xEventGroupGetBits(dwin_event_group) & BIT_IS_TIME) != 0U;
  if (main_data->timer_deadline_us == 0 && clock_valid && show_agenda_events(main_data, local_time)) {
    return;
  }
  print_at(334, 205, color_INFO, 1U, "%-16s", "");
  if (main_data->timer_deadline_us > 0) {
    if (main_data->timer_deadline_us <= now_us) {
      snprintf(text, sizeof(text), "Timer done");
    } else {
      const long long seconds = (long long)((main_data->timer_deadline_us - now_us + 999999) / 1000000);
      snprintf(text, sizeof(text), "Timer %02u:%02u:%02u",
               (unsigned int)(seconds / 3600 % 24), (unsigned int)(seconds / 60 % 60),
               (unsigned int)(seconds % 60));
    }
  } else if (!clock_valid) {
    snprintf(text, sizeof(text), "Time not set");
  } else if (dashboard_next_reminder(main_data->notif_data, NOTIF_PER_DAY, local_time->tm_wday,
                                     local_time->tm_hour, local_time->tm_min, &minutes)) {
    if (minutes == 0U) {
      snprintf(text, sizeof(text), "Reminder now");
    } else if (minutes < 60U) {
      snprintf(text, sizeof(text), "Reminder %um", minutes);
    } else if (minutes < 1440U) {
      snprintf(text, sizeof(text), "Next %uh %um", minutes / 60U, minutes % 60U);
    } else {
      snprintf(text, sizeof(text), "Next %ud %uh", minutes / 1440U, minutes / 60U % 24U);
    }
  }
  print_at(334, 216, color_INFO, 1U, "%-16.16s", text);
}

static void show_room_sensor(const dwin_data_t *main_data, int64_t now_us)
{
  room_sensor_sample_t sample;
  if (!espnow_room_sensor_snapshot(&sample)) {
    print_at(334, 140, GREY, 1U, "%-16s", "Room: no sensor");
    print_at(334, 151, GREY, 1U, "%-16s", "");
    return;
  }

  const bool fresh = timestamp_is_fresh(sample.updated_at_us, now_us, ROOM_SENSOR_MAX_AGE_US);
  char reading[24];
  snprintf(reading, sizeof(reading), "In %.1fC %.0f%%",
           (double)sample.temperature_centi_c / 100.0,
           (double)sample.humidity_centi_percent / 100.0);
  print_at(334, 140, fresh ? color_INFO : GREY, 1U, "%-16.16s", reading);
  print_at(334, 151, GREY, 1U, "%-16s", fresh ? "" : "Sensor old");
}

static void show_rain_summary(const dwin_data_t *main_data, bool fresh)
{
  const weather_data_t *weather = &main_data->weather_data;
  uint8_t probability;
  int64_t slot;
  const int64_t now_epoch = (int64_t)time(NULL);
  const bool clock_valid = (xEventGroupGetBits(dwin_event_group) & BIT_IS_TIME) != 0U;
  if (fresh && clock_valid &&
      dashboard_next_rain(weather->pop, NUMBER_DATA_WEATHER, weather->first_slot_epoch,
                          now_epoch, &probability, &slot)) {
    struct tm local_time;
    dwin_local_time((time_t)slot, &local_time);
    print_at(20, 92, color_INFO, 1U, "Rain %u%% at %02d:%02d          ",
             (unsigned int)probability, local_time.tm_hour, local_time.tm_min);
  } else {
    print_at(20, 92, color_DESC, 1U, "%-29.29s", weather->description);
  }
}

static void show_feels_like(const weather_data_t *weather, unsigned int slot,
                            uint16_t x, uint16_t y, bool with_unit)
{
  if ((weather->feels_like_mask & (1U << slot)) == 0U) {
    print_at(x, y, GREY, 1U, "--");
    return;
  }
  const float value = weather->feels_like[slot];
  print_at(x, y, dwin_help_get_color_temp(value), 1U, with_unit ? "%+.1f C" : "%+.1f", value);
}

static void show_forecast_columns(const dwin_data_t *main_data)
{
  const weather_data_t *weather = &main_data->weather_data;
  for (unsigned int slot = 0; slot < NUMBER_DATA_WEATHER; slot++) {
    const uint16_t x = (uint16_t)(79U + slot * 65U);
    if (slot >= weather->forecast_count) {
      print_at(x, 64, GREY, 1U, "--");
      continue;
    }
    if (weather->first_slot_epoch > 0) {
      const int64_t epoch = weather->first_slot_epoch + (int64_t)slot * STEP_DT_TX * 3600;
      struct tm local_time;
      dwin_local_time((time_t)epoch, &local_time);
      print_at(x, 64, color_INFO, 1U, "%02d:%02d", local_time.tm_hour, local_time.tm_min);
    } else {
      print_at(x, 64, GREY, 1U, "--");
    }
    print_at(x, 104, dwin_help_get_color_temp(weather->temp[slot]), 1U, "%+.1f", weather->temp[slot]);
    show_feels_like(weather, slot, x, 144, false);
    print_at(x, 184, weather->pop[slot] > 60 ? VIOLET : color_INFO, 1U, "%u%%",
             (unsigned int)weather->pop[slot]);
    print_at(x, 224, color_DESC, 1U, "%.1fm/s", weather->wind_speed[slot]);
  }
}

static void show_panel_details(const dwin_data_t *main_data, int64_t now_us, bool online,
                               bool weather_data_fresh)
{
  const int64_t weather_updated_at = main_data->weather_data.updated_at_us;
  const int64_t rates_updated_at = main_data->cur_value.updated_at_us;
  const bool rates_fresh =
      dwin_panel_sample_is_current(rates_updated_at, now_us);
  print_at(16, 8, GREEN, 1U, "%.40s", name_CITY);
  print_data_age(16, 23, online ? "Weather" : "WX offline",
                 weather_updated_at, now_us, weather_data_fresh, color_DESC);
  print_data_age(225, 23, "Rates", rates_updated_at, now_us, rates_fresh, color_DESC);
  if (weather_data_fresh) {
    show_forecast_columns(main_data);
  } else {
    print_at(87, 64, GREY, 1U, "No current forecast");
  }
}

static void show_currency_row(uint16_t y, float buy, float sell, currency_state_t trend,
                              bool visible, uint16_t info_color)
{
  if (!visible || buy <= 0.0f || sell <= 0.0f) {
    print_at(211, y, GREY, 1U, " -- / -- ");
    return;
  }
  char rates[12];
  const int size = snprintf(rates, sizeof(rates), "%5.2f/%5.2f", buy, sell);
  if (size != (int)sizeof(rates) - 1) {
    print_at(211, y, GREY, 1U, " -- / -- ");
    return;
  }
  print_at(211, y, info_color, 1U, "%s", rates);
  print_at(301, y, currency_trend_color(trend), 1U, "%s", currency_trend_arrow(trend));
}

static void show_main_rates(const dwin_data_t *main_data, int64_t now_us)
{
  const bool fresh = dwin_panel_sample_is_current(main_data->cur_value.updated_at_us, now_us);
  show_currency_row(16, usd_Bay, usd_Sale, usd_State, fresh, color_INFO);
  show_currency_row(40, eur_Bay, eur_Sale, eur_State, fresh, color_INFO);
}

void show_screen_main(const dwin_data_t *main_data, int32_t id,
                      void *time_pv) {
  const int64_t now_us = esp_timer_get_time();
  if ((uint8_t)id == KEY_TIMER_TICK) {
    show_next_panel_event(main_data, time_pv, now_us);
    return;
  }
  const bool online = (xEventGroupGetBits(dwin_event_group) & BIT_CON_STA_OK) != 0U;
  const int64_t weather_updated_at = main_data->weather_data.updated_at_us;
  const bool weather_data_fresh =
      dwin_panel_sample_is_current(weather_updated_at, now_us);
  if ((uint8_t)id == DETAILS_SCREEN) {
    show_panel_details(main_data, now_us, online, weather_data_fresh);
    return;
  }

  struct tm *cur_time = (struct tm *)time_pv;
  print_at(20, 140, color_CLOCK, FONT_BODY, "%s %d",
           WEEK_DAY[cur_time->tm_wday % 7], cur_time->tm_mday);
  if ((uint8_t)id == IS_NOTIFICATION) {
    print_at(260, 140, ORANGE, FONT_BODY, "[!]");
  }
  print_at(40, 166, color_CLOCK, FONT_CLOCK, "%2.2d:%2.2d", cur_time->tm_hour,
           cur_time->tm_min);

  show_next_panel_event(main_data, cur_time, now_us);
  show_room_sensor(main_data, now_us);
  if (weather_data_fresh && main_data->weather_data.weather_pic != NO_WEATHER_PIC) {
    print_at(76, 16, dwin_help_get_color_temp(temp_OUTDOOR), 1U,
             "%+2.1f C", temp_OUTDOOR);
    show_feels_like(&main_data->weather_data, 0, 76, 40, true);
    print_at(76, 64, color_INFO, 1U, "%u%%", (unsigned int)PoP[0]);
    show_rain_summary(main_data, weather_data_fresh);
    print_at(64, 240, color_INFO, FONT_BODY, "%2.2d:%2.2d - %2.2d:%2.2d",
             sunrise_HOUR, sunrise_MIN, sunset_HOUR, sunset_MIN);
  } else {
    print_at(76, 16, GREY, 1U, "%s", online ? "Wait" : "Offline");
    print_at(76, 40, GREY, 1U, "--");
    print_at(76, 64, GREY, 1U, "--");
    print_at(20, 92, GREY, 1U, "No forecast");
  }
  show_main_rates(main_data, now_us);
}

void show_screen_timer(const dwin_data_t *main_data, int32_t key,
                       void *event_data) {
  static int last_timer_minute = -1;
  if ((uint8_t)key == TIMER_RUN) {
    struct tm now_tm;
    wifi_dwin_get_time_tm(&now_tm);
    if (now_tm.tm_min != last_timer_minute) {
      last_timer_minute = now_tm.tm_min;
      print_at(196, 56, color_DESC, FONT_BODY, "%2.2d:%2.2d", now_tm.tm_hour,
               now_tm.tm_min);
    }
    const int hours = main_data->timer_data[INDEX_HOUR_T];
    const int minutes = main_data->timer_data[INDEX_MIN_T];
    const int seconds = main_data->timer_data[INDEX_SEC_T];
    const uint16_t color = minutes > 2 ? color_CLOCK : (minutes == 1 ? LEMON : ORANGE);
    if (hours != 0) {
      print_at(56, 118, color, FONT_CLOCK, "%2.2d:%2.2d:%2.2d", hours, minutes, seconds);
    } else if (minutes != 0) {
      print_at(110, 118, color, FONT_CLOCK, "%2.2d:%2.2d", minutes, seconds);
    } else {
      print_at(190, 118, color, FONT_CLOCK, "%2.2d", seconds);
    }
  } else {
    last_timer_minute = -1;
    for (int i = 0; i < SIZE_TIMER; i++) {
      const uint16_t x = 44 + (uint16_t)i * 154;
      print_at(x, 72, GET_COLOR_AREA(i), FONT_CLOCK, "%2.2d", main_data->timer_data[i]);
    }
  }
}

void welcome(void) {
  print_at(150, 110, SKY, FONT_LARGE, "Starting...");
}
