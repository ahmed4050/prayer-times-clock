#include "ui.h"
#include "config.h"
#include "prayer.h"
#include "time_manager.h"
#include "wifi_manager.h"

#include <Arduino.h>
#include <WiFi.h>
#include <lvgl.h>
#include <Preferences.h>
#include <esp_display_panel.hpp>

/* الخطوط العربية المولّدة (تُعرّف في font_arabic_*.c) */
LV_FONT_DECLARE(font_arabic_18);
LV_FONT_DECLARE(font_arabic_22);
LV_FONT_DECLARE(font_arabic_22_bold);
LV_FONT_DECLARE(font_arabic_28);
LV_FONT_DECLARE(font_arabic_44);

/* ألوان الواجهة */
#define C_BG       lv_color_hex(0x0B1026)
#define C_CARD     lv_color_hex(0x141E3F)
#define C_ACCENT   lv_color_hex(0x2E9E5B)
#define C_GOLD     lv_color_hex(0xE8C766)
#define C_TEXT     lv_color_hex(0xFFFFFF)
#define C_DIM      lv_color_hex(0x93A5D4)
#define C_BAD      lv_color_hex(0xE05A5A)
#define C_SEP      lv_color_hex(0x22305C)

static const char *const prayer_names[P_COUNT] = {
    "Fajr",
    "Sunrise",
    "Dhuhr",
    "Asr",
    "Maghrib",
    "Isha",
};

static const char *const month_names[12] = {
    "Jan", "Feb", "Mar", "Apr",
    "May", "Jun", "Jul", "Aug",
    "Sep", "Oct", "Nov", "Dec"
};

static const char *const weekday_names[7] = {
    "Sunday", "Monday", "Tuesday", "Wednesday",
    "Thursday", "Friday", "Saturday"
};

/* عناصر الواجهة */
static lv_obj_t *dd_city;
static lv_obj_t *lbl_date;
static lv_obj_t *lbl_wifi;
static lv_obj_t *lbl_clock;
static lv_obj_t *lbl_countdown;
static lv_obj_t *lbl_countdown_2;
static lv_obj_t *row_cont[P_COUNT];
static lv_obj_t *lbl_row_name[P_COUNT];
static lv_obj_t *lbl_row_time[P_COUNT];

static uint8_t g_city = 0;

/* --- وضع اقتصاد البطارية: إضاءة الخلفية --- */
#define SCREEN_TOUCH_IDLE_MS 30000   /* مدة بقاء الشاشة مضيئة بعد اللمس */
#define SCREEN_ADHAN_MARGIN_MIN 10   /* عدد الدقائق قبل/بعد الأذان */
static esp_panel::drivers::Backlight *g_bl = nullptr;
static bool g_screen_on = true;      /* هل الخلفية مضيئة حالياً؟ */
static uint32_t g_last_touch_ms = 0; /* آخر لمسة (millis) */

static lv_obj_t *scr_main;

/* شاشة العد التنازلي للأذان (آخر 10 ثوانٍ قبل كل أذان) */
static lv_obj_t *adhan_scr = nullptr;
static lv_obj_t *lbl_ah_name;
static lv_obj_t *lbl_ah_secs;
static lv_obj_t *lbl_ah_hint;

static void adhan_update(int next_idx, long remain);

/* شاشة إدارة الشبكة */
static lv_obj_t *wm_screen = nullptr;
static lv_obj_t *wm_title;
static lv_obj_t *wm_line1;
static lv_obj_t *wm_line2;
static lv_obj_t *wm_line3;
static lv_obj_t *wm_saved;
static lv_obj_t *wm_btn_retry;
static lv_obj_t *wm_btn_change;
static lv_obj_t *wm_btn_clock;
static lv_obj_t *wm_btn_forget;

/* كتابة دقيقة (منذ منتصف الليل) في صيغة 12 ساعة */
static void fmt_minutes(char *buf, size_t len, uint16_t minutes)
{
    if (minutes >= 1440) {
        snprintf(buf, len, "--:--");
        return;
    }
    int h = minutes / 60;
    int m = minutes % 60;
    int h12 = h % 12;
    if (h12 == 0) h12 = 12;
    const char *ampm = (h < 12) ? "AM" : "PM";
    snprintf(buf, len, "%d:%02d %s", h12, m, ampm);
}

/* الثواني المتبقية حتى الصلاة القادمة (0..1439)؛ يُرجِع فهرس الصلاة أو P_FAJR للغد
   skip_sunrise = حقيقي: نتجاهل الشروق (ليس أذاناً) */
