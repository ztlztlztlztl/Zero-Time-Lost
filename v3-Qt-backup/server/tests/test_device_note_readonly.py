import json

from fastapi.testclient import TestClient

from server.agent import AgentService
from server.app import create_app


def _paired_app(tmp_path, monkeypatch=None):
    app = create_app(
        path=tmp_path / "readonly.sqlite",
        token="readonly-admin-token",
        background=False,
        wx_resolver=lambda code: "test:" + code,
    )
    client = TestClient(app)
    admin = {"Authorization": "Bearer readonly-admin-token"}
    pair_code = client.post("/v1/devices/pair-code", headers=admin).json()["code"]
    paired = client.post(
        "/v1/devices/pair",
        json={"code": pair_code, "wxCode": "readonly-device", "name": "测试设备"},
    )
    assert paired.status_code == 200
    device = {"Authorization": "Bearer " + paired.json()["token"]}
    return app, client, admin, device


def test_device_cannot_write_note_order_or_vault_but_admin_can(tmp_path):
    _, client, admin, device = _paired_app(tmp_path)

    note = {"id": "note-1", "kind": 2, "title": "纸条", "body": "内容"}
    assert client.post("/v1/notes", json=note, headers=admin).status_code == 200
    assert client.get("/v1/notes", headers=device).status_code == 200

    assert client.post("/v1/notes", json={**note, "id": "note-2"}, headers=device).status_code == 403
    assert client.put("/v1/notes/order/2", json={"ids": ["note-1"]}, headers=device).status_code == 403
    assert client.put("/v1/notes/note-1", json={"body": "改写"}, headers=device).status_code == 403
    assert client.delete("/v1/notes/note-1", headers=device).status_code == 403

    for kind in ("note", "order"):
        response = client.post(
            "/v1/mutate",
            json={"op": "device-write", "kind": kind, "id": "note-1" if kind == "note" else "2", "base": 0,
                  "deleted": False, "payload": {"id": "note-1", "kind": 2, "title": "绕过"} if kind == "note" else {"ids": ["note-1"]}},
            headers=device,
        )
        assert response.status_code == 403, (kind, response.text)

    vault_item = {
        "id": "secret-1", "title": "秘密",
        "cipher": {"nonce": "AAAAAAAAAAAAAAAA", "tag": "AAAAAAAAAAAAAAAAAAAAAA==", "cipher": "AA=="},
    }
    assert client.post("/v1/vault/items", json={"item": vault_item}, headers=device).status_code == 403
    assert client.put("/v1/vault/items/secret-1", json={"item": vault_item, "base": 0}, headers=device).status_code == 403
    assert client.delete("/v1/vault/items/secret-1", headers=device).status_code == 403
    assert client.put("/v1/vault/meta", json={"meta": {}, "base": 0}, headers=device).status_code == 403

    # The desktop owner keeps the existing write paths.
    assert client.put("/v1/notes/note-1", json={"body": "桌面更新"}, headers=admin).status_code == 200
    meta = {"kdf": "PBKDF2-SHA256-600000", "salt": "AAAAAAAAAAAAAAAAAAAAAA==",
            "verifier": vault_item["cipher"]}
    assert client.put("/v1/vault/meta", json={"meta": meta, "base": 0}, headers=admin).status_code == 200
    admin_vault = client.post("/v1/vault/items", json={"item": vault_item}, headers=admin)
    assert admin_vault.status_code == 200, admin_vault.text


def test_device_chat_cannot_create_any_pending_write_action(tmp_path, monkeypatch):
    original_init = AgentService.__init__
    replies = [
        {"reply": "已准备创建", "action": action, "params": params, "summary": "待确认写入"}
        for action, params in (
            ("create_calendar", {"title": "日程", "type": "ddl", "due": "2026-12-31T12:00:00+08:00"}),
            ("create_note", {"kind": 2, "title": "纸条", "body": "内容"}),
            ("mute_sender", {"pattern": "spam@example.test", "kind": "email"}),
        )
    ]
    replies.append({"reply": "已准备创建", "action": "create_note",
                    "params": {"kind": 2, "title": "桌面纸条", "body": "内容"}, "summary": "桌面待确认"})

    def fake_init(self, store):
        def fake_chat(*args, **kwargs):
            return json.dumps(replies.pop(0), ensure_ascii=False)
        original_init(self, store, chat_caller=fake_chat)

    monkeypatch.setattr(AgentService, "__init__", fake_init)
    app, client, admin, device = _paired_app(tmp_path)
    app.state.store.save_agent_config({"apiKey": "test-key"})

    for _ in range(3):
        response = client.post("/v1/agent/chat", json={"message": "请执行写操作"}, headers=device)
        assert response.status_code == 200
        assert response.json()["pendingAction"] is None
    assert app.state.store.get_latest_pending_action() is None

    # Owner-authenticated desktop chat retains the existing confirmation workflow.
    response = client.post("/v1/agent/chat", json={"message": "桌面请创建纸条"}, headers=admin)
    assert response.status_code == 200
    assert response.json()["pendingAction"]["actionType"] == "create_note"
    pending = response.json()["pendingAction"]
    denied = client.post(f"/v1/agent/actions/{pending['id']}/confirm", headers=device)
    assert denied.status_code == 403
    assert app.state.store.get_pending_action(pending["id"])["status"] == "pending"
    confirmed = client.post(f"/v1/agent/actions/{pending['id']}/confirm", headers=admin)
    assert confirmed.status_code == 200
    assert confirmed.json()["status"] == "confirmed"
