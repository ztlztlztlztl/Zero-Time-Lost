import hashlib
import json
from pathlib import Path
import subprocess

from fastapi.testclient import TestClient

from server.app import create_app


def test_miniprogram_mail_uses_canonical_ids_from_server(tmp_path):
    token = "mail-owner-token-" + "x" * 32
    app = create_app(path=tmp_path / "consumer.sqlite", token=token, background=False)
    app.state.store.mutate({
        "op": "consumer-settings", "kind": "settings", "id": "shared", "base": 0,
        "deleted": False, "payload": {"accounts": [{"address": "active@example.test"}]},
    })
    with app.state.store.connect() as db:
        db.executemany("INSERT INTO mail(address,id,payload) VALUES(?,?,?)", [
            ("active@example.test", "42:10", json.dumps({"subject": "Active", "date": 200})),
            ("old@example.test", "9:3", json.dumps({"subject": "Archive", "date": 100})),
        ])
    with TestClient(app, headers={"Authorization": "Bearer " + token}) as client:
        listing = client.get("/v1/mail/messages").json()
    script = r"""
    const assert = require('node:assert/strict');
    const path = require('node:path');
    const root = process.argv[1];
    const listing = JSON.parse(process.argv[2]);
    const writes = [], bodies = [];
    const api = {
      getMailMessages: async () => listing,
      updateMailFlags: async (address, id, flags) => { writes.push({ address, id, flags }); },
      fetchMailBody: async (address, id) => { bodies.push(id); return { data: { body: 'body' } }; }
    };
    const apiPath = require.resolve(path.join(root, 'miniprogram/utils/api.js'));
    require.cache[apiPath] = { id: apiPath, filename: apiPath, loaded: true, exports: api };
    global.Page = (page) => { global.page = page; };
    global.wx = { showToast: () => {} };
    require(path.join(root, 'miniprogram/pages/mail/index.js'));
    page.setData = (patch) => Object.assign(page.data, patch);
    (async () => {
      await page.loadMessages();
      assert.deepEqual(page.data.messages, listing.messages);
      await page.openMail({ currentTarget: { dataset: { idx: 0 } } });
      await page.toggleStar();
      await page.deleteMail();
      assert.deepEqual(bodies, ['42:10']);
      assert.equal(writes.length, 3);
      assert.ok(writes.every((entry) => entry.id === '42:10'));
      await page.openMail({ currentTarget: { dataset: { idx: 1 } } });
      assert.equal(writes.length, 3);
      assert.equal(bodies.length, 1);
      assert.ok(page.data.bodyHtml.includes('只读'));
    })().catch((error) => { console.error(error); process.exitCode = 1; });
    """
    result = subprocess.run([
        "node", "-e", script, str(Path(__file__).resolve().parents[2]), json.dumps(listing),
    ], capture_output=True, text=True, encoding="utf-8")
    assert result.returncode == 0, result.stderr


def test_mail_without_active_accounts_is_visible_and_read_only(tmp_path):
    token = "mail-owner-token-" + "x" * 32
    app = create_app(path=tmp_path / "archive.sqlite", token=token, background=False)
    address = "old@example.test"
    with app.state.store.connect() as db:
        db.execute(
            "INSERT INTO mail(address,id,payload) VALUES(?,?,?)",
            (address, "42:10", json.dumps({"id": "42:10", "subject": "Archive"})),
        )

    with TestClient(app, headers={"Authorization": "Bearer " + token}) as client:
        listing = client.get("/v1/mail/messages")
        assert listing.status_code == 200
        messages = listing.json()["messages"]
        assert [message["id"] for message in messages] == ["42:10"]
        for uid in ("42:10", "10", "legacy:42:10"):
            result = client.post("/v1/mail/flags", json={"address": address, "uid": uid, "read": True})
            assert result.status_code == 409, (uid, result.json())
        assert messages[0]["legacy"] is True
        assert messages[0]["readOnly"] is True
        assert client.get("/v1/mail/messages").json()["unreadCount"] == 1


def test_mail_list_keeps_v2_orphans_visible_and_marks_them_read_only(tmp_path):
    app = create_app(path=tmp_path / "mail.sqlite", token="mail-owner-token-" + "x" * 32,
                     background=False, wx_resolver=lambda code: "openid:" + code)
    store = app.state.store
    store.mutate({
        "op": "mail-settings",
        "kind": "settings",
        "id": "shared",
        "base": 0,
        "deleted": False,
        "payload": {"accounts": [{"address": "active@example.test"}]},
    })
    with store.connect() as db:
        db.executemany(
            "INSERT INTO mail(address,id,payload) VALUES(?,?,?)",
            [
                ("active@example.test", "validity:12", json.dumps({
                    "id": "validity:12", "subject": "Active", "from": "sender@example.test"})),
                ("old@example.test", "old-validity:3", json.dumps({
                    "id": "old-validity:3", "subject": "V2 archive", "from": "legacy@example.test"})),
            ],
        )

    owner_token = "mail-owner-token-" + "x" * 32
    with TestClient(app) as client:
        code = client.post("/v1/devices/pair-code", headers={"Authorization": "Bearer " + owner_token}).json()["code"]
        paired = client.post("/v1/devices/pair", json={"code": code, "wxCode": "mini-test"})
        device = {"Authorization": "Bearer " + paired.json()["token"]}
        response = client.get("/v1/mail/messages", params={"uidFormat": "full"}, headers=device)

    assert response.status_code == 200
    messages = {item["account"]: item for item in response.json()["messages"]}
    assert set(messages) == {"active@example.test", "old@example.test"}
    assert messages["active@example.test"]["legacy"] is False
    assert messages["old@example.test"]["legacy"] is True
    assert messages["old@example.test"]["readOnly"] is True
    assert messages["active@example.test"]["uid"] == "validity:12"


