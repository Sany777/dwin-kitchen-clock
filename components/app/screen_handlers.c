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
#include "esp_timer.h"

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

void screen_handler_wifi_scan(dwin_data_t *main_data, uint8_t command,
                             uint8_t symbol) {
  static wifi_ap_record_t ap_info[MAX_SCAN_LIST_SIZE];
  static uint16_t ap_count;
  static bool init, next_page;
  if (command == KEY_CLOSE) {
    if (init) {
      esp_wifi_clear_ap_list();
      init = false;
      xEventGroupClearBits(dwin_event_group, BIT_DENIED_STA);
    }
    dwin_timer_set_new_command(START_STA);
    return;
  }
  if (command == KEY_INIT) {
    if (!init) {
      esp_err_t err = esp_wifi_stop();
      if (err != ESP_OK) {
        fail_wifi_scan(&init, err);
        return;
      }
      xEventGroupSetBits(dwin_event_group, BIT_DENIED_STA);
      init = true;
    }
    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err == ESP_OK) {
      err = esp_wifi_start();
    }
    if (err == ESP_OK) {
      err = esp_wifi_scan_start(NULL, true);
    }
    if (err == ESP_OK) {
      err = esp_wifi_scan_get_ap_num(&ap_count);
    }
    if (err != ESP_OK) {
      fail_wifi_scan(&init, err);
      return;
    }
    if (ap_count > MAX_SCAN_LIST_SIZE) {
      ap_count = MAX_SCAN_LIST_SIZE;
    }
    memset(ap_info, 0, MAX_SCAN_LIST_SIZE * sizeof(wifi_ap_record_t));
    err = esp_wifi_scan_get_ap_records(&ap_count, ap_info);
    if (err != ESP_OK) {
      fail_wifi_scan(&init, err);
      return;
    }
    next_page = false;
  } else if (KEY_IS_AREA_SCAN_SSID(command)) {
    uint8_t select_area = GET_AREA_VALUE(command);
    if (area_SCREEN == select_area) {
      size_t ind = area_SCREEN;
      if (next_page)
        ind += MAX_SSID_PEER_SCREEN;
      copy_bounded_string(name_SSID, sizeof(name_SSID),
                          (const char *)ap_info[ind].ssid,
                          sizeof(ap_info[ind].ssid));
      show_data_send_message("The SSID has been set");
    } else if (select_area < ap_count) {
      area_SCREEN = select_area;
    }
  } else if (command == KEY_NEXT && ap_count > MAX_SSID_PEER_SCREEN) {
    next_page = !next_page;
  }
  dwin_set_picture(SEARCH_PIC);
  show_screen(next_page ? ap_count * -1 : ap_count, &ap_info, sizeof(ap_info));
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
  } else if (KEY_IS_AREA_TOGGLE(command)) {
  }
}

void screen_handler_settings(dwin_data_t *main_data, uint8_t command,
                            uint8_t symbol) {
  static uint8_t pos;
  static char *selected_buf;
  static int pic;
  static bool need_write;
  if (command == KEY_INIT) {
    dwin_set_picture(SETTING_LOW_LETTER_PIC);
    vTaskDelay(DELAY_CHANGE_PIC);
    dwin_timer_set_periodic_event(START_STA, 2, ONLY_ONCE);
    pic = SETTING_LOW_LETTER_PIC;
    area_SCREEN = AREA_SSID;
    selected_buf = name_SSID;
    pos = strlen(selected_buf);
  } else if (command == KEY_CLOSE) {
    if (need_write) {
      static const data_identification_t setting_keys[] = {
          DATA_API, DATA_CITY, DATA_PWD, DATA_SSID};
      for (size_t i = 0; i < sizeof(setting_keys) / sizeof(setting_keys[0]); i++) {
        dwin_memory_write(main_data, setting_keys[i]);
      }
      need_write = false;
    }
    return;
  } else if (KEY_IS_AREA_SETTING(command)) {
    area_SCREEN = GET_AREA_VALUE(command);
    selected_buf = get_settings_buffer(main_data, area_SCREEN);
    pos = selected_buf ? strlen(selected_buf) : 0;
  } else if (command == KEY_SYNC) {
    xEventGroupSetBits(dwin_event_group, BIT_PROCESS);
    dwin_timer_set_periodic_event(GET_WEATHER, 1, ONLY_ONCE);
  } else if (command == UPDATE_WEATHER_COMPLETE) {
    xEventGroupClearBits(dwin_event_group, BIT_PROCESS);
    dwin_set_picture(pic);
    vTaskDelay(DELAY_CHANGE_PIC);
  } else if (command == KEY_ENTER) {
    if (!need_write)
      need_write = true;
  } else if (command == KEY_SETTING_SCREEN_LOW) {
    pic = SETTING_LOW_LETTER_PIC;
  } else if (command == KEY_SETTING_SCREEN_UP) {
    pic = SETTING_UP_LETTER_PIC;
  } else if (command == KEY_SETTING_SCREEN_SYMB) {
    pic = SETTING_SYMBOL_PIC;
  } else if (selected_buf) {
    if (command == KEY_BACKSPACE) {
      if (pos > 0) {
        selected_buf[--pos] = 0;
      }
    } else if (command == KEY_DELETE) {
      selected_buf[0] = 0;
      pos = 0;
    } else if (KEY_IS_SYMBOL(symbol)) {
      if (pos < MAX_STR_LEN) {
        if (area_SCREEN == AREA_CITY) {
          if (KEY_IS_CHAR(symbol)) {
            if (pos == 0 && symbol >= 'a' && symbol <= 'z')
              symbol = symbol + 'A' - 'a';
            selected_buf[pos++] = symbol;
          }
        } else {
          selected_buf[pos++] = symbol;
        }
        selected_buf[pos] = 0;
      }
    }
  }
  show_screen(0, NULL, 0);
}

