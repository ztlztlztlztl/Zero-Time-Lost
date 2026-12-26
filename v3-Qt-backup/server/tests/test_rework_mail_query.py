import json
from contextlib import contextmanager

from fastapi.testclient import TestClient
import pytest

from server.app import create_app


TOKEN = "mail-query-owner-token-" + "x" * 32


def test_mail_page_decodes_only_returned_payloads(tmp_path, monkeypatch):
    app = create_app(path=tmp_path / "pages.sqlite", token=TOKEN, background=False)
    with app.state.store.connect() as db:
        db.executemany("INSERT INTO mail(address,id,payload) VALUES(?,?,?)", [
            ("archive@test", f"v1:{index}", json.dumps({"subject": "query-probe", "date": index}))
            for index in range(2000)
        ])
    decoded = []
    original = json.loads

    def observe(value, *args, **kwargs):
        if isinstance(value, str) and '"subject": "query-probe"' in value:
            decoded.append(value)
        return original(value, *args, **kwargs)

    monkeypatch.setattr(json, "loads", observe)
    with TestClient(app, headers={"Authorization": "Bearer " + TOKEN}) as client:
        result = client.get("/v1/mail/messages", params={"limit": 7}).json()
    assert result["total"] == result["unreadCount"] == 2000
    assert len(result["messages"]) == 7
    assert result["more"] is True
    assert len(decoded) <= 7


@pytest.mark.parametrize("category,muted,deleted,expected", [
    ("all", True, False, ["v1:6", "v1:4", "v1:3", "v1:2", "v2:2"]),
    ("all", False, False, ["v1:4", "v1:3", "v1:2", "v2:2"]),
    ("unread", False, False, ["v1:3", "v1:2", "v2:2"]),
    ("starred", True, False, ["v1:3"]),
    ("deleted", True, False, ["v1:5"]),
    ("all", True, True, ["v1:6", "v1:5", "v1:4", "v1:3", "v1:2", "v2:2"]),
])
def test_mail_sql_filters_preserve_legacy_flags_and_cursor_scope(tmp_path, category, muted, deleted, expected):
    app = create_app(path=tmp_path / "filters.sqlite", token=TOKEN, background=False)
    store = app.state.store
    with store.connect() as db:
        db.executemany("INSERT INTO mail(address,id,payload) VALUES(?,?,?)", [
            ("archive@test", uid, json.dumps({"date": timestamp, "from": sender}))
            for uid, timestamp, sender in [
                ("v1:6", 6, "Muted <sender@muted.test>"), ("v1:5", 5, "x@ok.test"),
                ("v1:4", 4, "x@ok.test"), ("v1:3", 3, "x@ok.test"),
                ("v1:2", 2, "x@ok.test"), ("v2:2", 1, "x@ok.test"),
            ]
        ])
    for uid, state in [("5", {"hidden": True}), ("4", {"read": True}),
                       ("3", {"starred": True}), ("2", {"hidden": True})]:
        store.mutate({"op": uid, "kind": "mailflag", "id": uid, "base": 0, "deleted": False,
                      "payload": {"address": "archive@test", "uid": uid, **state}})
    store.add_mute("@muted.test", "test")
    params = {"category": category, "includeMuted": muted, "includeDeleted": deleted, "limit": 2}
    with TestClient(app, headers={"Authorization": "Bearer " + TOKEN}) as client:
        first = client.get("/v1/mail/messages", params=params).json()
        assert first["total"] == len(expected)
        assert first["unreadCount"] == 3
        items = first["messages"][:]
        page = first
        while page["more"]:
            page = client.get("/v1/mail/messages", params={**params, "snapshot": first["snapshot"],
                                                          "before": page["nextCursor"]}).json()
            assert page["total"] == len(expected)
            assert page["unreadCount"] == 3
            items.extend(page["messages"])
        assert [item["id"] for item in items] == expected
        offset = client.get("/v1/mail/messages", params={**params, "offset": 1}).json()
        assert [item["id"] for item in offset["messages"]] == expected[1:3]


def test_mail_query_indexes_exist_after_reopening_old_database(tmp_path):
    from server.store import Store
    path = tmp_path / "old.sqlite"
    store = Store(path)
    with store.connect() as db:
        db.execute("INSERT INTO mail(address,id,payload) VALUES('old@test','v1:1','{}')")
    store = Store(path)
    with store.connect() as db:
        indexes = {row[0] for row in db.execute("SELECT name FROM sqlite_master WHERE type='index'")}
        assert {"mail_received_order", "mail_account_received_order", "mail_uid_suffix", "mailflag_lookup"} <= indexes
        assert db.execute("SELECT COUNT(*) FROM mail").fetchone()[0] == 1


def test_mail_pagination_seeks_flag_indexes_and_avoids_temporary_sort(tmp_path, monkeypatch):
    app = create_app(path=tmp_path / "plan.sqlite", token=TOKEN, background=False)
    store = app.state.store
    with store.connect() as db:
        db.execute("INSERT INTO mail(address,id,payload) VALUES('archive@test','v1:1','{}')")
    plans = []
    connect = store.connect

    @contextmanager
    def traced():
        with connect() as db:
            def observe(sql):
                if sql.lstrip().startswith("WITH flagged"):
                    plans.extend(row[3] for row in db.execute("EXPLAIN QUERY PLAN " + sql))
            db.set_trace_callback(observe)
            yield db

    monkeypatch.setattr(store, "connect", traced)
    with TestClient(app, headers={"Authorization": "Bearer " + TOKEN}) as client:
        assert client.get("/v1/mail/messages").status_code == 200
    assert any("SEARCH f USING INDEX mailflag_lookup" in line for line in plans)
    assert all("SCAN f" not in line and "TEMP B-TREE" not in line for line in plans)