def test_miniprogram_displays_server_mail_body_error(tmp_path, monkeypatch):
    token = "mail-body-error-token-" + "x" * 32
    app = create_app(path=tmp_path / "body-error.sqlite", token=token, background=False)

    def fail_body(_request):
        raise RuntimeError("mail server unavailable")

    monkeypatch.setattr(app.state.jobs, "mail_request", fail_body)
    with TestClient(app, headers={"Authorization": "Bearer " + token}) as client:
        response = client.post("/v1/mail", json={"command": "body", "address": "x@example.test", "id": "1"})

    assert response.json()["ok"] is False
    assert response.json()["error"]
    script = r"""
    const assert = require('node:assert/strict');
    const path = require('node:path');
    const root = process.argv[1];
    const api = { fetchMailBody: async () => JSON.parse(process.argv[2]) };
    const apiPath = require.resolve(path.join(root, 'miniprogram/utils/api.js'));
    require.cache[apiPath] = { id: apiPath, filename: apiPath, loaded: true, exports: api };
    global.Page = (page) => { global.page = page; };
    global.wx = { showToast: () => {} };
    require(path.join(root, 'miniprogram/pages/mail/index.js'));
    page.setData = (patch) => Object.assign(page.data, patch);
    page.data.messages = [{ account: 'x@example.test', id: '1', read: true }];
    (async () => {
      await page.openMail({ currentTarget: { dataset: { idx: 0 } } });
      assert.equal(page.data.bodyError, JSON.parse(process.argv[2]).error);
      assert.equal(page.data.bodyHtml, '');
    })().catch((error) => { console.error(error); process.exitCode = 1; });
    """;
    result = subprocess.run([
        "node", "-e", script, str(Path(__file__).resolve().parents[2]), json.dumps(response.json()),
    ], capture_output=True, text=True, encoding="utf-8")
    assert result.returncode == 0, result.stderr


def test_numeric_mail_flags_resolve_only_unambiguous_complete_ids(tmp_path):
    token = "mail-owner-token-" + "x" * 32
    app = create_app(path=tmp_path / "identity.sqlite", token=token, background=False)
    store = app.state.store
    address = "active@example.test"
    store.mutate({
        "op": "mail-settings", "kind": "settings", "id": "shared", "base": 0,
        "deleted": False, "payload": {"accounts": [{"address": address}]},
    })
    with store.connect() as db:
        db.executemany("INSERT INTO mail(address,id,payload) VALUES(?,?,?)", [
            (address, "42:10", "{}"), (address, "42:11", "{}"), (address, "43:11", "{}"),
        ])
    store.mutate({
        "op": "legacy-flag", "kind": "mailflag",
        "id": hashlib.sha256((address + "\0" + "10").encode()).hexdigest(),
        "base": 0, "deleted": False,
        "payload": {"address": address, "uid": "10", "read": True, "starred": False, "hidden": False},
    })

    with TestClient(app, headers={"Authorization": "Bearer " + token}) as client:
        valid = client.post("/v1/mail/flags", json={"address": address, "uid": "10", "starred": True})
        ambiguous = client.post("/v1/mail/flags", json={"address": address, "uid": "11", "read": True})
        missing = client.post("/v1/mail/flags", json={"address": address, "uid": "999", "read": True})
        results = client.get("/v1/mail/messages").json()["messages"]

    assert valid.status_code == 200
    assert valid.json()["payload"] == {
        "address": address, "uid": "42:10", "read": True, "starred": True, "hidden": False,
    }
    assert ambiguous.status_code == 409
    assert missing.status_code == 404
    assert {item["id"]: (item["uid"], item["read"], item["starred"]) for item in results} == {
        "42:10": ("10", True, True), "42:11": ("11", False, False), "43:11": ("11", False, False),
    }