void screen_handler_main(dwin_data_t *main_data, uint8_t command, uint8_t symbol) {
  static bool menu_active, details, is_notify;
  static uint8_t last_picture = END_LIST_PIC;
  static size_t attempt;
  struct tm cur_time;
  wifi_dwin_get_time_tm(&cur_time);
  const uint8_t weather_picture = dwin_help_get_weather_picture(main_data);
  const bool has_recent_weather = weather_picture != NO_WEATHER_PIC;
  const bool previous_details = details;
  const bool previous_menu_active = menu_active;
  switch (command) {
  case KEY_INIT: {
    last_picture = END_LIST_PIC;
    details = false;
    menu_active = false;
    attempt = 0;
    dwin_timer_set_periodic_event(UPDATE_TIME_COMPLETE, DELAI_UPDATE_TIME_ON_SCREEN,
                       RELOAD_COUNT);
    dwin_timer_set_periodic_event(GET_WEATHER, DELAI_FIRST_UPDATE_WEATHER, ONLY_ONCE);
    dwin_timer_remove_periodic_event(MAIN_SCREEN);
    break;
  }
  case KEY_CLOSE: {
    dwin_timer_remove_periodic_event(GET_WEATHER);
    dwin_timer_remove_periodic_event(UPDATE_TIME_COMPLETE);
    dwin_timer_remove_periodic_event(KEY_MENU_SCREEN);
    return;
  }
  case UPDATE_WEATHER_COMPLETE: {
    if (!has_recent_weather) {
      if (attempt < ATEMPT_GET_WEATHER) {
        attempt++;
        dwin_timer_set_periodic_event(GET_WEATHER,
                           DELAI_FIRST_UPDATE_WEATHER * attempt * attempt,
                           ONLY_ONCE);
      } else {
      dwin_timer_set_periodic_event(
          GET_WEATHER, dwin_services_weather_retry_delay_sec(), ONLY_ONCE);
      }
    } else {
      if (attempt)
        attempt = 0;
      dwin_timer_set_periodic_event(GET_WEATHER, DELAI_UPDATE_WEATHER, ONLY_ONCE);
    }
    break;
  }
  case KEY_DETAILS_SCREEN: {
    if (details) {
      details = false;
      dwin_timer_set_periodic_event(UPDATE_TIME_COMPLETE, DELAI_UPDATE_TIME_ON_SCREEN,
                         RELOAD_COUNT);
      dwin_timer_remove_periodic_event(KEY_DETAILS_SCREEN);

    } else if (has_recent_weather) {
      details = true;
      dwin_timer_remove_periodic_event(UPDATE_TIME_COMPLETE);
      dwin_timer_set_periodic_event(KEY_DETAILS_SCREEN, 30, ONLY_ONCE);
    } else {
      dwin_timer_set_new_command(GET_WEATHER);
    }
    break;
  }
  case KEY_MENU_SCREEN: {
    if (menu_active) {
      menu_active = false;
      dwin_timer_set_periodic_event(UPDATE_TIME_COMPLETE, DELAI_UPDATE_TIME_ON_SCREEN,
                         RELOAD_COUNT);
      dwin_timer_remove_periodic_event(KEY_MENU_SCREEN);

    } else {
      menu_active = true;
      dwin_timer_remove_periodic_event(UPDATE_TIME_COMPLETE);
      dwin_timer_set_periodic_event(KEY_MENU_SCREEN, 30, ONLY_ONCE);
    }
    break;
  }
  case KEY_TIMER_TICK: {
    if (!details && !menu_active) {
      show_screen(KEY_TIMER_TICK, &cur_time, sizeof(cur_time));
    }
    return;
  }
  case UPDATE_TIME_COMPLETE: {

    is_notify = notification_alarm(main_data, &cur_time, true);
    break;
  }
  default:
    return;
  }
  if (details != previous_details || menu_active != previous_menu_active) {
    cur_view_generation++;
    xQueueReset(show_queue);
    dwin_clear_screen();
    last_picture = END_LIST_PIC;
  }
  if (details) {
    if (dwin_set_picture_if_changed(&last_picture, DETAILS_PIC)) {
      vTaskDelay(DELAY_CHANGE_PIC);
    }
    show_screen(DETAILS_SCREEN, NULL, 0);
  } else if (menu_active) {
    dwin_set_picture_if_changed(&last_picture, MENU_PIC);
  } else {
    if (dwin_set_picture_if_changed(&last_picture, weather_picture)) {
      vTaskDelay(DELAY_CHANGE_PIC);
    }
    show_screen(is_notify ? IS_NOTIFICATION : NORMAL_SCREEN, &cur_time,
                sizeof(struct tm));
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
