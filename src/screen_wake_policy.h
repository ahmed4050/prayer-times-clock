#pragma once
#include <stdint.h>

// Rows are yesterday, today and tomorrow, in the same local timezone.
constexpr bool prayer_window_active(int32_t seconds_today, const uint16_t (&days)[3][6]) {
    for (int day = 0; day < 3; ++day) {
        for (int prayer = 0; prayer < 6; ++prayer) {
            if (prayer == 1 || days[day][prayer] >= 1440) continue; // No sunrise adhan.
            const int32_t due = (day - 1) * 86400 + days[day][prayer] * 60;
            if (seconds_today >= due - 20 * 60 && seconds_today < due + 20 * 60) return true;
        }
    }
    return false;
}
