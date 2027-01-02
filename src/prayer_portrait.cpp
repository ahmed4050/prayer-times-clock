#ifdef PRAYER_PORTRAIT
#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <Preferences.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>
#include <memory>
#include <algorithm>
#include "ota_roots.h"
#include <esp_display_panel.hpp>
#include <lvgl.h>
#include <src/misc/lv_txt_ap.h>
#include <atomic>
#include "lvgl_port.h"
#include "prayer.h"
#include "time_manager.h"
#include "wifi_manager.h"
#include "qd35_audio/prayer_audio.h"
#include "qd35_audio/adhan_card.h"
#include "screen_wake_policy.h"
#include "power_policy.h"
#include "network_sync.h"
#include "web_page.h"
#include "ota_screen.h"
#include "update_policy.h"

LV_FONT_DECLARE(font_arabic_22_bold);
LV_FONT_DECLARE(font_arabic_28);
static const char *names[] = {"الفجر", "الشروق", "الظهر", "العصر", "المغرب", "العشاء"};
static constexpr int city_dropdown_width = 230;
static const char *days[] = {"الأحد", "الإثنين", "الثلاثاء", "الأربعاء", "الخميس", "الجمعة", "السبت"};
static uint8_t city;
static uint8_t rotation;
static uint16_t before_minutes = 20, after_minutes = 20;
static lv_obj_t *wake_screen, *before_caption, *after_caption;
static lv_obj_t *city_dropdown, *home_buttons[3];
static bool city_text_valid;
static uint32_t settings_opened_ms;

static void layout_home();
static bool verify_city_text(lv_obj_t *dropdown) {
    const uint16_t selected = lv_dropdown_get_selected(dropdown);
    bool valid = lv_dropdown_get_option_cnt(dropdown) == PRAYER_CITY_COUNT;
    for (uint16_t i = 0; i < PRAYER_CITY_COUNT; ++i) {
        char expected[256], actual[256];
        _lv_txt_ap_proc(c_cities[i].nameAr, expected);
        lv_dropdown_set_selected(dropdown, i);
        lv_dropdown_get_selected_str(dropdown, actual, sizeof(actual));
        valid = valid && strcmp(actual, expected) == 0;
        uint32_t offset = 0;
        while (actual[offset]) {
            const uint32_t codepoint = _lv_txt_encoded_next(actual, &offset);
            lv_font_glyph_dsc_t glyph;
            if (!lv_font_get_glyph_dsc(&font_arabic_22_bold, &glyph, codepoint, 0)) valid = false;
        }
    }
    lv_dropdown_set_selected(dropdown, selected);
    log_i("CITY_TEXT_CHECK cities=%u shaped_and_font=%d", unsigned(PRAYER_CITY_COUNT), valid);
    return valid;
}
static bool muted, touch_ready;
static Preferences prefs;
static lv_obj_t *home, *network, *date_label, *countdown_banner, *countdown_label, *countdown_time;
static lv_obj_t *clock_slots[8];
static char displayed_clock[] = "--:--:--";
static lv_obj_t *rows[6], *times_label[6], *row_names[6], *network_info, *mute_label;
static lv_obj_t *volume_caption, *brightness_caption, *idle_caption, *always_on_label;
static lv_obj_t *developer_screen;
static lv_obj_t *card_screen, *card_info, *display_screen;
static String card_files;
static String selected_adhan[2];
static int8_t prayer_offset[P_COUNT];
static uint8_t adhan_mask = 0x3F;
static bool quiet_on;
static uint8_t quiet_from = 23, quiet_to = 5;
static lv_obj_t *brightness_slider, *idle_slider, *window_sliders[2], *rotation_dropdown;
static lv_obj_t *volume_slider, *mic_slider, *update_label, *adhan_overlay, *overlay_title, *overlay_time;
static String latest_tag;
static String update_text();
static WebServer web_server(80);
static bool web_running, web_routes_set;

static void apply_offsets(uint16_t times[P_COUNT]) {
    for (int i = 0; i < P_COUNT; ++i) times[i] = constrain(int(times[i]) + prayer_offset[i], 0, 1439);
}
static bool quiet_at(int hour) {
    if (!quiet_on) return false;
    return quiet_from > quiet_to ? (hour >= quiet_from || hour < quiet_to) : (hour >= quiet_from && hour < quiet_to);
}
static lv_obj_t *adhan_dropdowns[2];
static lv_obj_t *microphone_screen, *sensitivity_caption, *sound_level_bar;
static uint8_t sound_sensitivity = 60;
static std::atomic<uint32_t> last_touch_ms{0};
static bool screen_on = true;
static bool ui_ready;
static uint32_t startup_ms;
static uint8_t brightness = 25;
static uint16_t idle_off_seconds = 60;
static bool always_on;
static uint32_t last_event;
static time_t previous_time;
static int8_t pending_adhan = -1;
static uint32_t pending_since_ms;
static esp_panel::board::Board *board;
static volatile uint32_t touch_polls;

