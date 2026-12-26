#!/usr/bin/env python3
"""Build the offline tables from Tawkit's OM directory and Dubai from its AE directory."""
from argparse import ArgumentParser
from calendar import monthrange
from collections import deque
from pathlib import Path
import json
import re
import sys

REPO = Path(__file__).resolve().parents[1]
BASE = {
    "muscat": "مسقط", "nizwa": "نزوى", "salala": "صلالة", "sohar": "صحار",
    "sur": "صور", "ibri": "عبري", "bahlaa": "بهلاء", "rostaq": "الرستاق",
}
DATES = [(m, d) for m in range(1, 13) for d in range(1, monthrange(2024, m)[1] + 1)]
MONTH_CUM = [DATES.index((month, 1)) for month in range(1, 13)] + [len(DATES)]
PRAYERS = (0, 2, 3, 4, 5)  # Sunrise is displayed but has no adhan.
MIN_DIFFERENCE = 3
CONSECUTIVE_DAYS = 7
MAX_DAILY_CHANGE = 5
ROW = re.compile(r'"(\d{2})-(\d{2})~~~~~([^"\r\n]*)"')
TIMES = re.compile(r'(?:\d\d:\d\d\|){5}\d\d:\d\d')
CITY = re.compile(r'"om\.([a-z0-9-]+)\.([^"\r\n]+)"')
# A canonical filename is missing for Daleel. For Buraimi use Tawkit's
# alternate copy with afternoon times in 24-hour form.
FILE_ALIASES = {"daleel-field": "daleel- field", "alburaimi": "albarimi"}
TEXT_FIXES = {
    ("sohar", (11, 15)): ("05:10S|", "05:10|"),
    ("alkhabora", (4, 4)): ("18:3419:45", "18:34|19:45"),
    ("wadi-hibi", (4, 29)): ("05:41`|", "05:41|"),
}
# Impossible source value (07:52) on this date; its neighbours are 12:30 and 12:29.
VALUE_FIXES = {("salala", (4, 13)): (2, 7 * 60 + 52, 12 * 60 + 30)}

# Tawkit's Dubai file has no entries for 26-30 June. These come from the June 2026
# table at https://www.propertyfinder.ae/blog/prayer-time-dubai, whose neighbouring
# days agree with Tawkit to within one minute.
DUBAI_FILE = "wtimes-ae.db__dubai.js"
MISSING_ROWS = {
    ("dubai", (6, 26)): "04:01|05:27|12:25|15:45|19:16|20:43",
    ("dubai", (6, 27)): "04:01|05:28|12:25|15:45|19:16|20:43",
    ("dubai", (6, 28)): "04:01|05:28|12:25|15:46|19:16|20:43",
    ("dubai", (6, 29)): "04:02|05:28|12:25|15:46|19:16|20:43",
    ("dubai", (6, 30)): "04:02|05:28|12:25|15:46|19:16|20:43",
}

def parse_city(directory, key):
    return parse_file(directory / f"wtimes-om.{FILE_ALIASES.get(key, key)}.js", key)

def parse_file(path, key):
    rows = {}
    previous = None
    for month, day, raw in ROW.findall(path.read_text(encoding="utf-8-sig")):
        date = (int(month), int(day))
        # A second 02-09 or 02-28 immediately following February 28 is
        # the entry occupying the February 29 slot in these files.
        if previous == (2, 28) and date in ((2, 9), (2, 28)) and date in rows:
            date = (2, 29)
        fix = TEXT_FIXES.get((key, date))
        if fix:
            raw = raw.replace(*fix)
        if date not in DATES or date in rows or not TIMES.fullmatch(raw):
            raise ValueError(f"invalid or duplicate entry on {date}: {raw}")
        hhmm = [tuple(map(int, value.split(":"))) for value in raw.split("|")]
        if any(h >= 24 or m >= 60 for h, m in hhmm):
            raise ValueError(f"invalid time on {date}: {raw}")
        values = tuple(h * 60 + m for h, m in hhmm)
        if (key, date) in VALUE_FIXES:
            prayer, wrong, right = VALUE_FIXES[key, date]
            if values[prayer] == wrong:
                values = values[:prayer] + (right,) + values[prayer + 1:]
        if any(a >= b for a, b in zip(values, values[1:])):
            raise ValueError(f"times out of order on {date}: {raw}")
        rows[date] = values
        previous = date
    if (2, 28) in rows:
        rows.setdefault((2, 29), rows[(2, 28)])
    for (city, date), raw in MISSING_ROWS.items():
        if city == key and date not in rows:
            rows[date] = tuple(int(v[:2]) * 60 + int(v[3:]) for v in raw.split("|"))
    missing = set(DATES) - rows.keys()
    if missing:
        raise ValueError(f"missing dates: {sorted(missing)}")
    return tuple(rows[date] for date in DATES)

def find_jumps(table):
    return [
        date for date, previous, current in zip(DATES, table[-1:] + table[:-1], table)
        if max(abs(a - b) for a, b in zip(previous, current)) > MAX_DAILY_CHANGE
    ]

