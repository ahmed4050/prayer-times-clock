#ifdef WELCOME_ANIMATION
#include <Arduino.h>
#include <assert.h>
#include <esp_display_panel.hpp>
#include <lvgl.h>
#include "lvgl_port.h"
#include "welcome_images.h"

static lv_obj_t *name_text, *welcome_text, *shine;
static lv_obj_t *particles[12];
static uint32_t frame;

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color) {
    auto obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    lv_obj_set_style_bg_color(obj, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(obj, LV_RADIUS_CIRCLE, 0);
    return obj;
}

static void animate(lv_timer_t *) {
    // An eight-second loop: reveal, hold, and gently fade before repeating.
    const uint32_t phase = (frame * 40) % 8000;
    auto opacity = [phase](uint32_t start) -> lv_opa_t {
        if (phase < start) return 0;
        if (phase < start + 1000) return (phase - start) * 255 / 1000;
        if (phase > 6800) return (8000 - phase) * 255 / 1200;
        return 255;
    };
    lv_obj_set_style_opa(name_text, opacity(300), 0);
    lv_obj_set_style_opa(welcome_text, opacity(1300), 0);
    lv_obj_set_y(name_text, 162 + (255 - opacity(300)) / 16);
    lv_obj_set_y(welcome_text, 248 + (255 - opacity(1300)) / 16);
    lv_obj_set_x(shine, 40 + (frame % 120) * 2);
    for (int i = 0; i < 12; ++i) {
        lv_obj_set_y(particles[i], 440 - ((frame + i * 37) % 410));
        lv_obj_set_style_bg_opa(particles[i], 50 + ((frame + i * 19) % 120), 0);
    }
    ++frame;
}

void setup() {
    Serial.begin(115200);
    delay(300);
    auto board = new esp_panel::board::Board();
    board->init();
    assert(board->begin());
    assert(lvgl_port_init(board->getLCD(), board->getTouch()));
    Serial.println("WELCOME: port ready");
    if (board->getBacklight()) board->getBacklight()->setBrightness(100);
    lvgl_port_lock(-1);
    Serial.println("WELCOME: creating scene");
    auto screen = lv_scr_act();
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x071A22), 0);
    lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    box(screen, 20, 20, 280, 2, 0xB68A42);
    box(screen, 20, 458, 280, 2, 0xB68A42);
    auto card = box(screen, 14, 115, 292, 245, 0x0C2931);
    lv_obj_set_style_radius(card, 24, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(0x567064), 0);
    for (int i = 0; i < 12; ++i)
        particles[i] = box(screen, 6 + (i * 73) % 305, 0, 2 + i % 3, 2 + i % 3, 0xD9B773);
    name_text = lv_img_create(screen);
    lv_img_set_src(name_text, &name_image);
    lv_obj_set_pos(name_text, 12, 162);
    lv_obj_set_style_img_recolor(name_text, lv_color_hex(0xF5D794), 0);
    lv_obj_set_style_img_recolor_opa(name_text, LV_OPA_COVER, 0);
    welcome_text = lv_img_create(screen);
    lv_img_set_src(welcome_text, &welcome_image);
    lv_obj_set_pos(welcome_text, 12, 248);
    lv_obj_set_style_img_recolor(welcome_text, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_img_recolor_opa(welcome_text, LV_OPA_COVER, 0);
    box(screen, 45, 239, 230, 1, 0x567064);
    shine = box(screen, 40, 238, 28, 3, 0xF5D794);
    animate(nullptr);
    lv_timer_create(animate, 40, nullptr);
    lvgl_port_unlock();
    Serial.println("WELCOME_READY: Arabic Ahmed Al Qassabi welcome, 320x480, loop=8s");
}

void loop() { delay(100); }
#endif
