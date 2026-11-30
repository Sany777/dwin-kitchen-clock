#include "dwin_server.h"
#include "http_body.h"
#include "web_dashboard.h"
#include "espnow_devices.h"
#include "esp_app_desc.h"
#include "esp_timer.h"
#include "ota_upload.h"
#include "dwin_boot_upload.h"
#include "dwin_drivers.h"
#include "dwin_commands.h"
#include "dwin_memory.h"
#include "dwin_timer.h"
#include "dwin_help.h"
#include "parser.h"
#include "wifi_dwin.h"
#include "show_data.h"
#include "math_utils.h"
#include "notification_utils.h"

#define LEN_DATA_SEND_NOTIF (SIZE_NOTIFICATION*2+1)
#define BASE_RESPONSE_SAVE "Save image to position"
#define LEN_RESPONSE_SAVE (sizeof(BASE_RESPONSE_SAVE))
#define BASE_PATH_SAVE_PIC "/savepic"

static char server_buf[SCRATCH_SIZE];
static httpd_handle_t server;

#define REGISTER_SERVER_URI(entry)                                            \
    do {                                                                      \
        e = httpd_register_uri_handler(server, &(entry));                     \
        if (e != ESP_OK) {                                                    \
            ESP_LOGE("Server", "URI registration failed for %s: %s",        \
                     (entry).uri, esp_err_to_name(e));                       \
            goto registration_error;                                          \
        }                                                                     \
    } while (0)

static int read_request_chunk(void *context, char *output, size_t length)
{
    return httpd_req_recv(context, output, length);
}

static bool read_settings_body(httpd_req_t *request, char *output)
{
    return request->content_len != 0U &&
           http_read_text_body(read_request_chunk, request, request->content_len, output, SCRATCH_SIZE);
}

static bool parse_picture_position(const char *text, int *position) {
    return parse_int_string(text, position) && *position >= 0 && *position <= 255;
}

static esp_err_t send_embedded_asset(httpd_req_t *req,
                                    const unsigned char *asset_start,
                                    const unsigned char *asset_end,
                                    const char *content_type)
{
    const esp_err_t type_result = httpd_resp_set_type(req, content_type);
    if (type_result != ESP_OK) {
        return type_result;
    }
    const bool is_html = strcmp(content_type, "text/html") == 0;
    httpd_resp_set_hdr(req, "Cache-Control", is_html ? "no-cache" : "public, max-age=300");
    return httpd_resp_send(req, (const char *)asset_start,
                           (ssize_t)(asset_end - asset_start));
}

static esp_err_t index_redirect_handler(httpd_req_t *req)
{
    httpd_resp_set_status(req, "307 Temporary Redirect");
    httpd_resp_set_hdr(req, "Location", "/index.html");
    httpd_resp_send(req, NULL, 0);  // Response body can be empty
    return ESP_OK;
}

/*index*/
static esp_err_t get_index_handler(httpd_req_t *req)
{
    extern const unsigned char index_html_start[] asm( "_binary_index_html_start" );
    extern const unsigned char index_html_end[] asm( "_binary_index_html_end" );
    return send_embedded_asset(req, index_html_start, index_html_end, "text/html");
}

static esp_err_t get_css_handler(httpd_req_t *req)
{
    extern const unsigned char style_css_start[] asm( "_binary_style_css_start" );
    extern const unsigned char style_css_end[] asm( "_binary_style_css_end" );
    return send_embedded_asset(req, style_css_start, style_css_end, "text/css");
}

static esp_err_t get_js_handler(httpd_req_t *req)
{
    extern const unsigned char script_js_start[] asm( "_binary_script_js_start" );
    extern const unsigned char script_js_end[] asm( "_binary_script_js_end" );
    return send_embedded_asset(req, script_js_start, script_js_end,
                               "text/javascript");
}

/*aqua*/
static esp_err_t get_aqua_handler(httpd_req_t *req)
{
    extern const unsigned char aqua_html_start[] asm( "_binary_aqua_html_start" );
    extern const unsigned char aqua_html_end[] asm( "_binary_aqua_html_end" );
    return send_embedded_asset(req, aqua_html_start, aqua_html_end, "text/html");
}

static esp_err_t get_aqua_css_handler(httpd_req_t *req)
{
    extern const unsigned char aqua_css_start[] asm( "_binary_aqua_css_start" );
    extern const unsigned char aqua_css_end[] asm( "_binary_aqua_css_end" );
    return send_embedded_asset(req, aqua_css_start, aqua_css_end, "text/css");
}

