#pragma once

/* إنشاء واجهة المستخدم. تُستدعى تحت قفل LVGL بعد تهيئة اللوحة. */
void ui_create(void);

/* عرض شاشة إدارة الشبكة (وضع الإعداد أو المعلومات). */
void ui_show_wifi_manager(void);

/* العودة إلى شاشة الساعة الرئيسية. */
void ui_show_clock(void);

/* تمرير مؤشر إضاءة الخلفية (بعد تهيئة اللوحة) لتمكين وضع اقتصاد البطارية. */
void ui_set_backlight(void *backlight);
