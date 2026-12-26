import base64
import hashlib
import sqlite3
from datetime import date, datetime
from types import SimpleNamespace
from zoneinfo import ZoneInfo

import pytest
from fastapi.testclient import TestClient

from server import almanac, calendar_engine
from server.app import create_app
from server.store import Store, encode

TOKEN = "test-token-" * 5
SH = ZoneInfo("Asia/Shanghai")


def b64(size):
    return base64.b64encode(bytes(range(size))).decode()


def cipher(extra=b"secret"):
    return {"nonce": b64(12), "tag": b64(16), "cipher": base64.b64encode(extra).decode()}


def vault_meta(salt=None):
    return {"kdf": "PBKDF2-SHA256-600000", "salt": salt or b64(16), "verifier": cipher(b"verify")}


def vault_item(identity="s1", title="邮箱", body=b"pw"):
    return {"id": identity, "title": title, "cipher": cipher(body)}


def ddl(identity="d1", due="2030-11-05T10:00:00+08:00", **extra):
    return dict(id=identity, title="事务 " + identity, type="ddl", hasDue=True, due=due, repeat="none",
                zone="Asia/Shanghai") | extra


@pytest.fixture
def app(tmp_path):
    return create_app(tmp_path / "cloud.db", TOKEN, background=False,
                      wx_resolver=lambda code: code if code.startswith("dev:") else "test:" + code)


@pytest.fixture
def admin(app):
    with TestClient(app, headers={"Authorization": "Bearer " + TOKEN}) as client:
        yield client


def pair(app, admin, openid="dev:alice"):
    code = admin.post("/v1/devices/pair-code").json()["code"]
    with TestClient(app) as anonymous:
        return anonymous.post("/v1/devices/pair", json=dict(code=code, wxCode=openid))


def device_client(app, token):
    return TestClient(app, headers={"Authorization": "Bearer " + token})


# ------------------------------------------------------------------ migration
V2_SCHEMA = """
    CREATE TABLE meta(key TEXT PRIMARY KEY,value TEXT);
    CREATE TABLE objects(kind TEXT,id TEXT,rev INTEGER,payload TEXT,deleted INTEGER NOT NULL,PRIMARY KEY(kind,id));
    CREATE TABLE changes(rev INTEGER PRIMARY KEY AUTOINCREMENT,kind TEXT,id TEXT,payload TEXT,deleted INTEGER);
    CREATE TABLE receipts(op TEXT PRIMARY KEY,request TEXT,response TEXT);
    CREATE TABLE mail(address TEXT,id TEXT,payload TEXT,seen INTEGER DEFAULT 0,PRIMARY KEY(address,id));
    CREATE TABLE mail_state(address TEXT PRIMARY KEY,payload TEXT);
    CREATE TABLE job_status(key TEXT PRIMARY KEY,payload TEXT);
    CREATE TABLE weather(city TEXT PRIMARY KEY,payload TEXT);
"""


def test_v2_database_upgrades_in_place_with_backup(tmp_path):
    path = tmp_path / "v2.sqlite"
    db = sqlite3.connect(path)
    db.executescript(V2_SCHEMA)
    db.execute("INSERT INTO meta VALUES('dataset','old-dataset')")
    payload = encode(ddl("legacy"))
    db.execute("INSERT INTO objects VALUES('calendar','legacy',1,?,0)", (payload,))
    db.execute("INSERT INTO changes(kind,id,payload,deleted) VALUES('calendar','legacy',?,0)", (payload,))
    db.commit()
    db.close()
    store = Store(path)
    assert store.dataset == "old-dataset"
    assert store.get("calendar", "legacy")["payload"]["title"] == "事务 legacy"
    backup = sqlite3.connect(str(path) + ".v2-backup.sqlite")
    assert backup.execute("SELECT COUNT(*) FROM objects").fetchone()[0] == 1
    assert not backup.execute("SELECT name FROM sqlite_master WHERE name='vault_items'").fetchone()
    backup.close()
    with store.connect() as conn:
        assert conn.execute("SELECT value FROM meta WHERE key='schema_version'").fetchone()[0] == "3"
    Store(path)  # reopening never replaces the first backup


