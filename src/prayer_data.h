/* بيانات مواقيت الصلاة مولّدة آلياً - لا تعدّل يدوياً */
#pragma once
#include <stdint.h>

#define PRAYER_DAY_COUNT 366
#define PRAYER_CITY_COUNT 8

typedef struct { const char *nameAr; const uint16_t (*table)[6]; } city_reg_t;

extern const uint16_t p_muscat[PRAYER_DAY_COUNT][6];
extern const uint16_t p_nizwa[PRAYER_DAY_COUNT][6];
extern const uint16_t p_salala[PRAYER_DAY_COUNT][6];
extern const uint16_t p_sohar[PRAYER_DAY_COUNT][6];
extern const uint16_t p_sur[PRAYER_DAY_COUNT][6];
extern const uint16_t p_ibri[PRAYER_DAY_COUNT][6];
extern const uint16_t p_bahlaa[PRAYER_DAY_COUNT][6];
extern const uint16_t p_rostaq[PRAYER_DAY_COUNT][6];
extern const city_reg_t c_cities[PRAYER_CITY_COUNT];
extern const uint16_t month_cum[13];
