import datetime as dt
import json
from fastapi.testclient import TestClient

from server.agent import AgentService
from server.app import CAPABILITIES, create_app
from server.jobs import Jobs
from server.store import Store


def test_agent_pending_action_confirm_and_cancel(tmp_path):
    store = Store(tmp_path / "ztl.sqlite")
    store.save_agent_config({"apiKey": "sk-test-1234", "model": "deepseek-chat"})

    responses = [
        json.dumps({
            "reply": "好的，已为您准备好创建纸条，请确认。",
            "action": "create_note",
            "params": {"kind": 2, "title": "提交 Phase 4 报告", "body": "整理测试结果"},
            "summary": "创建纸条：提交 Phase 4 报告",
        }),
        json.dumps({
            "reply": "已为您准备好创建日程。",
            "action": "create_calendar",
            "params": {"title": "项目评审", "type": "ddl", "due": "2026-12-12T15:00:00"},
            "summary": "创建日程：项目评审",
        }),
        json.dumps({
            "reply": "已为您准备好静音该发件人。",
            "action": "mute_sender",
            "params": {"pattern": "ads@example.com", "kind": "email"},
            "summary": "静音发件人：ads@example.com",
        }),
        json.dumps({
            "reply": "好的，已为您准备好创建纸条，请确认。",
            "action": "create_note",
            "params": {"kind": 2, "title": "取消测试"},
            "summary": "创建纸条：取消测试",
        }),
    ]

    def fake_chat(api_key, model, messages, json_mode=True):
        return responses.pop(0)

    svc = AgentService(store, chat_caller=fake_chat)

    # 1. create_note (kind=2) + order update
    res = svc.chat("帮我记个纸条：提交 Phase 4 报告")
    assert res["pendingAction"] is not None
    action_id = res["pendingAction"]["id"]
    assert res["pendingAction"]["status"] == "pending"
    assert len(store.list_objects("note")) == 0

    confirmed = svc.confirm_action(action_id)
    assert confirmed["status"] == "confirmed"
    notes = store.list_objects("note")
    assert len(notes) == 1
    assert notes[0]["payload"]["title"] == "提交 Phase 4 报告"
    order_rec = store.get("order", "2")
    assert order_rec is not None
    assert notes[0]["id"] in order_rec["payload"]["ids"]

    # 2. create_calendar (ddl)
    res_cal = svc.chat("明天下午3点项目评审")
    assert res_cal["pendingAction"] is not None
    svc.confirm_action(res_cal["pendingAction"]["id"])
    cals = store.list_objects("calendar")
    assert len(cals) == 1
    assert cals[0]["payload"]["title"] == "项目评审"

    # 3. mute_sender
    res_mute = svc.chat("静音 ads@example.com")
    assert res_mute["pendingAction"] is not None
    svc.confirm_action(res_mute["pendingAction"]["id"])
    assert any(m["pattern"] == "ads@example.com" for m in store.list_mutes())

    # 4. cancel flow
    res_cancel = svc.chat("再来一个")
    cancelled = svc.cancel_action(res_cancel["pendingAction"]["id"])
    assert cancelled["status"] == "cancelled"
    assert len(store.list_objects("note")) == 1


def test_agent_invalid_params_polite_fallback(tmp_path):
    store = Store(tmp_path / "ztl.sqlite")
    store.save_agent_config({"apiKey": "sk-test-1234"})

    def fake_chat(api_key, model, messages, json_mode=True):
        return json.dumps({
            "reply": "创建日程",
            "action": "create_calendar",
            "params": {"title": "", "type": "ddl"},
            "summary": "",
        })

    svc = AgentService(store, chat_caller=fake_chat)
    res = svc.chat("帮我建个日程")
    assert res["pendingAction"] is None
    assert "标题" in res["assistantMessage"]["content"]


def test_agent_web_search(tmp_path):
    store = Store(tmp_path / "ztl.sqlite")
    store.save_agent_config({"apiKey": "sk-test-1234", "webSearchEnabled": True})
    calls = []

    def fake_chat(api_key, model, messages, json_mode=True):
        if json_mode:
            return json.dumps({"reply": "", "action": "web_search", "params": {"query": "DeepSeek API"}, "summary": ""})
        calls.append("synth")
        return "这是联网搜索后的总结。"

    def fake_search(api_key, query, count=5):
        calls.append(("search", query))
        return [{"title": "DeepSeek Docs", "url": "https://api-docs.deepseek.com", "snippet": "Official docs"}]

    svc = AgentService(store, chat_caller=fake_chat, search_caller=fake_search)
    res = svc.chat("帮我搜一下 DeepSeek API")
    assert res["pendingAction"] is None
    assert "总结" in res["assistantMessage"]["content"]
    assert ("search", "DeepSeek API") in calls
    assert "synth" in calls


