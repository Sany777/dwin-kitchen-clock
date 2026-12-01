#include "screen_handlers.h"
#include "dwin_server.h"
#include "esp_wifi.h"
#include "dwin_services.h"
#include "dwin_timer.h"
#include "show_screen_handlers.h"
#include "dwin_memory.h"
#include "wifi_dwin.h"
#include "dwin_help.h"
#include "dwin_drivers.h"
#include "show_data.h"
#include "string_utils.h"

static void initialize_info_screen(uint8_t command) {
  if (command == KEY_INIT) {
    dwin_set_picture(DEVICE_INFO_PIC);
    vTaskDelay(DELAY_CHANGE_PIC);
    show_screen(UPDATE_DATA_COMPLETE, NULL, 0);
  }
}

static char *get_settings_buffer(dwin_data_t *main_data, uint8_t area) {
  switch (area) {
  case AREA_PASSWORD:
    return pwd_WIFI;
  case AREA_CITY:
    return name_CITY;
  case AREA_API:
    return api_KEY;
  case AREA_SSID:
    return name_SSID;
  default:
    return NULL;
  }
}

static void fail_wifi_scan(bool *scan_active, esp_err_t err) {
  ESP_LOGE("WiFi", "Access point scan failed: %s", esp_err_to_name(err));
  esp_wifi_clear_ap_list();
  *scan_active = false;
  xEventGroupClearBits(dwin_event_group, BIT_DENIED_STA);
  dwin_timer_set_new_command(START_STA);
  dwin_timer_set_new_command(MAIN_SCREEN);
}

void screen_handler_info(dwin_data_t *main_data, uint8_t command, uint8_t symbol) {
  initialize_info_screen(command);
}

static esp_err_t scan_wifi_networks(wifi_ap_record_t *records, uint16_t *count, bool *active)
{
  esp_err_t err = ESP_OK;
  if (!*active) {
    err = esp_wifi_stop();
    if (err != ESP_OK) {
      return err;
    }
    xEventGroupSetBits(dwin_event_group, BIT_DENIED_STA);
    *active = true;
    err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err == ESP_OK) {
      err = esp_wifi_start();
    }
  }
  if (err == ESP_OK) {
    err = esp_wifi_scan_start(NULL, true);
  }
  if (err == ESP_OK) {
    err = esp_wifi_scan_get_ap_num(count);
  }
  if (err != ESP_OK || *count == 0U) {
    return err;
  }
  if (*count > MAX_SCAN_LIST_SIZE) {
    *count = MAX_SCAN_LIST_SIZE;
  }
  return esp_wifi_scan_get_ap_records(count, records);
}

void screen_handler_wifi_scan(dwin_data_t *main_data, uint8_t command,
                             uint8_t symbol) {
  static wifi_ap_record_t records[MAX_SCAN_LIST_SIZE];
  static uint16_t count;
  static uint8_t first;
  static bool active;
  if (command == KEY_CLOSE) {
    if (active) {
      esp_wifi_clear_ap_list();
      active = false;
      xEventGroupClearBits(dwin_event_group, BIT_DENIED_STA);
    }
    dwin_timer_set_new_command(START_STA);
    return;
  }

  if (command == KEY_INIT || command == KEY_SYNC) {
    const esp_err_t err = scan_wifi_networks(records, &count, &active);
    if (err != ESP_OK) {
      fail_wifi_scan(&active, err);
      return;
    }
    first = 0U;
    area_SCREEN = UINT8_MAX;
  } else if (KEY_IS_AREA_SCAN_SSID(command)) {
    const uint8_t row = GET_AREA_VALUE(command);
    const size_t index = (size_t)first + row;
    if (row >= MAX_SSID_PEER_SCREEN || index >= count) {
      return;
    }
    if (area_SCREEN == row) {
      char selected_ssid[sizeof(name_SSID)];
      if (!copy_bounded_string(selected_ssid, sizeof(selected_ssid),
                               (const char *)records[index].ssid, sizeof(records[index].ssid))) {
        return;
      }
      xSemaphoreTake(dwin_data_mutex, portMAX_DELAY);
      memcpy(name_SSID, selected_ssid, sizeof(name_SSID));
      xSemaphoreGive(dwin_data_mutex);
      show_data_send_message("The SSID has been set");
    }
    area_SCREEN = row;
  } else if (command == KEY_NEXT && count > MAX_SSID_PEER_SCREEN) {
    first = first == 0U ? MAX_SSID_PEER_SCREEN : 0U;
    area_SCREEN = UINT8_MAX;
  } else {
    return;
  }

  const uint16_t remaining = count - first;
  const wifi_scan_view_t view = {
      .records = &records[first],
      .count = (uint8_t)(remaining > MAX_SSID_PEER_SCREEN ? MAX_SSID_PEER_SCREEN : remaining),
      .first = first,
  };
  _Static_assert(sizeof(view) <= sizeof(((show_queue_data_t *)0)->data), "Scan view fits render queue");
  // Older messages can refer to the scan buffer before it was refreshed.
  cur_view_generation++;
  xQueueReset(show_queue);
  dwin_set_picture(SEARCH_PIC);
  show_screen(UPDATE_DATA_COMPLETE, &view, sizeof(view));
}

