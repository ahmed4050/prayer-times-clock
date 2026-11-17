#ifdef PRAYER_PORTRAIT
#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <Preferences.h>
#include <esp_display_panel.hpp>
#include <lvgl.h>
#include <atomic>
#include "lvgl_port.h"
#include "prayer.h"
#include "time_manager.h"
#include "wifi_manager.h"
#include "qd35_audio/prayer_audio.h"
#include "screen_wake_policy.h"

LV_FONT_DECLARE(font_arabic_22_bold);
LV_FONT_DECLARE(font_arabic_28);
static const char *names[] = {"الفجر", "الشروق", "الظهر", "العصر", "المغرب", "العشاء"};
static const char *cities = "مسقط\nنزوى\nصلالة\nصحار\nصور\nعبري\nبهلاء\nالرستاق";
static const char *days[] = {"الأحد", "الإثنين", "الثلاثاء", "الأربعاء", "الخميس", "الجمعة", "السبت"};
static uint8_t city;
static uint8_t rotation;
static uint16_t before_minutes = 20, after_minutes = 20;
static lv_obj_t *wake_screen, *before_caption, *after_caption;
static lv_obj_t *city_dropdown, *home_buttons[3];
static uint32_t settings_opened_ms;

static void layout_home();
static bool muted, touch_ready;
static Preferences prefs;
static lv_obj_t *home, *network, *date_label, *countdown_label;
static lv_obj_t *clock_slots[8];
static char displayed_clock[] = "--:--:--";
static lv_obj_t *rows[6], *times_label[6], *row_names[6], *network_info, *mute_label;
static lv_obj_t *brightness_caption;
static lv_obj_t *developer_screen;
static lv_obj_t *microphone_screen, *sensitivity_caption, *sound_level_bar;
static uint8_t sound_sensitivity = 60;
static std::atomic<uint32_t> last_touch_ms{0};
static bool screen_on = true;
static uint32_t startup_ms;
static uint8_t brightness = 100;
static uint32_t last_event;
static time_t previous_time;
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
    data->state = LV_INDEV_STATE_RELEASED;
    uint8_t report[39];
    if (!touch_ready || !touch_read_register(0x10, report, sizeof(report))) return;
    static uint32_t last_report;
    if ((report[0] & 8) && millis() - last_report > 500) {
        last_report = millis();
        log_i("TOUCH_RAW info=%02x first=%02x,%02x,%02x,%02x irq=%d", report[0], report[4], report[5], report[6], report[7], digitalRead(47));
    }
    if (!(report[0] & 8)) return;
    for (int i = 0; i < 5; ++i) {
        const auto point = &report[4 + i * 7];
        if (!(point[0] & 0x80)) continue;
        int x = ((point[0] & 0x3F) << 8) | point[1];
        int y = ((point[2] & 0x3F) << 8) | point[3];
        if (x >= 320 || y >= 480) continue;
        data->point.x = x;
        data->point.y = y;
        last_touch_ms = millis();
        data->state = LV_INDEV_STATE_PRESSED;
        return;
    }
}