static esp_err_t get_aqua_js_handler(httpd_req_t *req)
{
    extern const unsigned char aqua_js_start[] asm( "_binary_aqua_js_start" );
    extern const unsigned char aqua_js_end[] asm( "_binary_aqua_js_end" );
    return send_embedded_asset(req, aqua_js_start, aqua_js_end,
                               "text/javascript");
}

/*setting*/
static esp_err_t get_setting_css_handler(httpd_req_t *req)
{
    extern const unsigned char setting_css_start[] asm( "_binary_setting_css_start" );
    extern const unsigned char setting_css_end[] asm( "_binary_setting_css_end" );
    return send_embedded_asset(req, setting_css_start, setting_css_end,
                               "text/css");
}

static esp_err_t get_setting_js_handler(httpd_req_t *req)
{
    extern const unsigned char setting_js_start[] asm( "_binary_setting_js_start" );
    extern const unsigned char setting_js_end[] asm( "_binary_setting_js_end" );
    return send_embedded_asset(req, setting_js_start, setting_js_end,
                               "text/javascript");
}

/*dwin portal*/
static esp_err_t get_dwin_handler(httpd_req_t *req)
{
    extern const unsigned char portal_html_start[] asm( "_binary_dwin_html_start" );
    extern const unsigned char portal_html_end[] asm( "_binary_dwin_html_end" );
    return send_embedded_asset(req, portal_html_start, portal_html_end,
                               "text/html");
}

static esp_err_t get_dwin_css_handler(httpd_req_t *req)
{
    extern const unsigned char dwin_css_start[] asm( "_binary_dwin_css_start" );
    extern const unsigned char dwin_css_end[] asm( "_binary_dwin_css_end" );
    return send_embedded_asset(req, dwin_css_start, dwin_css_end, "text/css");
}

static esp_err_t get_dwin_js_handler(httpd_req_t *req)
{
    extern const unsigned char dwin_js_start[] asm( "_binary_dwin_js_start" );
    extern const unsigned char dwin_js_end[] asm( "_binary_dwin_js_end" );
    return send_embedded_asset(req, dwin_js_start, dwin_js_end,
                               "text/javascript");
}

static esp_err_t get_ico_handler(httpd_req_t *req)
{
    extern const unsigned char favicon_ico_start[] asm( "_binary_favicon_ico_start" );
    extern const unsigned char favicon_ico_end[] asm( "_binary_favicon_ico_end" );
    return send_embedded_asset(req, favicon_ico_start, favicon_ico_end,
                               "image/x-icon");
}

static esp_err_t handler_update_dwin(httpd_req_t *req)
{
    const dwin_boot_result_t result = dwin_boot_upload(read_request_chunk, req, req->content_len,
                                                      req->user_ctx, SCRATCH_SIZE);
    if (result == DWIN_BOOT_INVALID_BODY) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "DWIN update body incomplete or invalid");
    }
    if (result == DWIN_BOOT_WRITE_FAILED) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "DWIN UART write failed");
    }
    return httpd_resp_sendstr(req, "DWIN update sent");
}

static esp_err_t handler_set_raw_data(httpd_req_t *req)
{
    char *const body = req->user_ctx;
    const size_t length = req->content_len;
    if (length >= MAX_LEN_COMMAND_DWIN || length > SCRATCH_SIZE ||
        !http_read_binary_body(read_request_chunk, req, length, body, SCRATCH_SIZE)) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid or incomplete DWIN command");
    }

    dwin_uart_tx_begin();
    const uint8_t header = FRAME_HEADER;
    const uint8_t footer[] = {FRAME_END};
    const bool sent = dwin_uart_write(&header, sizeof(header)) == (int)sizeof(header) &&
                      dwin_uart_write(body, length) == (int)length &&
                      dwin_uart_write(footer, sizeof(footer)) == (int)sizeof(footer);
    dwin_uart_tx_end();
    if (!sent) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "DWIN UART write failed");
    }
    return httpd_resp_sendstr(req, "Send ok");
}

static esp_err_t handler_update_esp(httpd_req_t *req)
{
    const esp_err_t result = ota_upload_image(read_request_chunk, req, req->content_len,
                                              req->user_ctx, SCRATCH_SIZE);
    if (result != ESP_OK) {
        ESP_LOGW("OTA", "Update rejected: %s", esp_err_to_name(result));
        httpd_err_code_t status = HTTPD_500_INTERNAL_SERVER_ERROR;
        if (result == ESP_ERR_INVALID_SIZE) {
            status = HTTPD_413_CONTENT_TOO_LARGE;
        } else if (result == ESP_ERR_TIMEOUT || result == ESP_ERR_INVALID_ARG) {
            status = HTTPD_400_BAD_REQUEST;
        }
        return httpd_resp_send_err(req, status, esp_err_to_name(result));
    }
    (void)httpd_resp_sendstr(req, "Update successful");
    vTaskDelay(100);
    esp_restart();
    return ESP_OK;
}