void screen_handler_ap(dwin_data_t *main_data, uint8_t command, uint8_t symbol) {
  if (command == KEY_INIT) {
    dwin_set_picture(AP_PIC);
    vTaskDelay(DELAY_CHANGE_PIC);
    xEventGroupSetBits(dwin_event_group, BIT_DENIED_STA);
    if (start_server(main_data) == ESP_OK) {
      dwin_timer_set_periodic_event(MAIN_SCREEN, DELAY_AUTOCLOSE, ONLY_ONCE);
      show_screen(UPDATE_DATA_COMPLETE, NULL, 0);
      dwin_timer_set_new_command(INIT_AP);
    } else {
      stop_server();
      xEventGroupClearBits(dwin_event_group, BIT_DENIED_STA);
      dwin_timer_set_new_command(MAIN_SCREEN);
    }
  } else if (command == KEY_CLOSE) {
    stop_server();
    xEventGroupClearBits(dwin_event_group, BIT_DENIED_STA);
    dwin_timer_set_new_command(START_STA);
  } else if (command == STATION_JOINE) {
    dwin_timer_remove_periodic_event(MAIN_SCREEN);
  }
}

typedef struct {
  size_t position;
  picture_t picture;
  bool save_on_close;
} settings_editor_t;

static void select_settings_field(dwin_data_t *data, settings_editor_t *editor, uint8_t field)
{
  data->area = field;
  const char *value = get_settings_buffer(data, field);
  editor->position = value != NULL ? strlen(value) : 0U;
}

static void save_settings(dwin_data_t *data)
{
  static const data_identification_t keys[] = {DATA_API, DATA_CITY, DATA_PWD, DATA_SSID};
  for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
    dwin_memory_write(data, keys[i]);
  }
}

static void edit_settings_text(dwin_data_t *data, settings_editor_t *editor,
                               uint8_t command, uint8_t symbol)
{
  char *value = get_settings_buffer(data, data->area);
  if (value == NULL) {
    return;
  }
  if (command == KEY_DELETE) {
    editor->position = 0U;
    value[0] = '\0';
  } else if (command == KEY_BACKSPACE) {
    if (editor->position > 0U) {
      value[--editor->position] = '\0';
    }
  } else if (editor->position < MAX_STR_LEN) {
    const bool space_allowed = data->area == AREA_SSID || data->area == AREA_PASSWORD;
    if (data->area == AREA_CITY) {
      if (!KEY_IS_CHAR(symbol)) {
        return;
      }
      if (editor->position == 0U && symbol >= 'a' && symbol <= 'z') {
        symbol = (uint8_t)(symbol + 'A' - 'a');
      }
    } else if (!KEY_IS_SYMBOL(symbol) && !(symbol == ' ' && space_allowed)) {
      return;
    }
    value[editor->position++] = (char)symbol;
    value[editor->position] = '\0';
  }
}