static long countdown_remain(const struct tm *t, int *next_out, bool skip_sunrise)
{
    uint16_t today[P_COUNT];
    prayer_day_times(c_cities[g_city].table, t->tm_mon + 1, t->tm_mday, today);
    int cur_min = tm_minute_of_day(t);
    int cur_sec = tm_seconds_of_day(t);

    int next = prayer_find_next(today, cur_min);
    long remain;
    if (next >= 0 && !(skip_sunrise && next == P_SUNRISE)) {
        remain = (long)today[next] * 60 - cur_sec;
    } else {
        /* انتهى اليوم: الصلاة القادمة هي فجر الغد */
        struct tm t2 = *t;
        t2.tm_mday += 1;
        mktime(&t2);
        uint16_t tomorrow[P_COUNT];
        prayer_day_times(c_cities[g_city].table, t2.tm_mon + 1, t2.tm_mday, tomorrow);
        remain = (long)tomorrow[P_FAJR] * 60 - cur_sec + 86400;
        next = P_FAJR;
    }
    if (remain < 0) remain = 0;

    if (next_out) *next_out = next;
    return remain;
}

static void refresh_all(void)
{
    struct tm t;
    tm_get_local(&t);

    /* التاريخ */
    char date_buf[64];
    snprintf(date_buf, sizeof(date_buf), "%s, %s %d, %d",
             weekday_names[t.tm_wday], month_names[t.tm_mon], t.tm_mday, t.tm_year + 1900);
    lv_label_set_text(lbl_date, date_buf);

    /* حالة الشبكة */
    WmState ws = wm_state();
    const char *txt_wifi;
    lv_color_t col_wifi;
    switch (ws) {
    case WM_STATE_CONNECTED:
        txt_wifi = "Connected";
        col_wifi = C_ACCENT;
        break;
    case WM_STATE_CONNECTING:
        txt_wifi = "Connecting...";
        col_wifi = C_GOLD;
        break;
    case WM_STATE_AP_MODE:
        txt_wifi = "WiFi Setup";
        col_wifi = C_GOLD;
        break;
    default:
        txt_wifi = "WiFi Off";
        col_wifi = C_BAD;
        break;
    }
    lv_label_set_text(lbl_wifi, txt_wifi);
    lv_obj_set_style_text_color(lbl_wifi, col_wifi, 0);

    bool synced = tm_is_synced();

    /* الساعة (نظام 12 ساعة) */
    if (synced) {
        int hour12 = t.tm_hour % 12;
        if (hour12 == 0) hour12 = 12;
        const char *ampm = (t.tm_hour < 12) ? "AM" : "PM";
        char clk[16];
        snprintf(clk, sizeof(clk), "%d:%02d:%02d %s", hour12, t.tm_min, t.tm_sec, ampm);
        lv_label_set_text(lbl_clock, clk);
    } else {
        lv_label_set_text(lbl_clock, "--:--:--");
    }

    /* أوقات الصلاة لهذا اليوم */
    uint16_t today[P_COUNT];
    prayer_day_times(c_cities[g_city].table, t.tm_mon + 1, t.tm_mday, today);

    int next = -1;
    if (synced) {
        int cur_min = tm_minute_of_day(&t);
        next = prayer_find_next(today, cur_min);
    }

    char time_buf[12];
    for (int i = 0; i < P_COUNT; i++) {
        fmt_minutes(time_buf, sizeof(time_buf), today[i]);
        lv_label_set_text(lbl_row_time[i], time_buf);

        bool active = (i == next);
        lv_obj_set_style_bg_opa(row_cont[i], active ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_color(row_cont[i], active ? lv_color_hex(0xFFFFFF) : C_CARD, 0);
        lv_obj_set_style_border_width(row_cont[i], active ? 0 : 0, 0);
        lv_obj_set_style_text_color(lbl_row_name[i], active ? lv_color_hex(0x000000) : C_DIM, 0);
        lv_obj_set_style_text_color(lbl_row_time[i], active ? lv_color_hex(0x000000) : C_DIM, 0);
        lv_obj_set_style_text_font(lbl_row_name[i], active ? &font_arabic_22_bold : &font_arabic_22, 0);
        lv_obj_set_style_text_font(lbl_row_time[i], active ? &font_arabic_22_bold : &font_arabic_22, 0);
    }

    /* العدّاد التنازلي */
    if (synced) {
        int target;
        long remain = countdown_remain(&t, &target, false);

        char cnt_buf[64];
        snprintf(cnt_buf, sizeof(cnt_buf), "Time until %s", prayer_names[target]);
        lv_label_set_text(lbl_countdown, cnt_buf);

        char cnt_time[24];
        snprintf(cnt_time, sizeof(cnt_time), "%02ld:%02ld:%02ld",
                 remain / 3600, (remain % 3600) / 60, remain % 60);
        /* نعرض العدّاد في سطر منفصل أسفل النص */
        lv_label_set_text(lbl_countdown_2, cnt_time);
    } else {
        lv_label_set_text(lbl_countdown, "Waiting for time sync...");
        lv_label_set_text(lbl_countdown_2, "--:--:--");
    }
}

/* هل نحن داخل نافذة أذان (±10 دقائق) من أي صلاة اليوم؟ */
static bool in_adhan_window(const struct tm *t)
{
    uint16_t today[P_COUNT];
    prayer_day_times(c_cities[g_city].table, t->tm_mon + 1, t->tm_mday, today);
    int cur = tm_minute_of_day(t);
    for (int i = 0; i < P_COUNT; i++) {
        if (today[i] >= 1440) continue;
        int diff = cur - (int)today[i];
        if (diff >= -SCREEN_ADHAN_MARGIN_MIN && diff <= SCREEN_ADHAN_MARGIN_MIN) {
            return true;
        }
    }
    return false;
}

void ui_set_backlight(void *backlight)
{
    g_bl = (esp_panel::drivers::Backlight *)backlight;
}

static void timer_cb(lv_timer_t *t)
{
    struct tm tnow;
    tm_get_local(&tnow);
    bool synced = tm_is_synced();
    bool touch_recent = (uint32_t)(millis() - g_last_touch_ms) < SCREEN_TOUCH_IDLE_MS;
    bool wm_active = (wm_screen != nullptr) && (lv_scr_act() == wm_screen);
    bool ap = (wm_state() == WM_STATE_AP_MODE);

    bool want_on = wm_active || ap || !synced || touch_recent || in_adhan_window(&tnow);

    if (want_on) {
        if (!g_screen_on) {
            g_screen_on = true;
            if (g_bl) g_bl->on();
        }

        /* شاشة العد التنازلي: آخر 10 ثوانٍ قبل الأذان */
        bool countdown_active = false;
        if (synced && !wm_active && !ap) {
        int next;
        long remain = countdown_remain(&tnow, &next, true);
            if (remain > 0 && remain <= ADHAN_COUNTDOWN_SECS) {
                countdown_active = true;
                adhan_update(next, remain);
            } else if (adhan_scr != nullptr && lv_scr_act() == adhan_scr) {
                lv_scr_load(scr_main);   /* مرّ الأذان: العودة للساعة */
            }
        }

        if (!countdown_active) {
            refresh_all();
        }
    } else if (g_screen_on) {
        g_screen_on = false;
        if (g_bl) g_bl->off();
    }
}

/* إيقاظ الشاشة عند اللمس */
static void screen_press_cb(lv_event_t *e)
{
    g_last_touch_ms = millis();
    if (!g_screen_on) {
        g_screen_on = true;
        if (g_bl) g_bl->on();
        refresh_all();
    }
}

/* اختيار مدينة من القائمة المنسدلة */
static void city_dd_cb(lv_event_t *e)
{
    lv_obj_t *dd = lv_event_get_target(e);
    uint16_t sel = lv_dropdown_get_selected(dd);
    if (sel >= PRAYER_CITY_COUNT || sel == g_city) {
        return;
    }
    g_city = sel;
    Preferences prefs;
    if (prefs.begin("ptimes", false)) {
        prefs.putUChar("city", g_city);
        prefs.end();
    }
    refresh_all();
}

/* فتح شاشة إدارة الشبكة عند لمس مؤشر الشبكة */
static void wifi_tap_cb(lv_event_t *e)
{
    if (wm_state() != WM_STATE_OFF) {
        ui_show_wifi_manager();
    }
}

static void wm_btn_retry_cb(lv_event_t *e)
{
    wm_retry();
}

static void wm_btn_change_cb(lv_event_t *e)
{
    wm_disconnect();
}

static void wm_btn_clock_cb(lv_event_t *e)
{
    ui_show_clock();
}

static void wm_btn_forget_cb(lv_event_t *e)
{
    wm_forget_network();
}

static lv_obj_t *wm_make_button(lv_obj_t *parent, lv_event_cb_t cb, lv_coord_t x, lv_coord_t y)
{
    lv_obj_t *btn = lv_btn_create(parent);
    lv_obj_set_size(btn, 460, 64);
    lv_obj_set_pos(btn, x, y);
    lv_obj_set_style_bg_color(btn, C_CARD, 0);
    lv_obj_set_style_border_color(btn, C_ACCENT, 0);
    lv_obj_set_style_border_width(btn, 2, 0);
    lv_obj_set_style_radius(btn, 10, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *lbl = lv_label_create(btn);
    lv_label_set_text(lbl, "");
    lv_obj_set_style_text_font(lbl, &font_arabic_22, 0);
    lv_obj_set_style_text_color(lbl, C_TEXT, 0);
    lv_obj_center(lbl);
    return btn;
}

static void wm_build_screen(void)
{
    if (wm_screen != nullptr) {
        return;
    }
    wm_screen = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(wm_screen, C_BG, 0);
    lv_obj_clear_flag(wm_screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(wm_screen, screen_press_cb, LV_EVENT_PRESSED, nullptr);

    wm_title = lv_label_create(wm_screen);
    lv_obj_set_style_text_font(wm_title, &font_arabic_28, 0);
    lv_obj_set_style_text_color(wm_title, C_GOLD, 0);
    lv_obj_set_style_text_align(wm_title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(wm_title, 480);
    lv_obj_align(wm_title, LV_ALIGN_TOP_MID, 0, 46);

    wm_line1 = lv_label_create(wm_screen);
    lv_obj_set_style_text_font(wm_line1, &font_arabic_22, 0);
    lv_obj_set_style_text_color(wm_line1, C_DIM, 0);
    lv_obj_set_style_text_align(wm_line1, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(wm_line1, 480);
    lv_obj_align(wm_line1, LV_ALIGN_TOP_MID, 0, 118);

    wm_line2 = lv_label_create(wm_screen);
    lv_obj_set_style_text_font(wm_line2, &font_arabic_28, 0);
    lv_obj_set_style_text_color(wm_line2, C_ACCENT, 0);
    lv_obj_set_style_text_align(wm_line2, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(wm_line2, 480);
    lv_obj_align(wm_line2, LV_ALIGN_TOP_MID, 0, 168);

    wm_line3 = lv_label_create(wm_screen);
    lv_obj_set_style_text_font(wm_line3, &font_arabic_22, 0);
    lv_obj_set_style_text_color(wm_line3, C_DIM, 0);
    lv_obj_set_style_text_align(wm_line3, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(wm_line3, 480);
    lv_obj_align(wm_line3, LV_ALIGN_TOP_MID, 0, 232);

    wm_saved = lv_label_create(wm_screen);
    lv_obj_set_style_text_font(wm_saved, &font_arabic_18, 0);
    lv_obj_set_style_text_color(wm_saved, C_DIM, 0);
    lv_obj_set_style_text_align(wm_saved, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(wm_saved, 480);
    lv_obj_align(wm_saved, LV_ALIGN_TOP_MID, 0, 296);

    wm_btn_retry = wm_make_button(wm_screen, wm_btn_retry_cb, 10, 370);
    lv_obj_t *lbl_r = lv_obj_get_child(wm_btn_retry, 0);
    lv_label_set_text(lbl_r, "Retry");

    wm_btn_change = wm_make_button(wm_screen, wm_btn_change_cb, 10, 370);
    lv_obj_t *lbl_c = lv_obj_get_child(wm_btn_change, 0);
    lv_label_set_text(lbl_c, "Change Network");

    wm_btn_clock = wm_make_button(wm_screen, wm_btn_clock_cb, 10, 470);
    lv_obj_t *lbl_k = lv_obj_get_child(wm_btn_clock, 0);
    lv_label_set_text(lbl_k, "Show Clock");

    wm_btn_forget = wm_make_button(wm_screen, wm_btn_forget_cb, 10, 560);
    lv_obj_t *lbl_f = lv_obj_get_child(wm_btn_forget, 0);
    lv_label_set_text(lbl_f, "Forget Network");
    lv_obj_set_style_border_color(wm_btn_forget, C_BAD, 0);
}

static void wm_update_labels(void)
{
    WmState ws = wm_state();
    bool in_ap = (ws == WM_STATE_AP_MODE);

    lv_label_set_text(wm_title, in_ap
        ? "WiFi Setup"
        : "Network Manager");

    lv_label_set_text(wm_line1, in_ap
        ? "Connect your phone to:"
        : "Connected to:");

    char buf2[64];
    if (in_ap) {
        snprintf(buf2, sizeof(buf2), "%s", wm_ap_ssid());
        lv_obj_set_style_text_color(wm_line2, C_ACCENT, 0);
    } else {
        snprintf(buf2, sizeof(buf2), "%s", wm_ssid());
        lv_obj_set_style_text_color(wm_line2, C_GOLD, 0);
    }
    lv_label_set_text(wm_line2, buf2);

    if (in_ap) {
        lv_label_set_text_fmt(wm_line3, "Password: %s\nthen open http://192.168.4.1", wm_ap_password());
    } else {
        lv_label_set_text(wm_line3, "Tap 'Change Network' to reconfigure");
    }
    lv_obj_set_style_text_color(wm_line3, C_DIM, 0);

    char buf4[96];
    if (wm_has_saved()) {
        snprintf(buf4, sizeof(buf4), "Saved network: %s", wm_ssid());
    } else {
        snprintf(buf4, sizeof(buf4), "No network saved yet");
    }
    lv_label_set_text(wm_saved, buf4);

    lv_obj_set_style_opa(wm_btn_retry, in_ap ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(wm_btn_retry, LV_OBJ_FLAG_CLICKABLE);
    if (in_ap) {
        lv_obj_add_flag(wm_btn_retry, LV_OBJ_FLAG_CLICKABLE);
    }
    lv_obj_set_style_opa(wm_btn_change, in_ap ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
    lv_obj_clear_flag(wm_btn_change, LV_OBJ_FLAG_CLICKABLE);
    if (!in_ap) {
        lv_obj_add_flag(wm_btn_change, LV_OBJ_FLAG_CLICKABLE);
    }
}

void ui_show_wifi_manager(void)
{
    wm_build_screen();
    wm_update_labels();
    lv_scr_load(wm_screen);
}

void ui_show_clock(void)
{
    lv_scr_load(scr_main);
}

/* إطار زخرفي إسلامي يطوق كامل الشاشة */
static void mosque_frame_draw_cb(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
    lv_area_t a;
    lv_obj_get_coords(obj, &a);   /* إحداثيات مطلقة */

    /* الإطار الخارجي (على كامل الشاشة) */
    lv_draw_rect_dsc_t r;
    lv_draw_rect_dsc_init(&r);
    r.radius = 22;
    r.border_width = 3;
    r.border_color = C_GOLD;
    r.border_opa = LV_OPA_COVER;
    r.bg_opa = LV_OPA_TRANSP;
    lv_area_t out = a;
    out.x1 += 3; out.y1 += 3; out.x2 -= 3; out.y2 -= 3;
    lv_draw_rect(ctx, &r, &out);

    /* الإطار الداخلي */
    r.radius = 16;
    r.border_width = 1;
    lv_area_t in = a;
    in.x1 += 10; in.y1 += 10; in.x2 -= 10; in.y2 -= 10;
    lv_draw_rect(ctx, &r, &in);

    /* نقاط ذهبية في الزوايا الأربع */
    r.radius = 99;
    r.border_width = 0;
    r.bg_color = C_GOLD;
    r.bg_opa = LV_OPA_COVER;
    int d = 9;
    lv_area_t dot;
    dot.x1 = in.x1 - d / 2; dot.y1 = in.y1 - d / 2; dot.x2 = dot.x1 + d; dot.y2 = dot.y1 + d;
    lv_draw_rect(ctx, &r, &dot);
    dot.x1 = in.x2 - d / 2; dot.y1 = in.y1 - d / 2; dot.x2 = dot.x1 + d; dot.y2 = dot.y1 + d;
    lv_draw_rect(ctx, &r, &dot);
    dot.x1 = in.x1 - d / 2; dot.y1 = in.y2 - d / 2; dot.x2 = dot.x1 + d; dot.y2 = dot.y1 + d;
    lv_draw_rect(ctx, &r, &dot);
    dot.x1 = in.x2 - d / 2; dot.y1 = in.y2 - d / 2; dot.x2 = dot.x1 + d; dot.y2 = dot.y1 + d;
    lv_draw_rect(ctx, &r, &dot);

    /* قبة في منتصف الحافة العلوية (تنزل للداخل) */
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.color = C_GOLD;
    arc.width = 3;
    arc.opa = LV_OPA_COVER;
    lv_point_t c;
    c.x = (a.x1 + a.x2) / 2;
    c.y = a.y1 + 3;
    lv_draw_arc(ctx, &arc, &c, 20, 0, 180);   /* قوس سفلي */

    /* قبة مقلوبة في منتصف الحافة السفلية (تصعد للداخل) */
    c.y = a.y2 - 3;
    lv_draw_arc(ctx, &arc, &c, 20, 180, 360);   /* قوس علوي */

    /* خطان مائلان من القبة العلوية (زخرفة) */
    lv_draw_line_dsc_t ln;
    lv_draw_line_dsc_init(&ln);
    ln.color = C_GOLD;
    ln.width = 2;
    ln.opa = LV_OPA_COVER;
    lv_point_t pa, pb;
    pa.x = c.x - 20; pa.y = a.y1 + 3;
    pb.x = a.x1 + 34; pb.y = a.y1 + 20;
    lv_draw_line(ctx, &ln, &pa, &pb);
    pa.x = c.x + 20; pa.y = a.y1 + 3;
    pb.x = a.x2 - 34; pb.y = a.y1 + 20;
    lv_draw_line(ctx, &ln, &pa, &pb);
}

/* هلال مرسوم بالكامل: قرص ذهبي تقطعه دائرة بلون الخلفية */
static void adhan_crescent_draw_cb(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    int cx = (a.x1 + a.x2) / 2;
    int cy = (a.y1 + a.y2) / 2;

    lv_draw_rect_dsc_t r;
    lv_draw_rect_dsc_init(&r);
    r.radius = LV_RADIUS_CIRCLE;
    r.bg_opa = LV_OPA_COVER;

    /* القرص الذهبي */
    r.bg_color = C_GOLD;
    lv_area_t disc;
    disc.x1 = cx - 45; disc.y1 = cy - 45; disc.x2 = cx + 45; disc.y2 = cy + 45;
    lv_draw_rect(ctx, &r, &disc);

    /* قصّ بلون الخلفية لإظهار الهلال */
    r.bg_color = C_BG;
    disc.x1 += 22; disc.x2 += 22;
    lv_draw_rect(ctx, &r, &disc);
}

/* إنشاء شاشة العد التنازلي للأذان */
static void adhan_build_screen(void)
{
    adhan_scr = lv_obj_create(NULL);
    lv_obj_set_size(adhan_scr, 480, 800);
    lv_obj_set_style_bg_color(adhan_scr, C_BG, 0);
    lv_obj_set_style_pad_all(adhan_scr, 0, 0);
    lv_obj_clear_flag(adhan_scr, LV_OBJ_FLAG_SCROLLABLE);

    /* هلال مرسوم بالكامل (دائرة ذهبية تُقصّ بدائرة بلون الخلفية) */
    lv_obj_t *icon = lv_obj_create(adhan_scr);
    lv_obj_set_size(icon, 140, 140);
    lv_obj_align(icon, LV_ALIGN_CENTER, 0, -150);
    lv_obj_set_style_radius(icon, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(icon, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(icon, C_GOLD, 0);
    lv_obj_set_style_border_width(icon, 3, 0);
    lv_obj_clear_flag(icon, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(icon, adhan_crescent_draw_cb, LV_EVENT_DRAW_MAIN, nullptr);

    /* اسم الصلاة */
    lbl_ah_name = lv_label_create(adhan_scr);
    lv_label_set_text(lbl_ah_name, "");
    lv_obj_set_style_text_font(lbl_ah_name, &font_arabic_44, 0);
    lv_obj_set_style_text_color(lbl_ah_name, C_TEXT, 0);
    lv_obj_set_style_text_align(lbl_ah_name, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(lbl_ah_name, 480);
    lv_obj_align(lbl_ah_name, LV_ALIGN_CENTER, 0, -30);

    /* الثواني المتبقية */
    lbl_ah_secs = lv_label_create(adhan_scr);
    lv_label_set_text(lbl_ah_secs, "");
    lv_obj_set_style_text_font(lbl_ah_secs, &font_arabic_44, 0);
    lv_obj_set_style_text_color(lbl_ah_secs, C_GOLD, 0);
    lv_obj_set_style_text_align(lbl_ah_secs, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(lbl_ah_secs, 480);
    lv_obj_align(lbl_ah_secs, LV_ALIGN_CENTER, 0, 90);

    /* تلميح */
    lbl_ah_hint = lv_label_create(adhan_scr);
    lv_label_set_text(lbl_ah_hint, "");
    lv_obj_set_style_text_font(lbl_ah_hint, &font_arabic_22, 0);
    lv_obj_set_style_text_color(lbl_ah_hint, C_DIM, 0);
    lv_obj_set_style_text_align(lbl_ah_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(lbl_ah_hint, 480);
    lv_obj_align(lbl_ah_hint, LV_ALIGN_CENTER, 0, 220);

    /* الإطار الإسلامي */
    lv_obj_t *frame = lv_obj_create(adhan_scr);
    lv_obj_set_size(frame, 480, 800);
    lv_obj_set_pos(frame, 0, 0);
    lv_obj_set_style_bg_opa(frame, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(frame, 0, 0);
    lv_obj_set_style_radius(frame, 0, 0);
    lv_obj_clear_flag(frame, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(frame, mosque_frame_draw_cb, LV_EVENT_DRAW_MAIN, nullptr);

    /* اللمس يوقظ الشاشة فقط */
    lv_obj_add_event_cb(adhan_scr, screen_press_cb, LV_EVENT_PRESSED, nullptr);
}

/* تحديث محتوى شاشة العد التنازلي */
static void adhan_update(int next_idx, long remain)
{
    if (adhan_scr == nullptr) {
        adhan_build_screen();
    }
    if (lv_scr_act() != adhan_scr) {
        lv_scr_load(adhan_scr);
    }
    lv_label_set_text(lbl_ah_name, prayer_names[next_idx]);
    char buf[16];
    snprintf(buf, sizeof(buf), "%ld", remain);
    lv_label_set_text(lbl_ah_secs, buf);
    lv_label_set_text(lbl_ah_hint, "Adhan in");
}

void ui_create(void)
{
    /* المدينة المحفوظة */
    Preferences prefs;
    if (prefs.begin("ptimes", false)) {
        g_city = prefs.getUChar("city", 1);   /* الافتراضي: نزوى */
        if (g_city >= PRAYER_CITY_COUNT) g_city = 0;
        prefs.end();
    }

    lv_obj_t *scr = lv_scr_act();
    scr_main = scr;
    lv_obj_set_style_bg_color(scr, C_BG, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(scr, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(scr, screen_press_cb, LV_EVENT_PRESSED, nullptr);

    /* --- شريط الرأس --- */
    lv_obj_t *header = lv_obj_create(scr);
    lv_obj_set_size(header, 480, 74);
    lv_obj_set_pos(header, 0, 0);
    lv_obj_set_style_bg_color(header, C_CARD, 0);
    lv_obj_set_style_border_width(header, 0, 0);
    lv_obj_set_style_radius(header, 0, 0);
    lv_obj_set_style_pad_all(header, 0, 0);
    lv_obj_clear_flag(header, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

    /* قائمة منسدلة لاختيار المدينة (مركز شريط الرأس) */
    dd_city = lv_dropdown_create(header);
    lv_dropdown_set_options(dd_city, prayer_city_options);
    lv_dropdown_set_selected(dd_city, g_city);
    lv_dropdown_set_symbol(dd_city, NULL);
    lv_dropdown_set_dir(dd_city, LV_DIR_BOTTOM);
    lv_obj_set_size(dd_city, 235, 40);
    lv_obj_center(dd_city);
    lv_obj_set_style_text_font(dd_city, &font_arabic_28, 0);
    lv_obj_set_style_base_dir(dd_city, LV_BASE_DIR_RTL, 0);
    lv_obj_set_style_text_color(dd_city, C_GOLD, 0);
    lv_obj_set_style_bg_opa(dd_city, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(dd_city, C_GOLD, 0);
    lv_obj_set_style_border_width(dd_city, 1, 0);
    lv_obj_set_style_radius(dd_city, 8, 0);
    lv_obj_set_style_pad_left(dd_city, 10, 0);
    lv_obj_set_style_pad_right(dd_city, 10, 0);
    lv_obj_t *dd_list = lv_dropdown_get_list(dd_city);
    lv_obj_set_style_text_font(dd_list, &font_arabic_22, LV_PART_MAIN);
    lv_obj_set_style_base_dir(dd_list, LV_BASE_DIR_RTL, 0);
    lv_obj_set_style_text_color(dd_list, C_TEXT, LV_PART_MAIN);
    lv_obj_set_style_bg_color(dd_list, C_CARD, LV_PART_MAIN);
    lv_obj_set_style_border_color(dd_list, C_GOLD, LV_PART_MAIN);
    lv_obj_set_style_border_width(dd_list, 1, LV_PART_MAIN);
    lv_obj_set_style_text_color(dd_list, C_TEXT, LV_PART_SELECTED);
    lv_obj_set_style_bg_color(dd_list, C_ACCENT, LV_PART_SELECTED);
    lv_obj_add_event_cb(dd_city, city_dd_cb, LV_EVENT_VALUE_CHANGED, nullptr);

    lbl_date = lv_label_create(header);
    lv_label_set_text(lbl_date, "");
    lv_obj_set_style_text_font(lbl_date, &font_arabic_18, 0);
    lv_obj_set_style_text_color(lbl_date, C_DIM, 0);
    lv_obj_set_pos(lbl_date, 14, 16);

    lbl_wifi = lv_label_create(header);
    lv_label_set_text(lbl_wifi, "");
    lv_obj_set_style_text_font(lbl_wifi, &font_arabic_18, 0);
    lv_obj_set_style_text_color(lbl_wifi, C_ACCENT, 0);
    lv_obj_set_pos(lbl_wifi, 14, 50);
    lv_obj_add_flag(lbl_wifi, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(lbl_wifi, wifi_tap_cb, LV_EVENT_CLICKED, nullptr);

    /* --- الساعة --- */
    lbl_clock = lv_label_create(scr);
    lv_label_set_text(lbl_clock, "--:--:--");
    lv_obj_set_style_text_font(lbl_clock, &font_arabic_44, 0);
    lv_obj_set_style_text_color(lbl_clock, C_TEXT, 0);
    lv_obj_set_style_text_align(lbl_clock, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(lbl_clock, 480);
    lv_obj_align(lbl_clock, LV_ALIGN_TOP_MID, 0, 96);

    /* --- العدّاد التنازلي --- */
    lbl_countdown = lv_label_create(scr);
    lv_label_set_text(lbl_countdown, "");
    lv_obj_set_style_text_font(lbl_countdown, &font_arabic_22, 0);
    lv_obj_set_style_text_color(lbl_countdown, C_ACCENT, 0);
    lv_obj_set_style_text_align(lbl_countdown, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(lbl_countdown, 480);
    lv_obj_align(lbl_countdown, LV_ALIGN_TOP_MID, 0, 186);

    lbl_countdown_2 = lv_label_create(scr);
    lv_label_set_text(lbl_countdown_2, "");
    lv_obj_set_style_text_font(lbl_countdown_2, &font_arabic_28, 0);
    lv_obj_set_style_text_color(lbl_countdown_2, C_GOLD, 0);
    lv_obj_set_style_text_align(lbl_countdown_2, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(lbl_countdown_2, 480);
    lv_obj_align(lbl_countdown_2, LV_ALIGN_TOP_MID, 0, 224);

    /* --- جدول الصلوات --- */
    int y0 = 300;
    int row_h = 72;
    for (int i = 0; i < P_COUNT; i++) {
        row_cont[i] = lv_obj_create(scr);
        lv_obj_set_size(row_cont[i], 460, row_h - 4);
        lv_obj_set_pos(row_cont[i], 10, y0 + i * row_h);
        lv_obj_set_style_bg_opa(row_cont[i], LV_OPA_TRANSP, 0);
        lv_obj_set_style_radius(row_cont[i], 6, 0);
        lv_obj_set_style_border_width(row_cont[i], 0, 0);
        lv_obj_set_style_pad_all(row_cont[i], 0, 0);
        lv_obj_clear_flag(row_cont[i], LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

        /* فاصل بين الصفوف */
        lv_obj_t *sep = lv_obj_create(scr);
        lv_obj_set_size(sep, 460, 1);
        lv_obj_set_pos(sep, 10, y0 + i * row_h + row_h - 6);
        lv_obj_set_style_bg_color(sep, C_SEP, 0);
        lv_obj_set_style_border_width(sep, 0, 0);
        lv_obj_set_style_radius(sep, 0, 0);
        lv_obj_clear_flag(sep, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

        lbl_row_name[i] = lv_label_create(row_cont[i]);
        lv_label_set_text(lbl_row_name[i], prayer_names[i]);
        lv_obj_set_style_text_font(lbl_row_name[i], &font_arabic_22, 0);
        lv_obj_set_style_text_color(lbl_row_name[i], C_DIM, 0);
        lv_obj_set_style_text_align(lbl_row_name[i], LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_set_size(lbl_row_name[i], 220, 40);
        lv_obj_align(lbl_row_name[i], LV_ALIGN_LEFT_MID, 24, 0);

        lbl_row_time[i] = lv_label_create(row_cont[i]);
        lv_label_set_text(lbl_row_time[i], "--:--");
        lv_obj_set_style_text_font(lbl_row_time[i], &font_arabic_22, 0);
        lv_obj_set_style_text_color(lbl_row_time[i], C_DIM, 0);
        lv_obj_set_style_text_align(lbl_row_time[i], LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_size(lbl_row_time[i], 160, 40);
        lv_obj_align(lbl_row_time[i], LV_ALIGN_RIGHT_MID, -24, 0);
    }

    /* مؤقت تحديث كل ثانية */
    lv_timer_create(timer_cb, 1000, nullptr);

    /* --- الإطار الإسلامي على كامل الشاشة (في المقدمة، لا يعترض اللمس) --- */
    lv_obj_t *frame = lv_obj_create(scr);
    lv_obj_set_size(frame, 480, 800);
    lv_obj_set_pos(frame, 0, 0);
    lv_obj_set_style_bg_opa(frame, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(frame, 0, 0);
    lv_obj_set_style_radius(frame, 0, 0);
    lv_obj_clear_flag(frame, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(frame, mosque_frame_draw_cb, LV_EVENT_DRAW_MAIN, nullptr);

    refresh_all();
}