static esp_err_t handler_set_img(httpd_req_t *req)
{
    return httpd_resp_send_err(req, HTTPD_501_METHOD_NOT_IMPLEMENTED, "DWIN image upload is unavailable");
}


static esp_err_t handler_set_color(httpd_req_t *req)
{
    char *const body = req->user_ctx;
    if (!read_settings_body(req, body)) {
        DWIN_RESP_ERR(req, "Invalid or incomplete request body", err);
    }
    cJSON *root = cJSON_Parse(body);
    if (root == NULL) {
        DWIN_RESP_ERR(req, "Invalid JSON", err);
    }
    const cJSON *bcolor_j = cJSON_GetObjectItemCaseSensitive(root, "b");
    const cJSON *fcolor_j = cJSON_GetObjectItemCaseSensitive(root, "f");
    uint16_t bcolor = 0, fcolor = 0;
    bool is_f = false, is_b = false;
    if(cJSON_IsNumber(bcolor_j)){
        bcolor = (uint16_t )bcolor_j->valueint;
        is_b = true;
    }
    if(cJSON_IsNumber(fcolor_j)){
        fcolor = (uint16_t )fcolor_j->valueint;
        is_f = true;
    }
    if(!is_b || !is_f){
        DWIN_RESP_ERR(req, "Data not read", _err);
    }
    dwin_set_color(fcolor, bcolor);
    httpd_resp_sendstr(req, "Success");
    cJSON_Delete(root);
    return ESP_OK;
_err:
    cJSON_Delete(root);
err:
    return ESP_FAIL;
}

static esp_err_t handler_save_pic(httpd_req_t *req)
{
    const char *pos_pic_str = get_data_from_uri(req->uri, BASE_PATH_SAVE_PIC);
    if(!pos_pic_str){
        DWIN_RESP_ERR(req, "Data not read", err);
    }
    int pos_pic;
    if (!parse_picture_position(pos_pic_str, &pos_pic)) {
        DWIN_RESP_ERR(req, "Wrong value position pic", err);
    }
    if (!dwin_save_picture((uint8_t)pos_pic)) {
        DWIN_RESP_ERR(req, "DWIN UART write failed", err);
    }
    char buf_resp[LEN_RESPONSE_SAVE+10];
    snprintf(buf_resp, sizeof(buf_resp), "%s %d", BASE_RESPONSE_SAVE, pos_pic);
    httpd_resp_sendstr(req, buf_resp);
    return ESP_OK;
err:
    return ESP_FAIL;
}

static esp_err_t handler_clear_screen(httpd_req_t *req)
{
    dwin_clear_screen();
    httpd_resp_sendstr(req, "Screen cleaning");
    return ESP_OK;
}

static esp_err_t handler_send_hello(httpd_req_t *req)
{
    xEventGroupClearBits(dwin_event_group, BIT_DWIN_RESPONSE_OK);
    dwin_send_hello();
    EventBits_t evBits = xEventGroupWaitBits(dwin_event_group, BIT_DWIN_RESPONSE_OK, false, false, 1000);
    if(evBits&BIT_DWIN_RESPONSE_OK){
        httpd_resp_sendstr(req, "Dwin ok");
    } else {
         httpd_resp_sendstr(req, "Dwin no response!");
    }
    return ESP_OK;
}

static esp_err_t handler_close(httpd_req_t *req)
{
    httpd_resp_sendstr(req, "Goodbay!");
    dwin_timer_set_periodic_event(MAIN_SCREEN, 1, ONLY_ONCE);
    return ESP_OK;
}

