#pragma once
#include <stdint.h>

enum class NetworkSyncStatus { connecting, syncing, setup, success, failed };
void network_sync_init();
void network_sync_tick();
// Safe to call from LVGL callbacks; network work runs in the Arduino loop.
void network_sync_request();
void network_setup_request();
// Keeps Wi-Fi on for the settings web page for a limited time.
void network_web_request();
uint32_t network_web_seconds_left();
NetworkSyncStatus network_sync_status();
