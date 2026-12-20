from fastapi.testclient import TestClient
import pytest

from server.app import create_app
from server.store import Store


def test_public_pairing_rejects_development_openid_without_wechat_credentials(tmp_path):
    app = create_app(path=tmp_path / "pairing-production.sqlite", token="admin-token", background=False)
    admin = TestClient(app, headers={"Authorization": "Bearer admin-token"})
    code = admin.post("/v1/devices/pair-code").json()["code"]

    response = TestClient(app).post("/v1/devices/pair", json={"code": code, "wxCode": "dev:attacker"})

    assert response.status_code == 400
    assert response.json()["detail"] == "尚未配置小程序 AppID / AppSecret"


@pytest.mark.parametrize("elapsed", [59, 60, 61])
def test_pair_code_expiry_boundary(tmp_path, monkeypatch, elapsed):
    monkeypatch.setattr("server.store.time.time", lambda: 1800000000)
    store = Store(tmp_path / "pair-expiry.sqlite")
    issued = store.create_pair_code(ttl_seconds=60)
    monkeypatch.setattr("server.store.time.time", lambda: 1800000000 + elapsed)
    if elapsed < 60:
        assert store.pair_device(issued["code"], "test-user")["deviceId"]
        with pytest.raises(PermissionError, match="无效或已过期"):
            store.pair_device(issued["code"], "test-user")
    else:
        with pytest.raises(PermissionError, match="无效或已过期"):
            store.pair_device(issued["code"], "test-user")


def test_pairing_limits_survive_restart_and_expire(tmp_path, monkeypatch):
    clock = [1800000000]
    monkeypatch.setattr("server.store.time.time", lambda: clock[0])
    path = tmp_path / "limited.sqlite"
    calls = []

    def resolver(code):
        calls.append(code)
        return "same-user"

    def client():
        return TestClient(create_app(path=path, token="admin-token", background=False, wx_resolver=resolver))

    public = client()
    for _ in range(5):
        assert public.post("/v1/devices/pair", json={"code": "123456", "wxCode": "wx"}).status_code == 401
    # A new app instance shares the cooldown, and a different IP cannot bypass the code/identity bucket.
    public = TestClient(create_app(path=path, token="admin-token", background=False, wx_resolver=resolver),
                        client=("198.51.100.7", 12345))
    response = public.post("/v1/devices/pair", json={"code": "123456", "wxCode": "wx"})
    assert response.status_code == 429
    assert 1 <= int(response.headers["Retry-After"]) <= 300
    clock[0] += 300
    issued = public.post("/v1/devices/pair-code", headers={"Authorization": "Bearer admin-token"}).json()
    paired = public.post("/v1/devices/pair", json={"code": issued["code"], "wxCode": "wx"})
    assert paired.status_code == 200
    assert public.post("/v1/devices/pair", json={"code": issued["code"], "wxCode": "wx"}).status_code == 401
    store = Store(path)
    assert store.revoke_device(paired.json()["deviceId"])
    assert public.post("/v1/devices/relogin", json={"wxCode": "wx"}).status_code == 401


def test_public_auth_ip_budget_is_checked_before_wechat(tmp_path):
    calls = []
    app = create_app(path=tmp_path / "ip.sqlite", token="admin-token", background=False,
                     wx_resolver=lambda code: calls.append(code) or code)
    public = TestClient(app)
    for i in range(30):
        assert public.post("/v1/devices/relogin", json={"wxCode": f"user-{i}"}).status_code == 401
    assert len(calls) == 30
    response = public.post("/v1/devices/relogin", json={"wxCode": "fresh-user"},
                           headers={"X-Forwarded-For": "198.51.100.8"})
    assert response.status_code == 429
    assert len(calls) == 30


def test_auth_limit_reservation_is_atomic_across_connections(tmp_path, monkeypatch):
    from concurrent.futures import ThreadPoolExecutor

    monkeypatch.setattr("server.store.time.time", lambda: 1800000000)
    path = tmp_path / "concurrent.sqlite"
    stores = [Store(path) for _ in range(8)]
    with ThreadPoolExecutor(max_workers=8) as pool:
        waits = list(pool.map(lambda store: store.reserve_auth_attempt([("test:identity", 5)], 300), stores))
    assert waits.count(0) == 5
    assert waits.count(300) == 3
    with stores[0].connect() as db:
        rows = db.execute("SELECT * FROM auth_limits").fetchall()
        assert len(rows) == 1
        assert "identity" not in str(dict(rows[0]))