static esp_err_t handler_set_network(httpd_req_t *req)
{
    dwin_data_t *main_data = req->user_ctx;
    char *const body = server_buf;
    if (!read_settings_body(req, body)) {
        DWIN_RESP_ERR(req, "Invalid or incomplete request body", err);
    }
    cJSON *root = cJSON_Parse(body);
    if (root == NULL || main_data == NULL) {
        cJSON_Delete(root);
        DWIN_RESP_ERR(req, "Invalid request data", err);
    }
    const cJSON *ssid_name_j = cJSON_GetObjectItemCaseSensitive(root, "SSID");
    const cJSON *pwd_wifi_j = cJSON_GetObjectItemCaseSensitive(root, "PWD");
    const char *ssid_name = NULL, *pwd_wifi = NULL;
    size_t pwd_len = 0, ssid_len = 0;
    if(cJSON_IsString(ssid_name_j) && (ssid_name_j->valuestring != NULL)){
        ssid_name = ssid_name_j->valuestring;
        ssid_len = strnlen(ssid_name, SIZE_BUF);
    }
    if(cJSON_IsString(pwd_wifi_j) && (pwd_wifi_j->valuestring != NULL)){
        pwd_wifi = pwd_wifi_j->valuestring;
        pwd_len = strnlen(pwd_wifi, SIZE_BUF);
    }
    if((!pwd_len && !ssid_len) 
        || ssid_len >= MAX_STR_LEN 
        || pwd_len >= MAX_STR_LEN)
    {
        DWIN_RESP_ERR(req, "Wrong format data", err_j);
    }
    if(ssid_len){
        memcpy(name_SSID, ssid_name, ssid_len+1);
        dwin_memory_write(main_data, DATA_SSID);
    }
    if(pwd_len){
        memcpy(pwd_WIFI, pwd_wifi, pwd_len+1);
        dwin_memory_write(main_data, DATA_PWD);
    }
    cJSON_Delete(root);
    httpd_resp_sendstr(req, "Successful");
    return ESP_OK;
err_j: 
    cJSON_Delete(root);
err:
    return ESP_FAIL;
}

static esp_err_t handler_set_api(httpd_req_t *req)
{
    dwin_data_t *main_data = req->user_ctx;
    char *const body = server_buf;
    if (!read_settings_body(req, body)) {
        DWIN_RESP_ERR(req, "Invalid or incomplete request body", err);
    }
    cJSON *root = cJSON_Parse(body);
    if (root == NULL || main_data == NULL) {
        cJSON_Delete(root);
        DWIN_RESP_ERR(req, "Invalid request data", err);
    }
    const cJSON *city_j = cJSON_GetObjectItemCaseSensitive(root, "City");
    const cJSON *key_j = cJSON_GetObjectItemCaseSensitive(root, "Key");
    const char *key = NULL, *city_name = NULL;
    size_t key_len = 0, city_len = 0;
    if(cJSON_IsString(city_j) && (city_j->valuestring != NULL)){
        city_name = city_j->valuestring;
        city_len = strnlen(city_name, SIZE_BUF);
    }
    if(cJSON_IsString(key_j) && (key_j->valuestring != NULL)){
        key = key_j->valuestring;
        key_len = strnlen(key, SIZE_BUF);
    }
    if((city_len == 0 && key_len == 0) 
        || city_len > MAX_STR_LEN || (key_len != 0U && key_len != SIZE_API))
    {
        DWIN_RESP_ERR(req, "Wrong format input", __err);
    }
    if(key_len == SIZE_API){
        memcpy(api_KEY, key, key_len+1);
        dwin_memory_write(main_data, DATA_API);
    }
    if(city_len){
        memcpy(name_CITY, city_name, city_len+1); 
        dwin_memory_write(main_data, DATA_CITY);
    }
    cJSON_Delete(root);
    httpd_resp_sendstr(req, "Successful");
    return ESP_OK;
__err:
    cJSON_Delete(root);
err:
    return ESP_FAIL;
}



static esp_err_t handler_clear_credential(httpd_req_t *req)
{
    dwin_data_t *data = req->user_ctx;
    char intent[sizeof("clear-credential")];
    if (httpd_req_get_hdr_value_str(req, "X-Kitchen-Clock-Intent", intent, sizeof(intent)) != ESP_OK ||
        strcmp(intent, "clear-credential") != 0) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing credential clear intent");
    }

    char body[sizeof("weather")];
    if (!http_read_text_body(read_request_chunk, req, req->content_len, body, sizeof(body))) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid credential type");
    }

    data_identification_t setting;
    if (strcmp(body, "wifi") == 0) {
        setting = DATA_PWD;
    } else if (strcmp(body, "weather") == 0) {
        setting = DATA_API;
    } else {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid credential type");
    }

    if (dwin_memory_clear_credential(setting) != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Could not clear credential");
    }

    xSemaphoreTake(dwin_data_mutex, portMAX_DELAY);
    if (setting == DATA_PWD) {
        memset(data->pwd_wifi, 0, sizeof(data->pwd_wifi));
    } else {
        memset(data->buf_api, 0, sizeof(data->buf_api));
    }
    xSemaphoreGive(dwin_data_mutex);
    return httpd_resp_sendstr(req, "Credential cleared");
}