static lv_obj_t *label(lv_obj_t *parent, const char *text, int x, int y, int width, const lv_font_t *font, uint32_t color) {
    auto obj = lv_label_create(parent);
    lv_label_set_text(obj, text);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_width(obj, width);
    lv_obj_set_style_text_font(obj, font, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
    lv_obj_set_style_text_opa(obj, LV_OPA_COVER, 0);
    if (color == 0x000000) {
        lv_obj_set_style_bg_color(obj, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    }
    lv_obj_set_style_text_align(obj, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_base_dir(obj, LV_BASE_DIR_AUTO, 0);
    return obj;
}

static lv_obj_t *button(lv_obj_t *parent, const char *text, int x, int y, int width, lv_event_cb_t callback) {
    auto obj = lv_btn_create(parent);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, width, 36);
    lv_obj_set_style_bg_color(obj, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(obj, 1, 0);
    lv_obj_set_style_border_color(obj, lv_color_hex(0xFFE080), 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    auto text_obj = label(obj, text, 0, 0, width, &font_arabic_22_bold, 0x000000);
    lv_obj_center(text_obj);
    lv_obj_add_event_cb(obj, callback, LV_EVENT_CLICKED, nullptr);
    return obj;
}

static bool touch_read_register(uint16_t reg, uint8_t *buffer, size_t length) {
    Wire.beginTransmission(0x55);
    Wire.write(uint8_t(reg >> 8));
    Wire.write(uint8_t(reg));
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom(uint8_t(0x55), uint8_t(length)) != length) return false;
    for (size_t i = 0; i < length; ++i) buffer[i] = Wire.read();
    return true;
}

static void touch_read(lv_indev_drv_t *, lv_indev_data_t *data) {
    ++touch_polls;
    static bool was_pressed;
    static int activity_x, activity_y;
    data->state = LV_INDEV_STATE_RELEASED;
    uint8_t report[39];
    if (!touch_ready || !touch_read_register(0x10, report, sizeof(report)) || !(report[0] & 8)) {
        was_pressed = false;
        return;
    }
    for (int i = 0; i < 5; ++i) {
        const auto point = &report[4 + i * 7];
        if (!(point[0] & 0x80)) continue;
        int x = ((point[0] & 0x3F) << 8) | point[1];
        int y = ((point[2] & 0x3F) << 8) | point[3];
        if (x >= 320 || y >= 480) continue;
        data->point.x = x;
        data->point.y = y;
        // A stationary contact with a few pixels of noise must not keep the panel lit.
        if (!was_pressed || abs(x - activity_x) >= 12 || abs(y - activity_y) >= 12) {
            last_touch_ms = millis();
            activity_x = x;
            activity_y = y;
        }
        was_pressed = true;
        data->state = LV_INDEV_STATE_PRESSED;
        return;
    }
    was_pressed = false;
}

static void preview_audio(lv_event_t *) {
    lvgl_port_lock(-1);
    if (prayer_audio_playing()) prayer_audio_stop();
    else prayer_audio_play_file(selected_adhan[1].c_str(), true);
    lvgl_port_unlock();
}
static void apply_mute(bool on) {
    muted = on;
    prefs.putBool("muted", muted);
    if (muted) prayer_audio_stop();
    lv_label_set_text(mute_label, muted ? "صامت" : "الصوت");
}
static void toggle_mute(lv_event_t *) { apply_mute(!muted); }
static void select_city(lv_event_t *event) {
    city = lv_dropdown_get_selected(lv_event_get_target(event));
    prefs.putUChar("city", city);
    log_i("CITY_SELECTED=%u", city);
    previous_time = 0;
}
static void show_network(lv_event_t *) { settings_opened_ms = millis(); lv_scr_load(network); }
static void show_display(lv_event_t *) { settings_opened_ms = millis(); lv_scr_load(display_screen); }
static void open_web(lv_event_t *) { network_web_request(); }
static void show_developer(lv_event_t *) {
    settings_opened_ms = millis();
    lv_scr_load(developer_screen);
    log_i("DEVELOPER_PAGE_OPENED");
}
static void show_home(lv_event_t *) { lv_scr_load(home); }
static void show_microphone(lv_event_t *) { settings_opened_ms = millis(); lv_scr_load(microphone_screen); }
static void reconfigure(lv_event_t *) { network_setup_request(); }
static void sync_now(lv_event_t *) { network_sync_request(); }
static void refresh_adhan_choices() {
    String options = "الأذان المدمج";
    const auto &files = adhan_card_files();
    for (const auto &path : files) options += "\n" + path.substring(path.lastIndexOf('/') + 1);
    for (int kind = 0; kind < 2; ++kind) {
        lv_dropdown_set_options(adhan_dropdowns[kind], options.c_str());
        uint16_t selected = 0;
        for (size_t i = 0; i < files.size(); ++i) if (files[i] == selected_adhan[kind]) selected = i + 1;
        if (selected == 0 && selected_adhan[kind].length()) {
            String missing = options + "\n" + selected_adhan[kind].substring(7) + " (غير موجود)";
            lv_dropdown_set_options(adhan_dropdowns[kind], missing.c_str());
            selected = files.size() + 1;
        }
        lv_dropdown_set_selected(adhan_dropdowns[kind], selected);
    }
}
static void choose_adhan(lv_event_t *event) {
    int kind = lv_event_get_target(event) == adhan_dropdowns[0] ? 0 : 1;
    uint16_t choice = lv_dropdown_get_selected(lv_event_get_target(event));
    const auto &files = adhan_card_files();
    if (choice > files.size()) return;
    selected_adhan[kind] = choice ? files[choice - 1] : "";
    prefs.putString(kind == 0 ? "fajr_file" : "adhan_file", selected_adhan[kind]);
    lv_label_set_text(card_info, "تم حفظ اختيار الأذان");
    log_i("ADHAN_SELECTED kind=%d file=%s", kind, selected_adhan[kind].c_str());
}
static void preview_choice(lv_event_t *event) {
    if (prayer_audio_playing()) { prayer_audio_stop(); return; }
    int kind = lv_event_get_user_data(event) ? 1 : 0;
    prayer_audio_play_file(selected_adhan[kind].c_str(), true);
}
static void scan_card(lv_event_t *) {
    if (prayer_audio_playing()) {
        lv_label_set_text(card_info, "أوقف الصوت قبل تحديث القائمة");
        return;
    }
    card_files = adhan_card_scan();
    refresh_adhan_choices();
    lv_label_set_text(card_info, card_files.c_str());
}
static void show_card(lv_event_t *) {
    settings_opened_ms = millis();
    lv_scr_load(card_screen);
}
static void set_volume(lv_event_t *event) {
    auto value = lv_slider_get_value(lv_event_get_target(event));
    prayer_audio_volume(value);
    lv_label_set_text_fmt(volume_caption, "مستوى الصوت %u%%", unsigned(value));
    if (lv_event_get_code(event) == LV_EVENT_RELEASED) prefs.putUChar("volume", value);
}
static void set_brightness(lv_event_t *event) {
    brightness = lv_slider_get_value(lv_event_get_target(event));
    if (board->getBacklight()) board->getBacklight()->setBrightness(brightness);
    lv_label_set_text_fmt(brightness_caption, "سطوع الشاشة %u%%", unsigned(brightness));
    if (lv_event_get_code(event) == LV_EVENT_RELEASED) {
        prefs.putUChar("brightness", brightness);
        log_i("BRIGHTNESS_SAVED=%u", unsigned(brightness));
    }
}
static void set_idle_off(lv_event_t *event) {
    idle_off_seconds = lv_slider_get_value(lv_event_get_target(event));
    lv_label_set_text_fmt(idle_caption, "الانطفاء بعد الخمول: %u ثانية", unsigned(idle_off_seconds));
    if (lv_event_get_code(event) == LV_EVENT_RELEASED) prefs.putUShort("idle_off", idle_off_seconds);
}
static void toggle_always_on(lv_event_t *) {
    always_on = !always_on;
    prefs.putBool("always_on", always_on);
    lv_label_set_text(always_on_label, always_on ? "تشغيل دائم للشاشة: نعم" : "تشغيل دائم للشاشة: لا");
}
static void set_sensitivity(lv_event_t *event) {
    sound_sensitivity = lv_slider_get_value(lv_event_get_target(event));
    prayer_microphone_sensitivity(sound_sensitivity);
    lv_label_set_text_fmt(sensitivity_caption, "حساسية الصوت %u%%", unsigned(sound_sensitivity));
    if (lv_event_get_code(event) == LV_EVENT_RELEASED) prefs.putUChar("sound_sens", sound_sensitivity);
}
static void style_slider(lv_obj_t *slider) {
    lv_obj_set_size(slider, 250, 12);
    lv_obj_set_ext_click_area(slider, 14);
    lv_obj_set_style_bg_color(slider, lv_color_hex(0x384858), LV_PART_MAIN);
    lv_obj_set_style_bg_color(slider, lv_color_hex(0xFFE080), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(slider, lv_color_hex(0xFFFFFF), LV_PART_KNOB);
}

static void show_wake(lv_event_t *) {
    settings_opened_ms = millis();
    lv_scr_load(wake_screen);
}
static void set_rotation(lv_event_t *event) {
    rotation = lv_dropdown_get_selected(lv_event_get_target(event));
    prefs.putUChar("rotation", rotation);
    lv_disp_set_rotation(nullptr, static_cast<lv_disp_rot_t>(rotation));
    layout_home();
}
static void set_window(lv_event_t *event) {
    bool before = lv_event_get_user_data(event) != nullptr;
    uint16_t value = lv_slider_get_value(lv_event_get_target(event));
    if (before) before_minutes = value;
    else after_minutes = value;
    lv_label_set_text_fmt(before ? before_caption : after_caption,
        before ? "قبل الأذان: %u دقيقة" : "بعد الأذان: %u دقيقة", unsigned(value));
    if (lv_event_get_code(event) == LV_EVENT_RELEASED)
        prefs.putUShort(before ? "wake_before" : "wake_after", value);
}
static void layout_home() {
    bool landscape = rotation == 1 || rotation == 3;
    int width = landscape ? 480 : 320;
    int offset = (width - 320) / 2;
    lv_obj_set_pos(city_dropdown, (width - city_dropdown_width) / 2, 8);
    int x = 32 + offset;
    for (int i = 0; i < 8; ++i) {
        lv_obj_set_pos(clock_slots[i], x, landscape ? 45 : 48);
        x += (i == 2 || i == 5) ? 20 : 36;
    }
    lv_obj_set_pos(date_label, 8, landscape ? 101 : 108);
    lv_obj_set_width(date_label, width - 16);
    lv_obj_set_pos(countdown_banner, 8, landscape ? 133 : 143);
    lv_obj_set_width(countdown_banner, width - 16);
    for (int i = 0; i < 6; ++i) {
        lv_obj_set_pos(rows[i], landscape ? 8 + (i / 3) * 236 : 12,
                       landscape ? 169 + (i % 3) * 36 : 190 + i * 37);
        lv_obj_set_width(rows[i], landscape ? 228 : 296);
        lv_obj_set_pos(row_names[i], landscape ? 119 : 165, 1);
        lv_obj_set_width(row_names[i], landscape ? 102 : 115);
        lv_obj_set_width(times_label[i], landscape ? 110 : 145);
        lv_obj_set_style_text_font(times_label[i], landscape ? &lv_font_montserrat_20 : &lv_font_montserrat_24, 0);
    }
    lv_obj_set_size(adhan_overlay, width, landscape ? 320 : 480);
    lv_obj_set_pos(overlay_title, 10, landscape ? 90 : 150);
    lv_obj_set_width(overlay_title, width - 20);
    lv_obj_set_pos(overlay_time, 10, landscape ? 160 : 220);
    lv_obj_set_width(overlay_time, width - 20);
    for (int i = 0; i < 3; ++i)
        lv_obj_set_pos(home_buttons[i], 12 + offset + i * 102, landscape ? 280 : 429);
}

static void create_ui() {
    home = lv_scr_act();
    lv_obj_set_style_bg_color(home, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(home, LV_OPA_COVER, 0);
    lv_obj_clear_flag(home, LV_OBJ_FLAG_SCROLLABLE);
    auto dropdown = lv_dropdown_create(home);
    city_dropdown = dropdown;
    // The copying API also applies Arabic contextual letter shaping.
    // The static API draws the original, disconnected letter forms.
    lv_dropdown_set_options(dropdown, prayer_city_options);
    lv_dropdown_set_symbol(dropdown, nullptr);
    lv_dropdown_set_selected(dropdown, city);
    lv_obj_set_size(dropdown, city_dropdown_width, 36);
    lv_obj_set_style_text_font(dropdown, &font_arabic_22_bold, 0);
    lv_obj_set_style_base_dir(dropdown, LV_BASE_DIR_RTL, 0);
    lv_obj_set_style_bg_color(dropdown, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_color(dropdown, lv_color_hex(0x000000), 0);
    lv_obj_set_style_border_width(dropdown, 1, 0);
    lv_obj_set_style_border_color(dropdown, lv_color_hex(0xFFE080), 0);
    lv_obj_set_style_bg_opa(dropdown, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_ver(dropdown, 2, 0);
    auto list = lv_dropdown_get_list(dropdown);
    lv_obj_set_style_text_font(list, &font_arabic_22_bold, 0);
    lv_obj_set_style_base_dir(list, LV_BASE_DIR_RTL, 0);
    lv_obj_set_style_bg_color(list, lv_color_hex(0x101820), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(list, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_text_color(list, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_set_style_bg_color(list, lv_color_hex(0xFFE080), LV_PART_SELECTED);
    lv_obj_set_style_bg_opa(list, LV_OPA_COVER, LV_PART_SELECTED);
    lv_obj_set_style_text_color(list, lv_color_hex(0x000000), LV_PART_SELECTED);
    lv_obj_add_event_cb(dropdown, select_city, LV_EVENT_VALUE_CHANGED, nullptr);
    // Fixed cells keep all six digits and both colons in place as the time changes.
    int clock_x = 32;
    for (int i = 0; i < 8; ++i) {
        int width = (i == 2 || i == 5) ? 20 : 36;
        char character[] = {displayed_clock[i], '\0'};
        clock_slots[i] = label(home, character, clock_x, 48, width, &lv_font_montserrat_48, 0xFFFFFF);
        lv_obj_set_height(clock_slots[i], 60);
        lv_label_set_long_mode(clock_slots[i], LV_LABEL_LONG_CLIP);
        lv_obj_set_style_base_dir(clock_slots[i], LV_BASE_DIR_LTR, 0);
        clock_x += width;
    }
    date_label = label(home, "بانتظار ضبط الوقت عبر الشبكة", 8, 108, 304, &font_arabic_22_bold, 0xFFFFFF);
    countdown_banner = lv_obj_create(home);
    lv_obj_set_height(countdown_banner, 30);
    lv_obj_set_style_bg_color(countdown_banner, lv_color_white(), 0);
    lv_obj_set_style_radius(countdown_banner, 0, 0);
    lv_obj_set_style_border_width(countdown_banner, 0, 0);
    lv_obj_set_style_pad_all(countdown_banner, 0, 0);
    lv_obj_clear_flag(countdown_banner, LV_OBJ_FLAG_SCROLLABLE);
    countdown_label = label(countdown_banner, "الصلاة القادمة", 0, 0, 280, &font_arabic_22_bold, 0x000000);
    lv_obj_center(countdown_label);
    countdown_time = label(countdown_banner, "", 0, 0, 80, &lv_font_montserrat_24, 0x000000);
    lv_obj_set_style_base_dir(countdown_time, LV_BASE_DIR_LTR, 0);
    lv_obj_align(countdown_time, LV_ALIGN_CENTER, -84, 0);
    lv_obj_add_flag(countdown_time, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < 6; ++i) {
        rows[i] = lv_obj_create(home);
        lv_obj_set_pos(rows[i], 12, 190 + i * 37);
        lv_obj_set_size(rows[i], 296, 34);
        lv_obj_set_style_bg_color(rows[i], lv_color_hex(0x101820), 0);
        lv_obj_set_style_bg_opa(rows[i], LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(rows[i], 0, 0);
        lv_obj_set_style_pad_all(rows[i], 0, 0);
        lv_obj_clear_flag(rows[i], LV_OBJ_FLAG_SCROLLABLE);
        row_names[i] = label(rows[i], names[i], 165, 1, 115, &font_arabic_22_bold, 0xFFFFFF);
        times_label[i] = label(rows[i], "--:--", 8, 1, 145, &lv_font_montserrat_24, 0xFFFFFF);
        lv_obj_set_style_base_dir(times_label[i], LV_BASE_DIR_LTR, 0);
    }
    adhan_overlay = lv_obj_create(lv_layer_top());
    lv_obj_set_size(adhan_overlay, 320, 480);
    lv_obj_set_pos(adhan_overlay, 0, 0);
    lv_obj_set_style_bg_color(adhan_overlay, lv_color_hex(0x0B3D91), 0);
    lv_obj_set_style_bg_opa(adhan_overlay, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(adhan_overlay, 0, 0);
    lv_obj_set_style_radius(adhan_overlay, 0, 0);
    lv_obj_set_style_pad_all(adhan_overlay, 0, 0);
    lv_obj_clear_flag(adhan_overlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(adhan_overlay, LV_OBJ_FLAG_HIDDEN);
    overlay_title = label(adhan_overlay, "", 10, 150, 300, &font_arabic_28, 0xFFFFFF);
    overlay_time = label(adhan_overlay, "", 10, 220, 300, &lv_font_montserrat_48, 0xFFFFFF);
    lv_obj_set_style_base_dir(overlay_time, LV_BASE_DIR_LTR, 0);

    auto mute_button = home_buttons[0] = button(home, muted ? "صامت" : "الصوت", 12, 429, 92, toggle_mute);
    mute_label = lv_obj_get_child(mute_button, 0);
    home_buttons[1] = button(home, "تجربة", 114, 429, 92, preview_audio);
    home_buttons[2] = button(home, "الإعدادات", 216, 429, 92, show_network);

    network = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(network, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(network, LV_OPA_COVER, 0);
    lv_obj_clear_flag(network, LV_OBJ_FLAG_SCROLLABLE);
    label(network, "الإعدادات", 10, 8, 300, &font_arabic_28, 0x000000);
    network_info = label(network, "", 15, 50, 290, &font_arabic_22_bold, 0xFFFFFF);
    // Four 26 px lines need 104 px; a shorter label replaces the end of the text with dots.
    lv_obj_set_height(network_info, 108);
    lv_label_set_long_mode(network_info, LV_LABEL_LONG_DOT);
    button(network, "مزامنة الوقت", 15, 160, 140, sync_now);
    button(network, "الشاشة والصوت", 165, 160, 140, show_display);
    button(network, "الشاشة والأذان", 15, 215, 140, show_wake);
    button(network, "الميكروفون", 165, 215, 140, show_microphone);
    button(network, "بطاقة الذاكرة", 15, 270, 140, show_card);
    button(network, "تغيير الشبكة", 165, 270, 140, reconfigure);
    button(network, "العودة للساعة", 15, 325, 140, show_home);
    button(network, "المبرمج", 165, 325, 140, show_developer);
    button(network, "صفحة الويب", 30, 370, 260, open_web);
    latest_tag = prefs.getString("latest_tag", "");
    update_label = label(network, "", 15, 418, 290, &font_arabic_22_bold, 0x000000);
    lv_label_set_text(update_label, update_text().c_str());
    lv_obj_add_flag(network, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(network, LV_DIR_VER);

    display_screen = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(display_screen, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(display_screen, LV_OPA_COVER, 0);
    lv_obj_clear_flag(display_screen, LV_OBJ_FLAG_SCROLLABLE);
    label(display_screen, "الشاشة والصوت", 10, 8, 300, &font_arabic_28, 0x000000);
    volume_caption = label(display_screen, "", 15, 70, 290, &font_arabic_22_bold, 0x000000);
    lv_label_set_text_fmt(volume_caption, "مستوى الصوت %u%%", unsigned(constrain(prefs.getUChar("volume", 15), 1, 25)));
    auto slider = volume_slider = lv_slider_create(display_screen);
    lv_obj_set_pos(slider, 35, 111);
    style_slider(slider);
    lv_slider_set_range(slider, 1, 25);
    lv_slider_set_value(slider, constrain(prefs.getUChar("volume", 15), 1, 25), LV_ANIM_OFF);
    lv_obj_add_event_cb(slider, set_volume, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_add_event_cb(slider, set_volume, LV_EVENT_RELEASED, nullptr);
    brightness_caption = label(display_screen, "", 15, 170, 290, &font_arabic_22_bold, 0x000000);
    lv_label_set_text_fmt(brightness_caption, "سطوع الشاشة %u%%", unsigned(brightness));
    brightness_slider = lv_slider_create(display_screen);
    lv_obj_set_pos(brightness_slider, 35, 211);
    style_slider(brightness_slider);
    lv_slider_set_range(brightness_slider, 1, 25);
    lv_slider_set_value(brightness_slider, brightness, LV_ANIM_OFF);
    lv_obj_add_event_cb(brightness_slider, set_brightness, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_add_event_cb(brightness_slider, set_brightness, LV_EVENT_RELEASED, nullptr);
    if (!board->getBacklight()) lv_obj_add_state(brightness_slider, LV_STATE_DISABLED);
    idle_caption = label(display_screen, "", 15, 280, 290, &font_arabic_22_bold, 0x000000);
    lv_label_set_text_fmt(idle_caption, "الانطفاء بعد الخمول: %u ثانية", unsigned(idle_off_seconds));
    idle_slider = lv_slider_create(display_screen);
    lv_obj_set_pos(idle_slider, 35, 321);
    style_slider(idle_slider);
    lv_slider_set_range(idle_slider, 0, 300);
    lv_slider_set_value(idle_slider, idle_off_seconds, LV_ANIM_OFF);
    lv_obj_add_event_cb(idle_slider, set_idle_off, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_add_event_cb(idle_slider, set_idle_off, LV_EVENT_RELEASED, nullptr);
    auto always_on_button = button(display_screen, "", 30, 380, 260, toggle_always_on);
    always_on_label = lv_obj_get_child(always_on_button, 0);
    lv_label_set_text(always_on_label, always_on ? "تشغيل دائم للشاشة: نعم" : "تشغيل دائم للشاشة: لا");
    button(display_screen, "رجوع للإعدادات", 30, 430, 260, show_network);

    card_screen = lv_obj_create(nullptr);
    lv_obj_set_scroll_dir(card_screen, LV_DIR_VER);
    label(card_screen, "اختيار الأذان", 10, 8, 300, &font_arabic_28, 0x000000);
    for (int kind = 0; kind < 2; ++kind) {
        int y = 55 + kind * 125;
        label(card_screen, kind == 0 ? "أذان الفجر" : "أذان بقية الصلوات", 10, y, 300, &font_arabic_22_bold, 0x000000);
        auto dropdown = adhan_dropdowns[kind] = lv_dropdown_create(card_screen);
        lv_obj_set_pos(dropdown, 15, y + 34);
        lv_obj_set_size(dropdown, 290, 38);
        lv_obj_set_style_text_font(dropdown, &font_arabic_22_bold, 0);
        lv_obj_set_style_text_font(lv_dropdown_get_list(dropdown), &font_arabic_22_bold, 0);
        lv_obj_set_style_base_dir(dropdown, LV_BASE_DIR_AUTO, 0);
        lv_obj_add_event_cb(dropdown, choose_adhan, LV_EVENT_VALUE_CHANGED, nullptr);
        auto preview = button(card_screen, "تجربة / إيقاف", 30, y + 78, 260, preview_choice);
        // Replace the button callback so each preview identifies its selection.
        lv_obj_remove_event_cb(preview, preview_choice);
        lv_obj_add_event_cb(preview, preview_choice, LV_EVENT_CLICKED, kind ? card_screen : nullptr);
    }
    refresh_adhan_choices();
    button(card_screen, "تحديث القائمة", 30, 315, 260, scan_card);
    button(card_screen, "العودة للإعدادات", 30, 360, 260, show_network);
    card_info = label(card_screen, "اختر الملف ليُحفظ تلقائيًا", 10, 405, 300, &font_arabic_22_bold, 0x000000);

    wake_screen = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(wake_screen, lv_color_hex(0x000000), 0);
    lv_obj_set_scroll_dir(wake_screen, LV_DIR_VER);
    label(wake_screen, "اتجاه الشاشة", 10, 8, 300, &font_arabic_28, 0xFFFFFF);
    auto direction = rotation_dropdown = lv_dropdown_create(wake_screen);
    lv_obj_set_pos(direction, 60, 52);
    lv_obj_set_size(direction, 200, 40);
    lv_dropdown_set_options(direction, "0 / Portrait\n90 / Landscape\n180 / Portrait\n270 / Landscape");
    lv_dropdown_set_selected(direction, rotation);
    lv_obj_add_event_cb(direction, set_rotation, LV_EVENT_VALUE_CHANGED, nullptr);
    before_caption = label(wake_screen, "", 10, 115, 300, &font_arabic_22_bold, 0xFFFFFF);
    after_caption = label(wake_screen, "", 10, 225, 300, &font_arabic_22_bold, 0xFFFFFF);
    lv_label_set_text_fmt(before_caption, "قبل الأذان: %u دقيقة", unsigned(before_minutes));
    lv_label_set_text_fmt(after_caption, "بعد الأذان: %u دقيقة", unsigned(after_minutes));
    for (int i = 0; i < 2; ++i) {
        auto window_slider = window_sliders[i] = lv_slider_create(wake_screen);
        style_slider(window_slider);
        lv_obj_set_pos(window_slider, 35, 172 + i * 110);
        lv_slider_set_range(window_slider, 0, 120);
        lv_slider_set_value(window_slider, i == 0 ? before_minutes : after_minutes, LV_ANIM_OFF);
        void *kind = i == 0 ? &before_minutes : nullptr;
        lv_obj_add_event_cb(window_slider, set_window, LV_EVENT_VALUE_CHANGED, kind);
        lv_obj_add_event_cb(window_slider, set_window, LV_EVENT_RELEASED, kind);
    }
    button(wake_screen, "العودة للإعدادات", 30, 350, 260, show_network);

    developer_screen = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(developer_screen, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(developer_screen, LV_OPA_COVER, 0);
    lv_obj_set_scroll_dir(developer_screen, LV_DIR_VER);
    label(developer_screen, "معلومات المبرمج", 10, 24, 300, &font_arabic_28, 0x000000);
    label(developer_screen, "الاسم", 15, 86, 290, &font_arabic_22_bold, 0x000000);
    auto developer_name = label(developer_screen, "Ahmed Alqassabi", 15, 122, 290, &lv_font_montserrat_22, 0x000000);
    lv_obj_set_style_base_dir(developer_name, LV_BASE_DIR_LTR, 0);
    label(developer_screen, "رقم الهاتف", 15, 184, 290, &font_arabic_22_bold, 0x000000);
    auto developer_phone = label(developer_screen, "99848382", 15, 220, 290, &lv_font_montserrat_26, 0x000000);
    lv_obj_set_style_base_dir(developer_phone, LV_BASE_DIR_LTR, 0);
    label(developer_screen, "البريد الإلكتروني", 15, 282, 290, &font_arabic_22_bold, 0x000000);
    auto developer_email = label(developer_screen, "ahmed4050@gmail.com", 15, 322, 290, &lv_font_montserrat_18, 0x000000);
    lv_obj_set_style_base_dir(developer_email, LV_BASE_DIR_LTR, 0);
    button(developer_screen, "العودة للإعدادات", 30, 420, 260, show_network);

    microphone_screen = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(microphone_screen, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_scroll_dir(microphone_screen, LV_DIR_VER);
    label(microphone_screen, "إعدادات الميكروفون", 10, 20, 300, &font_arabic_28, 0x000000);
    label(microphone_screen, "زيادة الحساسية تلتقط الأصوات الهادئة", 15, 83, 290, &font_arabic_22_bold, 0x000000);
    sensitivity_caption = label(microphone_screen, "", 15, 155, 290, &font_arabic_22_bold, 0x000000);
    lv_label_set_text_fmt(sensitivity_caption, "حساسية الصوت %u%%", unsigned(sound_sensitivity));
    auto sensitivity_slider = mic_slider = lv_slider_create(microphone_screen);
    lv_obj_set_pos(sensitivity_slider, 35, 210);
    style_slider(sensitivity_slider);
    lv_slider_set_range(sensitivity_slider, 0, 100);
    lv_slider_set_value(sensitivity_slider, sound_sensitivity, LV_ANIM_OFF);
    lv_obj_add_event_cb(sensitivity_slider, set_sensitivity, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_add_event_cb(sensitivity_slider, set_sensitivity, LV_EVENT_RELEASED, nullptr);
    if (!prayer_microphone_ready()) lv_obj_add_state(sensitivity_slider, LV_STATE_DISABLED);
    label(microphone_screen, prayer_microphone_ready() ? "مستوى الصوت المحيط" : "تعذر تهيئة الميكروفون", 15, 260, 290, &font_arabic_22_bold, 0x000000);
    sound_level_bar = lv_bar_create(microphone_screen);
    lv_obj_set_pos(sound_level_bar, 35, 305);
    lv_obj_set_size(sound_level_bar, 250, 16);
    lv_bar_set_range(sound_level_bar, 0, 100);
    lv_obj_set_style_bg_color(sound_level_bar, lv_color_hex(0xD0D0D0), LV_PART_MAIN);
    lv_obj_set_style_bg_color(sound_level_bar, lv_color_hex(0x17443E), LV_PART_INDICATOR);
    label(microphone_screen, "الصوت أو اللمس يضيء الشاشة لدقيقة", 15, 350, 290, &font_arabic_22_bold, 0x000000);
    button(microphone_screen, "العودة للإعدادات", 30, 420, 260, show_network);
}

static void set_screen(bool on) {
    lvgl_port_lock(-1);
    if (on && getCpuFrequencyMhz() != power_policy::active_cpu_mhz) {
        const bool changed = setCpuFrequencyMhz(power_policy::active_cpu_mhz);
        log_i("POWER_CPU mhz=%u changed=%d", unsigned(getCpuFrequencyMhz()), changed);
    }
    screen_on = on;
    lvgl_port_set_idle(!on);
    if (board->getBacklight()) board->getBacklight()->setBrightness(on ? brightness : 0);
    lvgl_port_unlock();
}

// An update result stays on the screen until it is touched or 30 seconds pass.
static uint32_t notice_started_ms;
static bool notice_open;

static void show_notice(bool ok, const char *title, const String &detail) {
    lvgl_port_lock(-1);
    ota_screen_result(ok, title, detail.c_str());
    lvgl_port_unlock();
    notice_started_ms = millis();
    notice_open = true;
}

static void notice_tick() {
    if (!notice_open) return;
    lvgl_port_lock(-1);
    if (millis() - notice_started_ms >= 30000) ota_screen_hide();
    notice_open = ota_screen_visible();
    lvgl_port_unlock();
}

static void manage_display() {
    static uint32_t last_check;
    uint32_t now = millis();
    if (now - last_check < 100) return;
    last_check = now;
    static bool prayer_window;
    static uint32_t last_calendar;
    bool synced = tm_is_synced();
    if (synced && now - last_calendar >= 1000) {
        last_calendar = now;
        struct tm local;
        tm_get_local(&local);
        uint16_t times[3][6];
        for (int day = 0; day < 3; ++day) {
            struct tm date = local;
            date.tm_mday += day - 1;
            mktime(&date);
            prayer_day_times(c_cities[city].table, date.tm_mon+1, date.tm_mday, times[day]);
            apply_offsets(times[day]);
        }
        prayer_window = prayer_window_active(tm_seconds_of_day(&local), times, before_minutes, after_minutes);
    }
    uint32_t sound = prayer_microphone_last_sound();
    bool sound_active = sound && now - sound < idle_off_seconds * 1000UL;
    bool touch_active = now - last_touch_ms.load() < idle_off_seconds * 1000UL;
    // Initial setup remains available for three minutes, but an unavailable
    // network must not keep the backlight on indefinitely.
    bool want_on = (!synced && now - startup_ms < power_policy::setup_timeout_ms) || prayer_window || prayer_audio_playing() ||
        always_on || notice_open || now - startup_ms < 60000 || touch_active || sound_active;
    if (want_on == screen_on) return;
    set_screen(want_on);
    log_i("SCREEN_STATE on=%d prayer_window=%d sound=%d touch=%d", want_on, prayer_window, sound_active, touch_active);
}

static void update_ui() {
    char buffer[240];
    if (wm_state() == WM_STATE_AP_MODE) {
        snprintf(buffer, sizeof(buffer), "اتصل بشبكة الجهاز\n%s\nكلمة المرور: %s\n192.168.4.1", wm_ap_ssid(), wm_ap_password());
    } else if (wm_connected()) {
        snprintf(buffer, sizeof(buffer), "الشبكة متصلة\n%s\n%s\n%s", wm_ssid(), WiFi.localIP().toString().c_str(), prayer_audio_ready() ? "الصوت جاهز" : "تعذر تشغيل الصوت");
    } else if (wm_state() == WM_STATE_OFF) {
        snprintf(buffer, sizeof(buffer), "%s\n%s",
            network_sync_status() == NetworkSyncStatus::success ? "تمت المزامنة" : "تعذرت المزامنة",
            "الشبكة مطفأة لتوفير الطاقة");
    } else snprintf(buffer, sizeof(buffer), "جار الاتصال بالشبكة\n%s", wm_ssid());
    lv_label_set_text(network_info, buffer);
    if (!tm_is_synced()) return;
    struct tm now;
    tm_get_local(&now);
    int hour = now.tm_hour % 12;
    snprintf(buffer, sizeof(buffer), "%02d:%02d:%02d", hour ? hour : 12, now.tm_min, now.tm_sec);
    for (int i = 0; i < 8; ++i) {
        if (buffer[i] == displayed_clock[i]) continue;
        char character[] = {buffer[i], '\0'};
        lv_label_set_text(clock_slots[i], character);
        displayed_clock[i] = buffer[i];
    }
    snprintf(buffer, sizeof(buffer), "%s  %04d/%02d/%02d  %s", days[now.tm_wday], now.tm_year + 1900, now.tm_mon + 1, now.tm_mday, now.tm_hour < 12 ? "ص" : "م");
    lv_label_set_text(date_label, buffer);
    uint16_t today[6];
    prayer_day_times(c_cities[city].table, now.tm_mon + 1, now.tm_mday, today);
    apply_offsets(today);
    int next = -1;
    long seconds = tm_seconds_of_day(&now), remaining = 0;
    for (int i = 0; i < 6; ++i) {
        snprintf(buffer, sizeof(buffer), "%02d:%02d %s", (today[i]/60)%12 ? (today[i]/60)%12 : 12, today[i]%60, today[i] < 720 ? "AM" : "PM");
        lv_label_set_text(times_label[i], buffer);
        if (next < 0 && i != P_SUNRISE && today[i] * 60L > seconds) { next = i; remaining = today[i]*60L - seconds; }
    }
    if (next < 0) {
        struct tm tomorrow = now;
        ++tomorrow.tm_mday;
        mktime(&tomorrow);
        next = P_FAJR;
        remaining = 86400L - seconds + (prayer_minute(c_cities[city].table, tomorrow.tm_mon+1, tomorrow.tm_mday, P_FAJR) + prayer_offset[P_FAJR])*60L;
    }
    if (prayer_audio_playing()) {
        lv_obj_add_flag(countdown_time, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_width(countdown_label, 280);
        lv_obj_center(countdown_label);
        lv_label_set_text(countdown_label, "الأذان يعمل - تجربة للإيقاف");
        lv_obj_add_flag(adhan_overlay, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_set_width(countdown_label, 170);
        lv_obj_align(countdown_label, LV_ALIGN_CENTER, 42, 0);
        lv_obj_clear_flag(countdown_time, LV_OBJ_FLAG_HIDDEN);
        snprintf(buffer, sizeof(buffer), "أذان %s بعد", names[next]);
        if (strcmp(lv_label_get_text(countdown_label), buffer) != 0) lv_label_set_text(countdown_label, buffer);
        // In the last minute before adhan, show seconds and highlight the banner.
        const bool final_minute = next != P_SUNRISE && remaining <= ADHAN_COUNTDOWN_SECS;
        if (final_minute) {
            snprintf(buffer, sizeof(buffer), "00:%02ld", remaining);
        } else {
            // Round up so 00:01 remains visible during the last partial minute.
            const long minutes = (remaining + 59) / 60;
            snprintf(buffer, sizeof(buffer), "%02ld:%02ld", minutes / 60, minutes % 60);
        }
        if (strcmp(lv_label_get_text(countdown_time), buffer) != 0) lv_label_set_text(countdown_time, buffer);
        if (final_minute) {
            char title[64];
            snprintf(title, sizeof(title), "أذان %s بعد", names[next]);
            lv_label_set_text(overlay_title, title);
            lv_label_set_text(overlay_time, buffer);
            lv_obj_clear_flag(adhan_overlay, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(adhan_overlay, LV_OBJ_FLAG_HIDDEN);
        }
    }
    for (int i = 0; i < 6; ++i) {
        bool selected = i == next;
        lv_obj_set_style_bg_color(rows[i], lv_color_hex(selected ? 0xFFE080 : 0x101820), 0);
        lv_obj_set_style_text_color(times_label[i], lv_color_hex(selected ? 0x0A0F2E : 0xFFFFFF), 0);
        lv_obj_set_style_text_color(row_names[i], lv_color_hex(selected ? 0x0A0F2E : 0xFFFFFF), 0);
    }
}

// The adhan has priority: stop a preview or startup tone, then start once it ends.
static void start_pending_adhan() {
    if (pending_adhan < 0) return;
    if (muted || millis() - pending_since_ms > 60000) {
        log_w("ADHAN_DROPPED prayer=%d muted=%d", pending_adhan, muted);
        pending_adhan = -1;
        return;
    }
    if (prayer_audio_playing()) { prayer_audio_stop(); return; }
    if (prayer_audio_play_file(selected_adhan[pending_adhan == P_FAJR ? 0 : 1].c_str(), false)) pending_adhan = -1;
}

static void schedule_adhan() {
    if (!tm_is_synced()) { previous_time = 0; return; }
    time_t current = time(nullptr);
    if (current == previous_time) return;
    if (previous_time && current > previous_time && current - previous_time <= 90) {
        struct tm now;
        localtime_r(&current, &now);
        uint16_t times[6];
        prayer_day_times(c_cities[city].table, now.tm_mon+1, now.tm_mday, times);
        apply_offsets(times);
        struct tm midnight = now;
        midnight.tm_hour = midnight.tm_min = midnight.tm_sec = 0;
        time_t start = mktime(&midnight);
        for (int i = 0; i < 6; ++i) {
            if (i == P_SUNRISE) continue;
            time_t due = start + times[i] * 60;
            uint32_t event = ((now.tm_year+1900)*10000UL+(now.tm_mon+1)*100+now.tm_mday)*10+i;
            if (previous_time < due && current >= due && event != last_event) {
                last_event = event;
                prefs.putUInt("last_adhan", event);
                const bool enabled = adhan_mask >> i & 1;
                if (!muted && enabled && !quiet_at(now.tm_hour)) {
                    pending_adhan = i;
                    pending_since_ms = millis();
                }
                log_i("ADHAN_EVENT prayer=%d muted=%d", i, muted);
            }
        }
    }
    previous_time = current;
}

static String ota_get(const String &url, int *status = nullptr) {
    auto secure = std::make_unique<WiFiClientSecure>();
    secure->setCACert(OTA_CA_CERTS);
    HTTPClient http;
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setUserAgent("PrayerClock");
    String body;
    int code = 0;
    if (http.begin(*secure, url)) {
        code = http.GET();
        if (code == 200) body = http.getString();
    }
    http.end();
    if (status) *status = code;
    return body;
}

static String ota_asset_url(const String &json, const char *name) {
    const int at = json.indexOf(String("\"name\":\"") + name + "\"");
    if (at < 0) return "";
    const String key = "\"browser_download_url\":\"";
    const int start = json.indexOf(key, at);
    if (start < 0) return "";
    const int from = start + key.length();
    return json.substring(from, json.indexOf('"', from));
}

static void ota_progress(int step, int percent) {
    lvgl_port_lock(-1);
    ota_screen_progress(step, percent);
    lvgl_port_unlock();
}

// Why an update must not start now, or an empty text.
static String ota_blocked() {
    if (!wm_connected()) return "الشبكة غير متصلة";
    if (prayer_audio_playing()) return "الصوت يعمل، حاول بعد قليل";
    if (!tm_is_synced()) return "";
    struct tm now;
    tm_get_local(&now);
    uint16_t times[P_COUNT];
    prayer_day_times(c_cities[city].table, now.tm_mon + 1, now.tm_mday, times);
    apply_offsets(times);
    const int prayer = update_policy::prayer_too_close(times, tm_seconds_of_day(&now));
    return prayer < 0 ? String("") : String("اقترب أذان ") + names[prayer] + "، حدّث الجهاز بعد الصلاة";
}

static String ota_update_now(bool &installed) {
    installed = false;
    const String blocked = ota_blocked();
    if (!blocked.isEmpty()) return blocked;

    int status = 0;
    const String json = ota_get(OTA_RELEASE_API, &status);
    if (json.isEmpty()) {
        if (status == 404) return "لا يوجد إصدار منشور على GitHub بعد";
        IPAddress github_ip;
        const bool dns_ok = WiFi.hostByName("api.github.com", github_ip) == 1;
        const size_t largest_kb = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024;
        return "تعذر الاتصال بـ GitHub (رمز " + String(status) + ", DNS " + (dns_ok ? "ok" : "فشل") +
               ", RAM " + String(largest_kb) + "KB)";
    }
    const int tag_at = json.indexOf("\"tag_name\":\"");
    if (tag_at < 0) return "تعذر قراءة رقم الإصدار";
    const int tag_from = tag_at + 12;
    const String tag = json.substring(tag_from, json.indexOf('"', tag_from));
    if (tag == FW_VERSION) return "البرنامج محدّث، الإصدار " + tag;

    const String bin_url = ota_asset_url(json, OTA_ASSET_NAME);
    const String sha_url = ota_asset_url(json, OTA_SHA_NAME);
    if (bin_url.isEmpty() || sha_url.isEmpty()) return "الإصدار " + tag + " لا يحتوي ملف التحديث";

    String expected = ota_get(sha_url);
    expected.trim();
    expected.toLowerCase();
    expected = expected.substring(0, 64);
    if (expected.length() != 64) return "ملف البصمة غير صالح";

    auto secure = std::make_unique<WiFiClientSecure>();
    secure->setCACert(OTA_CA_CERTS);
    HTTPClient http;
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setUserAgent("PrayerClock");
    if (!http.begin(*secure, bin_url) || http.GET() != 200) {
        http.end();
        return "تعذر تنزيل ملف التحديث";
    }
    const int size = http.getSize();
    if (size <= 0 || !Update.begin(size)) {
        http.end();
        return "مساحة التحديث غير كافية أو الحجم غير معروف";
    }

    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts(&ctx, 0);
    WiFiClient *stream = http.getStreamPtr();
    uint8_t buf[1024];
    int remaining = size;
    bool ok = true;
    int shown_percent = 0;
    const uint32_t download_started = millis();
    uint32_t last_data = download_started;
    while (remaining > 0 && ok && millis() - download_started < update_policy::download_limit_ms) {
        const int avail = stream->available();
        if (avail <= 0) {
            if (!http.connected() || millis() - last_data > 15000) break;
            delay(1);
            continue;
        }
        last_data = millis();
        const int n = stream->readBytes(buf, min(avail, int(sizeof(buf))));
        mbedtls_sha256_update(&ctx, buf, n);
        if (Update.write(buf, n) != size_t(n)) ok = false;
        remaining -= n;
        const int percent = int(int64_t(size - remaining) * 100 / size);
        if (percent != shown_percent) ota_progress(1, shown_percent = percent);
    }
    if (ok && remaining == 0) ota_progress(2, 100);

    uint8_t digest[32];
    mbedtls_sha256_finish(&ctx, digest);
    mbedtls_sha256_free(&ctx);
    http.end();

    char hex[65];
    for (int i = 0; i < 32; ++i) snprintf(hex + i * 2, 3, "%02x", digest[i]);
    if (!ok || remaining > 0 || expected != hex) {
        Update.abort();
        log_w("OTA verification failed remaining=%d", remaining);
        return "فشل التحقق من ملف التحديث، لم يتغير البرنامج";
    }
    if (!Update.end(true)) return "فشل حفظ التحديث";
    log_i("OTA installed tag=%s", tag.c_str());
    installed = true;
    return "تم التحديث إلى " + tag;
}

static bool ota_requested;
static String ota_message; // Why the last update did not install; shown on the web page.

static void ota_run() {
    ota_requested = false;
    log_i("OTA_START");
    ota_progress(1, 0);
    set_screen(true);
    prefs.putBool("ota_try", true);
    bool installed;
    const String result = ota_update_now(installed);
    if (installed) {
        delay(1500);
        ota_progress(3, 100);
        delay(5000);
        ESP.restart();
    }
    prefs.remove("ota_try");
    last_touch_ms = millis();
    ota_message = result;
    log_w("OTA_NOT_INSTALLED %s", result.c_str());
    // Technical codes in brackets go to the web page, not to the screen.
    const int codes = result.indexOf(" (");
    show_notice(false, "لم يكتمل التحديث", (codes < 0 ? result : result.substring(0, codes)) +
        "\nالساعة تعمل بالإصدار السابق " FW_VERSION);
}

// Tell the person how the update ended once the device is back.
static void ota_report_after_restart() {
    const String seen = prefs.getString("fw_seen", "");
    const bool interrupted = prefs.getBool("ota_try", false);
    if (!seen.isEmpty() && seen != FW_VERSION) {
        show_notice(true, "تم التحديث بنجاح", "تعمل الساعة بالإصدار " FW_VERSION);
        // Keep the web page reachable, so that the phone can show the result too.
        network_web_request();
    } else if (interrupted) {
        show_notice(false, "لم يكتمل التحديث", "توقف الجهاز أثناء التحديث\nالساعة تعمل بالإصدار السابق " FW_VERSION);
    }
    if (seen != FW_VERSION) prefs.putString("fw_seen", FW_VERSION);
    if (interrupted) prefs.remove("ota_try");
}

static String update_text() {
    String text = String("الإصدار الحالي: ") + FW_VERSION;
    if (!latest_tag.isEmpty() && latest_tag != FW_VERSION) text += "  |  يوجد تحديث: " + latest_tag;
    return text;
}

static bool ota_refresh_latest() {
    const String json = ota_get(OTA_RELEASE_API);
    const int at = json.indexOf("\"tag_name\":\"");
    if (at < 0) return false;
    const int from = at + 12;
    latest_tag = json.substring(from, json.indexOf('"', from));
    prefs.putString("latest_tag", latest_tag);
    const String text = update_text();
    lvgl_port_lock(-1);
    lv_label_set_text(update_label, text.c_str());
    lvgl_port_unlock();
    log_i("OTA_LATEST tag=%s", latest_tag.c_str());
    return true;
}

static bool web_authorized() {
    if (web_server.authenticate("admin", wm_ap_password())) return true;
    web_server.requestAuthentication(BASIC_AUTH, "PrayerClock");
    return false;
}

// Changing requests must carry this header. Another site cannot add it without
// the browser asking this server first, so a stray link cannot change settings.
static bool web_write_allowed() {
    if (!web_authorized()) return false;
    if (web_server.header("X-Clock") == "1") return true;
    web_server.send(403, "text/plain", "Forbidden");
    return false;
}

static String json_text(const String &value) {
    String out = "\"";
    for (size_t i = 0; i < value.length(); ++i) {
        const char c = value[i];
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if (uint8_t(c) < 0x20) {
            char escaped[8];
            snprintf(escaped, sizeof(escaped), "\\u%04x", unsigned(uint8_t(c)));
            out += escaped;
        } else out += c;
    }
    return out + "\"";
}

static String json_times(const uint16_t times[P_COUNT]) {
    String out = "[";
    for (int i = 0; i < P_COUNT; ++i) out += (i ? "," : "") + String(times[i]);
    return out + "]";
}

static void web_json(const String &body) {
    web_server.sendHeader("Cache-Control", "no-store");
    web_server.send(200, "application/json; charset=utf-8", body);
}

static void web_result(bool ok, const String &message) {
    web_json(String("{\"ok\":") + (ok ? "true" : "false") + ",\"msg\":" + json_text(message) + "}");
}

static void web_handle_root() {
    if (!web_authorized()) return;
    web_server.sendHeader("Cache-Control", "no-store");
    web_server.send_P(200, "text/html; charset=utf-8", WEB_PAGE, sizeof(WEB_PAGE) - 1);
}

static void web_handle_state() {
    if (!web_authorized()) return;
    struct tm now;
    tm_get_local(&now);
    struct tm tomorrow = now;
    ++tomorrow.tm_mday;
    mktime(&tomorrow);
    uint16_t today[P_COUNT];
    prayer_day_times(c_cities[city].table, now.tm_mon + 1, now.tm_mday, today);
    String p;
    p.reserve(4096);
    auto number = [&p](const char *key, long value) { p += String(",\"") + key + "\":" + String(value); };
    p = "{\"raw\":" + json_times(today) + ",\"off\":[";
    for (int i = 0; i < P_COUNT; ++i) p += (i ? "," : "") + String(prayer_offset[i]);
    p += "]";
    number("fajr2", prayer_minute(c_cities[city].table, tomorrow.tm_mon + 1, tomorrow.tm_mday, P_FAJR));
    number("sec", tm_seconds_of_day(&now));
    number("synced", tm_is_synced());
    number("left", network_web_seconds_left());
    number("city", city);
    number("mask", adhan_mask);
    number("muted", muted);
    number("vol", constrain(prefs.getUChar("volume", 15), 1, 25));
    number("sens", sound_sensitivity);
    number("mic", prayer_microphone_ready());
    number("quiet", quiet_on);
    number("qfrom", quiet_from);
    number("qto", quiet_to);
    number("bri", brightness);
    number("idle", idle_off_seconds);
    number("always", always_on);
    number("before", before_minutes);
    number("after", after_minutes);
    number("rot", rotation);
    p += ",\"ver\":" + json_text(FW_VERSION) + ",\"latest\":" + json_text(latest_tag) + ",\"ota\":" + json_text(ota_message);
    p += ",\"ip\":" + json_text(WiFi.localIP().toString()) + ",\"cities\":[";
    for (int i = 0; i < PRAYER_CITY_COUNT; ++i) p += (i ? "," : "") + json_text(c_cities[i].nameAr);
    p += "],\"files\":[";
    // The card list and choices can be changed from the touch screen task.
    lvgl_port_lock(-1);
    const auto &files = adhan_card_files();
    for (size_t i = 0; i < files.size(); ++i) p += (i ? "," : "") + json_text(files[i]);
    p += "],\"fajr\":" + json_text(selected_adhan[0]) + ",\"azan\":" + json_text(selected_adhan[1]) + "}";
    lvgl_port_unlock();
    web_json(p);
}

// Every field is optional; only the ones sent are changed.
static bool web_number(const char *name, int low, int high, int &value) {
    if (!web_server.hasArg(name)) return false;
    value = constrain(int(web_server.arg(name).toInt()), low, high);
    return true;
}

static void web_handle_save() {
    if (!web_write_allowed()) return;
    lvgl_port_lock(-1);
    int v;
    if (web_number("city", 0, PRAYER_CITY_COUNT - 1, v) && v != city) {
        city = v;
        prefs.putUChar("city", city);
        previous_time = 0;
        lv_dropdown_set_selected(city_dropdown, city);
    }
    for (int i = 0; i < P_COUNT; ++i) {
        const String key = "off" + String(i);
        if (web_number(key.c_str(), -60, 60, v) && v != prayer_offset[i]) {
            prayer_offset[i] = v;
            prefs.putChar(key.c_str(), prayer_offset[i]);
        }
    }
    if (web_number("mask", 0, 0x3F, v)) { adhan_mask = v; prefs.putUChar("adhan_mask", adhan_mask); }
    const auto &files = adhan_card_files();
    for (int kind = 0; kind < 2; ++kind) {
        const char *name = kind == 0 ? "fajr" : "azan";
        if (!web_server.hasArg(name)) continue;
        const String choice = web_server.arg(name);
        if (!choice.isEmpty() && std::find(files.begin(), files.end(), choice) == files.end()) continue;
        selected_adhan[kind] = choice;
        prefs.putString(kind == 0 ? "fajr_file" : "adhan_file", choice);
    }
    refresh_adhan_choices();
    if (web_number("vol", 1, 25, v)) {
        prayer_audio_volume(v);
        prefs.putUChar("volume", v);
        lv_slider_set_value(volume_slider, v, LV_ANIM_OFF);
        lv_label_set_text_fmt(volume_caption, "مستوى الصوت %u%%", unsigned(v));
    }
    if (web_number("sens", 0, 100, v)) {
        sound_sensitivity = v;
        prayer_microphone_sensitivity(sound_sensitivity);
        prefs.putUChar("sound_sens", sound_sensitivity);
        lv_slider_set_value(mic_slider, v, LV_ANIM_OFF);
        lv_label_set_text_fmt(sensitivity_caption, "حساسية الصوت %u%%", unsigned(v));
    }
    if (web_number("quiet", 0, 1, v)) { quiet_on = v; prefs.putBool("quiet_on", quiet_on); }
    if (web_number("qfrom", 0, 23, v)) { quiet_from = v; prefs.putUChar("quiet_from", quiet_from); }
    if (web_number("qto", 0, 23, v)) { quiet_to = v; prefs.putUChar("quiet_to", quiet_to); }
    if (web_number("bri", 1, 25, v)) {
        brightness = v;
        prefs.putUChar("brightness", brightness);
        if (screen_on && board->getBacklight()) board->getBacklight()->setBrightness(brightness);
        lv_slider_set_value(brightness_slider, v, LV_ANIM_OFF);
        lv_label_set_text_fmt(brightness_caption, "سطوع الشاشة %u%%", unsigned(v));
    }
    if (web_number("idle", 0, 300, v)) {
        idle_off_seconds = v;
        prefs.putUShort("idle_off", idle_off_seconds);
        lv_slider_set_value(idle_slider, v, LV_ANIM_OFF);
        lv_label_set_text_fmt(idle_caption, "الانطفاء بعد الخمول: %u ثانية", unsigned(v));
    }
    if (web_number("always", 0, 1, v)) {
        always_on = v;
        prefs.putBool("always_on", always_on);
        lv_label_set_text(always_on_label, always_on ? "تشغيل دائم للشاشة: نعم" : "تشغيل دائم للشاشة: لا");
    }
    if (web_number("before", 0, 120, v)) {
        before_minutes = v;
        prefs.putUShort("wake_before", before_minutes);
        lv_slider_set_value(window_sliders[0], v, LV_ANIM_OFF);
        lv_label_set_text_fmt(before_caption, "قبل الأذان: %u دقيقة", unsigned(v));
    }
    if (web_number("after", 0, 120, v)) {
        after_minutes = v;
        prefs.putUShort("wake_after", after_minutes);
        lv_slider_set_value(window_sliders[1], v, LV_ANIM_OFF);
        lv_label_set_text_fmt(after_caption, "بعد الأذان: %u دقيقة", unsigned(v));
    }
    if (web_number("rot", 0, 3, v) && v != rotation) {
        rotation = v;
        prefs.putUChar("rotation", rotation);
        lv_dropdown_set_selected(rotation_dropdown, rotation);
        lv_disp_set_rotation(nullptr, static_cast<lv_disp_rot_t>(rotation));
        layout_home();
    }
    lvgl_port_unlock();
    log_i("WEB_SETTINGS_SAVED city=%d mask=%u", city, unsigned(adhan_mask));
    web_result(true, "تم الحفظ");
}

static int days_in_month(int year, int month) {
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month == 2 && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0)) return 29;
    return days[month - 1];
}

static void web_handle_month() {
    if (!web_authorized()) return;
    struct tm now;
    tm_get_local(&now);
    const int year = now.tm_year + 1900;
    int month = web_server.arg("m").toInt();
    if (month < 1 || month > 12) month = now.tm_mon + 1;
    String p;
    p.reserve(1400);
    p = "{\"y\":" + String(year) + ",\"m\":" + String(month) +
        ",\"today\":" + String(month == now.tm_mon + 1 ? now.tm_mday : 0) + ",\"rows\":[";
    for (int d = 1; d <= days_in_month(year, month); ++d) {
        uint16_t t[P_COUNT];
        prayer_day_times(c_cities[city].table, month, d, t);
        apply_offsets(t);
        p += (d > 1 ? "," : "") + json_times(t);
    }
    web_json(p + "]}");
}

static void web_handle_action() {
    if (!web_write_allowed()) return;
    const String cmd = web_server.arg("cmd");
    if (cmd == "mute") {
        lvgl_port_lock(-1);
        apply_mute(web_server.arg("on") == "1");
        lvgl_port_unlock();
        web_result(true, "");
    } else if (cmd == "play") {
        if (prayer_audio_playing()) { web_result(false, "الصوت يعمل الآن، أوقفه أولًا"); return; }
        const bool started = prayer_audio_play_file(web_server.arg("file").c_str(), true);
        web_result(started, started ? "تجربة لمدة 8 ثوانٍ" : "تعذر تشغيل الصوت");
    } else if (cmd == "stop") {
        prayer_audio_stop();
        web_result(true, "");
    } else if (cmd == "sync") {
        network_sync_request();
        web_result(true, "");
    } else if (cmd == "extend") {
        network_web_request();
        web_result(true, "");
    } else if (cmd == "check") {
        if (!ota_refresh_latest()) { web_result(false, "تعذر الاتصال بـ GitHub"); return; }
        web_json("{\"ok\":true,\"latest\":" + json_text(latest_tag) + "}");
    } else if (cmd == "install") {
        // Answer first: the update keeps this loop busy until it ends.
        const String blocked = ota_blocked();
        ota_message = "";
        ota_requested = blocked.isEmpty();
        web_result(ota_requested, blocked);
    } else web_server.send(400, "text/plain", "Unknown command");
}

static void web_tick() {
    static bool update_checked;
    if (wm_connected()) {
        if (!update_checked) {
            update_checked = true;
            ota_refresh_latest();
        }
        if (!web_routes_set) {
            static const char *headers[] = {"X-Clock"};
            web_server.collectHeaders(headers, 1);
            web_server.on("/", HTTP_GET, web_handle_root);
            web_server.on("/api/state", HTTP_GET, web_handle_state);
            web_server.on("/api/month", HTTP_GET, web_handle_month);
            web_server.on("/api/save", HTTP_POST, web_handle_save);
            web_server.on("/api/action", HTTP_POST, web_handle_action);
            web_server.onNotFound([] {
                web_server.sendHeader("Location", "/");
                web_server.send(302, "text/plain", "");
            });
            web_routes_set = true;
        }
        if (!web_running) {
            web_server.begin();
            web_running = true;
            log_i("WEB_PANEL started ip=%s", WiFi.localIP().toString().c_str());
        }
        web_server.handleClient();
    } else {
        update_checked = false;
        if (web_running) {
            web_server.stop();
            web_running = false;
        }
    }
}

void setup() {
    startup_ms = millis();
    Serial.begin(115200);
    prefs.begin("ptimes", false);
    city = prefs.getUChar("city", 0);
    if (city >= PRAYER_CITY_COUNT) city = 0;
    if (!prefs.isKey("fajr_file")) prefs.putString("fajr_file", "/adhan/audio_fajr.mp3");
    if (!prefs.isKey("adhan_file")) prefs.putString("adhan_file", "/adhan/audio_azan.mp3");
    selected_adhan[0] = prefs.getString("fajr_file", "");
    selected_adhan[1] = prefs.getString("adhan_file", "");
    log_i("ADHAN_CONFIG fajr=%s other=%s", selected_adhan[0].c_str(), selected_adhan[1].c_str());
    muted = prefs.getBool("muted", false);
    last_event = prefs.getUInt("last_adhan", 0);
    brightness = constrain(prefs.getUChar("brightness", 25), 1, 25);
    sound_sensitivity = constrain(prefs.getUChar("sound_sens", 60), 0, 100);
    rotation = prefs.getUChar("rotation", 0) % 4;
    before_minutes = constrain(prefs.getUShort("wake_before", 20), 0, 120);
    after_minutes = constrain(prefs.getUShort("wake_after", 20), 0, 120);
    idle_off_seconds = constrain(prefs.getUShort("idle_off", 60), 0, 300);
    always_on = prefs.getBool("always_on", false);
    for (int i = 0; i < P_COUNT; ++i) prayer_offset[i] = prefs.getChar(("off" + String(i)).c_str(), 0);
    adhan_mask = prefs.getUChar("adhan_mask", 0x3F);
    quiet_on = prefs.getBool("quiet_on", false);
    quiet_from = constrain(prefs.getUChar("quiet_from", 23), 0, 23);
    quiet_to = constrain(prefs.getUChar("quiet_to", 5), 0, 23);
    board = new esp_panel::board::Board();
    board->init();
    if (!board->begin()) { log_e("Display initialization failed"); return; }
    if (board->getBacklight()) board->getBacklight()->setBrightness(brightness);
    Wire.begin(38, 39, 400000);
    Wire.setTimeOut(50);
    pinMode(48, OUTPUT);
    pinMode(47, INPUT_PULLUP);
    digitalWrite(48, LOW);
    delay(10);
    digitalWrite(48, HIGH);
    delay(100);
    Wire.beginTransmission(0x55);
    touch_ready = Wire.endTransmission() == 0;
    uint8_t max_points = 0;
    if (touch_ready) touch_read_register(9, &max_points, 1);
    log_i("TOUCH_READY=%d points=%u", touch_ready, max_points);
    bool audio = prayer_audio_init();
    prayer_audio_volume(constrain(prefs.getUChar("volume", 15), 1, 25));
    prayer_microphone_sensitivity(sound_sensitivity);
    if (audio) prayer_audio_startup_tone();
    card_files = adhan_card_scan();
    if (!lvgl_port_init(board->getLCD(), nullptr)) { log_e("LVGL failed"); return; }
    lvgl_port_lock(-1);
    static lv_indev_drv_t input;
    lv_indev_drv_init(&input);
    input.type = LV_INDEV_TYPE_POINTER;
    input.read_cb = touch_read;
    lv_indev_drv_register(&input);
    lv_disp_set_rotation(nullptr, static_cast<lv_disp_rot_t>(rotation));
    create_ui();
    layout_home();
    city_text_valid = verify_city_text(city_dropdown);
    log_i("CITY_TABLE_READY cities=%u selected=%u options=%u", unsigned(PRAYER_CITY_COUNT),
        unsigned(city), unsigned(lv_dropdown_get_option_cnt(city_dropdown)));
    lvgl_port_unlock();
    pinMode(0, INPUT_PULLUP);
    tm_init();
    network_sync_init();
    ota_report_after_restart();
    ui_ready = true;
    log_i("PRAYER_READY portrait=320x480 touch=%d audio=%d", touch_ready, audio);
}

void loop() {
    if (!ui_ready) { delay(1000); return; }
    static bool ota_marked;
    if (!ota_marked && millis() - startup_ms >= 60000) {
        ota_marked = true;
        esp_ota_mark_app_valid_cancel_rollback();
    }
    static bool startup_reported;
    if (!startup_reported && millis() - startup_ms >= 5000) {
        startup_reported = true;
        log_i("CITY_TEXT_CHECK cities=%u shaped_and_font=%d", unsigned(PRAYER_CITY_COUNT), city_text_valid);
        log_i("ADHAN_CARD_RESULT %s", card_files.c_str());
    }
    network_sync_tick();
    web_tick();
    if (ota_requested) {
        delay(300);
        ota_run();
    }
    notice_tick();
    static bool time_reported;
    if (!time_reported && tm_is_synced()) {
        time_reported = true;
        log_i("TIME_SYNCED epoch=%lld", (long long)time(nullptr));
    }
    lvgl_port_lock(-1);
    schedule_adhan();
    start_pending_adhan();
    lvgl_port_unlock();
    manage_display();
    static bool low_clock_failed;
    const uint32_t mic_read = prayer_microphone_last_read();
    const bool mic_recent = prayer_microphone_ready() && mic_read &&
        !power_policy::elapsed(millis(), mic_read, power_policy::microphone_timeout_ms);
    if (getCpuFrequencyMhz() == power_policy::idle_cpu_mhz && !mic_recent && !low_clock_failed) {
        low_clock_failed = true;
        log_w("POWER_CPU fallback=80 reason=microphone_timeout");
    }
    const uint32_t desired_mhz = power_policy::cpu_mhz(screen_on, prayer_audio_playing(),
        wm_state() != WM_STATE_OFF, mic_recent && !low_clock_failed);
    if (getCpuFrequencyMhz() != desired_mhz) {
        lvgl_port_lock(-1);
        bool changed = setCpuFrequencyMhz(desired_mhz);
        if (!changed && desired_mhz == power_policy::idle_cpu_mhz) {
            low_clock_failed = true;
            setCpuFrequencyMhz(power_policy::fallback_cpu_mhz);
            log_w("POWER_CPU fallback=80 reason=clock_switch_failed");
        }
        lvgl_port_unlock();
        log_i("POWER_CPU mhz=%u changed=%d", unsigned(getCpuFrequencyMhz()), changed);
    }
    static uint32_t last_meter;
    if (screen_on && millis() - last_meter >= 150) {
        last_meter = millis();
        lvgl_port_lock(-1);
        if (lv_scr_act() != home &&
            millis() - settings_opened_ms >= 10000 &&
            millis() - last_touch_ms.load() >= 10000) {
            lv_scr_load(home);
            log_i("SETTINGS_TIMEOUT home");
        }
        if (lv_scr_act() == card_screen && prayer_audio_error()[0]) lv_label_set_text(card_info, prayer_audio_error());
        if (lv_scr_act() == microphone_screen) {
            int level = prayer_microphone_level();
            lv_bar_set_value(sound_level_bar, level * 100 / (level + 200), LV_ANIM_OFF);
        }
        lvgl_port_unlock();
    }
    static uint32_t last_health;
    if (millis() - last_health > 60000) {
        last_health = millis();
        log_i("UI_HEALTH touch_polls=%u wifi=%d sync=%d cpu=%u screen=%d mic_recent=%d",
            unsigned(touch_polls), int(wm_state()), int(network_sync_status()),
            unsigned(getCpuFrequencyMhz()), screen_on, mic_recent);
    }
    static uint32_t last_ui;
    if (screen_on && millis() - last_ui >= 1000) {
        last_ui = millis();
        lvgl_port_lock(-1);
        update_ui();
        lvgl_port_unlock();
    }
    static bool previous_button = true;
    static uint32_t last_press;
    bool button_state = digitalRead(0);
    if (!button_state && previous_button && millis() - last_press > 300) {
        last_press = millis();
        preview_audio(nullptr);
    }
    previous_button = button_state;
    delay(screen_on || prayer_audio_playing() ? 20 : 100);
}
#endif