def sustained_distance(first, second):
    """Largest difference maintained for seven days for one adhan."""
    longest = 0
    for prayer in PRAYERS:
        window = deque(maxlen=CONSECUTIVE_DAYS)
        for a, b in zip(first[-(CONSECUTIVE_DAYS-1):] + first,
                        second[-(CONSECUTIVE_DAYS-1):] + second):
            window.append(a[prayer] - b[prayer])
            if len(window) == CONSECUTIVE_DAYS:
                longest = max(longest, min(window), -max(window))
    return longest

def literal(value):
    return json.dumps(value, ensure_ascii=False)

def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("om_directory", type=Path, help="Tawkit data/OM; data/AE must be beside it")
    args = parser.parse_args()
    directory = args.om_directory
    index = dict(CITY.findall((directory / "om.js").read_text(encoding="utf-8-sig")))
    tables = {key: parse_city(directory, key) for key in BASE}
    names = dict(BASE)
    for key, table in tables.items():
        jumps = find_jumps(table)
        if jumps:
            # Keep original timestamps with no independently confirmed replacement.
            print(f"REVIEW existing {key}: jumps on {jumps}", file=sys.stderr)

    candidates = []
    rejected = 0
    for key, name in index.items():
        if key in BASE:
            continue
        try:
            table = parse_city(directory, key)
            jumps = find_jumps(table)
            if jumps:
                raise ValueError(f"sudden jumps on {jumps}")
        except (OSError, ValueError) as error:
            print(f"SKIP {key}: {error}", file=sys.stderr)
            rejected += 1
            continue
        difference = min(sustained_distance(table, other) for other in tables.values())
        candidates.append((difference, key, name, table))

    # Start with the most distinct schedules. A new entry must differ from
    # every retained schedule, including previously selected new locations.
    approximate = 0
    for difference, key, name, table in sorted(candidates, key=lambda entry: -entry[0]):
        if difference < MIN_DIFFERENCE or any(
            sustained_distance(table, other) < MIN_DIFFERENCE
            for other_key, other in tables.items() if other_key not in BASE
        ):
            approximate += 1
            continue
        tables[key] = table
        names[key] = name
        print(f"ADD {key}: {name}")

    # Keep the first eight indices stable for devices with a saved city.
    keys = [*BASE, *(key for key in index if key in tables and key not in BASE)]
    # Dubai goes last so that saved city indices do not move.
    tables["dubai"] = parse_file(directory.parent / "AE" / DUBAI_FILE, "dubai")
    names["dubai"] = "دبي"
    jumps = find_jumps(tables["dubai"])
    if jumps:
        raise ValueError(f"dubai: sudden jumps on {jumps}")
    keys.append("dubai")
    assert len(keys) <= 255
    header = [
        "/* بيانات مواقيت الصلاة مولّدة آلياً - لا تعدّل يدوياً */",
        "#pragma once", "#include <stdint.h>", "",
        f"#define PRAYER_DAY_COUNT {len(DATES)}",
        f"#define PRAYER_CITY_COUNT {len(keys)}", "",
        "typedef struct { const char *nameAr; const uint16_t (*table)[6]; } city_reg_t;", "",
        "extern const city_reg_t c_cities[PRAYER_CITY_COUNT];",
        "extern const char prayer_city_options[];",
        "extern const uint16_t month_cum[13];", "",
    ]
    source = [
        "/* بيانات مواقيت الصلاة مولّدة آلياً - لا تعدّل يدوياً */",
        '#include "prayer_data.h"', "",
    ]
    symbols = {key: "p_" + key.replace("-", "_") for key in keys}
    for key in keys:
        table = tables[key]
        source.append(f"static const uint16_t {symbols[key]}[PRAYER_DAY_COUNT][6] = {{")
        for i in range(0, len(table), 5):
            line = ", ".join("{" + ",".join(map(str, values)) + "}" for values in table[i:i+5])
            source.append("    " + line + ",")
        source.extend(["};", ""])
    source.append("const city_reg_t c_cities[PRAYER_CITY_COUNT] = {")
    source.extend(f"    {{{literal(names[key])}, {symbols[key]}}}," for key in keys)
    source.extend(["};", "", "const char prayer_city_options[] ="])
    source.extend(f"    {literal(names[key] + chr(10))}" for key in keys[:-1])
    source.extend([f"    {literal(names[keys[-1]])};", "",
                   "const uint16_t month_cum[13] = {" + ",".join(map(str, MONTH_CUM)) + "};", ""])
    (REPO / "src/prayer_data.h").write_text("\n".join(header), encoding="utf-8", newline="\n")
    (REPO / "src/prayer_data.c").write_text("\n".join(source), encoding="utf-8", newline="\n")
    print(f"{len(BASE)} existing, {len(keys) - len(BASE)} added (with Dubai), {approximate} similar, {rejected} rejected")

if __name__ == "__main__":
    main()
