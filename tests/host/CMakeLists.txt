cmake_minimum_required(VERSION 3.16)
project(kitchen_clock_host_tests C)

enable_testing()

option(HOST_COVERAGE "Collect GCC coverage with gcov" OFF)
option(HOST_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

if(HOST_COVERAGE AND (HOST_SANITIZERS OR NOT CMAKE_C_COMPILER_ID STREQUAL "GNU"))
  message(FATAL_ERROR "Use a separate GCC build with HOST_COVERAGE and no sanitizers")
endif()
if(HOST_SANITIZERS AND NOT CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang)$")
  message(FATAL_ERROR "HOST_SANITIZERS requires GCC or Clang")
endif()

# All suites use assert(), including to invoke the functions under test.
add_compile_options(-UNDEBUG -Wall -Wextra -Werror)
if(HOST_COVERAGE)
  add_compile_options(-O0 -g --coverage)
  add_link_options(--coverage)
endif()
if(HOST_SANITIZERS)
  add_compile_options(-g -fsanitize=address,undefined -fno-sanitize-recover=all
                      -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

get_filename_component(components "${CMAKE_CURRENT_SOURCE_DIR}/../../components" ABSOLUTE)
foreach(module IN ITEMS freshness_utils math_utils notification_utils string_utils)
  add_subdirectory("${components}/core/tests/${module}" "${module}")
endforeach()
add_subdirectory("${components}/dwin_screen/tests/parser" parser)

add_executable(test_dwin_integration
  direct_uart_fake.c
  "${components}/dwin_screen/dwin_uart_phy.c"
  "${components}/core/freshness_utils.c"
  test_dwin_integration.c
  "${components}/core/math_utils.c"
  "${components}/core/notification_utils.c"
  "${components}/core/string_utils.c"
  "${components}/dwin_screen/dwin_drivers.c"
  "${components}/dwin_screen/dwin_help.c"
)
target_include_directories(test_dwin_integration PRIVATE
  sdk "${components}/dwin_screen" "${components}/core/includes" "${components}/dwin_screen/includes"
)
target_compile_features(test_dwin_integration PRIVATE c_std_11)

foreach(scenario IN ITEMS active disabled muted overnight hourly hour_boundary quiet_boundary)
  add_test(NAME notification_${scenario}
           COMMAND test_dwin_integration ${scenario})
  set_tests_properties(notification_${scenario} PROPERTIES LABELS integration)
endforeach()

foreach(scenario IN ITEMS payload empty oversized)
  add_test(NAME show_queue_${scenario} COMMAND test_dwin_integration queue_${scenario})
  set_tests_properties(show_queue_${scenario} PROPERTIES LABELS integration)
endforeach()

foreach(scenario IN ITEMS commands busy_timeout)
  add_test(NAME driver_${scenario} COMMAND test_dwin_integration driver_${scenario})
  set_tests_properties(driver_${scenario} PROPERTIES LABELS integration)
endforeach()

add_test(NAME time_and_brightness COMMAND test_dwin_integration time_and_brightness)
set_tests_properties(time_and_brightness PROPERTIES LABELS integration)
add_test(NAME picture_cache COMMAND test_dwin_integration picture_cache)
set_tests_properties(picture_cache PROPERTIES LABELS integration)
add_test(NAME text_frame COMMAND test_dwin_integration text_frame)
set_tests_properties(text_frame PROPERTIES LABELS integration)

option(HOST_NETWORK_TESTS "Build HTTP integration tests with cJSON" OFF)
set(HOST_CJSON_SOURCE_DIR "" CACHE PATH "Directory containing cJSON.c and cJSON.h")

find_package(Threads REQUIRED)
add_executable(test_app_integration
  "${components}/core/agenda.c"
  direct_uart_fake.c
  "${components}/dwin_screen/dwin_uart_phy.c"
  "${components}/core/freshness_utils.c"
  test_app_integration.c
  fake_nvs.c
  "${components}/app/dwin_events.c"
  "${components}/app/screen_handler_timer.c"
  "${components}/core/dwin_timer.c"
  "${components}/core/math_utils.c"
  "${components}/core/string_utils.c"
  "${components}/dwin_screen/dwin_help.c"
  "${components}/dwin_screen/dwin_drivers.c"
  "${components}/dwin_screen/dwin_memory.c"
)
target_include_directories(test_app_integration PRIVATE sdk "${components}/dwin_screen"
  "${components}/app/includes"
  "${components}/core/includes"
  "${components}/dwin_screen/includes"
  "${components}/net/includes"
  "${components}/wifi/includes")
target_compile_features(test_app_integration PRIVATE c_std_11)
target_link_libraries(test_app_integration PRIVATE Threads::Threads)
foreach(scenario IN ITEMS timer timer_queue_full timer_registration display display_transitions touch_symbol display_queue_full service_queue_full rtc_reply rtc_timeout weather_picture_snapshot wifi_persistence nvs_boundaries nvs_write_failure nvs_clear_credential agenda_persistence)
  add_test(NAME ${scenario} COMMAND test_app_integration ${scenario})
  set_tests_properties(${scenario} PROPERTIES LABELS integration TIMEOUT 10)
endforeach()

foreach(scenario IN ITEMS timer_capacity timer_duration_edit timer_without_queue timer_lifecycle timer_missed_ticks background_timer timer_parallel_registration timer_registration_rollback timer_picture_rollback)
  add_test(NAME ${scenario} COMMAND test_app_integration ${scenario})
  set_tests_properties(${scenario} PROPERTIES LABELS "core;integration" TIMEOUT 10)
endforeach()
foreach(scenario IN ITEMS timer timer_queue_full timer_registration)
  set_property(TEST ${scenario} APPEND PROPERTY LABELS core)
endforeach()

if(HOST_NETWORK_TESTS)
  add_executable(test_web_dashboard test_web_dashboard.c "${components}/net/web_dashboard.c")
  target_include_directories(test_web_dashboard PRIVATE
    "${components}/net/includes"
    "${components}/core/includes")
  target_compile_features(test_web_dashboard PRIVATE c_std_11)
  add_test(NAME web_dashboard_json COMMAND test_web_dashboard)
  set_tests_properties(web_dashboard_json PROPERTIES LABELS network TIMEOUT 10)
  if(NOT HOST_CJSON_SOURCE_DIR AND DEFINED ENV{IDF_PATH})
    set(HOST_CJSON_SOURCE_DIR "$ENV{IDF_PATH}/components/json/cJSON")
  endif()
  if(HOST_CJSON_SOURCE_DIR)
    add_library(host_cjson STATIC "${HOST_CJSON_SOURCE_DIR}/cJSON.c")
    target_include_directories(host_cjson SYSTEM PUBLIC "${HOST_CJSON_SOURCE_DIR}")
    target_link_libraries(test_app_integration PRIVATE host_cjson)
    target_link_libraries(test_web_dashboard PRIVATE host_cjson)
  else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(CJSON REQUIRED IMPORTED_TARGET libcjson)
    target_link_libraries(test_app_integration PRIVATE PkgConfig::CJSON)
    target_link_libraries(test_web_dashboard PRIVATE PkgConfig::CJSON)
  endif()
  add_executable(test_dwin_panel test_dwin_panel.c
    "${components}/app/screen_handlers.c"
    "${components}/app/show_screen_handlers.c"
    "${components}/dwin_screen/parser.c"
    "${components}/core/agenda.c"
    "${components}/core/dashboard_utils.c"
    "${components}/core/freshness_utils.c"
    "${components}/core/math_utils.c"
    "${components}/core/string_utils.c"
    "${components}/dwin_screen/dwin_drivers.c"
    "${components}/dwin_screen/dwin_help.c")
  target_include_directories(test_dwin_panel PRIVATE sdk
    "${components}/core/includes"
    "${components}/app/includes"
    "${components}/dwin_screen/includes"
    "${components}/net/includes"
    "${components}/wifi/includes")
  target_compile_options(test_dwin_panel PRIVATE -ffunction-sections -fdata-sections -Wno-unused-parameter)
  target_link_options(test_dwin_panel PRIVATE -Wl,--gc-sections -Wl,--wrap=time)
  if(TARGET host_cjson)
    target_link_libraries(test_dwin_panel PRIVATE host_cjson)
  else()
    target_link_libraries(test_dwin_panel PRIVATE PkgConfig::CJSON)
  endif()
  foreach(scenario IN ITEMS lifetime empty wifi_scan ap settings)
    add_test(NAME dwin_panel_${scenario} COMMAND test_dwin_panel ${scenario})
    set_tests_properties(dwin_panel_${scenario} PROPERTIES LABELS "core;integration;dwin" TIMEOUT 10)
  endforeach()

  target_sources(test_app_integration PRIVATE
    fake_http.c
    "${components}/dwin_screen/parser.c"
    "${components}/net/dwin_services.c"
    "${components}/net/dwin_service_payload.c")
  foreach(scenario IN ITEMS currency_publication weather_rates_queue)
    add_test(NAME ${scenario} COMMAND test_app_integration ${scenario})
    set_tests_properties(${scenario} PROPERTIES LABELS "integration;network" TIMEOUT 10)
  endforeach()
  target_compile_definitions(test_app_integration PRIVATE HOST_NETWORK_TESTS)
  foreach(scenario IN ITEMS success incomplete timeout short_timestamp reconnect numeric_types invalid_first bad_json)
    add_test(NAME weather_${scenario} COMMAND test_app_integration weather_${scenario})
    set_tests_properties(weather_${scenario} PROPERTIES LABELS "integration;network" TIMEOUT 10)
  endforeach()
endif()

add_executable(test_uart_tx test_uart_tx.c "${components}/dwin_screen/dwin_uart_tx.c")
target_include_directories(test_uart_tx PRIVATE sdk
  "${components}/core/includes"
  "${components}/dwin_screen"
  "${components}/dwin_screen/includes")
target_compile_features(test_uart_tx PRIVATE c_std_11)
target_link_libraries(test_uart_tx PRIVATE Threads::Threads)
add_test(NAME uart_tx_owner COMMAND test_uart_tx)
set_tests_properties(uart_tx_owner PROPERTIES LABELS integration TIMEOUT 10)

add_executable(test_dashboard_utils test_dashboard_utils.c "${components}/core/dashboard_utils.c")
target_include_directories(test_dashboard_utils PRIVATE "${components}/core/includes")
target_compile_features(test_dashboard_utils PRIVATE c_std_11)
add_test(NAME dashboard_utils COMMAND test_dashboard_utils)
set_tests_properties(dashboard_utils PROPERTIES LABELS "core;unit")

add_executable(test_room_sensor test_room_sensor.c
  "${components}/core/freshness_utils.c"
  "${components}/wifi/espnow_devices.c")
target_include_directories(test_room_sensor PRIVATE sdk
  "${components}/core/includes" "${components}/wifi/includes")
target_compile_features(test_room_sensor PRIVATE c_std_11)
add_test(NAME room_sensor COMMAND test_room_sensor)
set_tests_properties(room_sensor PROPERTIES LABELS integration TIMEOUT 10)

add_executable(test_agenda test_agenda.c "${components}/core/agenda.c")
target_include_directories(test_agenda PRIVATE "${components}/core/includes")
target_compile_features(test_agenda PRIVATE c_std_11)
add_test(NAME agenda COMMAND test_agenda)
set_tests_properties(agenda PROPERTIES LABELS "core;unit")

add_executable(test_http_body test_http_body.c "${components}/net/http_body.c")
target_include_directories(test_http_body PRIVATE "${components}/net/includes")
target_compile_features(test_http_body PRIVATE c_std_11)
add_test(NAME http_body COMMAND test_http_body)
set_tests_properties(http_body PROPERTIES LABELS "network;unit")

add_executable(test_clock_screen test_clock_screen.c "${components}/app/screen_handler_clock.c")
target_include_directories(test_clock_screen PRIVATE sdk
  "${components}/app/includes" "${components}/core/includes" "${components}/dwin_screen/includes")
target_compile_features(test_clock_screen PRIVATE c_std_11)
add_test(NAME clock_screen COMMAND test_clock_screen)
set_tests_properties(clock_screen PROPERTIES LABELS integration TIMEOUT 10)

add_executable(test_ota_upload test_ota_upload.c
  "${components}/net/http_body.c" "${components}/net/ota_upload.c")
target_include_directories(test_ota_upload PRIVATE sdk
  "${components}/core/includes" "${components}/net/includes")
target_compile_features(test_ota_upload PRIVATE c_std_11)
add_test(NAME ota_upload COMMAND test_ota_upload)
set_tests_properties(ota_upload PROPERTIES LABELS "network;integration" TIMEOUT 10)

add_executable(test_dwin_boot_upload test_dwin_boot_upload.c
  "${components}/net/http_body.c" "${components}/net/dwin_boot_upload.c")
target_include_directories(test_dwin_boot_upload PRIVATE sdk
  "${components}/core/includes" "${components}/net/includes" "${components}/dwin_screen/includes")
target_compile_features(test_dwin_boot_upload PRIVATE c_std_11)
add_test(NAME dwin_boot_upload COMMAND test_dwin_boot_upload)
set_tests_properties(dwin_boot_upload PROPERTIES LABELS "network;integration" TIMEOUT 10)

add_executable(test_wifi_mode test_wifi_mode.c
  "${components}/wifi/wifi_mode.c" "${components}/wifi/wifi_events.c" "${components}/core/string_utils.c")
target_include_directories(test_wifi_mode PRIVATE sdk
  "${components}/core/includes" "${components}/wifi/includes" "${components}/dwin_screen/includes")
target_compile_features(test_wifi_mode PRIVATE c_std_11)
add_test(NAME wifi_mode COMMAND test_wifi_mode)
set_tests_properties(wifi_mode PROPERTIES LABELS "network;integration" TIMEOUT 10)

option(HOST_REQUIRE_NODE_TESTS "Fail configuration when Node.js host tests cannot run" OFF)
find_program(HOST_NODE_EXECUTABLE NAMES node nodejs)
if(HOST_NODE_EXECUTABLE)
  execute_process(COMMAND "${HOST_NODE_EXECUTABLE}" -p "Number(process.versions.node.split('.')[0])"
    RESULT_VARIABLE node_result OUTPUT_VARIABLE node_version OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  if(node_result STREQUAL "0" AND node_version GREATER_EQUAL 18)
    set(host_web_tests_enabled TRUE)
    add_test(NAME web_settings COMMAND "${HOST_NODE_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_web_settings.mjs")
    set_tests_properties(web_settings PROPERTIES LABELS "network;unit;web" TIMEOUT 10)
    foreach(scenario IN ITEMS polling aquarium)
      add_test(NAME web_${scenario} COMMAND "${HOST_NODE_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/test_web_dashboard.mjs" ${scenario})
      set_tests_properties(web_${scenario} PROPERTIES LABELS "web;network" TIMEOUT 10)
    endforeach()
  endif()
endif()

if(HOST_REQUIRE_NODE_TESTS AND NOT host_web_tests_enabled)
  message(FATAL_ERROR "Node.js 18 or newer is required for host web tests")
endif()

option(HOST_DWIN_ASSETS_TESTS "Verify generated DWIN layouts and deployed BMP assets" OFF)
if(HOST_DWIN_ASSETS_TESTS)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  add_test(NAME dwin_assets_layout COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_dwin_layout.py")
  set_tests_properties(dwin_assets_layout PROPERTIES
    LABELS "assets;dwin" TIMEOUT 15 WORKING_DIRECTORY "${components}/..")
endif()
