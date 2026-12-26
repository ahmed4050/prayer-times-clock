#ifdef PRAYER_PORTRAIT
#include "network_sync.h"
#include "power_policy.h"
#include "wifi_manager.h"
#include "time_manager.h"
#include "lvgl_port.h"
#include <Arduino.h>
#include <esp_netif.h>
#include <esp_sntp.h>
#include <atomic>

static std::atomic<unsigned> request{0};
static std::atomic<bool> fresh_response{false};
static std::atomic<NetworkSyncStatus> status{NetworkSyncStatus::connecting};
static bool active, ntp_started, allow_setup;
static uint32_t started_ms, idle_since_ms, setup_started_ms;
static uint32_t next_sync_ms = power_policy::sync_interval_ms;
static unsigned failures;
static WmState previous_state = WM_STATE_OFF;

static void received_time(struct timeval *) { fresh_response = true; }

static void stop_ntp() {
    if (!ntp_started) return;
    esp_sntp_stop();
    ntp_started = false;
}

static uint32_t web_until_ms;

static bool web_window_open() {
    return web_until_ms && uint32_t(web_until_ms - millis()) < power_policy::web_window_ms;
}

uint32_t network_web_seconds_left() {
    return web_window_open() ? uint32_t(web_until_ms - millis()) / 1000 : 0;
}

static void finish(bool success) {
    stop_ntp();
    active = false;
    idle_since_ms = millis();
    failures = success ? 0 : min(failures + 1, 3u);
    next_sync_ms = power_policy::next_sync_ms(failures, tm_is_synced(), wm_has_saved());
    status = success ? NetworkSyncStatus::success : NetworkSyncStatus::failed;
    if (web_window_open()) {
        log_i("POWER_SYNC result=%s wifi=ON web_window=1", success ? "success" : "failed");
        return;
    }
    wm_power_off();
    log_i("POWER_SYNC result=%s wifi=OFF next_in_minutes=%u", success ? "success" : "failed", unsigned(next_sync_ms / 60000));
}

static void begin(bool setup, bool boot = false) {
    // Restore the system and APB clocks before enabling the Wi-Fi radio.
    if (getCpuFrequencyMhz() != power_policy::active_cpu_mhz) {
        lvgl_port_lock(-1);
        setCpuFrequencyMhz(power_policy::active_cpu_mhz);
        lvgl_port_unlock();
    }
    stop_ntp();
    fresh_response = false;
    active = true;
    allow_setup = setup || boot || !wm_has_saved();
    started_ms = setup_started_ms = millis();
    previous_state = WM_STATE_OFF;
    status = setup ? NetworkSyncStatus::setup : NetworkSyncStatus::connecting;
    if (setup) wm_disconnect();
    else if (boot) wm_init();
    // Keep a live connection, so a sync does not cut off the settings page.
    else if (wm_state() != WM_STATE_CONNECTED || !wm_connected()) wm_retry();
    log_i("POWER_SYNC start setup=%d boot=%d", setup, boot);
}

void network_sync_init() {
    esp_netif_init();
    esp_sntp_set_time_sync_notification_cb(received_time);
    begin(false, true);
}
void network_sync_request() { request = 1; }
void network_setup_request() { request = 2; }
void network_web_request() { request = 3; }
NetworkSyncStatus network_sync_status() { return status.load(); }

void network_sync_tick() {
    unsigned requested = request.exchange(0);
    if (requested == 3) {
        web_until_ms = millis() + power_policy::web_window_ms;
        if (!active) begin(false);
    } else if (requested) {
        begin(requested == 2);
    }
    if (!active) {
        if (web_window_open()) {
            wm_tick();
            return;
        }
        if (web_until_ms) {
            web_until_ms = 0;
            wm_power_off();
        }
        if (power_policy::elapsed(millis(), idle_since_ms, next_sync_ms))
            begin(false);
        else return;
    }
    wm_tick();
    const uint32_t now = millis();
    const WmState state = wm_state();
    if (state != previous_state) {
        if (state == WM_STATE_AP_MODE) setup_started_ms = now;
        // Saving credentials in the setup portal starts a new bounded attempt.
        if (previous_state == WM_STATE_AP_MODE && state != WM_STATE_AP_MODE) {
            started_ms = now;
            stop_ntp();
            fresh_response = false;
        }
        previous_state = state;
    }
    if (ntp_started && fresh_response.load()) { finish(true); return; }
    if (state == WM_STATE_AP_MODE) {
        status = NetworkSyncStatus::setup;
        if (!allow_setup || power_policy::elapsed(now, setup_started_ms, power_policy::setup_timeout_ms))
            finish(false);
        return;
    }
    if (state == WM_STATE_CONNECTED && !ntp_started) {
        status = NetworkSyncStatus::syncing;
        ntp_started = true;
        tm_configure_ntp();
    }
    const auto result = power_policy::sync_result(now, started_ms, ntp_started && fresh_response.load());
    if (result != power_policy::SyncResult::waiting) finish(result == power_policy::SyncResult::success);
}
#endif