def test_migration_import_is_idempotent(app, admin):
    bundle = dict(
        vaultMeta=vault_meta(),
        vaultItems=[dict(vault_item(), createdAt=123)],
        desktopBookmarks=[dict(id="b1", kind=1, targetType="folder", target="D:\\资料", title="资料夹")],
        calendarItems=[ddl("c1")],
        notes=[dict(id="n1", kind=2, title="纸条", body="内容"), dict(id="w1", kind=1, targetType="website", target="https://example.test", title="站点")],
        mailFlags=[dict(address="a@example.test", uid="9", read=True, starred=False, hidden=False)],
    )
    first = admin.post("/v1/migration/import", json=bundle).json()["imported"]
    assert first["vaultItems"] == 1 and first["desktopBookmarks"] == 1 and first["calendarItems"] == 1 and first["notes"] == 2
    second = admin.post("/v1/migration/import", json=bundle).json()["imported"]
    assert not any(second.values())
    assert [i["title"] for i in admin.get("/v1/vault").json()["items"]] == ["邮箱"]
    notes = {n["id"]: n for n in admin.get("/v1/notes").json()["notes"]}
    assert notes["b1"]["desktopOnly"] is True and "n1" in notes and "w1" in notes
    assert admin.get("/v1/notes").json()["orders"]["1"] == ["b1", "w1"]
    other_salt = dict(bundle, vaultMeta=vault_meta(base64.b64encode(b"x" * 16).decode()))
    assert admin.post("/v1/migration/import", json=other_salt).status_code == 422


def test_file_bookmarks_still_rejected_without_desktop_marker(admin):
    bad = dict(id="f1", kind=1, targetType="file", target="C:/a.txt", title="文件")
    assert admin.post("/v1/notes", json=bad).status_code == 422
    assert admin.post("/v1/notes", json=dict(bad, desktopOnly=True)).status_code == 200


# ------------------------------------------------------------ calendar engine
NOW = "2030-11-05T10:01:00+08:00"


def make_recurring(admin, **extra):
    payload = ddl("daily", "2030-11-01T10:00:00+08:00", repeat="daily", instances={"2030-11-01": {"done": True}}, **extra)
    assert admin.post("/v1/calendar/items", json=payload).status_code == 200


def test_recurring_overdue_instances_stack_individually(admin):
    make_recurring(admin)
    agenda = admin.get("/v1/calendar/agenda", params=dict(at=NOW)).json()
    assert [o["key"] for o in agenda["overdue"]] == ["2030-11-02", "2030-11-03", "2030-11-04", "2030-11-05"]
    assert all(o["overdue"] and o["state"] == "已逾期" for o in agenda["overdue"])
    assert [o["key"] for o in agenda["upcoming"]] == ["2030-11-06"]
    assert agenda["summary"]["overdue"] == 4
    done = admin.post("/v1/calendar/occurrences/action", json=dict(itemId="daily", key="2030-11-03", action="complete"))
    assert done.status_code == 200
    again = admin.get("/v1/calendar/agenda", params=dict(at=NOW)).json()
    assert [o["key"] for o in again["overdue"]] == ["2030-11-02", "2030-11-04", "2030-11-05"]


