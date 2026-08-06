#include "prayer.h"

uint16_t prayer_index_for(int month, int day)
{
    if (month < 1) month = 1;
    if (month > 12) month = 12;
    if (day < 1) day = 1;
    if (day > 31) day = 31;
    uint16_t idx = (uint16_t)(month_cum[month - 1] + (day - 1));
    if (idx >= PRAYER_DAY_COUNT) {
        idx = PRAYER_DAY_COUNT - 1;
    }
    return idx;
}

uint16_t prayer_minute(const uint16_t (*table)[6], int month, int day, int which)
{
    if (which < 0 || which >= P_COUNT || table == 0) {
        return 0xFFFF;
    }
    return table[prayer_index_for(month, day)][which];
}

void prayer_day_times(const uint16_t (*table)[6], int month, int day, uint16_t out[6])
{
    uint16_t idx = prayer_index_for(month, day);
    for (int i = 0; i < P_COUNT; i++) {
        out[i] = table[idx][i];
    }
}

int prayer_find_next(const uint16_t times[6], int cur_min)
{
    for (int i = 0; i < P_COUNT; i++) {
        if (times[i] > cur_min) {
            return i;
        }
    }
    return -1;   /* انتهى اليوم، القادم فجر الغد */
}