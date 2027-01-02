#pragma once

// Full-screen update messages. Call these with the LVGL lock held.
// step is 1..3; percent is 0..100.
void ota_screen_progress(int step, int percent);
void ota_screen_result(bool ok, const char *title, const char *detail);
void ota_screen_hide();
bool ota_screen_visible();