def test_occurrence_actions(admin):
    make_recurring(admin)
    base = dict(itemId="daily")
    assert admin.post("/v1/calendar/occurrences/action", json=dict(base, key="2030-11-04", action="delete_occurrence")).status_code == 200
    assert admin.post("/v1/calendar/occurrences/action", json=dict(base, key="2030-11-04", action="complete")).status_code == 422
    moved = dict(base, key="2030-11-06", action="override", values={"due": "2030-11-07T08:00:00+08:00"})
    assert admin.post("/v1/calendar/occurrences/action", json=moved).status_code == 200
    window = admin.get("/v1/calendar/occurrences", params={"from": "2030-11-06", "to": "2030-11-07", "at": NOW}).json()["occurrences"]
    assert ("2030-11-07", "08:00") in {(o["date"], o["due"][11:16]) for o in window if o["key"] == "2030-11-06"}
    snooze = dict(base, key="2030-11-08", action="snooze", values={"minutes": 15})
    assert admin.post("/v1/calendar/occurrences/action", json=snooze).status_code == 200
    assert admin.post("/v1/calendar/occurrences/action", json=dict(base, key="2030-10-01", action="complete")).status_code == 422
    assert admin.get("/v1/calendar/agenda", params=dict(at=NOW)).json()["summary"]["overdue"] == 3


def test_finite_series_remaining_count():
    task = ddl("finite", "2030-11-01T10:00:00+08:00", repeat="daily", countLimited=True, countLimit=5)
    now = datetime(2030, 11, 3, 10, 1, tzinfo=SH)
    assert calendar_engine.remaining_count(task, now) == 2
    assert calendar_engine.last_date(task) == date(2030, 11, 5)
    assert not calendar_engine.scheduled(task, date(2030, 11, 6))


def test_template_history_splits_series():
    task = ddl("hist", "2030-11-01T10:00:00+08:00", repeat="daily", templateHistory=[
        {"from": "2030-11-01", "until": "2030-11-03T23:59:59+08:00", "fields": {"title": "旧标题", "due": "2030-11-01T09:00:00+08:00"}}])
    now = datetime(2030, 11, 1, 0, 0, tzinfo=SH)
    old = calendar_engine.build_occurrence(task, "2030-11-02", None, now, SH)
    new = calendar_engine.build_occurrence(task, "2030-11-05", None, now, SH)
    assert (old["title"], old["due"][11:16]) == ("旧标题", "09:00")
    assert (new["title"], new["due"][11:16]) == ("事务 hist", "10:00")


def test_label_keeps_calendar_date_in_other_timezones(admin):
    label = dict(id="l1", title="假期", type="label", hasDue=True, due="2030-11-05T00:00:00+08:00", repeat="none", zone="Asia/Shanghai")
    assert admin.post("/v1/calendar/items", json=label).status_code == 200
    items = admin.get("/v1/calendar/occurrences", params={"from": "2030-11-05", "to": "2030-11-05", "tz": "UTC", "at": NOW}).json()["occurrences"]
    assert [o["date"] for o in items] == ["2030-11-05"]
    assert admin.get("/v1/calendar/occurrences", params={"from": "2030-11-05", "to": "2030-11-05", "tz": "Nowhere/Bad"}).status_code == 422


def test_calendar_item_crud_and_validation(admin):
    assert admin.post("/v1/calendar/items", json=dict(ddl("bad"), repeat="weekly", weekdays=[])).status_code == 422
    created = admin.post("/v1/calendar/items", json=ddl("one")).json()
    assert created["payload"]["identity"] == "one/single"
    assert admin.post("/v1/calendar/items", json=ddl("one")).status_code == 409
    changed = admin.put("/v1/calendar/items/one", json={"title": "改名"}).json()
    assert changed["payload"]["title"] == "改名" and changed["payload"]["revision"] == 1
    assert admin.delete("/v1/calendar/items/one").status_code == 200
    assert admin.get("/v1/calendar/items").json()["items"] == []


# ------------------------------------------------------------------- almanac
def test_statutory_days_and_lunar_info():
    spring = almanac.day_info(date(2026, 2, 17))
    assert spring["statutory"]["badge"] == "休" and spring["subtitle"] == "春节"
    assert almanac.day_info(date(2026, 2, 14))["statutory"]["badge"] == "班"
    for day in range(1, 6):
        assert almanac.day_info(date(2026, 5, day))["statutory"]["badge"] == "休"
    assert almanac.day_info(date(2027, 2, 5))["statutory"]["badge"] == "休"
    assert almanac.day_info(date(2027, 2, 5))["subtitle"] == "除夕"
    assert almanac.day_info(date(2026, 12, 22))["solarTerm"] == "冬至"
    assert almanac.day_info(date(2026, 12, 20))["subtitle"] == "十二"