static esp_err_t handler_get_info(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/json");
    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                            "Not enough storage");
        return ESP_FAIL;
    }
    esp_chip_info_t chip_info;
    esp_chip_info(&chip_info);
    cJSON_AddStringToObject(root, "version", IDF_VER);
    cJSON_AddStringToObject(root, "chip", get_chip(chip_info.model));
    cJSON_AddNumberToObject(root, "revision", chip_info.revision);
    const char *sys_info = cJSON_Print(root);
    if(sys_info){
        httpd_resp_sendstr(req, sys_info);
        free((void *)sys_info);
    }
    cJSON_Delete(root);
    return ESP_OK;
}

static esp_err_t handler_set_time(httpd_req_t *req)
{
    char *const body = req->user_ctx;
    if (!read_settings_body(req, body)) {
        DWIN_RESP_ERR(req, "Invalid or incomplete request body", err);
    }
    int64_t time_ms;
    if (!parse_int64_string(body, &time_ms) || time_ms <= 0) {
        DWIN_RESP_ERR(req, "Value wrong", err);
    }
    struct timeval tv;
    tv.tv_sec = time_ms / 1000;
    tv.tv_usec = (time_ms % 1000) * 1000;
    set_time_tv(&tv);
    set_dwin_clock();
    httpd_resp_sendstr(req, "Set time successfully");
    return ESP_OK;
err:
    return ESP_FAIL;
}


static esp_err_t handler_give_data(httpd_req_t *req)
{
    char notif_send[LEN_DATA_SEND_NOTIF];
    dwin_data_t *main_data = (dwin_data_t *)req->user_ctx;
    EventBits_t uxBits = xEventGroupGetBits(dwin_event_group);
    httpd_resp_set_type(req, "application/json");
    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                            "Not enough storage");
        return ESP_FAIL;
    }
    cJSON_AddStringToObject(root, "SSID", name_SSID);
    cJSON_AddBoolToObject(root, "password_set", pwd_WIFI[0] != '\0');
    cJSON_AddBoolToObject(root, "key_set", api_KEY[0] != '\0');
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    cJSON_AddStringToObject(root, "City", name_CITY);
    uint32_t status = 0;
    status |= (uxBits & BIT_SOUNDS_ALLOW) ? 1U << 0 : 0;
    status |= (uxBits & BIT_SNTP_ALLOW) ? 1U << 1 : 0;
    status |= (uxBits & BIT_SECURITY) ? 1U << 2 : 0;
    status |= (uxBits & BIT_WEATHER_OK) ? 1U << 3 : 0;
    status |= (uxBits & BIT_CON_STA_OK) ? 1U << 4 : 0;
    cJSON_AddNumberToObject(root, "Status", status);
    if (!format_notification_schedule(notification_DATA,
                                      sizeof(notification_DATA), SIZE_WEEK,
                                      NOTIF_PER_DAY, notif_send,
                                      sizeof(notif_send))) {
        cJSON_Delete(root);
        DWIN_RESP_ERR(req, "Invalid notification data", err);
    }
    cJSON_AddStringToObject(root, "Notification", notif_send);
    const char *data_info = cJSON_Print(root);
    if(!data_info){
        DWIN_RESP_ERR(req, "Not enough storage", err);
    }
    httpd_resp_sendstr(req, data_info);
    free((void *)data_info);
    cJSON_Delete(root);
    return ESP_OK;
err:
    return ESP_FAIL;
}

static esp_err_t handler_set_flag(httpd_req_t *req)
{
    char *const body = req->user_ctx;
    if (!read_settings_body(req, body)) {
        DWIN_RESP_ERR(req, "Invalid or incomplete request body", err);
    }
    int flags;
    if (!parse_int_string(body, &flags)) {
        DWIN_RESP_ERR(req, "Invalid flags", err);
    }
    static const EventBits_t editable_flags[] = {
        BIT_SOUNDS_ALLOW, BIT_SNTP_ALLOW, BIT_SECURITY};
    for (size_t i = 0; i < sizeof(editable_flags) / sizeof(editable_flags[0]); i++) {
        if (flags & (1L << i)) {
            xEventGroupSetBits(dwin_event_group, editable_flags[i]);
        } else {
            xEventGroupClearBits(dwin_event_group, editable_flags[i]);
        }
    }
    dwin_memory_write(NULL, DATA_FLAGS);
    httpd_resp_sendstr(req, "Set flags successfully");
    return ESP_OK;
err:
    return ESP_FAIL;
}


