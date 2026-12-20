from datetime import datetime, timedelta
from concurrent.futures import ThreadPoolExecutor
from threading import Barrier
from zoneinfo import ZoneInfo

from fastapi.testclient import TestClient

from server.agent import AgentService
from server.app import create_app


def test_confirmed_agent_records_keep_canonical_ids_across_api_reads(tmp_path):
    token = "agent-contract-token-" + "x" * 32
    app = create_app(path=tmp_path / "agent-contract.sqlite", token=token, background=False)
    service = AgentService(app.state.store)
    note_action, error = service.prepare_action(
        "create_note", {"kind": 2, "title": "确认后的纸条", "body": "能被客户端读取"}, "创建纸条"
    )
    assert error is None and note_action
    service.confirm_action(note_action["id"])
    note_id = app.state.store.list_objects("note")[0]["id"]

    due = (datetime.now(ZoneInfo("Asia/Shanghai")) + timedelta(days=1)).isoformat()
    calendar_action, error = service.prepare_action(
        "create_calendar", {"title": "确认后的日程", "type": "ddl", "due": due}, "创建日程"
    )
    assert error is None and calendar_action
    service.confirm_action(calendar_action["id"])
    calendar_id = app.state.store.list_objects("calendar")[0]["id"]

    with TestClient(app, headers={"Authorization": "Bearer " + token}) as client:
        notes = client.get("/v1/notes")
        calendar_items = client.get("/v1/calendar/items")
        agenda = client.get("/v1/calendar/agenda").json()

    assert notes.status_code == 200
    note = next(item for item in notes.json()["notes"] if item["title"] == "确认后的纸条")
    assert note["id"] == note_id
    assert note_id in notes.json()["orders"]["2"]
    calendar = next(item for item in calendar_items.json()["items"] if item["title"] == "确认后的日程")
    assert calendar["id"] == calendar_id
    occurrence = next(item for item in agenda["upcoming"] if item["title"] == "确认后的日程")
    assert occurrence["taskId"] == calendar_id


def test_concurrent_confirmation_executes_action_once(tmp_path):
    app = create_app(path=tmp_path / "agent-concurrent.sqlite", token="token", background=False)
    store = app.state.store
    service = AgentService(store)
    action, error = service.prepare_action(
        "create_note", {"kind": 2, "title": "并发确认", "body": "只能执行一次"}, "创建纸条"
    )
    assert error is None and action
    action_id = action["id"]

    barrier = Barrier(2)
    original_get = store.get_pending_action

    def synchronized_get(identity):
        result = original_get(identity)
        if identity == action_id and result and result["status"] == "pending":
            barrier.wait(timeout=5)
        return result

    store.get_pending_action = synchronized_get
    def confirm_once(identity):
        try:
            return service.confirm_action(identity)["status"]
        except ValueError:
            return "rejected"

    with ThreadPoolExecutor(max_workers=2) as pool:
        results = list(pool.map(confirm_once, [action_id, action_id]))

    assert results.count("confirmed") == 1
    assert results.count("rejected") == 1
    assert len(store.list_objects("note")) == 1
    assert store.get_pending_action(action_id)["status"] == "confirmed"


def test_confirmation_rolls_back_note_when_order_write_fails(tmp_path, monkeypatch):
    app = create_app(path=tmp_path / "agent-rollback.sqlite", token="token", background=False)
    store = app.state.store
    service = AgentService(store)
    action, error = service.prepare_action(
        "create_note", {"kind": 2, "title": "回滚确认", "body": "保持待确认"}, "创建纸条"
    )
    assert error is None and action
    original_put = store._put

    def fail_order_write(db, kind, identity, payload, deleted=False):
        if kind == "order":
            raise RuntimeError("simulated order write failure")
        return original_put(db, kind, identity, payload, deleted)

    monkeypatch.setattr(store, "_put", fail_order_write)
    try:
        service.confirm_action(action["id"])
    except RuntimeError:
        pass
    else:
        raise AssertionError("expected simulated order write failure")

    assert store.list_objects("note") == []
    assert store.get_pending_action(action["id"])["status"] == "pending"
