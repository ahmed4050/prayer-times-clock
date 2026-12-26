#pragma once
#include <stdint.h>

namespace power_policy {
constexpr uint32_t sync_interval_ms = 24UL * 60 * 60 * 1000;
// After a failed attempt retry after 1, 5, then every 15 minutes while the clock is
// unset; hourly once the clock is valid. Without a saved network wait the full interval.
constexpr uint32_t next_sync_ms(unsigned failures, bool clock_valid, bool has_network) {
    if (!failures || !has_network) return sync_interval_ms;
    if (failures == 1) return 60UL * 1000;
    if (failures == 2) return 5UL * 60 * 1000;
    return clock_valid ? 60UL * 60 * 1000 : 15UL * 60 * 1000;
}
constexpr uint32_t sync_timeout_ms = 60UL * 1000;
constexpr uint32_t setup_timeout_ms = 3UL * 60 * 1000;
constexpr uint32_t web_window_ms = 10UL * 60 * 1000;
constexpr bool elapsed(uint32_t now, uint32_t since, uint32_t duration) {
    return uint32_t(now - since) >= duration;
}
enum class SyncResult { waiting, success, timeout };
// A previously valid clock must never be mistaken for a fresh NTP response.
constexpr SyncResult sync_result(uint32_t now, uint32_t started, bool fresh_response) {
    return fresh_response ? SyncResult::success :
        elapsed(now, started, sync_timeout_ms) ? SyncResult::timeout : SyncResult::waiting;
}
constexpr uint32_t active_cpu_mhz = 240;
constexpr uint32_t idle_cpu_mhz = 40;
constexpr uint32_t fallback_cpu_mhz = 80;
constexpr uint32_t microphone_timeout_ms = 1200;
constexpr uint32_t cpu_mhz(bool display_on, bool audio_playing, bool network_on, bool low_clock_allowed) {
    if (display_on || audio_playing || network_on) return active_cpu_mhz;
    return low_clock_allowed ? idle_cpu_mhz : fallback_cpu_mhz;
}
}
