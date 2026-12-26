#include "../src/power_policy.h"
static_assert(power_policy::next_sync_ms(0, true, true) == power_policy::sync_interval_ms);
static_assert(power_policy::next_sync_ms(1, false, true) == 60000);
static_assert(power_policy::next_sync_ms(2, false, true) == 300000);
static_assert(power_policy::next_sync_ms(3, false, true) == 900000);
static_assert(power_policy::next_sync_ms(3, true, true) == 3600000);
static_assert(power_policy::next_sync_ms(3, false, false) == power_policy::sync_interval_ms);
#include "../src/qd35_audio/sound_energy.h"
using namespace power_policy;
static_assert(!elapsed(sync_interval_ms - 1, 0, sync_interval_ms), "no hourly/daily early wake");
static_assert(elapsed(sync_interval_ms, 0, sync_interval_ms), "daily sync boundary");
constexpr uint32_t near_wrap = UINT32_MAX - 1000;
static_assert(!elapsed(uint32_t(near_wrap + sync_interval_ms - 1), near_wrap, sync_interval_ms), "wrap before daily boundary");
static_assert(elapsed(uint32_t(near_wrap + sync_interval_ms), near_wrap, sync_interval_ms), "daily sync survives millis wrap");
static_assert(sync_result(1000, 0, false) == SyncResult::waiting, "wait for a fresh NTP reply even with an old valid clock");
static_assert(sync_result(sync_timeout_ms, 0, false) == SyncResult::timeout, "network attempt is bounded");
static_assert(sync_result(sync_timeout_ms, 0, true) == SyncResult::success, "fresh response takes priority at timeout");
static_assert(cpu_mhz(false, false, false, true) == 40, "idle clock");
static_assert(cpu_mhz(false, false, false, false) == 80, "fallback keeps APB clock at 80 MHz");
static_assert(cpu_mhz(true, false, false, true) == 240, "display resumes full performance");
static_assert(cpu_mhz(false, true, false, true) == 240, "audio takes priority");
static_assert(cpu_mhz(false, false, true, true) == 240, "network takes priority");
static_assert(sound_variance_numerator(160 * 32767LL, 160 * 32767ULL * 32767, 160) == 0, "positive DC removed");
static_assert(sound_variance_numerator(-160 * 32768LL, 160 * 32768ULL * 32768, 160) == 0, "negative DC removed without overflow");
static_assert(sound_variance_numerator(0, 160 * 1000ULL * 1000, 160) == 160ULL * 160 * 1000 * 1000, "alternating signal energy");
static_assert(sound_variance_numerator(-80, 80 * (32768ULL * 32768 + 32767ULL * 32767), 160) == 80ULL * 80 * 65535 * 65535, "full-scale AC without overflow");