def test_legacy_mail_flags_are_rejected_but_active_mail_flags_are_shared(tmp_path):
    app = create_app(path=tmp_path / "readonly.sqlite", token="mail-owner-token-" + "x" * 32,
                     background=False)
    store = app.state.store
    store.mutate({
        "op": "mail-settings",
        "kind": "settings",
        "id": "shared",
        "base": 0,
        "deleted": False,
        "payload": {"accounts": [{"address": "active@example.test"}]},
    })
    with store.connect() as db:
        db.executemany(
            "INSERT INTO mail(address,id,payload) VALUES(?,?,?)",
            [
                ("active@example.test", "validity:12", json.dumps({"id": "validity:12", "subject": "Active"})),
                ("old@example.test", "old-validity:3", json.dumps({"id": "old-validity:3", "subject": "Archive"})),
            ],
        )

    with TestClient(app, headers={"Authorization": "Bearer " + "mail-owner-token-" + "x" * 32}) as client:
        active = client.post("/v1/mail/flags", json={
            "address": "active@example.test", "uid": "validity:12", "read": True,
        })
        archived = client.post("/v1/mail/flags", json={
            "address": "old@example.test", "uid": "old-validity:3", "read": True,
        })
        archived_cloud_flag = client.post("/v1/mutate", json={
            "op": "archive-flag",
            "kind": "mailflag",
            "id": hashlib.sha256(b"old@example.test\0old-validity:3").hexdigest(),
            "base": 0,
            "deleted": False,
            "payload": {"address": "old@example.test", "uid": "old-validity:3",
                        "read": True, "starred": False, "hidden": False},
        })

    assert active.status_code == 200
    assert archived.status_code == 409
    assert archived_cloud_flag.status_code == 409


def test_mail_snapshot_cursor_is_stable_when_new_messages_arrive(tmp_path):
    app = create_app(path=tmp_path / "cursor.sqlite", token="mail-owner-token-" + "x" * 32,
                     background=False)
    store = app.state.store
    with store.connect() as db:
        db.executemany(
            "INSERT INTO mail(address,id,payload) VALUES(?,?,?)",
            [("legacy@example.test", f"v1:{uid}", json.dumps({
                "id": f"v1:{uid}", "subject": f"message {uid}", "from": "sender@example.test"}))
             for uid in (1, 2, 3)],
        )

    with TestClient(app, headers={"Authorization": "Bearer " + "mail-owner-token-" + "x" * 32}) as client:
        first = client.get("/v1/mail/messages", params={"limit": 1, "includeDeleted": True}).json()
        assert first["more"] is True
        with store.connect() as db:
            db.execute(
                "INSERT INTO mail(address,id,payload) VALUES(?,?,?)",
                ("legacy@example.test", "v1:4", json.dumps({
                    "id": "v1:4", "subject": "arrived during page", "from": "sender@example.test"})),
            )
        next_page = client.get("/v1/mail/messages", params={
            "limit": 10, "includeDeleted": True, "snapshot": first["snapshot"],
            "before": first["nextCursor"],
        }).json()

    assert {item["subject"] for item in next_page["messages"]} == {"message 1", "message 2"}
    assert "arrived during page" not in {item["subject"] for item in next_page["messages"]}
    assert next_page["total"] == first["total"]
    assert next_page["unreadCount"] == first["unreadCount"]


def test_cross_account_mail_is_sorted_by_received_time_and_archived_after_removal(tmp_path):
    token = "mail-owner-token-" + "x" * 32
    app = create_app(path=tmp_path / "cross-account.sqlite", token=token, background=False)
    store = app.state.store
    accounts = ["first@example.test", "second@example.test"]
    shared = store.mutate({
        "op": "initial-accounts", "kind": "settings", "id": "shared", "base": 0,
        "deleted": False, "payload": {"accounts": [{"address": address} for address in accounts]},
    })["record"]
    expected = []
    with store.connect() as db:
        for index in range(50):
            address = accounts[index % 2]
            uid = f"42:{100 - index}"
            db.execute("INSERT INTO mail(address,id,payload) VALUES(?,?,?)",
                       (address, uid, json.dumps({"date": 200 + index})))
            expected.insert(0, (address, uid))
        db.execute("INSERT INTO mail(address,id,payload) VALUES(?,?,?)",
                   ("old@example.test", "30:150", json.dumps({"date": 100})))
        expected.append(("old@example.test", "30:150"))

    with TestClient(app, headers={"Authorization": "Bearer " + token}) as client:
        first = client.get("/v1/mail/messages", params={"limit": 25}).json()
        second = client.get("/v1/mail/messages", params={
            "limit": 30, "snapshot": first["snapshot"], "before": first["nextCursor"],
        }).json()
        assert first["unreadCount"] == first["total"] == 51
        assert first["more"] is True
        assert second["more"] is False
        assert [(m["account"], m["id"]) for m in first["messages"] + second["messages"]] == expected

        store.mutate({
            "op": "remove-account", "kind": "settings", "id": "shared", "base": shared["rev"],
            "deleted": False, "payload": {"accounts": [{"address": accounts[0]}]},
        })
        removed = client.get("/v1/mail/messages", params={"account": accounts[1]}).json()
        assert removed["total"] == 25
        assert all(message["legacy"] and message["readOnly"] for message in removed["messages"])