static esp_err_t set_notif_handler(httpd_req_t *req)
{
    const int total_len = req->content_len;
    if(total_len != LEN_DATA_SEND_NOTIF-1){
        DWIN_RESP_ERR(req, "Wrong data format", err);
    }
    char * const loc_buf = server_buf;
    dwin_data_t * main_data = (dwin_data_t *)req->user_ctx;
    const int received = httpd_req_recv(req, loc_buf, total_len);
    if (received != total_len) {
        DWIN_RESP_ERR(req, "Data not read", err);
    }
    for(size_t  i=0,num_notif = 0,dayi=0,val=0; i<total_len; dayi++){
        if(dayi >= SIZE_WEEK){
            num_notif++;
            if(num_notif == NOTIF_PER_DAY) break;
            dayi = 0;
        }
        val = GET_NUMBER(loc_buf[i])*10 + GET_NUMBER(loc_buf[i+1]);
        if(!IS_HOUR(val)){
           DWIN_RESP_ERR(req, "Value hour is wrong", err); 
        }
        SET_NOTIF_HOUR(num_notif, dayi, val);
        val = GET_NUMBER(loc_buf[i+2])*10 + GET_NUMBER(loc_buf[i+3]);
        if(!IS_MIN_OR_SEC(val)){
           DWIN_RESP_ERR(req, "Value minute is wrong", err); 
        }
        SET_NOTIF_MIN(num_notif, dayi, val);
        i+=4;
    }
    dwin_memory_write(main_data, DATA_NOTIF);
    httpd_resp_sendstr(req, "Update notification");
    return ESP_OK;
err:
    return ESP_FAIL;
}


esp_err_t stop_server()
{
    if (server == NULL) {
        return ESP_OK;
    }
    esp_err_t err = httpd_stop(server);
    if (err == ESP_OK) {
        server = NULL;
    }
    return err;
}


static esp_err_t handler_get_agenda(httpd_req_t *req)
{
    const dwin_data_t *data = req->user_ctx;
    char text[AGENDA_TEXT_CAPACITY];
    xSemaphoreTake(dwin_data_mutex, portMAX_DELAY);
    memcpy(text, data->agenda_text, sizeof(text));
    xSemaphoreGive(dwin_data_mutex);
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    return httpd_resp_sendstr(req, text);
}

static esp_err_t handler_set_agenda(httpd_req_t *req)
{
    dwin_data_t *data = req->user_ctx;
    const size_t length = req->content_len;
    char text[AGENDA_TEXT_CAPACITY];
    if (length >= sizeof(text)) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Agenda exceeds 511 bytes");
    }
    if (!http_read_text_body(read_request_chunk, req, length, text, sizeof(text))) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Agenda body incomplete or invalid");
    }
    if (!agenda_validate(text)) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Use YYYY-MM-DD HH:MM | Title");
    }
    if (dwin_memory_save_agenda(text) != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Could not save agenda");
    }
    xSemaphoreTake(dwin_data_mutex, portMAX_DELAY);
    memcpy(data->agenda_text, text, length + 1U);
    xSemaphoreGive(dwin_data_mutex);
    return httpd_resp_sendstr(req, "Agenda saved");
}

static int64_t sample_age_seconds(int64_t updated_at_us, int64_t now_us)
{
    return updated_at_us > 0 && now_us >= updated_at_us ? (now_us - updated_at_us) / 1000000 : -1;
}