void screen_handler_settings(dwin_data_t *main_data, uint8_t command, uint8_t symbol)
{
  static settings_editor_t editor;
  if (KEY_IS_AREA_SETTING(command)) {
    select_settings_field(main_data, &editor, GET_AREA_VALUE(command));
  } else {
    switch (command) {
    case KEY_INIT:
      dwin_set_picture(SETTING_LOW_LETTER_PIC);
      vTaskDelay(DELAY_CHANGE_PIC);
      dwin_timer_set_periodic_event(START_STA, 2, ONLY_ONCE);
      editor.picture = SETTING_LOW_LETTER_PIC;
      select_settings_field(main_data, &editor, AREA_SSID);
      break;
    case KEY_CLOSE:
      if (editor.save_on_close) {
        save_settings(main_data);
        editor.save_on_close = false;
      }
      return;
    case KEY_SYNC:
      xEventGroupSetBits(dwin_event_group, BIT_PROCESS);
      dwin_timer_set_periodic_event(GET_WEATHER, 1, ONLY_ONCE);
      break;
    case UPDATE_WEATHER_COMPLETE:
      xEventGroupClearBits(dwin_event_group, BIT_PROCESS);
      dwin_set_picture(editor.picture);
      vTaskDelay(DELAY_CHANGE_PIC);
      break;
    case KEY_ENTER:
      editor.save_on_close = true;
      break;
    case KEY_SETTING_SCREEN_LOW:
      editor.picture = SETTING_LOW_LETTER_PIC;
      break;
    case KEY_SETTING_SCREEN_UP:
      editor.picture = SETTING_UP_LETTER_PIC;
      break;
    case KEY_SETTING_SCREEN_SYMB:
      editor.picture = SETTING_SYMBOL_PIC;
      break;
    default:
      edit_settings_text(main_data, &editor, command, symbol);
      break;
    }
  }
  show_screen(0, NULL, 0);
}

typedef struct {
  bool menu_active;
  bool details_active;
  bool notification_active;
  bool weather_visible;
  bool rates_visible;
  uint8_t last_picture;
  size_t weather_attempt;
} main_panel_t;

static void schedule_panel_clock(void)
{
  dwin_timer_set_periodic_event(UPDATE_TIME_COMPLETE, DELAI_UPDATE_TIME_ON_SCREEN, RELOAD_COUNT);
}

static void schedule_panel_weather(main_panel_t *panel, bool has_recent_weather)
{
  size_t delay;
  if (has_recent_weather) {
    panel->weather_attempt = 0U;
    delay = DELAI_UPDATE_WEATHER;
  } else if (panel->weather_attempt < ATEMPT_GET_WEATHER) {
    panel->weather_attempt++;
    delay = DELAI_FIRST_UPDATE_WEATHER * panel->weather_attempt * panel->weather_attempt;
  } else {
    delay = dwin_services_weather_retry_delay_sec();
  }
  dwin_timer_set_periodic_event(GET_WEATHER, delay, ONLY_ONCE);
}

static void toggle_panel_details(main_panel_t *panel, bool has_recent_weather)
{
  panel->details_active = !panel->details_active;
  if (panel->details_active) {
    dwin_timer_set_periodic_event(KEY_DETAILS_SCREEN, 30, ONLY_ONCE);
    if (!has_recent_weather) {
      dwin_timer_set_new_command(GET_WEATHER);
    }
  } else {
    schedule_panel_clock();
    dwin_timer_remove_periodic_event(KEY_DETAILS_SCREEN);
  }
}

static void toggle_panel_menu(main_panel_t *panel)
{
  panel->menu_active = !panel->menu_active;
  if (panel->menu_active) {
    dwin_timer_remove_periodic_event(UPDATE_TIME_COMPLETE);
    dwin_timer_set_periodic_event(KEY_MENU_SCREEN, 30, ONLY_ONCE);
  } else {
    schedule_panel_clock();
    dwin_timer_remove_periodic_event(KEY_MENU_SCREEN);
  }
}

static bool apply_panel_command(dwin_data_t *data, main_panel_t *panel, uint8_t command,
                                bool has_recent_weather, const struct tm *clock)
{
  switch (command) {
  case KEY_INIT:
    panel->last_picture = END_LIST_PIC;
    panel->details_active = false;
    panel->menu_active = false;
    panel->weather_attempt = 0U;
    schedule_panel_clock();
    dwin_timer_set_periodic_event(GET_WEATHER, DELAI_FIRST_UPDATE_WEATHER, ONLY_ONCE);
    dwin_timer_remove_periodic_event(MAIN_SCREEN);
    return true;
  case KEY_CLOSE:
    dwin_timer_remove_periodic_event(GET_WEATHER);
    dwin_timer_remove_periodic_event(UPDATE_TIME_COMPLETE);
    dwin_timer_remove_periodic_event(KEY_MENU_SCREEN);
    dwin_timer_remove_periodic_event(KEY_DETAILS_SCREEN);
    return false;
  case UPDATE_WEATHER_COMPLETE:
    schedule_panel_weather(panel, has_recent_weather);
    return true;
  case KEY_DETAILS_SCREEN:
    toggle_panel_details(panel, has_recent_weather);
    return true;
  case KEY_MENU_SCREEN:
    toggle_panel_menu(panel);
    return true;
  case KEY_TIMER_TICK:
    if (!panel->details_active && !panel->menu_active) {
      show_screen(KEY_TIMER_TICK, clock, sizeof(*clock));
    }
    return false;
  case UPDATE_TIME_COMPLETE:
    panel->notification_active = notification_alarm(data, clock, true);
    return true;
  case UPDATE_DATA_COMPLETE:
    return true;
  default:
    return false;
  }
}