def test_remote_holiday_cache_overrides_builtin(admin, app):
    app.state.store.save_holidays(2026, {"2026-12-22": {"name": "测试日", "isOffDay": True}}, "test")
    days = admin.get("/v1/calendar/almanac", params={"from": "2026-12-22", "to": "2026-12-22"}).json()["days"]
    assert days[0]["statutory"] == {"name": "测试日", "isOffDay": True, "badge": "休"}
    assert admin.get("/v1/calendar/almanac", params={"from": "2026-01-01", "to": "2028-01-01"}).status_code == 422
    parsed = almanac.parse_holiday_cn({"days": [{"date": "2030-01-01", "name": "元旦", "isOffDay": True}]})
    assert parsed == {"2030-01-01": {"name": "元旦", "isOffDay": True}}
    assert almanac.fetch_year_holidays(2030, http_get=lambda *a, **k: (_ for _ in ()).throw(OSError())) is None


# --------------------------------------------------------------------- vault
def test_vault_crud_conflicts_and_rekey(admin):
    assert admin.put("/v1/vault/meta", json=dict(meta=vault_meta(), base=0)).json()["ok"]
    assert admin.post("/v1/vault/items", json=dict(item=vault_item(), op="o1")).json()["ok"]
    assert admin.post("/v1/vault/items", json=dict(item=vault_item(), op="o1")).json()["ok"]  # replay
    assert admin.post("/v1/vault/items", json=dict(item=vault_item(title="其他"), op="o1")).status_code == 422
    rev = admin.get("/v1/vault").json()["items"][0]["rev"]
    stale = admin.put("/v1/vault/items/s1", json=dict(item=vault_item(title="新"), base=rev - 1)).json()
    assert not stale["ok"] and stale["conflict"]["id"] == "s1"
    assert admin.put("/v1/vault/items/s1", json=dict(item=vault_item(title="新"), base=rev)).json()["ok"]
    bad = vault_item("s2")
    bad["cipher"]["nonce"] = b64(8)
    assert admin.post("/v1/vault/items", json=dict(item=bad)).status_code == 422
    new_salt = base64.b64encode(b"y" * 16).decode()
    assert admin.put("/v1/vault/meta", json=dict(meta=vault_meta(new_salt))).status_code == 422
    rekeyed = admin.put("/v1/vault/meta", json=dict(meta=vault_meta(new_salt), items=[vault_item("s1", "新", b"new")]))
    assert rekeyed.json()["ok"]
    state = admin.get("/v1/vault").json()
    assert state["meta"]["salt"] == new_salt and state["items"][0]["cipher"]["cipher"] == base64.b64encode(b"new").decode()
    assert admin.delete("/v1/vault/items/s1").json()["deleted"]
    assert admin.get("/v1/vault").json()["items"] == []


# ------------------------------------------------------- pairing and devices
SETTINGS = dict(weather=dict(savedCities=[], currentCityIndex=-1), mail=dict(pollingInterval=5), calendar=dict(),
                noteTags=[], weatherKey="amap-secret-key",
                accounts=[dict(name="主邮箱", address="me@example.test", server="imap.example.test", port="993", code="imap-secret-code")])


