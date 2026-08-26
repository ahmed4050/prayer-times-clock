# 🕌 ساعة أوقات الصلاة

[![Platform](https://img.shields.io/badge/Platform-ESP32--S3%20Touch%20LCD-blue)](https://www.waveshare.com/)
[![Language](https://img.shields.io/badge/Language-C++%20%7C%20LVGL-orange)](https://www.arduino.cc/)
[![Islamic](https://img.shields.io/badge/Islamic-Prayer%20Times-green)](https://en.wikipedia.org/wiki/Prayer#Salah)

## 📋 نظرة عامة

ساعة ذكية لأوقات الصلاة مبنية على لوحة **Waveshare ESP32-S3-Touch-LCD-4.3B**. تعرض أوقات الصلاة لمدن عمانية مع ميزات متقدمة.

## 🏙️ المدن المدعومة

| المدينة | المحافظة |
|--------|----------|
| مسقط | مسقط |
| نزوى | الدakhليا |
| صلالة | ظفار |
| صحار | الباطنة |
| صور | الشرقية |
| إبري | الظاهرة |
| بهلا | الدakhليا |
| الرستاق | الباطنة |

## ⭐ المميزات

### ⏰ العرض
- ساعة 12 ساعة (صباحاً/مساءً)
- عد تنازلي للصلاة القادمة
- تمييز الصلاة القادمة بخلفية بيضاء

### 🕌 المعلومات
- أوقات الـ 5 صلوات اليومية
- اختيار المدينة من القائمة المنسدلة
- حفظ المدينة في NVS

### 🔋 توفير الطاقة
- شاشة تعمل عند اللمس (30 ثانية)
- تشغيل تلقائي قبل الأذان بـ 10 دقائق
- إيقاف تلقائي بعد الأذان بـ 10 دقائق

### 🌐 الاتصال
- WiFi Manager مع Captive Portal
- مزامنة NTP كل ساعة
- نسخة احتياطية PCF85063 RTC

### 🎨 الواجهة
- إطار ذهبي إسلامي
- خطوط عربية (18px، 22px، 28px، 44px)
- واجهة لمسية (GT911)

## 🔌 التوصيل

```
Waveshare ESP32-S3-Touch-LCD-4.3B
├── GT911 (Touch) → I2C (Mدمج)
├── PCF85063 (RTC) → I2C (Mدمج)
├── LCD 4.3" → SPI (Mدمج)
└── WiFi → للاتصال بمزامنة الوقت
```

## 🚀 التشغيل

```bash
# استنساخ المستودع
git clone https://github.com/ahmed4050/prayer-times-clock.git

# فتح في PlatformIO
# رفع الكود على اللوحة

# الاتصال بالجهاز
# فتح المتصفح: http://prayer-clock.local
```

## ⚙️ الإعدادات

```cpp
// timezone.h
constexpr int UTC_OFFSET = 4;  // Oman (UTC+4)
constexpr char NTP_SERVER[] = "pool.ntp.org";

// cities.h
// تعديل بيانات المدن حسب الحاجة
```

## 📱 الواجهة

```
┌────────────────────────────────┐
│    🕌 أوقات الصلاة - مسقط      │
├────────────────────────────────┤
│                                │
│        ████████████████████    │
│        ██                  ██  │
│        ██   10:30 AM       ██  │
│        ██                  ██  │
│        ████████████████████    │
│                                │
│  ┌──────┬──────┬──────┬──────┐│
│  │ الفجر│الشروق│ الظهر│العصر ││
│  │ 4:30 │ 5:45 │ 12:00│ 3:30 ││
│  └──────┴──────┴──────┴──────┘│
│  ┌──────┬──────┐              │
│  │المغرب│العشاء│              │
│  │ 6:15 │ 7:30 │              │
│  └──────┴──────┘              │
│                                │
│  الصلاة القادمة: الظهر بعد 2:30│
└────────────────────────────────┘
```

## 🛠️ المتطلبات

- Waveshare ESP32-S3-Touch-LCD-4.3B
- PlatformIO
- اتصال WiFi (初次 الإعداد فقط)

## 📚 المراجع

- [Waveshare ESP32-S3-Touch-LCD-4.3B](https://www.waveshare.com/esp32-s3-touch-lcd-4.3.htm)
- [LVGL Documentation](https://docs.lvgl.io/)
- [Prayer Times Calculation](https://en.wikipedia.org/wiki/Prayer_times#Calculation_methods)

## 👨‍💻 المؤلف

**Ahmed Al-Qassabi** - [GitHub](https://github.com/ahmed4050)

## 📄 الرخصة

هذا المشروع مرخص بموجب رخصة MIT.
