#ifdef PRAYER_PORTRAIT
#include "ota_screen.h"
#include <lvgl.h>

LV_FONT_DECLARE(font_arabic_22_bold);
LV_FONT_DECLARE(font_arabic_28);

static lv_obj_t *overlay, *title_label, *percent_label, *bar, *step_label, *notice, *notice_label, *hint_label;
static bool dismissible;

static lv_obj_t *text(lv_obj_t *parent, const lv_font_t *font, uint32_t color) {
    auto obj = lv_label_create(parent);
    lv_label_set_long_mode(obj, LV_LABEL_LONG_WRAP);
    lv_label_set_text(obj, "");
    lv_obj_set_style_text_font(obj, font, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(obj, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_base_dir(obj, LV_BASE_DIR_RTL, 0);
    return obj;
}

static void place(lv_obj_t *obj, int y, int width) {
    lv_obj_set_width(obj, width);
    lv_obj_align(obj, LV_ALIGN_TOP_MID, 0, y);
}

static void show(lv_obj_t *obj, bool visible) {
    if (visible) lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

static void open(uint32_t background) {
    if (!overlay) {
        overlay = lv_obj_create(lv_layer_top());
        lv_obj_set_style_border_width(overlay, 0, 0);
        lv_obj_set_style_radius(overlay, 0, 0);
        lv_obj_set_style_pad_all(overlay, 0, 0);
        lv_obj_set_style_bg_opa(overlay, LV_OPA_COVER, 0);
        lv_obj_clear_flag(overlay, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_event_cb(overlay, [](lv_event_t *) { if (dismissible) ota_screen_hide(); }, LV_EVENT_CLICKED, nullptr);
        title_label = text(overlay, &font_arabic_28, 0xFFFFFF);
        percent_label = text(overlay, &lv_font_montserrat_48, 0xF0D27A);
        lv_obj_set_style_base_dir(percent_label, LV_BASE_DIR_LTR, 0);
        bar = lv_bar_create(overlay);
        lv_obj_set_style_bg_color(bar, lv_color_hex(0x3A4A7C), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_bg_color(bar, lv_color_hex(0xF0D27A), LV_PART_INDICATOR);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_INDICATOR);
        lv_bar_set_range(bar, 0, 100);
        step_label = text(overlay, &font_arabic_22_bold, 0xFFFFFF);
        notice = lv_obj_create(overlay);
        lv_obj_set_style_bg_color(notice, lv_color_hex(0xF0D27A), 0);
        lv_obj_set_style_border_width(notice, 0, 0);
        lv_obj_set_style_radius(notice, 10, 0);
        lv_obj_set_style_pad_all(notice, 0, 0);
        lv_obj_clear_flag(notice, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_clear_flag(notice, LV_OBJ_FLAG_CLICKABLE);
        notice_label = text(notice, &font_arabic_28, 0x0B1026);
        lv_label_set_text(notice_label, "لا تفصل التيار الكهربائي");
        hint_label = text(overlay, &font_arabic_22_bold, 0xFFFFFF);
    }
    const int width = lv_disp_get_hor_res(nullptr), height = lv_disp_get_ver_res(nullptr);
    lv_obj_set_size(overlay, width, height);
    lv_obj_set_pos(overlay, 0, 0);
    lv_obj_set_style_bg_color(overlay, lv_color_hex(background), 0);
    lv_obj_move_foreground(overlay);
    show(overlay, true);
}

void ota_screen_progress(int step, int percent) {
    static const char *const steps[] = {"1 من 3: تنزيل التحديث", "2 من 3: التحقق من التحديث", "3 من 3: إعادة التشغيل"};
    open(0x0B1026);
    dismissible = false;
    const int width = lv_disp_get_hor_res(nullptr);
    const bool wide = width > lv_disp_get_ver_res(nullptr);
    show(percent_label, true);
    show(bar, true);
    show(step_label, true);
    show(notice, true);
    lv_label_set_text(title_label, "يجري تحديث البرنامج");
    place(title_label, wide ? 10 : 30, width - 20);
    lv_label_set_text_fmt(percent_label, "%d%%", percent);
    place(percent_label, wide ? 50 : 90, width - 20);
    lv_obj_set_size(bar, width - 48, 16);
    lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, wide ? 112 : 158);
    lv_bar_set_value(bar, percent, LV_ANIM_OFF);
    lv_label_set_text(step_label, steps[step < 1 ? 0 : step > 3 ? 2 : step - 1]);
    place(step_label, wide ? 136 : 186, width - 20);
    lv_obj_set_size(notice, width - 32, 52);
    lv_obj_align(notice, LV_ALIGN_TOP_MID, 0, wide ? 176 : 242);
    lv_obj_set_width(notice_label, width - 40);
    lv_obj_center(notice_label);
    lv_label_set_text(hint_label, step == 3
        ? "ستنطفئ الشاشة لحظات ثم تعود وحدها.\nهذا أمر طبيعي."
        : "قد يتأخر التحديث عدة دقائق.\nهذا أمر طبيعي.\nستعيد الشاشة تشغيل نفسها عند الانتهاء.");
    place(hint_label, wide ? 240 : 316, width - 28);
}

void ota_screen_result(bool ok, const char *title, const char *detail) {
    open(ok ? 0x14532D : 0x7A2530);
    dismissible = true;
    const int width = lv_disp_get_hor_res(nullptr);
    const bool wide = width > lv_disp_get_ver_res(nullptr);
    show(percent_label, false);
    show(bar, false);
    show(step_label, false);
    show(notice, false);
    lv_label_set_text(title_label, title);
    place(title_label, wide ? 60 : 110, width - 20);
    lv_label_set_text_fmt(hint_label, "%s\n\nالمس الشاشة للمتابعة", detail);
    place(hint_label, wide ? 120 : 190, width - 28);
}

void ota_screen_hide() { if (overlay) show(overlay, false); }
bool ota_screen_visible() { return overlay && !lv_obj_has_flag(overlay, LV_OBJ_FLAG_HIDDEN); }
#endif