static esp_err_t handler_dashboard(httpd_req_t *request)
{
    const dwin_data_t *data = request->user_ctx;
    weather_data_t weather;
    currency_t rates;
    char agenda[AGENDA_TEXT_CAPACITY];
    char city[SIZE_BUF];
    xSemaphoreTake(dwin_data_mutex, portMAX_DELAY);
    weather = data->weather_data;
    rates = data->cur_value;
    const int64_t timer_deadline = data->timer_deadline_us;
    memcpy(agenda, data->agenda_text, sizeof(agenda));
    memcpy(city, data->city_name, sizeof(city));
    xSemaphoreGive(dwin_data_mutex);
    weather.description[sizeof(weather.description) - 1U] = '\0';
    city[sizeof(city) - 1U] = '\0';

    const int64_t now_us = esp_timer_get_time();
    const EventBits_t bits = xEventGroupGetBits(dwin_event_group);
    char clock[16] = "";
    agenda_event_t events[2];
    size_t event_count = 0U;
    if ((bits & BIT_IS_TIME) != 0U) {
        struct tm now;
        wifi_dwin_get_time_tm(&now);
        strftime(clock, sizeof(clock), "%H:%M:%S", &now);
        event_count = agenda_upcoming(agenda, &now, events);
    }

    room_sensor_sample_t room = {0};
    const bool room_available = espnow_room_sensor_snapshot(&room);
    const web_dashboard_t dashboard = {
        .firmware = esp_app_get_description()->version,
        .city = city,
        .weather_description = weather.description,
        .clock = clock,
        .uptime_s = now_us / 1000000,
        .free_heap_bytes = esp_get_free_heap_size(),
        .weather_age_s = sample_age_seconds(weather.updated_at_us, now_us),
        .currency_age_s = sample_age_seconds(rates.updated_at_us, now_us),
        .room_age_s = room_available ? sample_age_seconds(room.updated_at_us, now_us) : -1,
        .timer_s = timer_deadline > now_us ? (timer_deadline - now_us + 999999) / 1000000 : 0,
        .rain_probability = weather.pop[0],
        .outdoor_c = weather.outdoor,
        .room_c = (float)room.temperature_centi_c / 100.0f,
        .room_humidity = (float)room.humidity_centi_percent / 100.0f,
        .usd_uah = rates.usd_sale,
        .eur_uah = rates.eur_sale,
        .station_connected = (bits & BIT_CON_STA_OK) != 0U,
        .events = events,
        .event_count = event_count,
    };
    if (!web_dashboard_json(&dashboard, server_buf, WEB_DASHBOARD_JSON_CAPACITY)) {
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Dashboard unavailable");
    }
    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_sendstr(request, server_buf);
}

