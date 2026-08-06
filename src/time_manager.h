#pragma once

#include <stdbool.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ضبط المنطقة الزمنية (لسلطنة عُمان UTC+4). تُستدعى مرة في البداية. */
void tm_init(void);

/* تهيئة NTP مع خوادم الإعدادات. */
void tm_configure_ntp(void);

/* انتظار مزامنة الوقت من NTP حتى timeout_ms. تعيد true عند النجاح. */
bool tm_wait_sync(uint32_t timeout_ms);

/* هل تم الحصول على وقت صحيح (محتوى NTP أو RTC)؟ */
bool tm_is_synced(void);

/* تحميل وقت الـ RTC (إن كان صحيحاً) إلى ساعة النظام. تعيد true عند النجاح. */
bool tm_load_from_rtc(void);

/* كتابة وقت النظام الحالي إلى الـ RTC. */
bool tm_save_to_rtc(void);

/* قراءة الوقت المحلي (عُمان UTC+4). */
void tm_get_local(struct tm *out);

/* الدقيقة الحالية من منتصف الليل (0..1439) */
int tm_minute_of_day(const struct tm *t);

/* الثانية الحالية من منتصف الليل (0..86399) */
int tm_seconds_of_day(const struct tm *t);

#ifdef __cplusplus
}
#endif