def test_pairing_privileges_and_relogin(app, admin):
    assert admin.post("/v1/mutate", json=dict(op="s", kind="settings", id="shared", base=0, payload=SETTINGS)).json()["ok"]
    admin.post("/v1/notes", json=dict(id="plain", kind=2, title="纸条", body="x"))
    admin.post("/v1/notes", json=dict(id="local", kind=1, targetType="folder", target="D:/x", title="本机", desktopOnly=True))
    with TestClient(app) as anonymous:
        assert anonymous.post("/v1/devices/pair", json=dict(code="000000", wxCode="dev:alice")).status_code == 401
        assert anonymous.get("/health").status_code == 401
    paired = pair(app, admin).json()
    assert len(paired["token"]) > 30
    with device_client(app, paired["token"]) as device:
        assert device.get("/v1/calendar/agenda").status_code == 200
        assert device.get("/v1/vault").status_code == 200
        ids = [n["id"] for n in device.get("/v1/notes").json()["notes"]]
        assert ids == ["plain"]
        assert {n["id"] for n in admin.get("/v1/notes").json()["notes"]} == {"plain", "local"}
        public = device.get("/v1/settings/public")
        assert public.status_code == 200
        assert "amap-secret-key" not in public.text and "imap-secret-code" not in public.text
        assert public.json()["accounts"] == [dict(name="主邮箱", address="me@example.test")]
        assert device.get("/v1/changes").status_code == 403
        assert device.get("/v1/devices").status_code == 403
        assert device.post("/v1/devices/pair-code").status_code == 403
        assert device.post("/v1/mutate", json=dict(op="s2", kind="settings", id="shared", base=1, payload=SETTINGS)).status_code == 403
        assert pair(app, admin, "dev:bob").status_code == 409
        with TestClient(app) as anon:
            again = anon.post("/v1/devices/relogin", json=dict(wxCode="dev:alice")).json()
        assert device.get("/v1/vault").status_code == 401  # old token rotated away
    with device_client(app, again["token"]) as fresh:
        assert fresh.get("/v1/vault").status_code == 200
    with TestClient(app) as anon:
        assert anon.post("/v1/devices/relogin", json=dict(wxCode="dev:bob")).status_code == 401
        code = admin.post("/v1/devices/pair-code").json()["code"]
        used = anon.post("/v1/devices/pair", json=dict(code=code, wxCode="dev:alice"))
        assert used.status_code == 200
        assert anon.post("/v1/devices/pair", json=dict(code=code, wxCode="dev:alice")).status_code == 401
    assert admin.delete(f"/v1/devices/{paired['deviceId']}").json()["ok"]
    with device_client(app, used.json()["token"]) as revoked:
        assert revoked.get("/v1/vault").status_code == 401
    with TestClient(app) as anon:
        assert anon.post("/v1/devices/relogin", json=dict(wxCode="dev:alice")).status_code == 401


# ----------------------------------------------------- mute rules and reminders
def test_muted_senders_do_not_notify_or_count_unread(app, admin):
    store, jobs = app.state.store, app.state.jobs
    assert admin.post("/v1/mail/mutes", json=dict(pattern="@Ads.Example")).json()["kind"] == "domain"
    assert admin.post("/v1/mail/mutes", json=dict(pattern="Spam@Other.test")).json()["pattern"] == "spam@other.test"
    assert admin.post("/v1/mail/mutes", json=dict(pattern="no-domain")).status_code == 422
    messages = [dict(id="7:1", subject="广告", date=1, **{"from": "促销 <promo@mail.ads.example>"}),
                dict(id="7:2", subject="垃圾", date=2, **{"from": "spam@other.test"}),
                dict(id="7:3", subject="你好", date=3, **{"from": "朋友 <friend@good.test>"})]
    jobs.save_mail("me@example.test", dict(messages=messages), True)
    events = admin.get("/v1/reminders/pending").json()["events"]
    assert [e["title"] for e in events if e["kind"] == "mail"] == ["你好"]
    listing = admin.get("/v1/mail/messages").json()
    assert listing["unreadCount"] == 1 and {m["subject"]: m["muted"] for m in listing["messages"]} == {"广告": True, "垃圾": True, "你好": False}
    assert [m["subject"] for m in admin.get("/v1/mail/messages", params=dict(includeMuted=False)).json()["messages"]] == ["你好"]
    uid = hashlib.sha256(b"me@example.test\x003").hexdigest()
    assert store.mutate(dict(op="f", kind="mailflag", id=uid, base=0, deleted=False,
                             payload=dict(address="me@example.test", uid="3", read=False, starred=True, hidden=False)))["ok"] is True
    assert [m["subject"] for m in admin.get("/v1/mail/messages", params=dict(category="starred")).json()["messages"]] == ["你好"]
    assert admin.delete("/v1/mail/mutes", params=dict(pattern="@ads.example")).json()["ok"]
    jobs.save_mail("me@example.test", dict(messages=[dict(id="7:4", subject="新广告", date=4, **{"from": "x@ads.example"})]), True)
    assert "新广告" in [e["title"] for e in admin.get("/v1/reminders/pending").json()["events"]]