esp_err_t start_server(dwin_data_t *main_data)
{
    if (main_data == NULL || server != NULL) return ESP_ERR_INVALID_STATE;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = DEVICE_AP_SERVER_PORT;
    config.max_uri_handlers = 35;
    config.uri_match_fn = httpd_uri_match_wildcard;
    esp_err_t e = httpd_start(&server, &config);
    if (e != ESP_OK){
        server = NULL;
        return e;
    }

    const httpd_uri_t dashboard = {
        .uri = "/api/v1/dashboard", .method = HTTP_GET, .handler = handler_dashboard, .user_ctx = main_data,
    };
    REGISTER_SERVER_URI(dashboard);

    const httpd_uri_t clear_credential = {
        .uri = "/api/v1/credentials/clear",
        .method = HTTP_POST,
        .handler = handler_clear_credential,
        .user_ctx = main_data,
    };
    REGISTER_SERVER_URI(clear_credential);

    const httpd_uri_t agenda_get = {
        .uri = "/agenda", .method = HTTP_GET, .handler = handler_get_agenda, .user_ctx = main_data,
    };
    const httpd_uri_t agenda_post = {
        .uri = "/agenda", .method = HTTP_POST, .handler = handler_set_agenda, .user_ctx = main_data,
    };
    REGISTER_SERVER_URI(agenda_get);
    REGISTER_SERVER_URI(agenda_post);

    httpd_uri_t send_flags = {
        .uri      = "/Status",
        .method   = HTTP_POST,
        .handler  = handler_set_flag,
        .user_ctx = server_buf
    };
    REGISTER_SERVER_URI(send_flags);

    httpd_uri_t send_raw = {
        .uri      = "/sendraw",
        .method   = HTTP_POST,
        .handler  = handler_set_raw_data,
        .user_ctx = server_buf
    };
    REGISTER_SERVER_URI(send_raw);
     
    httpd_uri_t get_info = {
        .uri      = "/getinfo",
        .method   = HTTP_GET,
        .handler  = handler_get_info,
        .user_ctx = server_buf
    };
    REGISTER_SERVER_URI(get_info);

    httpd_uri_t savepic = {
        .uri      = "/savepic/*",
        .method   = HTTP_POST,
        .handler  = handler_save_pic,
        .user_ctx = NULL
    };
    REGISTER_SERVER_URI(savepic);

    httpd_uri_t clear = {
        .uri      = "/clear",
        .method   = HTTP_POST,
        .handler  = handler_clear_screen,
        .user_ctx = NULL
    };
    REGISTER_SERVER_URI(clear);

    httpd_uri_t get_setting = {
        .uri      = "/data?",
        .method   = HTTP_GET,
        .handler  = handler_give_data,
        .user_ctx = main_data
    };
    REGISTER_SERVER_URI(get_setting);

     httpd_uri_t dwin_uri = {
        .uri      = "/updatedwin",
        .method   = HTTP_POST,
        .handler  = handler_update_dwin,
        .user_ctx = server_buf
    };
    REGISTER_SERVER_URI(dwin_uri);

    
     httpd_uri_t img_uri = {
        .uri      = "/img/*",
        .method   = HTTP_POST,
        .handler  = handler_set_img,
        .user_ctx = server_buf
    };
    REGISTER_SERVER_URI(img_uri);


     httpd_uri_t set_color_uri = {
        .uri      = "/color",
        .method   = HTTP_POST,
        .handler  = handler_set_color,
        .user_ctx = server_buf
    };
    REGISTER_SERVER_URI(set_color_uri);


     httpd_uri_t hello_uri = {
        .uri      = "/hello",
        .method   = HTTP_POST,
        .handler  = handler_send_hello,
        .user_ctx = NULL
    };
    REGISTER_SERVER_URI(hello_uri);

    
     httpd_uri_t close_uri = {
        .uri      = "/close",
        .method   = HTTP_POST,
        .handler  = handler_close,
        .user_ctx = NULL
    };
    REGISTER_SERVER_URI(close_uri);

     httpd_uri_t net_uri = {
        .uri      = "/Network",
        .method   = HTTP_POST,
        .handler  = handler_set_network,
        .user_ctx = main_data
    };
    REGISTER_SERVER_URI(net_uri);

     httpd_uri_t api_uri = {
        .uri      = "/API",
        .method   = HTTP_POST,
        .handler  = handler_set_api,
        .user_ctx = main_data
    };
    REGISTER_SERVER_URI(api_uri);

     httpd_uri_t time_uri = {
        .uri      = "/time",
        .method   = HTTP_POST,
        .handler  = handler_set_time,
        .user_ctx = server_buf
    };
    REGISTER_SERVER_URI(time_uri);

     httpd_uri_t update_uri = {
        .uri      = "/Update",
        .method   = HTTP_POST,
        .handler  = handler_update_esp,
        .user_ctx = server_buf
    };
    REGISTER_SERVER_URI(update_uri);


    static const httpd_uri_t asset_routes[] = {
        {.uri = "/", .method = HTTP_GET, .handler = get_index_handler},
        {.uri = "/index.html", .method = HTTP_GET, .handler = get_index_handler},
        {.uri = "/aqua.html", .method = HTTP_GET, .handler = get_aqua_handler},
        {.uri = "/favicon.ico", .method = HTTP_GET, .handler = get_ico_handler},
        {.uri = "/style.css", .method = HTTP_GET, .handler = get_css_handler},
        {.uri = "/script.js", .method = HTTP_GET, .handler = get_js_handler},
        {.uri = "/aqua.css", .method = HTTP_GET, .handler = get_aqua_css_handler},
        {.uri = "/aqua.js", .method = HTTP_GET, .handler = get_aqua_js_handler},
        {.uri = "/dwin.css", .method = HTTP_GET, .handler = get_dwin_css_handler},
        {.uri = "/dwin.js", .method = HTTP_GET, .handler = get_dwin_js_handler},
        {.uri = "/dwin.html", .method = HTTP_GET, .handler = get_dwin_handler},
        {.uri = "/setting.css", .method = HTTP_GET, .handler = get_setting_css_handler},
        {.uri = "/setting.js", .method = HTTP_GET, .handler = get_setting_js_handler},
    };
    for (size_t i = 0U; i < sizeof(asset_routes) / sizeof(asset_routes[0]); i++) {
        REGISTER_SERVER_URI(asset_routes[i]);
    }

     httpd_uri_t notif_uri = {
        .uri      = "/Notification",
        .method   = HTTP_POST,
        .handler  = set_notif_handler,
        .user_ctx = main_data
    };
    REGISTER_SERVER_URI(notif_uri);

     httpd_uri_t redir_uri = {
        .uri      = "/*",
        .method   = HTTP_GET,
        .handler  = index_redirect_handler,
        .user_ctx = NULL
    };
    REGISTER_SERVER_URI(redir_uri);

    return ESP_OK;

registration_error:
    if (server != NULL) {
        esp_err_t stop_result = httpd_stop(server);
        server = NULL;
        if (stop_result != ESP_OK) {
            ESP_LOGE("Server", "Could not stop partially initialized server: %s",
                     esp_err_to_name(stop_result));
        }
    }
    return e;
}