def test_daily_brief_job_once_per_day(tmp_path):
    store = Store(tmp_path / "ztl.sqlite")
    store.save_agent_config({"dailyBriefEnabled": True, "dailyBriefTime": "08:30"})
    store.save_agent_config({"apiKey": "sk-test"})
    jobs = Jobs(store, holiday_sync=False)
    morning = dt.datetime(2026, 12, 11, 8, 35)
    assert jobs.scan_daily_brief(now=morning) == 1
    assert jobs.scan_daily_brief(now=morning) == 0
    events = store.pending_reminders()
    assert any(e["kind"] == "daily_brief" for e in events)


def test_daily_brief_generation_is_claimed_once_and_only_includes_today_ddl(tmp_path, monkeypatch):
    store = Store(tmp_path / "brief-once.sqlite")
    store.save_agent_config({"dailyBriefEnabled": True, "dailyBriefTime": "08:30", "apiKey": "sk-test"})
    now = dt.datetime(2026, 12, 11, 8, 35)
    store.mutate({"op": "today", "kind": "calendar", "id": "today", "base": 0, "deleted": False,
                  "payload": {"id": "today", "title": "今日DDL", "type": "ddl", "repeat": "none", "hasDue": True,
                              "due": "2026-12-11T12:00:00+08:00", "done": False}})
    store.mutate({"op": "tomorrow", "kind": "calendar", "id": "tomorrow", "base": 0, "deleted": False,
                  "payload": {"id": "tomorrow", "title": "明日DDL", "type": "ddl", "repeat": "none", "hasDue": True,
                              "due": "2026-12-12T12:00:00+08:00", "done": False}})
    store.mutate({"op": "note", "kind": "note", "id": "note", "base": 0, "deleted": False,
                  "payload": {"id": "note", "kind": 2, "title": "秘密纸条", "body": "private"}})
    jobs = Jobs(store, holiday_sync=False)
    assert jobs.scan_daily_brief(now=now) == 1
    assert jobs.scan_daily_brief(now=now) == 0
    messages = store.list_chat_messages()
    assert len(messages) == 1
    assert messages[0]["brief"]["ddl"]["total"] == 1
    assert "今日DDL" not in messages[0]["content"]
    assert "明日DDL" not in messages[0]["content"]
    assert "秘密纸条" not in messages[0]["content"]


def test_agent_api_routes(tmp_path):
    assert "agent" in CAPABILITIES
    app = create_app(path=tmp_path / "api.sqlite", token="tok-secret", background=False)
    client = TestClient(app)
    headers = {"Authorization": "Bearer tok-secret"}

    r = client.put("/v1/agent/config", json={"apiKey": "sk-abcdef1234", "dailyBriefTime": "09:00"}, headers=headers)
    assert r.status_code == 200
    assert r.json()["hasApiKey"] is True
    assert r.json()["apiKey"] == "***1234"

    r2 = client.post("/v1/agent/daily-brief", headers=headers)
    assert r2.status_code == 200
    assert "每日简报" in r2.json()["content"]
    assert r2.json()["brief"] == r2.json()["message"]["brief"]

    r3 = client.get("/v1/agent/history", headers=headers)
    assert r3.status_code == 200
    assert isinstance(r3.json()["messages"], list)


def test_agent_api_exposes_latest_pending_action_for_recovery(tmp_path):
    app = create_app(path=tmp_path / "pending-api.sqlite", token="pending-token", background=False)
    service = AgentService(app.state.store)
    action, error = service.prepare_action(
        "create_note", {"kind": 2, "title": "恢复操作", "body": "网络可恢复"}, "创建纸条"
    )
    assert error is None and action
    response = TestClient(app, headers={"Authorization": "Bearer pending-token"}).get("/v1/agent/actions/pending")
    assert response.status_code == 200
    assert response.json()["pendingAction"]["id"] == action["id"]


def test_help_uses_capabilities_without_key_and_preserves_pending(tmp_path):
    store = Store(tmp_path / "help.sqlite")
    pending = store.create_pending_action("create_note", {"title": "已有"}, "已有操作")
    def unexpected(*args, **kwargs):
        raise AssertionError("help must not call upstream")
    svc = AgentService(store, chat_caller=unexpected, search_caller=unexpected)
    admin = svc.chat("  帮助  ")
    device = svc.chat_readonly("帮助")
    assert admin["pendingAction"] is None and device["pendingAction"] is None
    assert store.get_latest_pending_action()["id"] == pending["id"]
    assert "创建纸条" in admin["assistantMessage"]["content"]
    assert "创建纸条" not in device["assistantMessage"]["content"]
    assert "只" in device["assistantMessage"]["content"]
    assert "联网搜索" in device["assistantMessage"]["content"]
    assert "联网查一下今天的科技新闻" in svc.capabilities(False)["examples"]
    store.save_agent_config({"webSearchEnabled": False})
    assert "已关闭" in svc.chat("帮助")["assistantMessage"]["content"]
    assert "联网查一下今天的科技新闻" not in svc.capabilities(False)["examples"]
    assert [m["role"] for m in store.list_chat_messages(limit=10)] == ["user", "assistant"] * 3
    import pytest
    with pytest.raises(ValueError, match="API Key"):
        svc.chat("请帮助我查询日程")
