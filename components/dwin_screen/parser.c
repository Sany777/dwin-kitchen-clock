#include "parser.h"
#include "esp_wifi.h"

uint16_t dwin_help_get_color_temp(float temp)
{
    if(temp <= 0.0){
        return VIOLET;
    } else if(temp > 24.0 ){
        return ORANGE;
    } else if(temp > 18.0){
        return YELLOW;
    } else {
        return WHITE;
    }
}

picture_t get_pic(unsigned int weather_id, bool night)
{
    static const struct {
        uint16_t first;
        uint16_t last;
        picture_t day;
        picture_t night;
    } ranges[] = {
        {200, 202, WEAT_THUNDER_PIC, WEAT_THUNDER_PIC},
        {210, 212, WEAT_THUNDER_PIC, WEAT_THUNDER_PIC},
        {221, 221, WEAT_THUNDER_PIC, WEAT_THUNDER_PIC},
        {230, 232, WEAT_THUNDER_PIC, WEAT_THUNDER_PIC},
        {300, 302, WEAT_RAIN_SUN_PIC, WEAT_RAIN_MOON_PIC},
        {310, 314, WEAT_RAIN_SUN_PIC, WEAT_RAIN_MOON_PIC},
        {321, 321, WEAT_RAIN_SUN_PIC, WEAT_RAIN_MOON_PIC},
        {500, 504, WEAT_RAIN_PIC, WEAT_RAIN_PIC},
        {511, 511, WEAT_RAIN_PIC, WEAT_RAIN_PIC},
        {520, 522, WEAT_RAIN_PIC, WEAT_RAIN_PIC},
        {531, 531, WEAT_RAIN_PIC, WEAT_RAIN_PIC},
        {600, 602, WEAT_SNOW_PIC, WEAT_SNOW_PIC},
        {611, 612, WEAT_SNOW_PIC, WEAT_SNOW_PIC},
        {615, 616, WEAT_SNOW_PIC, WEAT_SNOW_PIC},
        {620, 622, WEAT_SNOW_PIC, WEAT_SNOW_PIC},
        {701, 701, WEAT_FOG_PIC, WEAT_FOG_PIC},
        {711, 711, WEAT_FOG_PIC, WEAT_FOG_PIC},
        {721, 721, WEAT_FOG_PIC, WEAT_FOG_PIC},
        {731, 731, WEAT_FOG_PIC, WEAT_FOG_PIC},
        {741, 741, WEAT_FOG_PIC, WEAT_FOG_PIC},
        {751, 751, WEAT_FOG_PIC, WEAT_FOG_PIC},
        {761, 762, WEAT_FOG_PIC, WEAT_FOG_PIC},
        {771, 771, WEAT_FOG_PIC, WEAT_FOG_PIC},
        {781, 781, WEAT_FOG_PIC, WEAT_FOG_PIC},
        {800, 800, WEAT_CLEAR_DAY_PIC, WEAT_CLEAR_NIGHT_PIC},
        {801, 801, WEAT_CLOUD_SMALL_DAY_PIC, WEAT_CLOUD_SMALL_NIGHT_PIC},
        {802, 802, WEAT_CLOUD_MEDIUM_PIC, WEAT_CLOUD_MEDIUM_PIC},
        {803, 804, WEAT_CLOUD_HEAVY_PIC, WEAT_CLOUD_HEAVY_PIC},
    };
    for (size_t i = 0; i < sizeof(ranges) / sizeof(ranges[0]); i++) {
        if (weather_id >= ranges[i].first && weather_id <= ranges[i].last) {
            return night ? ranges[i].night : ranges[i].day;
        }
    }
    return NO_WEATHER_PIC;
}

const char *parser_get_auth_mode(int authmode) {
    switch (authmode) {
    case WIFI_AUTH_OPEN:
        return "OPEN";
    case WIFI_AUTH_OWE:
        return "OWE";
    case WIFI_AUTH_WEP:
        return "WEP";
    case WIFI_AUTH_WPA_PSK:
        return "WPA";
    case WIFI_AUTH_WPA2_PSK:
        return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK:
        return "WPA2";
    case WIFI_AUTH_WPA2_ENTERPRISE:
        return "WPA2 E.";
    case WIFI_AUTH_WPA3_PSK:
        return "WPA3";
    default:
        return "UNK.";
    }
}

const char *parser_get_rssi_description(int8_t rssi) 
{
    if(rssi > -65)return "perf.";
	else if(rssi > -85)return "good";
	else return "bad";
}


static int decode_rtc_bcd(uint8_t value)
{
    const int tens = value >> 4;
    const int units = value & 0x0F;
    return tens <= 9 && units <= 9 ? tens * 10 + units : -1;
}

bool dwin_parse_rtc_time(const uint8_t *frame, size_t length, struct tm *result)
{
    if (frame == NULL || length < 14U || result == NULL) {
        return false;
    }
    struct tm decoded = {
        .tm_year = decode_rtc_bcd(frame[3]),
        .tm_mon = decode_rtc_bcd(frame[4]),
        .tm_mday = decode_rtc_bcd(frame[5]),
        .tm_hour = decode_rtc_bcd(frame[7]),
        .tm_min = decode_rtc_bcd(frame[8]),
        .tm_sec = decode_rtc_bcd(frame[9]),
        .tm_isdst = -1,
    };
    if (decoded.tm_year < 23 || decoded.tm_mon < 0 || decoded.tm_mon > 11 ||
        decoded.tm_mday < 1 || decoded.tm_hour < 0 || decoded.tm_hour > 23 ||
        decoded.tm_min < 0 || decoded.tm_min > 59 || decoded.tm_sec < 0 || decoded.tm_sec > 59) {
        return false;
    }

    static const int month_days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap_day = decoded.tm_mon == 1 && decoded.tm_year % 4 == 0;
    if (decoded.tm_mday > month_days[decoded.tm_mon] + leap_day) {
        return false;
    }

    decoded.tm_year += 100;
    *result = decoded;
    return true;
}
