#pragma once

enum class NetworkSyncStatus { connecting, syncing, setup, success, failed };
void network_sync_init();
void network_sync_tick();
// Safe to call from LVGL callbacks; network work runs in the Arduino loop.
void network_sync_request();
void network_setup_request();
NetworkSyncStatus network_sync_status();
