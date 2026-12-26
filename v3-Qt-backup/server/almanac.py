"""Chinese calendar helpers: statutory holidays/make-up days plus lunar dates and solar terms."""
import json
from datetime import date, timedelta
from pathlib import Path

import httpx
from lunar_python import Solar

BUILTIN_HOLIDAYS = json.loads(Path(__file__).with_name("holidays_builtin.json").read_text(encoding="utf-8"))
MAJOR_SOLAR = {"元旦", "劳动节", "国庆节", "儿童节", "教师节"}
SOURCES = (
    "https://fastly.jsdelivr.net/gh/NateScarlet/holiday-cn@master/{year}.json",
    "https://raw.githubusercontent.com/NateScarlet/holiday-cn/master/{year}.json",
)


def parse_holiday_cn(raw):
    days = {}
    for item in raw.get("days", []):
        day, name, off = item.get("date"), item.get("name"), item.get("isOffDay")
        if isinstance(day, str) and isinstance(name, str) and isinstance(off, bool):
            date.fromisoformat(day)
            days[day] = {"name": name, "isOffDay": off}
    return days


def fetch_year_holidays(year, http_get=httpx.get):
    for template in SOURCES:
        try:
            response = http_get(template.format(year=year), timeout=10)
            if response.status_code != 200:
                continue
            days = parse_holiday_cn(response.json())
            if days:
                return days
        except Exception:
            continue
    return None


def day_info(d, cached_years=None):
    solar = Solar.fromYmd(d.year, d.month, d.day)
    lunar = solar.getLunar()
    lunar_month = lunar.getMonthInChinese() + "月"
    lunar_day = lunar.getDayInChinese()
    term = lunar.getJieQi() or ""
    lunar_festivals = list(lunar.getFestivals())
    solar_festivals = list(solar.getFestivals())
    table = (cached_years or {}).get(d.year)
    if table is None:
        table = BUILTIN_HOLIDAYS.get(str(d.year), {})
    entry = table.get(d.isoformat())
    statutory = None
    if entry:
        off = bool(entry["isOffDay"])
        statutory = {"name": entry["name"], "isOffDay": off, "badge": "休" if off else "班"}
    if lunar_festivals:
        subtitle = lunar_festivals[0]
    elif statutory and statutory["isOffDay"]:
        subtitle = statutory["name"]
    elif term:
        subtitle = term
    else:
        major = next((f for f in solar_festivals if f in MAJOR_SOLAR), "")
        if not major and solar_festivals and len(solar_festivals[0]) <= 4:
            major = solar_festivals[0]
        subtitle = major or (lunar_month if lunar.getDay() == 1 else lunar_day)
    return {"date": d.isoformat(), "lunarMonth": lunar_month, "lunarDay": lunar_day, "solarTerm": term,
            "festivals": lunar_festivals + solar_festivals, "statutory": statutory, "subtitle": subtitle}


def range_info(start, end, store=None):
    if start > end:
        raise ValueError("起始日期晚于结束日期")
    if (end - start).days > 400:
        raise ValueError("日期范围最多 401 天")
    cached = store.get_holidays(range(start.year, end.year + 1)) if store else {}
    return [day_info(start + timedelta(days=i), cached) for i in range((end - start).days + 1)]
