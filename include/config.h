#pragma once

/* رقم الإصدار يُحدَّث تلقائياً من اسم الوسم (tag) عند النشر، انظر .github/workflows/release.yml */
#define FW_VERSION "v1.0.0"

/* مصدر التحديثات: إصدارات GitHub العامة للمستودع */
#define OTA_RELEASE_API "https://api.github.com/repos/ahmed4050/prayer-times-clock/releases/latest"
#define OTA_ASSET_NAME  "firmware-QD35.bin"
#define OTA_SHA_NAME    "firmware-QD35.sha256"

/* خوادم NTP */
#define NTP_SERVER1   "pool.ntp.org"
#define NTP_SERVER2   "time.google.com"
#define NTP_SERVER3   "time.nist.gov"

/* فرق التوقيت: سلطنة عُمان UTC+4 بدون توقيت صيفي */
#define TZ_OFFSET_SEC (4 * 3600)
#define TZ_DST_SEC    0

/* عنوان RTC PCF85063 على ناقل I2C (دبابيس SDA=8, SCL=9) */
#define RTC_I2C_ADDR     (0x51)
#define RTC_I2C_PORT     (0)      /* نفس منفذ I2C الذي تستخدمه مكتبة اللوحة */
#define RTC_I2C_TIMEOUT  (100)

/* فترات */
#define WIFI_SYNC_INTERVAL_MS  (3600UL * 1000UL)   /* مزامنة NTP كل ساعة */
#define RTC_WRITE_INTERVAL_MS  (3600UL * 1000UL)   /* كتابة الوقت للـ RTC كل ساعة */
#define NTP_RETRY_MS           (15000UL)           /* إعادة محاولة مزامنة NTP عند الفشل */

/* مهلة انتظار مزامنة NTP عند الاستيقاظ */
#define NTP_WAIT_TIMEOUT_MS    (5000UL)

/* عدد الثواني قبل الأذان التي يبدأ فيها العدّاد التنازلي */
#define ADHAN_COUNTDOWN_SECS  (60)

/* مؤشرات الصلوات في جدول البيانات */
enum {
    P_FAJR = 0,
    P_SUNRISE,
    P_DHUHR,
    P_ASR,
    P_MAGHRIB,
    P_ISHA,
    P_COUNT
};