static void refresh_panel(main_panel_t *panel, dwin_panel_cache_t cache,
                          bool navigation_changed, const struct tm *clock)
{
  const bool cache_changed = !panel->menu_active &&
      (cache.rates_visible != panel->rates_visible || cache.weather_visible != panel->weather_visible);
  panel->rates_visible = cache.rates_visible;
  panel->weather_visible = cache.weather_visible;
  if (navigation_changed || cache_changed) {
    cur_view_generation++;
    xQueueReset(show_queue);
    dwin_clear_screen();
    panel->last_picture = END_LIST_PIC;
  }
  if (panel->details_active) {
    if (dwin_set_picture_if_changed(&panel->last_picture, DETAILS_PIC)) {
      vTaskDelay(DELAY_CHANGE_PIC);
    }
    show_screen(DETAILS_SCREEN, NULL, 0);
  } else if (panel->menu_active) {
    dwin_set_picture_if_changed(&panel->last_picture, MENU_PIC);
  } else {
    if (dwin_set_picture_if_changed(&panel->last_picture, cache.weather_picture)) {
      vTaskDelay(DELAY_CHANGE_PIC);
    }
    show_screen(panel->notification_active ? IS_NOTIFICATION : NORMAL_SCREEN, clock, sizeof(*clock));
  }
}

void screen_handler_main(dwin_data_t *main_data, uint8_t command, uint8_t symbol)
{
  static main_panel_t panel = {.last_picture = END_LIST_PIC};
  const bool previous_details = panel.details_active;
  const bool previous_menu = panel.menu_active;
  struct tm clock;
  wifi_dwin_get_time_tm(&clock);
  const dwin_panel_cache_t cache = dwin_help_get_panel_cache(main_data);
  if (apply_panel_command(main_data, &panel, command, cache.weather_picture != NO_WEATHER_PIC, &clock)) {
    const bool navigation_changed = previous_details != panel.details_active || previous_menu != panel.menu_active;
    refresh_panel(&panel, cache, navigation_changed, &clock);
  }
}

void handle_state_screen(dwin_data_t *main_data, uint8_t command, uint8_t symbol) {
  if (command == KEY_CLOSE) {
    dwin_timer_remove_periodic_event(UPDATE_DATA_COMPLETE);
    return;
  }
  EventBits_t xEventGroup = xEventGroupGetBits(dwin_event_group);
  if (command == KEY_SOUND_TOGGLE) {
    if (xEventGroup & BIT_SOUNDS_ALLOW) {
      xEventGroupClearBits(dwin_event_group, BIT_SOUNDS_ALLOW);
    } else {
      xEventGroupSetBits(dwin_event_group, BIT_SOUNDS_ALLOW);
    }
  } else if (command == KEY_INIT) {
    dwin_set_picture(INFO_PIC);
    dwin_timer_set_periodic_event(UPDATE_DATA_COMPLETE, 5, RELOAD_COUNT);
  } else if (command == KEY_SNTP_TOGGLE) {
    if (xEventGroup & BIT_SNTP_ALLOW) {
      xEventGroupClearBits(dwin_event_group, BIT_SNTP_ALLOW);
      dwin_timer_set_periodic_event(STOP_SNTP, 2, ONLY_ONCE);
    } else {
      xEventGroupSetBits(dwin_event_group, BIT_SNTP_ALLOW);
      dwin_timer_set_periodic_event(INIT_SNTP, 2, ONLY_ONCE);
    }
  } else if (command == KEY_SECURITY_TOGGLE) {
    if (xEventGroup & BIT_SECURITY) {
      xEventGroupClearBits(dwin_event_group, BIT_SECURITY);
      pwd_WIFI[0] = 0;
      dwin_memory_write(main_data, DATA_PWD);
      show_data_send_message("Need set\n password WiFi!");
      dwin_set_picture(INFO_PIC);
    } else {
      xEventGroupSetBits(dwin_event_group, BIT_SECURITY);
    }
  } else if (command == KEY_ENTER) {
    dwin_memory_write(main_data, DATA_FLAGS);
    dwin_timer_set_new_command(GET_WEATHER);
  }
  show_screen(UPDATE_DATA_COMPLETE, NULL, 0);
}

