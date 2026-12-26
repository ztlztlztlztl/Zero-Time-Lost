"""Cloud-side calendar engine: a Python port of desktop recurrence/calendar rules.

All instances are derived here so every client (desktop, mini program, WeCom) sees identical results.
Unlike the desktop v2 agenda, every uncompleted past occurrence of a recurring DDL stays in `overdue`.
"""
import calendar as month_calendar
import copy
import uuid
from datetime import date, datetime, time, timedelta, timezone
from zoneinfo import ZoneInfo

from . import validation

DEFAULT_TZ = "Asia/Shanghai"
MAX_DATE = date(9999, 12, 31)


# ---------------------------------------------------------------- time helpers
def zone_of(name, default=DEFAULT_TZ):
    try:
        return ZoneInfo(name or default)
    except Exception:
        return ZoneInfo(default)


def task_zone(task, default_tz=DEFAULT_TZ):
    return zone_of(task.get("zone"), default_tz)


def reminder_body(event):
    due = datetime.fromtimestamp(event["dueAt"], zone_of(event["timezone"]))
    kind = event["triggerKind"]
    if kind == "advance":
        detail = f"提前 {event['advanceMinutes']} 分钟提醒"
    else:
        detail = "稍后提醒" if kind == "snooze" else "已到期"
    return f"截止时间：{due:%Y-%m-%d %H:%M}\n{detail}"


def parse_instant(value, fallback_zone):
    if not isinstance(value, str) or "T" not in value:
        return None
    try:
        dt = datetime.fromisoformat(value.replace("Z", "+00:00"))
    except ValueError:
        return None
    return dt if dt.tzinfo else dt.replace(tzinfo=fallback_zone)


def parse_day(value):
    try:
        return date.fromisoformat(value)
    except (TypeError, ValueError):
        return None


def at(day, wall, zone):
    local = datetime(day.year, day.month, day.day, wall.hour, wall.minute, wall.second, tzinfo=zone)
    # Resolve missing wall times forward by the gap and overlaps to the earlier instant.
    return local.astimezone(timezone.utc).astimezone(zone)


def start_of(task, default_tz=DEFAULT_TZ):
    zone = task_zone(task, default_tz)
    dt = parse_instant(task.get("due"), zone)
    return dt.astimezone(zone) if dt else None


# ------------------------------------------------------------------ recurrence
def template_at(task, day, default_tz=DEFAULT_TZ):
    effective = dict(task)
    if day is None:
        return effective
    zone = task_zone(task, default_tz)
    for entry in task.get("templateHistory", []):
        fields = entry.get("fields", {})
        begin = parse_day(entry.get("from"))
        if begin is None or day < begin:
            continue
        due = parse_instant(fields.get("due"), zone)
        until = parse_instant(entry.get("until"), zone)
        if due is None or until is None:
            continue
        if at(day, due.astimezone(zone).time(), zone) > until:
            continue
        effective.update(fields)
        break
    return effective


def end_at(task, day, default_tz=DEFAULT_TZ):
    t = template_at(task, day, default_tz)
    zone = task_zone(t, default_tz)
    first = start_of(t, default_tz)
    end = at(day, first.time(), zone)
    if t.get("type") == "interval":
        base = parse_instant(t.get("start"), zone)
        if base:
            base = base.astimezone(zone)
            begin = at(day, base.time(), zone)
            if (begin.time() != base.time() or end.time() != first.time()
                    or begin.astimezone(timezone.utc) >= end.astimezone(timezone.utc)):
                duration = datetime.combine(day, first.time()) - datetime.combine(day, base.time())
                end = (begin.astimezone(timezone.utc) + duration).astimezone(zone)
    return end


def selected_days(task, default_tz=DEFAULT_TZ):
    weekly = task.get("repeat") == "weekly"
    top = 7 if weekly else 31
    result = []
    for v in task.get("weekdays" if weekly else "monthdays", []) or []:
        if type(v) is int and 1 <= v <= top and v not in result:
            result.append(v)
    if not weekly and not result:
        first = start_of(task, default_tz)
        if first:
            result.append(first.day)
    return sorted(result)


def raw_scheduled(task, day, default_tz=DEFAULT_TZ):
    first = start_of(task, default_tz)
    if day is None or first is None or day < first.date():
        return False
    until = parse_day(task.get("until"))
    if until and day > until:
        return False
    repeat = task.get("repeat")
    if repeat == "weekly":
        return day.isoweekday() in selected_days(task, default_tz)
    if repeat == "monthly":
        return day.day in selected_days(task, default_tz)
    return repeat == "daily"


