"""Cloud-owned IMAP polling and weather cache; no client needs to stay open."""
import importlib.util
import json
import logging
import threading
import time
import re
import uuid
from contextvars import ContextVar
from datetime import datetime, timedelta
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
from zoneinfo import ZoneInfo

import httpx

from . import agent, almanac, calendar_engine, validation
from .store import Store, encode

mail_path = Path(__file__).resolve().parents[1] / "scripts/mail_worker.py"
if not mail_path.is_file():
    mail_path = Path(__file__).resolve().parents[1] / "shared/mail_worker.py"
spec = importlib.util.spec_from_file_location("ztl_mail_worker", mail_path)
worker = importlib.util.module_from_spec(spec)
spec.loader.exec_module(worker)
log = logging.getLogger("ztl.jobs")
job_id = ContextVar("ztl_job_id", default="")


def log_failure(step, error, correlation=""):
    log.warning("job failed step=%s category=%s jobId=%s", step, type(error).__name__,
                correlation or job_id.get() or uuid.uuid4().hex)


class Jobs:
    def __init__(self, store, notifier=None, holiday_sync=False):
        self.store = store
        self.notifier = notifier
        self.holiday_sync = holiday_sync
        self.holiday_fetcher = almanac.fetch_year_holidays
        self.lock = threading.RLock()
        self.account_locks = {}
        self.weather_lock = threading.RLock()
        self.pool = ThreadPoolExecutor(max_workers=4, thread_name_prefix="ztl-network")
        self.stop = threading.Event()
        self.thread = None
        self.network_slots = threading.BoundedSemaphore(4)

    def account_lock(self, address):
        with self.lock:
            return self.account_locks.setdefault(address, threading.RLock())

    def execute(self, request):
        if self.stop.is_set():
            raise TimeoutError("scheduler stopping")
        if not self.network_slots.acquire(timeout=1):
            raise worker.MailAccessError("后台网络任务繁忙，请稍后重试")
        try:
            return worker.execute(dict(request, _cancel=self.stop))
        finally:
            self.network_slots.release()

    @contextmanager
    def account_operation(self, address):
        lock = self.account_lock(address)
        if not lock.acquire(timeout=1):
            raise worker.MailAccessError("该邮箱正在收取或读取邮件，当前显示已保存内容，请稍后刷新")
        try:
            yield
        finally:
            lock.release()

    def config(self):
        record = self.store.get("settings", "shared")
        return record["payload"] if record and not record["deleted"] else {}

    def status(self, key, error=""):
        with self.store.connect() as db:
            db.execute("INSERT OR REPLACE INTO job_status VALUES(?,?)",
                       (key, encode({"updated": int(time.time()), "error": error})))

    def mail_status(self, address, error=None):
        key = "mail:" + address
        with self.store.connect() as db:
            row = db.execute("SELECT payload FROM job_status WHERE key=?", (key,)).fetchone()
            state = json.loads(row[0]) if row else {}
            if error is not None:
                now = int(time.time())
                state.update(updated=now, error=error, checked=now, result="failure" if error else "success")
                if not error:
                    state["lastSuccess"] = now
                db.execute("INSERT OR REPLACE INTO job_status VALUES(?,?)", (key, encode(state)))
            return state

    def account(self, address):
        for account in self.config().get("accounts", []):
            if account.get("address") == address:
                return account
        raise ValueError("邮箱尚未同步到服务器，请先执行数据同步")

    def poll(self, account):
        address = account["address"]
        try:
            with self.account_operation(address):
                with self.store.connect() as db:
                    row = db.execute("SELECT payload FROM mail_state WHERE address=?", (address,)).fetchone()
                    state = json.loads(row[0]) if row else {}
                settings = self.config().get("mail", {})
                data = self.execute(dict(command="sync", account=account, cursor=state.get("cursor", 0),
                                           validity=state.get("validity", ""), retryUids=state.get("retryUids", []), limit=settings.get("initialNumber", 50)))
                self.save_mail(address, data, True)
                self.mail_status(address, data.get("warning", ""))
                self.mark_seen(account)
                return data
        except Exception as error:
            self.mail_status(address, worker.failure_message(error))
            raise

    def save_mail(self, address, data, sync=False):
        with self.store.connect() as db:
            rules = [(r["pattern"], r["kind"]) for r in db.execute("SELECT pattern,kind FROM muted_senders")]
            for message in data["messages"]:
                inserted = db.execute("INSERT OR IGNORE INTO mail(address,id,payload) VALUES(?,?,?)",
                                      (address, message["id"], encode(message))).rowcount > 0
                if inserted and sync and not Store.sender_muted_in(rules, message.get("from", "")):
                    db.execute("INSERT OR IGNORE INTO reminder_events(event_key,kind,target_id,title,body,created_at) "
                               "VALUES(?,?,?,?,?,?)", (f"mail:{address}:{message['id']}", "mail", f"{address}:{message['id']}",
                               message.get("subject") or "(无主题)", message.get("from", ""), int(time.time())))
            if not sync and "retryUids" in data:
                row = db.execute("SELECT payload FROM mail_state WHERE address=?", (address,)).fetchone()
                state = json.loads(row[0]) if row else {}
                if state.get("validity") == data.get("validity"):
                    state["retryUids"] = data["retryUids"]
                    db.execute("INSERT OR REPLACE INTO mail_state VALUES(?,?)", (address, encode(state)))
            if sync:
                db.execute("INSERT OR REPLACE INTO mail_state VALUES(?,?)", (address, encode(data | {"messages": []})))

    def mark_seen(self, account):
        address = account["address"]
        deadline = time.monotonic() + 25
        for _ in range(4):
            if self.stop.is_set() or time.monotonic() >= deadline:
                break
            with self.store.connect() as db:
                ids = [r[0] for r in db.execute("SELECT id FROM mail WHERE address=? AND seen=0 LIMIT 100", (address,))]
            if not ids:
                break
            result = self.execute(dict(command="markSeen", account=account, ids=ids))
            if result.get("acknowledged") != ids:
                raise ValueError("IMAP 已读确认无效")
            with self.store.connect() as db:
                db.executemany("UPDATE mail SET seen=1 WHERE address=? AND id=?", [(address, i) for i in ids])

    def history(self, account, request):
        with self.account_operation(account["address"]):
            with self.store.connect() as db:
                row = db.execute("SELECT payload FROM mail_state WHERE address=?", (account["address"],)).fetchone()
                state = json.loads(row[0]) if row else {}
            data = self.execute(dict(command="history", account=account, before=request.get("before", 0),
                validity=request.get("validity", ""), retryUids=state.get("retryUids", []),
                limit=self.config().get("mail", {}).get("earlierNumber", 10)))
            self.save_mail(account["address"], data)
            self.mark_seen(account)
            return data

    def mail_request(self, request):
        address = request["address"]
        account = self.account(address)
        command = request["command"]
        if command in ("body", "restore"):
            with self.account_operation(address):
                return self.execute(dict(command=command, account=account, id=request["id"]))
        if command == "history":
            return self.history(account, request)
        if command != "sync":
            raise ValueError("不支持的邮件命令")
        # First use and manual refresh can poll, while background polling works independently.
        warning = ""
        if request.get("force", False):
            try:
                result = self.poll(account)
                warning = (result or {}).get("warning", "")
            except Exception as error:
                warning = worker.failure_message(error)
        else:
            warning = self.mail_status(address).get("error", "")
        with self.store.connect() as db:
            row = db.execute("SELECT payload FROM mail_state WHERE address=?", (address,)).fetchone()
            state = json.loads(row[0]) if row else {}
            validity = state.get("validity", "")
            cursor = int(request.get("cursor") or 0) if request.get("validity") == validity else 0
            rows = db.execute("SELECT payload FROM mail WHERE address=? AND id LIKE ? "
                "AND CAST(substr(id,instr(id,':')+1) AS INTEGER)>? "
                "ORDER BY CAST(substr(id,instr(id,':')+1) AS INTEGER) LIMIT 100",
                (address, validity + ":%", cursor)).fetchall()
        messages = [json.loads(r[0]) for r in rows]
        muted_rules = [(m["pattern"], m["kind"]) for m in self.store.list_mutes()]
        for message in messages:
            message["muted"] = Store.sender_muted_in(muted_rules, message.get("from", ""))
        end = max([cursor] + [int(m["id"].split(":")[1]) for m in messages])
        return dict(messages=messages, validity=validity, cursor=end, remaining=int(len(messages) == 100), warning=warning, pollStatus=self.mail_status(address))


    def weather(self, city, force=False):
        with self.store.connect() as db:
            row = db.execute("SELECT payload FROM weather WHERE city=?", (city,)).fetchone()
            cached = json.loads(row[0]) if row else {}
        if not force and time.time() - cached.get("attempted", 0) < 1200:
            return cached
        if self.stop.is_set():
            return dict(cached, error='后台任务正在停止')
        if not self.weather_lock.acquire(timeout=1):
            return dict(cached, error='天气正在刷新，当前显示已保存内容，请稍后重试')
        try:
            with self.store.connect() as db:
                row = db.execute("SELECT payload FROM weather WHERE city=?", (city,)).fetchone()
                cached = json.loads(row[0]) if row else {}
            if not force and time.time() - cached.get("attempted", 0) < 1200:
                return cached
            result_attempted = int(time.time())
            result = dict(cached, attempted=result_attempted, error="")
            try:
                key = self.config().get("weatherKey", "")
                if not key:
                    raise ValueError("尚未配置高德天气 Key")
                response = httpx.get("https://restapi.amap.com/v3/weather/weatherInfo",
                                     params={"key": key, "city": city, "extensions": "base"}, timeout=15)
                response.raise_for_status()
                data = response.json()
                if data.get("status") != "1" or not data.get("lives"):
                    raise ValueError("天气服务拒绝请求，请检查 Web 服务 Key 与配额")
                live = data["lives"][0]
                result = {field: live.get(field, "") for field in
                          ("temperature", "weather", "winddirection", "windpower", "humidity", "reporttime")}
                result.update(updated=int(time.time()), attempted=result_attempted, error="")
            except Exception as error:
                result["error"] = str(error) if isinstance(error, ValueError) else "天气连接失败，请稍后刷新"
            with self.store.connect() as db:
                db.execute("INSERT OR REPLACE INTO weather VALUES(?,?)", (city, encode(result)))
            self.status("weather:" + city, result.get("error", ""))
            return result
        finally:
            self.weather_lock.release()

    def scan_reminders(self, now_ts=None):
        """Record DDL reminders (mirrors desktop DDLDepartment::checkReminders) and notify once."""
        now_ts = int(now_ts if now_ts is not None else time.time())
        calendar_config = self.config().get("calendar", {})
        zone_name = calendar_config.get("zone") or calendar_engine.DEFAULT_TZ
        zone = calendar_engine.zone_of(zone_name)
        now = datetime.fromtimestamp(now_ts, tz=zone)
        advance_minutes = calendar_config.get("advanceMinutesList")
        if advance_minutes is None:
            # Shared settings written by older desktops store the global value in seconds.
            legacy = calendar_config.get("remindTime")
            seconds = int(legacy) if type(legacy) is int or (isinstance(legacy, str) and re.fullmatch(r"[0-9]{1,6}", legacy)) else 0
            advance_minutes = [min(seconds // 60, 10080)] if seconds >= 60 else []
        records = {r["id"]: r for r in self.store.list_objects("calendar")}
        tasks = [r["payload"] for r in records.values()]
        today = now.date()
        items = calendar_engine.range_occurrences(tasks, today - timedelta(days=1), today + timedelta(days=8), now, zone_name)
        known = {o["taskId"] + "/" + o["key"] for o in items}
        for t in tasks:
            for key, state in t.get("instances", {}).items():
                if state.get("snooze", 0) > 0 and t["id"] + "/" + key not in known:
                    day = calendar_engine.parse_day(key)
                    if t.get("repeat", "none") != "none" and not calendar_engine.scheduled(t, day):
                        continue
                    nominal = calendar_engine.parse_instant(t.get("due"), calendar_engine.task_zone(t)) if day is None else \
                        calendar_engine.at(day, calendar_engine.start_of(t).time(), calendar_engine.task_zone(t))
                    items.append(calendar_engine.public(calendar_engine.build_occurrence(t, key, nominal, now, zone)))
        created = []
        for o in items:
            if o["type"] != "ddl" or o["done"] or o["deleted"] or o["paused"] or not o["due"]:
                continue
            record = records.get(o["taskId"])
            if record is None:
                continue
            t = record["payload"]
            state = t.get("instances", {}).get(o["key"], {})
            zone_for_task = calendar_engine.task_zone(t)
            due_ts = int(datetime.fromisoformat(o["due"]).timestamp())
            prefix = f"ddl:{o['identity']}/{t.get('revision', 0)}/{state.get('revision', 0)}/"
            if o["snooze"] > 0:
                triggers = [(o["snooze"], "snooze", "snooze-" + str(state.get("snoozeVersion", "")), None)]
            elif not t.get("remind", True):
                continue
            elif due_ts <= now_ts:
                triggers = [(due_ts, "due", "due", None)]
            else:
                triggers = [(due_ts - minutes * 60, "advance", f"advance-{minutes}", minutes)
                            for minutes in sorted(advance_minutes, reverse=True)]
            for trigger, kind, suffix, minutes in triggers:
                if not now_ts - 86400 <= trigger <= now_ts:
                    continue
                if any(trigger >= w.get("from", 0) and (not w.get("to") or trigger < w["to"]) for w in t.get("pauseWindows", [])):
                    continue
                event = dict(eventKey=prefix + suffix, kind="ddl", targetId=o["identity"], title=o["title"],
                             dueAt=due_ts, timezone=zone_for_task.key, triggerKind=kind,
                             taskId=o["taskId"], instanceKey=o["key"], taskRevision=t.get("revision", 0),
                             instanceRevision=state.get("revision", 0), triggerAt=trigger,
                             snoozeVersion=state.get("snoozeVersion", ""))
                if minutes is not None:
                    event["advanceMinutes"] = minutes
                event["body"] = calendar_engine.reminder_body(event)
                suppressed = prefix + "due" if kind == "snooze" and due_ts <= now_ts else None
                if self.store.record_ddl_reminder(event, now_ts, suppressed):
                    created.append(event)
                if kind == "snooze":
                    latest = self.store.get("calendar", t["id"])
                    if not latest or latest["deleted"]:
                        continue
                    latest_state = latest["payload"].get("instances", {}).get(o["key"], {})
                    if latest["payload"].get("revision", 0) != t.get("revision", 0) or latest_state != state:
                        continue
                    payload = json.loads(json.dumps(latest["payload"]))
                    payload["instances"][o["key"]]["snooze"] = 0
                    self.store.mutate(dict(op=str(uuid.uuid4()), kind="calendar", id=t["id"], base=latest["rev"],
                                           deleted=False, payload=payload))
        self.deliver_pending(now_ts=now_ts)
        return created

    def valid_ddl_reminder(self, event, now_ts=None):
        # Old rows lack unambiguous identifiers and cannot safely be reconstructed.
        required = ("taskId", "instanceKey", "taskRevision", "instanceRevision", "triggerAt")
        if any(k not in event for k in required):
            return False
        now_ts = int(time.time() if now_ts is None else now_ts)
        trigger = event["triggerAt"]
        if not isinstance(trigger, int) or not now_ts - 86400 <= trigger <= now_ts:
            return False
        record = self.store.get("calendar", event["taskId"])
        if not record or record["deleted"]:
            return False
        task = record["payload"]
        key = event["instanceKey"]
        state = task.get("instances", {}).get(key, {})
        if task.get("revision", 0) != event["taskRevision"] or state.get("revision", 0) != event["instanceRevision"]:
            return False
        if task.get("repeat", "none") != "none":
            day = calendar_engine.parse_day(key)
            if not day or not calendar_engine.scheduled(task, day):
                return False
            nominal = calendar_engine.at(day, calendar_engine.start_of(task).time(), calendar_engine.task_zone(task))
        else:
            nominal = calendar_engine.parse_instant(task.get("due"), calendar_engine.task_zone(task))
        now = datetime.fromtimestamp(now_ts, tz=calendar_engine.task_zone(task))
        occurrence = calendar_engine.build_occurrence(task, key, nominal, now, calendar_engine.task_zone(task))
        due = occurrence["_due"]
        if occurrence["type"] != "ddl" or occurrence["done"] or occurrence["deleted"] or occurrence["paused"] or not due or int(due.timestamp()) != event["dueAt"]:
            return False
        if any(trigger >= w.get("from", 0) and (not w.get("to") or trigger < w["to"]) for w in task.get("pauseWindows", [])):
            return False
        kind = event.get("triggerKind")
        if kind == "snooze":
            return state.get("snoozeVersion", "") == event.get("snoozeVersion", "") and state.get("snooze", 0) in (0, trigger)
        if not task.get("remind", True) or state.get("snooze", 0):
            return False
        if kind == "due":
            return trigger == event["dueAt"]
        if kind != "advance":
            return False
        calendar_config = self.config().get("calendar", {})
        advances = calendar_config.get("advanceMinutesList")
        if advances is None:
            legacy = calendar_config.get("remindTime")
            seconds = int(legacy) if type(legacy) is int or (isinstance(legacy, str) and re.fullmatch(r"[0-9]{1,6}", legacy)) else 0
            advances = [min(seconds // 60, 10080)] if seconds >= 60 else []
        minutes = event.get("advanceMinutes")
        return minutes in advances and trigger == event["dueAt"] - minutes * 60

    def pending_reminders(self, *, channel="wecom", now_ts=None):
        return self.store.pending_reminders(channel=channel, validate=lambda event: self.valid_ddl_reminder(event, now_ts))

    def deliver_pending(self, now_ts=None):
        if not self.notifier:
            return
        for event in self.pending_reminders(now_ts=now_ts):
            try:
                result = self.notifier(event)
                if result is False:
                    continue
            except Exception as error:
                log_failure("reminder_delivery", error)
                continue
            self.store.mark_reminder_delivered(event["eventKey"], int(time.time()))

    def sync_holidays(self):
        if not self.holiday_sync:
            return
        try:
            with self.store.connect() as db:
                row = db.execute("SELECT payload FROM job_status WHERE key='holidays:sync'").fetchone()
            if row and time.time() - json.loads(row[0]).get("updated", 0) < 7 * 86400:
                return
            year, failed = datetime.now(ZoneInfo(calendar_engine.DEFAULT_TZ)).year, False
            for target in (year, year + 1):
                days = self.holiday_fetcher(target)
                if days:
                    self.store.save_holidays(target, days, "holiday-cn")
                else:
                    failed = True
            self.status("holidays:sync", "部分年份暂无数据" if failed else "")
        except Exception as error:
            log_failure("holiday_sync", error)

    def scan_daily_brief(self, now=None):
        cfg = self.store.get_agent_config()
        if not cfg.get("dailyBriefEnabled", True):
            return 0
        zone_name = self.config().get("calendar", {}).get("zone") or calendar_engine.DEFAULT_TZ
        zone = calendar_engine.zone_of(zone_name)
        now = now or datetime.now(zone)
        if now.tzinfo is None:
            now = now.replace(tzinfo=zone)
        else:
            now = now.astimezone(zone)
        hh, mm = validation.daily_brief_time(cfg["dailyBriefTime"])
        if (now.hour, now.minute) < (hh, mm):
            return 0
        today = now.strftime("%Y-%m-%d")
        event_key = f"daily_brief:{today}"
        if not self.store.claim_daily_brief(event_key, today, int(now.timestamp())):
            return 0
        svc = agent.AgentService(self.store)
        try:
            brief = svc.build_daily_brief(now=now)
            body = svc.render_daily_brief(brief)
            return int(self.store.finish_daily_brief(event_key, brief, body))
        except Exception:
            self.store.release_daily_brief(event_key)
            raise

    def tick(self):
        token = job_id.set(uuid.uuid4().hex)
        try:
            self._tick()
        finally:
            job_id.reset(token)

    def _tick(self):
        correlation = job_id.get()
        for step in (self.scan_reminders, self.scan_daily_brief, self.sync_holidays):
            try:
                step()
            except Exception as error:
                log_failure(step.__name__, error)
        config = self.config()
        value = config.get("mail", {}).get("pollingInterval", 5)
        interval = max(60, min(86400, value * 60)) if type(value) is int else 300
        futures = []
        def poll_one(account):
            key = "mail:" + account["address"]
            warning = ""
            try:
                # Drain a bounded number of batches; persisted cursor resumes the next tick.
                for _ in range(3):
                    if self.stop.is_set():
                        return
                    data = self.poll(account)
                    warning = (data or {}).get("warning", "")
                    with self.store.connect() as db:
                        row = db.execute("SELECT payload FROM mail_state WHERE address=?", (account["address"],)).fetchone()
                    if not row or not json.loads(row[0]).get("remaining", 0):
                        break
            except Exception as error:
                log_failure("mail_poll", error, correlation)
        if value != -1:
            for account in config.get("accounts", []):
                if self.stop.is_set():
                    break
                if not isinstance(account, dict) or not account.get("address"):
                    self.status("mail:invalid", "邮箱配置缺少 address")
                    continue
                key = "mail:" + account["address"]
                with self.store.connect() as db:
                    row = db.execute("SELECT payload FROM job_status WHERE key=?", (key,)).fetchone()
                    updated = json.loads(row[0]).get("updated", 0) if row else 0
                if time.time() - updated >= interval:
                    futures.append(self.pool.submit(poll_one, account))
        # Weather runs in its own scheduler lane while IMAP workers are active.
        for city in config.get("weather", {}).get("savedCities", []):
            if self.stop.is_set():
                break
            if not isinstance(city, dict) or not re.fullmatch(r"[0-9]{6}", str(city.get("code", ""))):
                self.status("weather:invalid", "城市配置缺少有效 code")
                continue
            try:
                self.weather(city["code"])
            except Exception as error:
                self.status("weather:" + city["code"], "天气任务失败")
                log_failure("weather", error)
        for future in futures:
            if self.stop.is_set():
                future.cancel()
            else:
                future.result()
        self.deliver_pending()

    def start(self):
        def run():
            while not self.stop.is_set():
                try:
                    self.tick()
                except Exception as error:
                    log_failure("scheduler_tick", error)
                self.stop.wait(30)
        self.thread = threading.Thread(target=run, name="ztl-jobs", daemon=True)
        self.thread.start()

    def close(self):
        self.stop.set()
        if self.thread:
            self.thread.join(timeout=18)
        self.pool.shutdown(wait=False, cancel_futures=True)
