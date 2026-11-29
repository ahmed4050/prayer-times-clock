#pragma once

#include <Arduino.h>
#include <IPAddress.h>

/*
 * إدارة الـ WiFi:
 *  - يحاول الاتصال بالبيانات المحفوظة في NVS.
 *  - إن لم توجد بيانات أو فشل الاتصال، يتحول تلقائياً إلى وضع "نقطة وصول + بوابة أسيرة"
 *    (WiFi Manager) عبر صفحة ويب على http://192.168.4.1 لحفظ اسم الشبكة وكلمة المرور.
 */

enum WmState {
    WM_STATE_OFF = 0,       /* WiFi متوقف */
    WM_STATE_CONNECTING,    /* يحاول الاتصال بالشبكة المحفوظة */
    WM_STATE_CONNECTED,     /* متصل بالإنترنت */
    WM_STATE_AP_MODE,       /* وضع إعداد الشبكة (Access Point + بوابة أسيرة) */
};

/* تهيئة النظام: تحميل الإعدادات وبدء محاولة الاتصال أو دخول وضع الإعداد. */
void wm_init(void);

/* Stop radio and setup portal without erasing saved credentials. */
void wm_power_off(void);

/* يُستدعى دورياً في loop: يتابع الحالة ويدير خادم البوابة الأسيرة. */
void wm_tick(void);

/* الحالة الحالية. */
WmState wm_state(void);

/* هل يوجد اتصال فعلي بالإنترنت؟ */
bool wm_connected(void);

/* هل توجد بيانات شبكة محفوظة في NVS؟ */
bool wm_has_saved(void);

/* اسم الشبكة الحالية (المحفوظة أو التي نحاول الاتصال بها). */
const char *wm_ssid(void);

/* اسم نقطة الوصول في وضع الإعداد. */
const char *wm_ap_ssid(void);

/* كلمة مرور نقطة الوصول في وضع الإعداد. */
const char *wm_ap_password(void);

/* IP نقطة الوصول في وضع الإعداد. */
IPAddress wm_ap_ip(void);

/* الخروج من وضع الإعداد وإعادة محاولة الاتصال بالشبكة المحفوظة. */
bool wm_retry(void);

/* قطع الاتصال الحالي والدخول في وضع الإعداد (لتغيير الشبكة). */
void wm_disconnect(void);

/* مسح بيانات الشبكة المحفوظة من NVS والبحث عن شبكات جديدة في وضع الإعداد. */
void wm_forget_network(void);
