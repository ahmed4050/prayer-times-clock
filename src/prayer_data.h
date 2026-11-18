/* بيانات مواقيت الصلاة مولّدة آلياً - لا تعدّل يدوياً */
#pragma once
#include <stdint.h>

#define PRAYER_DAY_COUNT 366
#define PRAYER_CITY_COUNT 31

typedef struct { const char *nameAr; const uint16_t (*table)[6]; } city_reg_t;

extern const city_reg_t c_cities[PRAYER_CITY_COUNT];
extern const char prayer_city_options[];
extern const uint16_t month_cum[13];