static void preview_audio(lv_event_t *) {
    if (prayer_audio_playing()) prayer_audio_stop();
    else prayer_audio_play(true);
}
static void toggle_mute(lv_event_t *) {
    muted = !muted;
    prefs.putBool("muted", muted);
    if (muted) prayer_audio_stop();
    lv_label_set_text(mute_label, muted ? "صامت" : "الصوت");
}
static void select_city(lv_event_t *event) {
    city = lv_dropdown_get_selected(lv_event_get_target(event));
    prefs.putUChar("city", city);
    log_i("CITY_SELECTED=%u", city);
    previous_time = 0;
}
static void show_network(lv_event_t *) { settings_opened_ms = millis(); lv_scr_load(network); }
static void show_developer(lv_event_t *) {
    settings_opened_ms = millis();
    lv_scr_load(developer_screen);
    log_i("DEVELOPER_PAGE_OPENED");
}
static void show_home(lv_event_t *) { lv_scr_load(home); }
static void show_microphone(lv_event_t *) { settings_opened_ms = millis(); lv_scr_load(microphone_screen); }
static void reconfigure(lv_event_t *) { wm_disconnect(); }
static void set_volume(lv_event_t *event) {
    auto value = lv_slider_get_value(lv_event_get_target(event));
    prayer_audio_volume(value);
    prefs.putUChar("volume", value);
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
    lv_obj_set_pos(city_dropdown, 95 + offset, 8);
    int x = 32 + offset;
    for (int i = 0; i < 8; ++i) {
        lv_obj_set_pos(clock_slots[i], x, landscape ? 45 : 48);
        x += (i == 2 || i == 5) ? 20 : 36;
    }
    lv_obj_set_pos(date_label, 8, landscape ? 101 : 108);
    lv_obj_set_width(date_label, width - 16);
    lv_obj_set_pos(countdown_label, 8, landscape ? 133 : 143);
    lv_obj_set_width(countdown_label, width - 16);
    for (int i = 0; i < 6; ++i) {
        lv_obj_set_pos(rows[i], landscape ? 8 + (i / 3) * 236 : 12,
                       landscape ? 169 + (i % 3) * 36 : 190 + i * 37);
        lv_obj_set_width(rows[i], landscape ? 228 : 296);
        lv_obj_set_pos(row_names[i], landscape ? 119 : 165, 1);
        lv_obj_set_width(row_names[i], landscape ? 102 : 115);
        lv_obj_set_width(times_label[i], landscape ? 110 : 145);
        lv_obj_set_style_text_font(times_label[i], landscape ? &lv_font_montserrat_20 : &lv_font_montserrat_24, 0);
    }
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
    lv_dropdown_set_options(dropdown, cities);
    lv_dropdown_set_symbol(dropdown, nullptr);
    lv_dropdown_set_selected(dropdown, city);
    lv_obj_set_pos(dropdown, 95, 8);
    lv_obj_set_size(dropdown, 130, 36);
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
    countdown_label = label(home, "الصلاة القادمة", 8, 143, 304, &font_arabic_22_bold, 0x000000);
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
    lv_obj_set_height(network_info, 100);
    lv_label_set_long_mode(network_info, LV_LABEL_LONG_DOT);
    label(network, "مستوى الصوت", 15, 160, 290, &font_arabic_22_bold, 0x000000);
    auto slider = lv_slider_create(network);
    lv_obj_set_pos(slider, 35, 201);
    style_slider(slider);
    lv_slider_set_range(slider, 10, 100);
    lv_slider_set_value(slider, prefs.getUChar("volume", 60), LV_ANIM_OFF);
    lv_obj_add_event_cb(slider, set_volume, LV_EVENT_RELEASED, nullptr);
    brightness_caption = label(network, "", 15, 230, 290, &font_arabic_22_bold, 0x000000);
    lv_label_set_text_fmt(brightness_caption, "سطوع الشاشة %u%%", unsigned(brightness));
    auto brightness_slider = lv_slider_create(network);
    lv_obj_set_pos(brightness_slider, 35, 273);
    style_slider(brightness_slider);
    lv_slider_set_range(brightness_slider, 10, 100);
    lv_slider_set_value(brightness_slider, brightness, LV_ANIM_OFF);
    lv_obj_add_event_cb(brightness_slider, set_brightness, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_add_event_cb(brightness_slider, set_brightness, LV_EVENT_RELEASED, nullptr);
    if (!board->getBacklight()) lv_obj_add_state(brightness_slider, LV_STATE_DISABLED);
    button(network, "الميكروفون", 30, 310, 260, show_microphone);
    button(network, "تغيير الشبكة", 15, 365, 140, reconfigure);
    button(network, "المبرمج", 165, 365, 140, show_developer);
    button(network, "الشاشة والأذان", 30, 415, 260, show_wake);
    button(network, "العودة للساعة", 30, 470, 260, show_home);
    lv_obj_add_flag(network, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(network, LV_DIR_VER);

    wake_screen = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(wake_screen, lv_color_hex(0x000000), 0);
    lv_obj_set_scroll_dir(wake_screen, LV_DIR_VER);
    label(wake_screen, "اتجاه الشاشة", 10, 8, 300, &font_arabic_28, 0xFFFFFF);
    auto direction = lv_dropdown_create(wake_screen);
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
        auto window_slider = lv_slider_create(wake_screen);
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
    auto sensitivity_slider = lv_slider_create(microphone_screen);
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
        }
        prayer_window = prayer_window_active(tm_seconds_of_day(&local), times, before_minutes, after_minutes);
    }
    uint32_t sound = prayer_microphone_last_sound();
    bool sound_active = sound && now - sound < 60000;
    bool touch_active = now - last_touch_ms.load() < 60000;
    bool want_on = !synced || prayer_window || prayer_audio_playing() ||
        now - startup_ms < 60000 || touch_active || sound_active;
    if (want_on == screen_on) return;
    lvgl_port_lock(-1);
    screen_on = want_on;
    if (board->getBacklight()) board->getBacklight()->setBrightness(want_on ? brightness : 0);
    lvgl_port_unlock();
    log_i("SCREEN_STATE on=%d prayer_window=%d sound=%d touch=%d", want_on, prayer_window, sound_active, touch_active);
}

