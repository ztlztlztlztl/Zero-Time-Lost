import base64
import json
import os
from pathlib import Path
import subprocess
from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from cryptography.hazmat.primitives.kdf.pbkdf2 import PBKDF2HMAC
from fastapi.testclient import TestClient

from server.app import create_app

ROOT = Path(__file__).resolve().parents[2]
MP = ROOT / "miniprogram"


def test_miniprogram_static_and_js_syntax():
    app_cfg = json.loads((MP / "app.json").read_text(encoding="utf-8"))
    for p in app_cfg["pages"]:
        for ext in (".js", ".json", ".wxml", ".wxss"):
            assert (MP / (p + ext)).is_file(), f"Missing {p}{ext}"
        json.loads((MP / (p + ".json")).read_text(encoding="utf-8"))
    for tab in app_cfg["tabBar"]["list"]:
        for key in ("iconPath", "selectedIconPath"):
            icon = MP / tab[key]
            assert icon.is_file(), f"Missing icon {tab[key]}"
            assert icon.read_bytes()[:8] == b"\x89PNG\r\n\x1a\n"
    json.loads((MP / "project.config.json").read_text(encoding="utf-8"))
    json.loads((MP / "sitemap.json").read_text(encoding="utf-8"))

    for js_file in MP.rglob("*.js"):
        res = subprocess.run(["node", "--check", str(js_file)], capture_output=True, text=True)
        assert res.returncode == 0, f"JS syntax error in {js_file}: {res.stderr}"


def test_miniprogram_config_pairing_and_mail_flags(tmp_path):
    app = create_app(path=tmp_path / "mp.sqlite", token="admin-tok", background=False,
                     wx_resolver=lambda code: code if code.startswith("dev:") else "test:" + code)
    client = TestClient(app)
    admin_h = {"Authorization": "Bearer admin-tok"}

    r = client.put("/v1/miniprogram/config", json={"appId": "wx123456", "appSecret": "sec-abc-9876"}, headers=admin_h)
    assert r.status_code == 200
    assert r.json()["hasAppSecret"] is True
    assert r.json()["appSecret"] == "***9876"
    client.put("/v1/miniprogram/config", json={"appId": "", "appSecret": ""}, headers=admin_h)

    # Pair device
    code = client.post("/v1/devices/pair-code", headers=admin_h).json()["code"]
    paired = client.post("/v1/devices/pair", json={"code": code, "wxCode": "dev:wx-1", "name": "我的微信"})
    assert paired.status_code == 200
    dev_h = {"Authorization": "Bearer " + paired.json()["token"]}

    # Public settings never leak secrets
    pub = client.get("/v1/settings/public", headers=dev_h)
    assert pub.status_code == 200
    assert "weatherKey" not in pub.json()

    # Notes exclude desktopOnly
    client.post("/v1/notes", json={"kind": 1, "desktopOnly": True, "targetType": "folder", "title": "本地", "target": "D:/a"}, headers=admin_h)
    client.post("/v1/notes", json={"kind": 2, "title": "云端纸条", "body": "hello"}, headers=admin_h)
    notes = client.get("/v1/notes", headers=dev_h).json()["notes"]
    assert [n["title"] for n in notes] == ["云端纸条"]

    # Mail flags update
    app.state.store.mutate({
        "op": "mail-settings", "kind": "settings", "id": "shared",
        "base": 0, "deleted": False, "payload": {"accounts": [{"address": "a@b.com"}]},
    })
    with app.state.store.connect() as db:
        db.execute("INSERT INTO mail(address,id,payload) VALUES(?,?,?)",
                   ("a@b.com", "v1:10", json.dumps({"id": "v1:10", "subject": "Hi", "from": "x@y.com"})))
    m1 = client.get("/v1/mail/messages", headers=dev_h).json()
    assert m1["unreadCount"] == 1
    assert m1["messages"][0]["uid"] == "10"
    client.post("/v1/mail/flags", json={"address": "a@b.com", "uid": "10", "read": True, "starred": True}, headers=dev_h)
    m2 = client.get("/v1/mail/messages", headers=dev_h).json()
    assert m2["unreadCount"] == 0
    assert m2["messages"][0]["starred"] is True


def test_vault_crypto_node_python_interoperability(tmp_path):
    password = "TestMasterPassword123!"
    salt = os.urandom(16)
    salt_b64 = base64.b64encode(salt).decode("ascii")
    kdf = PBKDF2HMAC(algorithm=hashes.SHA256(), length=32, salt=salt, iterations=600000)
    key = kdf.derive(password.encode("utf-8"))

    def py_encrypt(plain_str: str) -> dict:
        nonce = os.urandom(12)
        ct_tag = AESGCM(key).encrypt(nonce, plain_str.encode("utf-8"), None)
        return {
            "nonce": base64.b64encode(nonce).decode("ascii"),
            "tag": base64.b64encode(ct_tag[-16:]).decode("ascii"),
            "cipher": base64.b64encode(ct_tag[:-16]).decode("ascii"),
        }

    meta = {"kdf": "PBKDF2-SHA256-600000", "salt": salt_b64, "verifier": py_encrypt(json.dumps({"magic": "ZTL-VAULT-V3", "salt": salt_b64}))}
    py_item = {
        "id": "sec-1",
        "title": "服务器密钥",
        "cipher": py_encrypt(json.dumps({"id": "sec-1", "kind": 0, "title": "服务器密钥", "body": "中文密文内容🔐", "createdAt": "2026-12-19T00:00:00Z"})),
        "rev": 1,
    }

    node_script = """
    const vc = require(process.argv[1]);
    const data = JSON.parse(process.argv[2]);
    if (vc.unlockVaultSync(data.meta, data.items, 'WrongPass123!') !== null) {
      throw new Error('Wrong password should return null');
    }
    const unlocked = vc.unlockVaultSync(data.meta, data.items, data.password);
    if (!unlocked || unlocked.items[0].body !== '中文密文内容🔐') {
      throw new Error('Unlock mismatch: ' + JSON.stringify(unlocked));
    }
    const nonce = new Uint8Array([1,2,3,4,5,6,7,8,9,10,11,12]);
    const sealed = vc.sealVaultItemSync({ id: 'mp-2', title: '小程序新建', body: '端侧加密🔑', createdAt: '2026-12-19T01:00:00Z' }, unlocked.key, nonce);
    console.log(JSON.stringify(sealed));
    """
    proc = subprocess.run(
        ["node", "-e", node_script, str(MP / "utils/vault_crypto.js"), json.dumps({"meta": meta, "items": [py_item], "password": password})],
        capture_output=True, text=True, encoding="utf-8"
    )
    assert proc.returncode == 0, proc.stderr
    sealed = json.loads(proc.stdout.strip())
    c = sealed["cipher"]
    pt = AESGCM(key).decrypt(
        base64.b64decode(c["nonce"]),
        base64.b64decode(c["cipher"]) + base64.b64decode(c["tag"]),
        None,
    )
    obj = json.loads(pt.decode("utf-8"))
    assert obj["id"] == "mp-2" and obj["kind"] == 0 and obj["title"] == "小程序新建" and obj["body"] == "端侧加密🔑"