def put_settings(store, **calendar):
    store.mutate(dict(op="settings", kind="settings", id="shared", base=0, deleted=False,
                      payload=dict(SETTINGS, calendar=calendar)))


def put_task(store, payload):
    store.mutate(dict(op="task-" + payload["id"], kind="calendar", id=payload["id"], base=0, deleted=False, payload=payload))


def test_reminder_channels_deliver_each_point_at_night(app, admin, monkeypatch):
    store, jobs = app.state.store, app.state.jobs
    wecom = app.state.wecom
    pending = "/v1/reminders/pending"
    sent = []
    monkeypatch.setattr(wecom, "is_push_enabled", lambda: True)
    monkeypatch.setattr(wecom, "send_text", sent.append)
    settings = dict(SETTINGS, calendar=dict(advanceMinutesList=[60, 15], quietStart=23, quietEnd=7))
    request = dict(op="settings", kind="settings", id="shared", base=0, deleted=False, payload=settings)
    assert admin.post("/v1/mutate", json=request).json()["ok"]
    assert admin.get("/v1/settings/public").json()["calendar"]["advanceMinutesList"] == [60, 15]
    for invalid in ([15, 15], [True], [0], [10081], [15.5], "15"):
        request["payload"]["calendar"]["advanceMinutesList"] = invalid
        assert admin.post("/v1/mutate", json=request).status_code == 422
    for name in ("甲", "乙"):
        put_task(store, ddl(name, "2030-11-05T02:00:00+08:00", remind=True, advanceMinutes=5))
    due = int(datetime(2030, 11, 5, 2, 0, tzinfo=SH).timestamp())
    monkeypatch.setattr("server.jobs.time", SimpleNamespace(time=lambda: due))
    assert jobs.scan_reminders(due - 3601) == []
    for minutes in (60, 15):
        events = jobs.scan_reminders(due - minutes * 60)
        assert len(events) == 2
        assert {e["advanceMinutes"] for e in events} == {minutes}
        assert {e["title"] for e in events} == {"事务 甲", "事务 乙"}
        assert {e["dueAt"] for e in events} == {due}
        assert {e["timezone"] for e in events} == {"Asia/Shanghai"}
        assert {e["triggerKind"] for e in events} == {"advance"}
        assert jobs.scan_reminders(due - minutes * 60 + 1) == []
    assert set(sent) == {
        f"事务 {name}\n截止时间：2030-11-05 02:00\n提前 {minutes} 分钟提醒"
        for name in ("甲", "乙") for minutes in (60, 15)
    }
    assert len(sent) == 4
    assert admin.get(pending).json()["events"] == []
    desktop = admin.get(pending, params={"channel": "desktop"}).json()["events"]
    assert len({e["eventKey"] for e in desktop}) == 4
    assert len(desktop) == 4
    device = device_client(app, pair(app, admin).json()["token"])
    assert device.get(pending, params={"channel": "desktop"}).status_code == 403
    assert device.post("/v1/reminders/ack", json={"eventKey": desktop[0]["eventKey"]}).status_code == 403
    # Desktop reconnects after WeCom delivery. Retrying an acknowledgement is harmless.
    for event in desktop:
        for _ in range(2):
            assert admin.post("/v1/reminders/ack", json={"eventKey": event["eventKey"]}).json() == {"ok": True}
    assert admin.get(pending, params={"channel": "desktop"}).json()["events"] == []
    assert admin.post("/v1/reminders/ack", json={"eventKey": "unknown"}).status_code == 404

    # Desktop delivery leaves the independent WeCom queue intact.
    jobs.notifier = None
    at_deadline = jobs.scan_reminders(due)
    assert len(at_deadline) == 2
    for event in at_deadline:
        assert event["triggerKind"] == "due"
        assert "advanceMinutes" not in event
        assert admin.post("/v1/reminders/ack", json={"eventKey": event["eventKey"]}).status_code == 200
    assert {e["eventKey"] for e in admin.get(pending).json()["events"]} == {e["eventKey"] for e in at_deadline}


