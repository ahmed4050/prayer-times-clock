#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
توليد بيانات مواقيت الصلاة من ملفات توقيت (tawkit) إلى ملف رأس C واحد.
المدخلات: ملفات wtimes-om.*.js في مجلد DataDir.
المخرج: prayer_data.h (جداول uint16 بالدقائق منذ منتصف الليل + سجل المدن).
"""
import os, re, sys

TAWKIT_DIR = r"C:\Users\AHMED ALQASSABI\Downloads\tawkit-9.63-html-db084\data\OM"
OUT_HDR    = r"C:\Users\AHMED ALQASSABI\Documents\Open Code files\chats for AI in computer\PrayerTimes_ESP32S3\src\prayer_data.h"
OUT_SRC    = r"C:\Users\AHMED ALQASSABI\Documents\Open Code files\chats for AI in computer\PrayerTimes_ESP32S3\src\prayer_data.c"

# city key (اسم الملف) : الاسم الإنجليزي للعرض
CITIES = [
    ("muscat",  "Muscat"),
    ("nizwa",   "Nizwa"),
    ("salala",  "Salalah"),
    ("sohar",   "Sohar"),
    ("sur",     "Sur"),
    ("ibri",    "Ibri"),
    ("bahlaa",  "Bahla"),
    ("rostaq",  "Rustaq"),
]

LINE_RE = re.compile(r'^"(\d{2})-(\d{2})~~~~~(\d{2}):(\d{2})\|(\d{2}):(\d{2})\|(\d{2}):(\d{2})\|(\d{2}):(\d{2})\|(\d{2}):(\d{2})\|(\d{2}):(\d{2})",?$')

# تراكم أيام السنة (سنة كبيسة) لفهرسة (شهر, يوم) -> فهرس: index = cum[month-1] + day - 1
MONTH_CUM = [0, 31, 60, 91, 121, 152, 182, 213, 244, 274, 305, 335, 366]

# أيام كل شهر (سنة كبيسة)
MONTH_DAYS = [31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31]

def parse_city(key):
    path = os.path.join(TAWKIT_DIR, f"wtimes-om.{key}.js")
    rows = {}
    with open(path, "r", encoding="utf-8") as f:
        for raw in f:
            m = LINE_RE.match(raw.strip())
            if not m:
                continue
            mo = int(m.group(1)); da = int(m.group(2))
            times = [(int(m.group(i)) * 60 + int(m.group(i + 1)))
                     for i in range(3, 15, 2)]
            rows[(mo, da)] = times
    # تسلسل 366 يوماً وفق سنة كبيسة؛ الأيام الناقصة (29 فبراير) تُعبأ من اليوم السابق
    seq = []
    prev = rows[(1, 1)]
    for mo in range(1, 13):
        for da in range(1, MONTH_DAYS[mo - 1] + 1):
            t = rows.get((mo, da), prev)
            seq.append(t)
            prev = t
    return seq

def main():
    tables = []
    n = None
    for key, ar in CITIES:
        seq = parse_city(key)
        if n is None:
            n = len(seq)
        elif len(seq) != n:
            raise SystemExit(f"مشكلة عدد الأيام لـ {key}: {len(seq)} != {n}")
        tables.append((key, ar, seq))
        print(f"{key}: {len(seq)} يوم")

    daycount = n

    hdr = []
    hdr.append("/* بيانات مواقيت الصلاة مولّدة آلياً - لا تعدّل يدوياً */")
    hdr.append("#pragma once")
    hdr.append("#include <stdint.h>")
    hdr.append("")
    hdr.append(f"#define PRAYER_DAY_COUNT {daycount}")
    hdr.append(f"#define PRAYER_CITY_COUNT {len(tables)}")
    hdr.append("")
    hdr.append("typedef struct { const char *nameAr; const uint16_t (*table)[6]; } city_reg_t;")
    hdr.append("")
    for key, ar, _ in tables:
        hdr.append("extern const uint16_t p_%s[PRAYER_DAY_COUNT][6];" % key)
    hdr.append("extern const city_reg_t c_cities[PRAYER_CITY_COUNT];")
    hdr.append("extern const uint16_t month_cum[13];")
    hdr.append("")

    src = []
    src.append("/* بيانات مواقيت الصلاة مولّدة آلياً - لا تعدّل يدوياً */")
    src.append("#include \"prayer_data.h\"")
    src.append("")
    for key, ar, seq in tables:
        src.append("const uint16_t p_%s[PRAYER_DAY_COUNT][6] = {" % key)
        for j in range(0, len(seq), 5):
            chunk = seq[j:j+5]
            row = ", ".join("{%d,%d,%d,%d,%d,%d}" % tuple(t) for t in chunk)
            src.append("    " + row + ("," if (j+5) < len(seq) else ""))
        src.append("};")
        src.append("")
    src.append("const city_reg_t c_cities[PRAYER_CITY_COUNT] = {")
    for key, ar, _ in tables:
        src.append("    {\"%s\", p_%s}," % (ar, key))
    src.append("};")
    src.append("")
    # جدول فهرسة (شهر, يوم) -> فهرس
    src.append("const uint16_t month_cum[13] = {0,31,60,91,121,152,182,213,244,274,305,335,366};")
    src.append("")

    with open(OUT_HDR, "w", encoding="utf-8") as f:
        f.write("\n".join(hdr))
    with open(OUT_SRC, "w", encoding="utf-8") as f:
        f.write("\n".join(src))
    print("تمت الكتابة:", OUT_HDR, "و", OUT_SRC, f"- {len(tables)} مدن, {daycount} يوم")

if __name__ == "__main__":
    main()