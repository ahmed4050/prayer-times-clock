# ساعة مواقيت الصلاة | Prayer Times Clock

ساعة مواقيت صلاة ذكية تعمل على لوحة **Waveshare ESP32-S3-Touch-LCD-4.3B**، تعرض مواقيت الصلاة لثماني مدن عمانية، مع ساعة 12 ساعة، عدّاد تنازلي للصلاة القادمة، مزامنة تلقائية للوقت عبر NTP، ونسخ احتياطي عبر RTC. الواجهة مبنية بـ **LVGL** مع خطوط عربية مولّدة.

A smart prayer-times clock for the **Waveshare ESP32-S3-Touch-LCD-4.3B** board. It displays prayer times for 8 Omani cities, a 12-hour clock, a countdown to the next prayer, automatic time sync via NTP, and an RTC backup. The UI is built with **LVGL** using generated Arabic fonts.

---

## المميزات | Features

- مواقيت الصلاة لـ 8 مدن عمانية: مسقط، نزوى، صلالة، صحار، صور، عبري، بهلا، الرستاق
  (Prayer times for 8 Omani cities: Muscat, Nizwa, Salalah, Sohar, Sur, Ibri, Bahla, Rustaq)
- اختيار المدينة من **قائمة منسدلة** مع الحفظ في الذاكرة (NVS) — الافتراضي: نزوى
  (City selection via a **dropdown list**, saved to NVS — default: Nizwa)
- ساعة 12 ساعة (AM/PM) ومواقيت صلاة بصيغة 12 ساعة
  (12-hour clock and prayer times)
- عدّاد تنازلي حتى الصلاة القادمة
  (Countdown to the next prayer)
- تمييز الصلاة التالية بخلفية بيضاء وسميكة
  (Next prayer highlighted in bold white)
- إطار إسلامي ذهبي يطوّق الشاشة بالكامل
  (Full-screen Islamic gold frame)
- مدير شبكة مدمج: عند فشل الاتصال تتحول الشاشة إلى **نقطة اتصال (AP)** مع بوابة أسيرة لإدخال بيانات الواي فاي
  (Built-in WiFi manager: on connection failure the board starts an **Access Point** with a captive portal)
- مزامنة الوقت تلقائياً من NTP كل ساعة مع حفظ في ساعة RTC (PCF85063)
  (Hourly NTP sync with RTC backup)
- **وضع اقتصاد البطارية**: تضيء الشاشة عند اللمس (30 ثانية)، وتضيء قبل الأذان بـ 10 دقائق وتنطفئ بعده بـ 10 دقائق، مع إيقاف رسم LVGL عند الانطفاء
  (Battery-saving mode: lights up on touch for 30s, turns on 10 minutes before each adhan and off 10 minutes after, and stops LVGL redraw when off)

---

## الأجهزة المطلوبة | Hardware Requirements

- لوحة **Waveshare ESP32-S3-Touch-LCD-4.3B** (شاشة RGB 480x800 + لمس GT911)
- ساعة زمن حقيقي **PCF85063** (اختياري لكن موصى به للحفاظ على الوقت عند انقطاع الشبكة)

### توصيل الـ RTC | RTC Wiring

| PCF85063 | ESP32-S3 |
|----------|----------|
| VCC      | 3V3      |
| GND      | GND      |
| SDA      | GPIO 8   |
| SCL      | GPIO 9   |
| INT (اختياري) | غير مستخدم |

عنوان I2C: `0x51`.

---

## طريقة الإعداد | Getting Started

### 1. المتطلبات | Prerequisites

- [PlatformIO Core](https://platformio.org/) (أو امتداد PlatformIO في VS Code)
- حساب Wi-Fi للاتصال بالشبكة

### 2. بيانات الشبكة | WiFi Credentials

أنشئ ملف `include/secrets.h` (لا يُرفع إلى Git):

```cpp
#pragma once
#define WIFI_SSID "اسم_شبكتك"
#define WIFI_PASS "كلمة_المرور"
```

### 3. البناء والرفع | Build & Upload

```bash
pio run -t upload --upload-port COM11
```

غيّر `COM11` إلى منفذ لوحتك. شاهد المخرجات:

```bash
pio device monitor -b 115200
```

### 4. تغيير المدينة والمنطقة الزمنية | City & Timezone

- المدينة الافتراضية في `src/ui.cpp` (`prefs.getUChar("city", 1)` = نزوى) ويمكن تغييرها من القائمة المنسدلة على الشاشة.
- المنطقة الزمنية في `include/config.h` (`TZ_OFFSET_SEC = 4 * 3600` لسلطنة عُمان UTC+4).

---

## طريقة الاستخدام | Usage

- **شريط الرأس**: القائمة المنسدلة للمدينة في المنتصف، التاريخ، وحالة الواي فاي.
- **اللمس**: أي لمسة تُضيء الشاشة (30 ثانية) ولا تغيّر المدينة.
- **إدارة الشبكة**: المس مؤشر الواي فاي لفتح مدير الشبكة (إعادة المحاولة، تغيير الشبكة، نسيان الشبكة).
- **وضع الاقتصاد**: الشاشة مطفأة معظم الوقت، وتضيء تلقائياً قبل الأذان بـ 10 دقائق وتنطفئ بعد 10 دقائق من الأذان، أو عند اللمس.

Tap the WiFi indicator to open the network manager (retry / change network / forget network). Touch anywhere to wake the screen for 30 seconds.

---

## بنية المشروع | Project Structure

```
include/
  config.h          # إعدادات NTP، المنطقة الزمنية، الـ RTC
  secrets.h         # بيانات الواي فاي (مستثنى من Git)
src/
  main.cpp          # تسلسل التشغيل وحلقة البرنامج
  ui.cpp / ui.h     # واجهة LVGL: الساعة، القائمة المنسدلة، الإطار، وضع الاقتصاد
  prayer.cpp/.h     # منطق مواقيت الصلاة
  prayer_data.c/.h  # جداول المواقيت المولّدة (8 مدن × 366 يوم)
  time_manager.cpp  # NTP + المنطقة الزمنية
  wifi_manager.cpp  # الاتصال + بوابة الأسيرة + AP
  rtc_pcf85063.cpp  # سائق RTC
  lvgl_port.cpp     # ربط LVGL بالشاشة
  fonts/            # خطوط عربية مولّدة (lv_font_conv)
  lv_conf.h         # إعدادات LVGL
tools/
  generate_prayer_data.py  # مولد جداول المواقيت
boards/
  BOARD_WAVESHARE_ESP32_S3_TOUCH_LCD_4_3_B.json
platformio.ini
```

---

## ملاحظات | Notes

- `include/secrets.h` مستثنى من Git عبر `.gitignore` — لا ترفع بيانات شبكتك أبداً.
  (`include/secrets.h` is excluded via `.gitignore` — never commit your credentials.)
- تحذير `Unable to initialize the I2C address` من سائق GT911 أثناء التشغيل غير مؤذٍ.
  (The GT911 `Unable to initialize the I2C address` warning at boot is benign.)
- جميع الخطوط والمكتبات تُبنى تلقائياً من `platformio.ini` (LVGL v8.4، ESP32_Display_Panel).
