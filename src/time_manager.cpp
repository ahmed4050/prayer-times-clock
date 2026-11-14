#include "time_manager.h"
#include "config.h"
#include "rtc_pcf85063.h"

#include <Arduino.h>

static volatile bool time_synced = false;

void tm_init(void)
{
    /* سلطنة عُمان UTC+4 بدون توقيت صيفي */
    setenv("TZ", "UTC-4", 1);
    tzset();
}

void tm_configure_ntp(void)
{
    configTime(TZ_OFFSET_SEC, TZ_DST_SEC, NTP_SERVER1, NTP_SERVER2, NTP_SERVER3);
}

bool tm_wait_sync(uint32_t timeout_ms)
{
    uint32_t deadline = millis() + timeout_ms;
    while (millis() < deadline) {
        time_t now = time(nullptr);
        if (now > 1600000000) {   /* بعد 2020-09: وقت صحيح */
            time_synced = true;
            return true;
        }
        delay(100);
    }
    return false;
}

bool tm_is_synced(void)
{
    if (time_synced) {
        return true;
    }
    time_t now = time(nullptr);
    if (now > 1600000000) {
        time_synced = true;
        return true;
    }
    return false;
}

bool tm_load_from_rtc(void)
{
#ifdef PRAYER_PORTRAIT
    return false; // This QD35 board has no confirmed external RTC.
#else
    time_t t;
    if (!pcf_get_epoch(&t)) {
        return false;
    }
    struct timeval tv = { .tv_sec = t, .tv_usec = 0 };
    settimeofday(&tv, nullptr);
    time_synced = true;
    return true;
#endif
}

bool tm_save_to_rtc(void)
{
#ifdef PRAYER_PORTRAIT
    return false;
#else
    if (!tm_is_synced()) {
        return false;
    }
    return pcf_set_epoch(time(nullptr));
#endif
}

void tm_get_local(struct tm *out)
{
    time_t now = time(nullptr);
    localtime_r(&now, out);
}

int tm_minute_of_day(const struct tm *t)
{
    return t->tm_hour * 60 + t->tm_min;
}

int tm_seconds_of_day(const struct tm *t)
{
    return t->tm_hour * 3600 + t->tm_min * 60 + t->tm_sec;
}
