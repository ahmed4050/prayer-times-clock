#include "../src/update_policy.h"
using update_policy::prayer_too_close;
constexpr uint16_t times[6] = {330, 410, 740, 920, 1060, 1135};
static_assert(prayer_too_close(times, 330 * 60 - 901) == -1);
static_assert(prayer_too_close(times, 330 * 60 - 900) == 0);
static_assert(prayer_too_close(times, 330 * 60) == 0);
static_assert(prayer_too_close(times, 330 * 60 + 60) == -1);
static_assert(prayer_too_close(times, 410 * 60 - 60) == -1); // sunrise has no adhan
static_assert(prayer_too_close(times, 1135 * 60 - 1) == 5);
static_assert(prayer_too_close(times, 23 * 3600) == -1);
int main() {}