def test_reminder_advance_snooze_and_notifier(app):
    store, jobs = app.state.store, app.state.jobs
    sent = []
    jobs.notifier = sent.append
    put_settings(store, advanceMinutesList=[30])
    put_task(store, ddl("later", "2030-11-05T12:20:00+08:00", remind=True, advanceMinutes=30, createdAt=1))
    noon = int(datetime(2030, 11, 5, 12, 0, tzinfo=SH).timestamp())
    assert jobs.scan_reminders(noon - 3600) == []
    assert len(jobs.scan_reminders(noon)) == 1
    assert [e["title"] for e in sent] == ["事务 later"] and store.pending_reminders() == []
    assert jobs.scan_reminders(noon + 60) == []
    put_task(store, ddl("nap", "2030-11-05T09:00:00+08:00", remind=False, createdAt=2,
                        instances={"2030-11-05T09:00:00+08:00": {"snooze": noon - 30, "snoozeVersion": "v1"}}))
    woke = jobs.scan_reminders(noon)
    assert [e["title"] for e in woke] == ["事务 nap"]
    assert [e["triggerKind"] for e in woke] == ["snooze"]
    assert sent[-1]["eventKey"] == woke[0]["eventKey"]
    assert len(sent) == 2
    assert store.get("calendar", "nap")["payload"]["instances"]["2030-11-05T09:00:00+08:00"]["snooze"] == 0


def test_empty_advance_list_keeps_due_reminders(app):
    store, jobs = app.state.store, app.state.jobs
    put_settings(store, advanceMinutesList=[], remindTime="3600")
    put_task(store, ddl("due-only", advanceMinutes=30))
    due = int(datetime(2030, 11, 5, 10, tzinfo=SH).timestamp())
    assert jobs.scan_reminders(due - 600) == []
    assert [event["triggerKind"] for event in jobs.scan_reminders(due)] == ["due"]


def test_reminder_schema_upgrades_preserving_legacy_wecom_queue(tmp_path):
    path = tmp_path / "legacy-reminders.sqlite"
    db = sqlite3.connect(path)
    try:
        db.executescript("""
            CREATE TABLE reminder_events(event_key TEXT PRIMARY KEY,kind TEXT NOT NULL,target_id TEXT NOT NULL,
                title TEXT NOT NULL DEFAULT '',body TEXT NOT NULL DEFAULT '',created_at INTEGER NOT NULL,
                delivered_at INTEGER NOT NULL DEFAULT 0,status TEXT NOT NULL DEFAULT 'pending');
            INSERT INTO reminder_events(event_key,kind,target_id,title,body,created_at)
            VALUES('ddl:legacy/1/0/advance','ddl','legacy','旧 DDL','旧版提醒内容',1);
        """)
    finally:
        db.close()
    store = Store(path)
    assert store.pending_reminders()[0]["body"] == "旧版提醒内容"
    assert store.pending_reminders(channel="desktop") == []


def test_health_reports_v3_capabilities(admin):
    health = admin.get("/health").json()
    assert health["protocol"] == 1 and health["schemaVersion"] == 3 and "calendar-engine" in health["capabilities"]