def ordinal(task, day, default_tz=DEFAULT_TZ):
    first_dt = start_of(task, default_tz)
    if first_dt is None or day is None:
        return 0
    first = first_dt.date()
    until = parse_day(task.get("until"))
    if until:
        day = min(day, until)
    if day < first:
        return 0
    repeat = task.get("repeat")
    if repeat == "daily":
        return (day - first).days + 1
    chosen = selected_days(task, default_tz)
    if repeat == "weekly":
        length = (day - first).days + 1
        count = (length // 7) * len(chosen)
        for i in range(length % 7):
            if (first + timedelta(days=i)).isoweekday() in chosen:
                count += 1
        return count
    if repeat == "monthly":
        count, year, month = 0, first.year, first.month
        while (year, month) <= (day.year, day.month):
            last = month_calendar.monthrange(year, month)[1]
            for d in chosen:
                if d > last:
                    continue
                current = date(year, month, d)
                if first <= current <= day:
                    count += 1
            month += 1
            if month > 12:
                year, month = year + 1, 1
        return count
    return 0


def nth_date(task, n, default_tz=DEFAULT_TZ):
    first_dt = start_of(task, default_tz)
    if n < 1 or first_dt is None:
        return None
    first = first_dt.date()
    repeat = task.get("repeat")
    try:
        if repeat == "daily":
            return first + timedelta(days=n - 1)
        chosen = selected_days(task, default_tz)
        if not chosen:
            return None
        if repeat == "weekly":
            week = first - timedelta(days=first.isoweekday() - 1)
            for d in chosen:
                if week + timedelta(days=d - 1) >= first:
                    n -= 1
                    if n == 0:
                        return week + timedelta(days=d - 1)
            base = week + timedelta(days=7)
            return base + timedelta(days=((n - 1) // len(chosen)) * 7 + chosen[(n - 1) % len(chosen)] - 1)
        if repeat == "monthly":
            candidate = {k: v for k, v in task.items() if k != "until"}
            if ordinal(candidate, MAX_DATE, default_tz) < n:
                return None
            low, high = first.toordinal(), MAX_DATE.toordinal()
            while low < high:
                mid = (low + high) // 2
                if ordinal(candidate, date.fromordinal(mid), default_tz) >= n:
                    high = mid
                else:
                    low = mid + 1
            return date.fromordinal(low)
    except OverflowError:
        return None
    return None


def last_date(task, default_tz=DEFAULT_TZ):
    if not task.get("countLimited"):
        return None
    last = parse_day(task.get("repeatLast")) or nth_date(task, task.get("countLimit", 0), default_tz)
    until = parse_day(task.get("until"))
    if last and until:
        return min(last, until)
    return last


def scheduled(task, day, default_tz=DEFAULT_TZ):
    if not raw_scheduled(task, day, default_tz):
        return False
    if not task.get("countLimited"):
        return True
    end = last_date(task, default_tz)
    return bool(end and day <= end)


def remaining_count(task, now, default_tz=DEFAULT_TZ):
    if not task.get("countLimited") or task.get("repeat") == "none":
        return 0
    zone = task_zone(task, default_tz)
    final = last_date(task, default_tz)
    if final is None:
        return 0
    limit = min(task.get("countLimit", 0), ordinal(task, final, default_tz))
    passed = now.astimezone(zone).date()
    if end_at(task, passed, default_tz) > now:
        passed -= timedelta(days=1)
    passed = min(passed, final)
    used = min(limit, ordinal(task, passed, default_tz))
    actions = set(task.get("excluded", [])) | set(task.get("consumed", []))
    instances = task.get("instances", {})
    for key, state in instances.items():
        day = parse_day(key)
        if not scheduled(task, day, default_tz):
            continue
        actual = parse_instant(state.get("due"), zone) if "due" in state else None
        actual = actual or end_at(task, day, default_tz)
        before, after = day <= passed, actual <= now
        if before != after:
            used += 1 if after else -1
        if state.get("done") or state.get("deleted"):
            actions.add(key)
    for key in actions:
        day = parse_day(key)
        if not scheduled(task, day, default_tz):
            continue
        actual = end_at(task, day, default_tz)
        state = instances.get(key, {})
        if "due" in state:
            actual = parse_instant(state["due"], zone) or actual
        if actual > now:
            used += 1
    return max(0, min(limit - used, limit))


# ------------------------------------------------------------------ occurrences
def _single_state(task, key, due_dt):
    instances = task.get("instances", {})
    candidates = [key]
    if due_dt is not None:
        candidates.append(due_dt.isoformat())
        if due_dt.utcoffset() == timedelta(0):
            candidates.append(due_dt.strftime("%Y-%m-%dT%H:%M:%SZ"))
    for candidate in candidates:
        if candidate in instances:
            return instances[candidate]
    return {}


def build_occurrence(task, key, nominal, now, display_tz, default_tz=DEFAULT_TZ):
    zone = task_zone(task, default_tz)
    repeat = task.get("repeat", "none")
    key_day = parse_day(key) if repeat != "none" else None
    t = template_at(task, key_day, default_tz) if key_day else task
    state = (t.get("instances", {}) if key_day else _single_state(t, key, nominal)) or {}
    if key_day:
        state = t.get("instances", {}).get(key, {})
    kind = t.get("type", "ddl")
    if "due" in state:
        due = parse_instant(state["due"], zone)
    elif repeat != "none" and key_day:
        due = end_at(task, key_day, default_tz)
    else:
        due = nominal
    start = None
    issue = ""
    label_date = ""
    if kind == "label":
        label_date = t.get("labelDate") or (due.date().isoformat() if due else "")
        label_day = parse_day(label_date)
        due = at(label_day, time(0, 0), display_tz) if label_day else due
    if kind == "interval":
        base = parse_instant(t.get("start"), zone)
        base = base.astimezone(zone) if base else None
        end_local = due.astimezone(zone) if due else None
        if "start" in state:
            start = parse_instant(state["start"], zone)
        elif base and end_local:
            start = at(end_local.date(), base.time(), zone)
        if (start is None or due is None or start.astimezone(timezone.utc) >= due.astimezone(timezone.utc)
                or start.astimezone(zone).date() != due.astimezone(zone).date()):
            issue = "时间异常，请编辑修正"
    done = bool(state.get("done"))
    deleted = bool(t.get("deleted") or state.get("deleted") or key in t.get("excluded", []))
    paused = bool(t.get("paused"))
    if state.get("identity"):
        stable = state["identity"]
    elif repeat == "none":
        stable = t.get("identity", "")
    else:
        stable = (t.get("identityRoot") + "/" + key) if t.get("identityRoot") else ""
    identity = stable or f"{t.get('id', '')}/{key}"
    overdue = bool(kind == "ddl" and not done and not deleted and not paused and due is not None and due <= now)
    if kind == "label":
        status = "全天"
    elif kind == "interval":
        status = issue or ("未开始" if now < start else "进行中" if now < due else "已结束")
    elif done:
        status = "已完成"
    elif overdue:
        status = "已逾期"
    else:
        status = "待完成"
    shown = due.astimezone(display_tz) if due else None
    shown_start = start.astimezone(display_tz) if start else None
    if kind == "label":
        day_text = label_date
    else:
        day_text = shown.date().isoformat() if shown else ""
    result = {
        "taskId": t.get("id", ""), "key": key, "identity": identity, "type": kind,
        "title": state.get("title", t.get("title", "")), "note": state.get("note", t.get("note", "")),
        "tags": state.get("tags", t.get("tags", "")), "repeat": repeat,
        "due": shown.isoformat() if shown else "", "start": shown_start.isoformat() if shown_start else "",
        "date": day_text, "done": done, "deleted": deleted, "paused": paused,
        "priority": state.get("priority", t.get("priority", 0)), "createdAt": t.get("createdAt", 0),
        "snooze": state.get("snooze", 0), "overdue": overdue, "state": status, "issue": issue,
        "remaining": remaining_count(task, now, default_tz) if repeat != "none" and task.get("countLimited") else None,
        "_due": due, "_start": start,
    }
    return result


def public(occurrence):
    return {k: v for k, v in occurrence.items() if not k.startswith("_")}


def _sort_key(o):
    due = o["_due"]
    return (0 if due else 1, due.astimezone(timezone.utc) if due else datetime.min.replace(tzinfo=timezone.utc),
            o["createdAt"] if o["type"] == "label" else 0, o["identity"])


def _single_key(task):
    return task["due"] if task.get("hasDue") else "undated"


def _single_occurrence(task, now, display_tz, default_tz):
    zone = task_zone(task, default_tz)
    if not task.get("hasDue"):
        return build_occurrence(task, "undated", None, now, display_tz, default_tz)
    nominal = parse_instant(task.get("due"), zone)
    if nominal is None:
        return None
    return build_occurrence(task, _single_key(task), nominal, now, display_tz, default_tz)


def range_occurrences(tasks, from_date, to_date, now, tz_name=DEFAULT_TZ, default_tz=DEFAULT_TZ):
    display = zone_of(tz_name)
    result = []
    for t in tasks:
        if t.get("deleted"):
            continue
        zone = task_zone(t, default_tz)
        repeat = t.get("repeat", "none")
        found = []
        if not t.get("hasDue") or repeat == "none":
            o = _single_occurrence(t, now, display, default_tz)
            if o:
                found.append(o)
        else:
            first = start_of(t, default_tz)
            if first is None:
                continue
            end = to_date
            if t.get("countLimited"):
                last = last_date(t, default_tz)
                end = min(end, last) if last else from_date - timedelta(days=2)
            until = parse_day(t.get("until"))
            if until and until < end:
                end = until
            generated = set()
            day = max(from_date - timedelta(days=1), first.date())
            while day <= end + timedelta(days=1):
                if scheduled(t, day, default_tz):
                    key = day.isoformat()
                    generated.add(key)
                    found.append(build_occurrence(t, key, at(day, first.time(), zone), now, display, default_tz))
                day += timedelta(days=1)
            for key, state in t.get("instances", {}).items():
                if key in generated:
                    continue
                original = parse_day(key)
                moved = parse_instant(state.get("due"), zone) if "due" in state else None
                if scheduled(t, original, default_tz) and moved:
                    found.append(build_occurrence(t, key, at(original, first.time(), zone), now, display, default_tz))
        for o in found:
            if o["deleted"]:
                continue
            if o["_due"] is not None and o["type"] != "undated":
                day_value = parse_day(o["date"])
                if day_value and not (from_date <= day_value <= to_date):
                    continue
            result.append(o)
    result.sort(key=_sort_key)
    return [public(o) for o in result]


def _agenda_visible(o, now, show_completed, today):
    due = o["_due"]
    if o["deleted"] or o["paused"]:
        return False
    if o["type"] == "ddl":
        if o["done"] and not show_completed:
            return False
        if o["done"] and due is not None and due <= now:
            return False
    if o["type"] == "interval" and not (o["issue"] or (due and due > now)):
        return False
    if o["type"] == "label" and (parse_day(o["date"]) or today) < today:
        return False
    return True


def agenda_view(tasks, now, tz_name=DEFAULT_TZ, show_completed=False, lookback_days=365, default_tz=DEFAULT_TZ):
    display = zone_of(tz_name)
    today = now.astimezone(display).date()
    overdue, upcoming = [], []
    for t in tasks:
        if t.get("deleted"):
            continue
        zone = task_zone(t, default_tz)
        repeat = t.get("repeat", "none")
        kind = t.get("type", "ddl")
        if not t.get("hasDue") or repeat == "none":
            o = _single_occurrence(t, now, display, default_tz)
            if not o or o["deleted"] or o["paused"]:
                continue
            if o["overdue"]:
                overdue.append(o)
            elif _agenda_visible(o, now, show_completed, today):
                upcoming.append(o)
            continue
        if t.get("paused") or kind == "label":
            continue
        first = start_of(t, default_tz)
        if first is None:
            continue
        local_today = now.astimezone(zone).date()
        instances = t.get("instances", {})
        # every uncompleted past occurrence stays visible until completed or removed
        if kind == "ddl":
            seen = set()
            day = max(first.date(), local_today - timedelta(days=lookback_days))
            while day <= local_today:
                if scheduled(t, day, default_tz):
                    key = day.isoformat()
                    seen.add(key)
                    o = build_occurrence(t, key, at(day, first.time(), zone), now, display, default_tz)
                    if o["overdue"]:
                        overdue.append(o)
                day += timedelta(days=1)
            for key in instances:
                day = parse_day(key)
                if key not in seen and scheduled(t, day, default_tz):
                    o = build_occurrence(t, key, at(day, first.time(), zone), now, display, default_tz)
                    if o["overdue"]:
                        overdue.append(o)
        best, ongoing = None, {}

        def consider(o):
            nonlocal best
            if not _agenda_visible(o, now, show_completed, today) or o["_due"] is None or o["_due"] <= now:
                return
            if o["type"] == "interval" and o["_start"] and o["_start"] <= now:
                ongoing.setdefault(o["identity"], o)
                return
            if best is None or _sort_key(o) < _sort_key(best):
                best = o
        for key in instances:
            day = parse_day(key)
            if scheduled(t, day, default_tz):
                consider(build_occurrence(t, key, at(day, first.time(), zone), now, display, default_tz))
        until = parse_day(t.get("until"))
        if t.get("countLimited"):
            last = last_date(t, default_tz)
            if last is None:
                continue
            until = min(until, last) if until else last
        day = max(first.date(), local_today)
        for _ in range(3700):
            if until and day > until:
                break
            nominal = at(day, first.time(), zone)
            if best is not None and best["_due"] is not None and nominal > best["_due"]:
                break
            if scheduled(t, day, default_tz):
                key = day.isoformat()
                o = build_occurrence(t, key, nominal, now, display, default_tz)
                consider(o)
                if (not o["deleted"] and (not o["done"] or show_completed) and o["_due"] > now
                        and key not in instances and (o["type"] != "interval" or o["_start"] > now)):
                    break
            day += timedelta(days=1)
        upcoming.extend(ongoing.values())
        if best is not None:
            upcoming.append(best)
    overdue.sort(key=_sort_key)
    upcoming.sort(key=_sort_key)
    window = range_occurrences(tasks, today, today + timedelta(days=1), now, tz_name, default_tz)
    ddls = [o for o in window if o["type"] == "ddl" and not o["done"] and not o["paused"] and o["due"]]
    summary = {
        "today": sum(1 for o in ddls if o["date"] == today.isoformat()),
        "todayRemaining": sum(1 for o in ddls if o["date"] == today.isoformat() and not o["overdue"]),
        "tomorrow": sum(1 for o in ddls if o["date"] == (today + timedelta(days=1)).isoformat()),
        "overdue": len(overdue),
    }
    return {"now": now.astimezone(display).isoformat(), "tz": tz_name, "overdue": [public(o) for o in overdue],
            "upcoming": [public(o) for o in upcoming], "summary": summary}


# ------------------------------------------------------------------ mutations
def canonical_empty_prefix(t, default_tz=DEFAULT_TZ):
    if "until" not in t or t.get("repeat") not in ("daily", "weekly", "monthly"):
        return t
    until = parse_day(t.get("until"))
    first = start_of(t, default_tz)
    if until is None or first is None or until >= first.date():
        return t
    day = first.date().isoformat()
    excluded = list(t.get("excluded", []))
    if day not in excluded:
        excluded.append(day)
    return dict(t, until=day, excluded=excluded)


def _recurrence_error(t, default_tz):
    repeat = t.get("repeat", "none")
    if repeat == "none":
        return ""
    if repeat in ("weekly", "monthly") and not selected_days(t, default_tz):
        return "请选择至少一个循环日期"
    if t.get("countLimited"):
        limit = t.get("countLimit", 0)
        last = nth_date(t, limit, default_tz) if type(limit) is int and limit >= 1 else None
        if last is None or last.year > 9999:
            return "循环次数须为正数，且末次日期不能超过 9999 年"
    return ""


def prepare_task_save(payload, existing, now, default_tz=DEFAULT_TZ):
    t = {k: v for k, v in payload.items() if v is not None}
    previous = existing or {}
    if not t.get("id"):
        t["id"] = previous.get("id") or str(uuid.uuid4())
    if "createdAt" not in t:
        t["createdAt"] = previous.get("createdAt") or int(now.timestamp() * 1000)
    t.setdefault("zone", previous.get("zone") or default_tz)
    zone = task_zone(t, default_tz)
    kind = t.get("type", "ddl")
    if previous and previous.get("type", "ddl") != kind:
        raise ValueError("编辑时不能更改事务类别")
    if kind == "label":
        due = parse_instant(t.get("due"), zone)
        if due:
            t["labelDate"] = due.date().isoformat()
        t.update(note="", tags="", priority=0)
    if kind != "ddl":
        t["remind"] = False
    repeat = t.get("repeat", "none")
    if repeat == "none":
        t["identity"] = previous.get("identity") or t["id"] + "/single"
    if previous and "excluded" not in t and "excluded" in previous:
        t["excluded"] = previous["excluded"]
    if previous and repeat == "none" and previous.get("repeat", "none") == "none":
        old_key = previous["due"] if previous.get("hasDue") else "undated"
        new_key = t["due"] if t.get("hasDue") else "undated"
        if old_key != new_key:
            instances = dict(t.get("instances", previous.get("instances", {})))
            if old_key in instances:
                state = dict(instances.pop(old_key))
                state.pop("due", None)
                instances[new_key] = state
                t["instances"] = instances
    timing = not previous
    for field in ("due", "start", "repeat", "weekdays", "monthdays", "remind", "advanceMinutes"):
        if t.get(field) != previous.get(field):
            timing = True
    t["revision"] = previous.get("revision", 0) + (1 if timing else 0)
    if repeat != "none" and not t.get("hasDue"):
        raise ValueError("循环事务需要时间")
    requested = t.pop("remainingCount", None)
    if requested is not None and t.get("countLimited") and repeat != "none":
        if type(requested) is not int or not 1 <= requested <= 1000000:
            raise ValueError("剩余次数须为 1–1000000 的正数")
        t["countLimit"] = requested
        t.pop("repeatLast", None)
        if previous:
            current = now
            low = requested
            high = min(1000000, ordinal(t, current.astimezone(zone).date(), default_tz) + requested
                       + len(t.get("instances", {})) + len(t.get("excluded", [])) + len(t.get("consumed", [])) + 1)
            while low < high:
                mid = (low + high) // 2
                t["countLimit"] = mid
                t["repeatLast"] = (nth_date(t, mid, default_tz) or MAX_DATE).isoformat()
                if remaining_count(t, current, default_tz) >= requested:
                    high = mid
                else:
                    low = mid + 1
            t["countLimit"] = low
            t["repeatLast"] = (nth_date(t, low, default_tz) or MAX_DATE).isoformat()
            if remaining_count(t, current, default_tz) != requested:
                raise ValueError("循环有效日期不足，请调整循环规则或次数")
    t.pop("repeatLast", None)
    error = _recurrence_error(t, default_tz)
    if error:
        raise ValueError(error)
    if t.get("countLimited"):
        t["repeatLast"] = nth_date(t, t["countLimit"], default_tz).isoformat()
    t = canonical_empty_prefix(t, default_tz)
    validation.calendar(t)
    return t


ACTIONS = ("complete", "uncomplete", "delete_occurrence", "snooze", "override")
OVERRIDE_FIELDS = ("title", "note", "tags", "due", "start", "priority")


def apply_occurrence_action(task, key, action, values, now, default_tz=DEFAULT_TZ):
    if action not in ACTIONS:
        raise ValueError("未知操作")
    t = copy.deepcopy(task)
    repeat = t.get("repeat", "none")
    zone = task_zone(t, default_tz)
    if repeat != "none":
        day = parse_day(key)
        if not scheduled(t, day, default_tz):
            raise ValueError("本次已不在原循环中，请重新打开")
    if key in t.get("excluded", []):
        raise ValueError("本次事务已永久移除")
    values = values or {}
    if action == "delete_occurrence":
        if repeat == "none":
            t["deleted"] = True
        else:
            t["excluded"] = list(t.get("excluded", [])) + [key]
        validation.calendar(t)
        return t
    instances = t.setdefault("instances", {})
    state = instances.setdefault(key, {})
    if action == "complete":
        if t.get("type", "ddl") != "ddl":
            raise ValueError("只有 DDL 可以完成")
        state["done"] = True
    elif action == "uncomplete":
        state.pop("done", None)
    elif action == "snooze":
        minutes = values.get("minutes", 10)
        if type(minutes) is not int or not 1 <= minutes <= 1440 or t.get("type", "ddl") != "ddl" or state.get("done"):
            raise ValueError("只能稍后提醒有时间的未完成事务")
        state["snooze"] = int(now.timestamp()) + minutes * 60
        state["snoozeVersion"] = str(uuid.uuid4())
    else:
        unknown = set(values) - set(OVERRIDE_FIELDS)
        if unknown:
            raise ValueError("不支持的字段：" + ",".join(sorted(unknown)))
        if t.get("countLimited") and "due" in values and repeat != "none":
            day = parse_day(key)
            previous_due = end_at(t, day, default_tz)
            if state.get("done") or previous_due <= now:
                t["consumed"] = list(t.get("consumed", [])) + ([key] if key not in t.get("consumed", []) else [])
        state.update(values)
    state["revision"] = state.get("revision", 0) + 1
    if not state or state == {"revision": state["revision"]} and action == "uncomplete":
        pass
    validation.calendar(t)
    return t