void handle_color_settings_screen(dwin_data_t *main_data, uint8_t command,
                                  uint8_t symbol) {
  if (command == KEY_CLOSE) {
    return;
  }
  if (KEY_IS_AREA_CUSTOM(command)) {
    area_SCREEN = GET_AREA_VALUE(command);
  } else if (command == KEY_THEME_TOGGLE) {
    if (xEventGroupGetBits(dwin_event_group) & BIT_LIGHT_THEME) {
      xEventGroupClearBits(dwin_event_group, BIT_LIGHT_THEME);
    } else {
      xEventGroupSetBits(dwin_event_group, BIT_LIGHT_THEME);
    }
    dwin_memory_write(main_data, DATA_FLAGS);
  } else if (KEY_IS_AREA_TOGGLE(command)) {
    const uint8_t color_idx = GET_VALUE_TOGGLE(command);
    if (color_idx < 10) {
      colors_INTERFACE[area_SCREEN] = color_idx;
    }
  } else if (command == KEY_ENTER) {
    dwin_memory_write(main_data, DATA_COLOR);
    dwin_memory_write(main_data, DATA_FLAGS);
  }
  show_screen(UPDATE_DATA_COMPLETE, NULL, 0);
}

void screen_handler_notifications(dwin_data_t *main_data, uint8_t command,
                                 uint8_t symbol) {
  static uint8_t cur_day, cur_notif, cur_type_data;
  static uint8_t entered_digits, entered_value;
  bool schedule_changed = false;
  if (command == KEY_CLOSE) {
    return;
  }
  if (command == KEY_INIT) {
    struct tm cur_time;
    wifi_dwin_get_time_tm(&cur_time);
    cur_day = (uint8_t)cur_time.tm_wday;
    cur_notif = 0;
    cur_type_data = AREA_HOUR;
    entered_digits = 0;
    entered_value = 0;
  } else if (KEY_IS_AREA_NOTIF(command)) {
    area_SCREEN = GET_AREA_VALUE(command);
    cur_notif = GET_NOTIF_NUMBER(area_SCREEN);
    cur_type_data = GET_NOTIF_TYPE_DATA(area_SCREEN);
    entered_digits = 0;
    entered_value = 0;
  } else if (KEY_IS_DAY(command)) {
    cur_day = GET_DAY(command);
    entered_digits = 0;
    entered_value = 0;
  } else if (KEY_IS_AREA_TOGGLE_DAY(command)) {
    cur_day = GET_DAY_TOGGLE(command);
    TOOGLE_DAY_NOTIF(cur_day);
    schedule_changed = true;
    entered_digits = 0;
    entered_value = 0;
  } else if (KEY_IS_NUMBER(command) || KEY_IS_NUMBER(symbol)) {
    uint8_t number = GET_NUMBER(KEY_IS_NUMBER(command) ? command : symbol);
    entered_value = (uint8_t)(entered_value * 10 + number);
    if (++entered_digits < 2) {
      show_screen(cur_day, &cur_day, sizeof(cur_day));
      return;
    }
    switch (cur_type_data) {
    case AREA_HOUR: {
      if (IS_HOUR(entered_value)) {
        SET_NOTIF_HOUR(cur_notif, cur_day, entered_value);
        schedule_changed = true;
      }
      break;
    }
    case AREA_MIN: {
      if (IS_MIN_OR_SEC(entered_value)) {
        SET_NOTIF_MIN(cur_notif, cur_day, entered_value);
        schedule_changed = true;
      }
      break;
    }
    default:
      break;
    }
    entered_digits = 0;
    entered_value = 0;
  } else if (command == KEY_ENTER) {
    dwin_memory_write(main_data, DATA_NOTIF);
  } else if (KEY_IS_AREA_TOGGLE(command)) {
    uint8_t area = GET_VALUE_TOGGLE(command);
    if (area < NOTIF_PER_DAY) {
      TOOGLE_NOTIF(area, cur_day);
      schedule_changed = true;
    } else {
      TOOGLE_DAY_NOTIF(cur_day);
      schedule_changed = true;
    }
  }
  if (schedule_changed) {
    dwin_memory_write(main_data, DATA_NOTIF);
    entered_digits = 0;
    entered_value = 0;
  }
  show_screen(cur_day, &cur_day, sizeof(cur_day));
}
