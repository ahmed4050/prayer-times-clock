#pragma once

#include <stdint.h>
#include "config.h"
#include "prayer_data.h"

#ifdef __cplusplus
extern "C" {
#endif

/* فهرس اليوم في الجدول (0..365) من (شهر, يوم) مع حدود آمنة */
uint16_t prayer_index_for(int month, int day);

/* دقيقة الصلاة (منذ منتصف الليل) ليوم معين؛ يرجع 0xFFF عند الخروج عن النطاق */
uint16_t prayer_minute(const uint16_t (*table)[6], int month, int day, int which);

/* نسخ أوقات يوم كامل إلى out[6] */
void prayer_day_times(const uint16_t (*table)[6], int month, int day, uint16_t out[6]);

/* أقرب صلاة بعد cur_min (دقيقة من منتصف الليل) ضمن أوقات اليوم.
 * يرجع فهرس الصلاة، أو -1 إذا انتهى اليوم (الصلاة القادمة هي فجر الغد). */
int prayer_find_next(const uint16_t times[6], int cur_min);

#ifdef __cplusplus
}
#endif