static void update_ui() {
    char buffer[240];
    if (wm_state() == WM_STATE_AP_MODE) {
        snprintf(buffer, sizeof(buffer), "اتصل بشبكة الجهاز\n%s\n192.168.4.1", wm_ap_ssid());
    } else if (wm_connected()) {
        snprintf(buffer, sizeof(buffer), "الشبكة متصلة\n%s\n%s\n%s", wm_ssid(), WiFi.localIP().toString().c_str(), prayer_audio_ready() ? "الصوت جاهز" : "تعذر تشغيل الصوت");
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
        remaining = 86400L - seconds + prayer_minute(c_cities[city].table, tomorrow.tm_mon+1, tomorrow.tm_mday, P_FAJR)*60L;
    }
    if (prayer_audio_playing()) snprintf(buffer, sizeof(buffer), "الأذان يعمل - تجربة للإيقاف");
    else snprintf(buffer, sizeof(buffer), "%s بعد %02ld:%02ld:%02ld", names[next], remaining/3600, (remaining/60)%60, remaining%60);
    lv_label_set_text(countdown_label, buffer);
    for (int i = 0; i < 6; ++i) {
        bool selected = i == next;
        lv_obj_set_style_bg_color(rows[i], lv_color_hex(selected ? 0xFFE080 : 0x101820), 0);
        lv_obj_set_style_text_color(times_label[i], lv_color_hex(selected ? 0x000000 : 0xFFFFFF), 0);
        lv_obj_set_style_text_color(row_names[i], lv_color_hex(selected ? 0x000000 : 0xFFFFFF), 0);
    }
}

static void schedule_adhan() {
    if (!tm_is_synced()) { previous_time = 0; return; }
    time_t current = time(nullptr);
    if (previous_time && current > previous_time && current - previous_time <= 90) {
        struct tm now;
        localtime_r(&current, &now);
        uint16_t times[6];
        prayer_day_times(c_cities[city].table, now.tm_mon+1, now.tm_mday, times);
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
                if (!muted) prayer_audio_play();
                log_i("ADHAN_EVENT prayer=%d muted=%d", i, muted);
            }
        }
    }
    previous_time = current;
}

void setup() {
    startup_ms = millis();
    Serial.begin(115200);
    prefs.begin("ptimes", false);
    city = prefs.getUChar("city", 0);
    if (city >= PRAYER_CITY_COUNT) city = 0;
    muted = prefs.getBool("muted", false);
    last_event = prefs.getUInt("last_adhan", 0);
    brightness = constrain(prefs.getUChar("brightness", 100), 10, 100);
    sound_sensitivity = constrain(prefs.getUChar("sound_sens", 60), 0, 100);
    rotation = prefs.getUChar("rotation", 0) % 4;
    before_minutes = constrain(prefs.getUShort("wake_before", 20), 0, 120);
    after_minutes = constrain(prefs.getUShort("wake_after", 20), 0, 120);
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
    prayer_audio_volume(prefs.getUChar("volume", 60));
    prayer_microphone_sensitivity(sound_sensitivity);
    if (audio) prayer_audio_startup_tone();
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
    lvgl_port_unlock();
    pinMode(0, INPUT_PULLUP);
    tm_init();
    wm_init();
    log_i("PRAYER_READY portrait=320x480 touch=%d audio=%d", touch_ready, audio);
}

void loop() {
    wm_tick();
    static bool ntp_started;
    if (wm_connected() && !ntp_started) { tm_configure_ntp(); ntp_started = true; }
    static bool time_reported;
    if (!time_reported && tm_is_synced()) {
        time_reported = true;
        log_i("TIME_SYNCED epoch=%lld", (long long)time(nullptr));
    }
    schedule_adhan();
    manage_display();
    static uint32_t last_meter;
    if (millis() - last_meter >= 150) {
        last_meter = millis();
        lvgl_port_lock(-1);
        if (lv_scr_act() != home &&
            millis() - settings_opened_ms >= 10000 &&
            millis() - last_touch_ms.load() >= 10000) {
            lv_scr_load(home);
            log_i("SETTINGS_TIMEOUT home");
        }
        if (lv_scr_act() == microphone_screen) {
            int level = prayer_microphone_level();
            lv_bar_set_value(sound_level_bar, level * 100 / (level + 200), LV_ANIM_OFF);
        }
        lvgl_port_unlock();
    }
    static uint32_t last_health;
    if (millis() - last_health > 5000) {
        last_health = millis();
        log_i("UI_HEALTH touch_polls=%u", unsigned(touch_polls));
    }
    static uint32_t last_ui;
    if (millis() - last_ui >= 1000) {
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
    delay(10);
}
#endif
