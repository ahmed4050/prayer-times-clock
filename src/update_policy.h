#pragma once
#include <stdint.h>

// The device cannot sound the adhan while it installs an update, so an update
// does not start close to a prayer. The download limit is shorter than that gap.
namespace update_policy {
constexpr int guard_seconds = 15 * 60;
constexpr uint32_t download_limit_ms = 10UL * 60 * 1000;
static_assert(download_limit_ms / 1000 < uint32_t(guard_seconds), "An update must end before the next adhan");

// Index of a prayer that is due within the guard time, or -1. Index 1 is sunrise.
constexpr int prayer_too_close(const uint16_t (&times)[6], int second_of_day) {
    for (int i = 0; i < 6; ++i) {
        const int left = times[i] * 60 - second_of_day;
        if (i != 1 && left > -60 && left <= guard_seconds) return i;
    }
    return -1;
}
}
