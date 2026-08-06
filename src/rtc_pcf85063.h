/*
 * سائق RTC ساعة PCF85063 عبر واجهة I2C القديمة (driver/i2c.h) للتوافق مع
 * مكتبة ESP32_Display_Panel التي تُثبّت الناقل على نفس المنفذ والدبابيس.
 */
#pragma once

#include <stdbool.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/* تهيئة الوصول إلى الـ RTC. تُستدعى بعد board->begin(). تعيد true إذا وُجد الجهاز. */
bool pcf_init(void);

/* هل الـ RTC موجود ويحتفظ بالوقت (بطارية وغير متوقف)؟ */
bool pcf_is_valid(void);

/* ضبط وقت الـ RTC من زمن UNIX (UTC). */
bool pcf_set_epoch(time_t t);

/* قراءة وقت الـ RTC (UTC). */
bool pcf_get_epoch(time_t *t);

#ifdef __cplusplus
}
#endif