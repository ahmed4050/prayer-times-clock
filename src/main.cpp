#include <Arduino.h>
#include <assert.h>
#include <esp_display_panel.hpp>
#include <lvgl.h>

#include "config.h"
#include "lvgl_port.h"
#include "time_manager.h"
#include "rtc_pcf85063.h"
#include "wifi_manager.h"
#include "ui.h"

using namespace esp_panel::drivers;
using namespace esp_panel::board;

static bool sync_time_from_ntp(void)
{
    tm_configure_ntp();
    if (tm_wait_sync(NTP_WAIT_TIMEOUT_MS)) {
        tm_save_to_rtc();
        Serial.println("Time synced from NTP and saved to RTC.");
        return true;
    }
    Serial.println("NTP sync timeout.");
    return false;
}

void setup()
{
    Serial.begin(115200);
    delay(300);
    Serial.println("=== Prayer Times ESP32-S3 ===");
    log_i("setup: start");

    /* 1) تهيئة اللوحة (الشاشة + اللمس) */
    log_i("setup: board init");
    Board *board = new Board();
    board->init();
#if LVGL_PORT_AVOID_TEARING_MODE
    auto lcd = board->getLCD();
    // When avoid tearing function is enabled, the frame buffer number should be set in the board driver
    lcd->configFrameBufferNumber(LVGL_PORT_DISP_BUFFER_NUM);
    auto lcd_bus = lcd->getBus();
    if (lcd_bus->getBasicAttributes().type == ESP_PANEL_BUS_TYPE_RGB) {
        static_cast<BusRGB *>(lcd_bus)->configRGB_BounceBufferSize(lcd->getFrameWidth() * 10);
    }
#endif
    assert(board->begin());
    log_i("setup: board ready");

    /* تمرير إضاءة الخلفية للواجهة (وضع اقتصاد البطارية) */
    ui_set_backlight(board->getBacklight());

    /* 2) ربط LVGL */
    log_i("setup: lvgl init");
    lvgl_port_init(board->getLCD(), board->getTouch());
    log_i("setup: lvgl done");

    /* 3) RTC (بعد تهيئة ناقل I2C داخل اللوحة) */
    log_i("setup: rtc init");
    if (pcf_init()) {
        if (pcf_is_valid()) {
            log_i("RTC PCF85063 OK (has time)");
        } else {
            log_w("RTC PCF85063 found but oscillator stopped (battery must be present).");
        }
    } else {
        log_w("RTC PCF85063 NOT found.");
    }

    /* 4) الوقت: منطقة زمنية، ثم RTC */
    log_i("setup: time init");
    tm_init();
    if (tm_load_from_rtc()) {
        log_i("Time loaded from RTC.");
    }
    log_i("setup: wifi init");
    wm_init();
    log_i("setup: wifi done");

    /* 6) واجهة المستخدم */
    log_i("setup: ui create");
    lvgl_port_lock(-1);
    ui_create();
    lvgl_port_unlock();

    log_i("setup: READY");
}

void loop()
{
    /* إدارة WiFi: متابعة الحالة + خدمة البوابة الأسيرة في وضع الإعداد */
    wm_tick();

    /* تحديث شاشة الواجهة حسب حالة الشبكة */
    static WmState last_state = WM_STATE_OFF;
    WmState cur = wm_state();
    if (cur != last_state) {
        WmState old = last_state;
        last_state = cur;
        lvgl_port_lock(-1);
        if (cur == WM_STATE_AP_MODE) {
            ui_show_wifi_manager();
        } else if (cur == WM_STATE_OFF || old == WM_STATE_AP_MODE) {
            ui_show_clock();
        }
        lvgl_port_unlock();
    }

    /* مزامنة الوقت من NTP: فوراً عند أول اتصال، ثم إعادة محاولة عند الفشل، وكل ساعة لاحقاً */
    static uint32_t last_sync = 0;
    static uint32_t last_attempt = 0;
    static bool ever_synced = false;
    static bool pending_first = true;
    uint32_t now = millis();
    if (wm_connected()) {
        if (!ever_synced) {
            if (pending_first) {
                pending_first = false;
                last_attempt = now;
                if (sync_time_from_ntp()) {
                    ever_synced = true;
                    last_sync = now;
                }
            } else if ((now - last_attempt) >= NTP_RETRY_MS) {
                last_attempt = now;
                if (sync_time_from_ntp()) {
                    ever_synced = true;
                    last_sync = now;
                }
            }
        } else if ((now - last_sync) >= WIFI_SYNC_INTERVAL_MS) {
            last_sync = now;
            sync_time_from_ntp();
        }
    } else {
        ever_synced = false;
        pending_first = true;
    }

    delay(20);
}