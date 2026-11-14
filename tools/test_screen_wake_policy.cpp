#include "../src/screen_wake_policy.h"
constexpr uint16_t regular[3][6] = {
    {300,360,720,900,1080,1200},
    {300,360,720,900,1080,1200},
    {300,360,720,900,1080,1200}
};
static_assert(!prayer_window_active(280*60-1, regular), "off before the 20-minute window");
static_assert(prayer_window_active(280*60, regular), "on exactly 20 minutes before fajr");
static_assert(prayer_window_active(300*60, regular), "on at fajr");
static_assert(prayer_window_active(320*60-1, regular), "on until the end of the window");
static_assert(!prayer_window_active(320*60, regular), "off exactly 20 minutes after fajr");
static_assert(!prayer_window_active(360*60, regular), "sunrise does not wake the display");
static_assert(prayer_window_active(720*60, regular), "dhuhr wakes the display");
static_assert(prayer_window_active(900*60, regular), "asr wakes the display");
static_assert(prayer_window_active(1080*60, regular), "maghrib wakes the display");
static_assert(prayer_window_active(1200*60, regular), "isha wakes the display");
constexpr uint16_t midnight[3][6] = {
    {300,360,720,900,1080,1430},
    {300,360,720,900,1080,1200},
    {10,360,720,900,1080,1200}
};
static_assert(prayer_window_active(0, midnight), "yesterday's late isha crosses midnight");
static_assert(!prayer_window_active(10*60, midnight), "yesterday's window ends today");
static_assert(!prayer_window_active(1430*60-1, midnight), "off before tomorrow's early fajr window");
static_assert(prayer_window_active(1430*60, midnight), "tomorrow's fajr wakes today");
