import datetime as dt
from server.agent import AgentService
from server.jobs import Jobs
from server.store import Store, encode


def test_brief_snapshot_and_job_are_shared(tmp_path):
    store = Store(tmp_path / 'brief.sqlite')
    now = dt.datetime(2026, 12, 11, 8, 35)
    for name, due, done in [('done', '2026-12-11T10:00:00+08:00', True), ('open', '2026-12-11T11:00:00+08:00', False), ('old', '2026-12-10T11:00:00+08:00', False)]:
        payload = {'id': name, 'title': name, 'type': 'ddl', 'repeat': 'none', 'hasDue': True, 'due': due,
                   'instances': {due: {'done': done}}}
        store.mutate({'op': name, 'kind': 'calendar', 'id': name, 'base': 0, 'deleted': False, 'payload': payload})
    svc = AgentService(store)
    brief = svc.build_daily_brief(now)
    assert brief['ddl'] == {'total': 2, 'unfinished': 1, 'overdueBeforeToday': 1}
    assert brief['weather'] == '天气不可用'
    msg = store.save_daily_brief(brief, svc.render_daily_brief(brief))
    jobs = Jobs(store, holiday_sync=False)
    assert jobs.scan_daily_brief(now) == 1
    assert jobs.scan_daily_brief(now) == 0
    assert store.list_chat_messages() == [msg]
    assert store.pending_reminders()[0]['body'] == msg['content']
    store.clear_chat_messages('device')
    assert not store.list_chat_messages(device_id='device')
    assert store.save_daily_brief(brief, 'changed', 'device') == msg
    assert store.list_chat_messages(device_id='device') == [msg]


def test_brief_time_validation_fallback_and_calendar_zone(tmp_path):
    from fastapi.testclient import TestClient
    from server.app import create_app

    app = create_app(path=tmp_path / "time.sqlite", token="test-token", background=False)
    store = app.state.store
    client = TestClient(app)
    headers = {"Authorization": "Bearer test-token"}
    assert client.get("/v1/agent/config", headers=headers).json()["dailyBriefTime"] == "08:00"
    assert client.put("/v1/agent/config", headers=headers, json={"dailyBriefTime": "08:30"}).status_code == 200
    for value in (None, 830, "8:30", "24:00", "12:60", "bad"):
        response = client.put("/v1/agent/config", headers=headers, json={"dailyBriefTime": value, "model": "changed"})
        assert response.status_code == 422
        assert "dailyBriefTime" in response.json()["detail"]
        config = client.get("/v1/agent/config", headers=headers).json()
        assert config["dailyBriefTime"] == "08:30" and config["model"] != "changed"
    with store.connect() as db:
        db.execute("INSERT OR REPLACE INTO meta VALUES('agent_config',?)", (store.credentials.dumps({"dailyBriefTime": "25:00"}),))
    config = client.get("/v1/agent/config", headers=headers).json()
    assert config["dailyBriefTime"] == "08:00" and config["dailyBriefTimeWarning"]
    store.mutate({"op": "settings", "kind": "settings", "id": "shared", "base": 0, "deleted": False,
                  "payload": {"calendar": {"zone": "America/New_York"}}})
    jobs = Jobs(store, holiday_sync=False)
    assert jobs.scan_daily_brief(dt.datetime(2026, 12, 11, 12, 59, tzinfo=dt.timezone.utc)) == 0
    assert jobs.scan_daily_brief(dt.datetime(2026, 12, 11, 13, 0, tzinfo=dt.timezone.utc)) == 1
    assert store.list_chat_messages()[0]["brief"]["date"] == "2026-12-11"
    saved = client.put("/v1/agent/config", headers=headers, json={"dailyBriefTime": "00:00"}).json()
    assert saved["dailyBriefTime"] == "00:00" and "dailyBriefTimeWarning" not in saved
