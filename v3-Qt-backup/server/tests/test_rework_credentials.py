import base64
import json
import sqlite3

import pytest
from cryptography.fernet import Fernet
from fastapi.testclient import TestClient

from server.app import create_app
from server.store import Store


KEY = base64.urlsafe_b64encode(bytes(range(32))).decode()
SECRETS = ["sk-audit-private", "imap-private-code", "wecom-private-secret", "wx-private-secret"]


def test_paired_device_cannot_access_administrative_configs(tmp_path):
    app = create_app(path=tmp_path / "permissions.sqlite", token="admin-token", background=False)
    store = app.state.store
    issued = store.create_pair_code()
    device = store.pair_device(issued["code"], "test-user")
    client = TestClient(app, headers={"Authorization": "Bearer " + device["token"]})
    for resource in ("agent", "wecom", "miniprogram"):
        assert client.get(f"/v1/{resource}/config").status_code == 403
        assert client.put(f"/v1/{resource}/config", json={"apiKey": "changed"}).status_code == 403
    assert store.get_agent_config()["apiKey"] == ""


def test_credentials_encrypted_in_all_sqlite_copies_and_retry_receipts(tmp_path, monkeypatch):
    monkeypatch.setenv("ZTL_CREDENTIAL_KEY", KEY)
    path = tmp_path / "secrets.sqlite"
    store = Store(path)
    store.save_agent_config({"apiKey": SECRETS[0]})
    store.save_wecom_config({"secret": SECRETS[2]})
    store.save_miniprogram_config({"appSecret": SECRETS[3]})
    request = dict(op="private-settings", kind="settings", id="shared", base=0, deleted=False,
                   payload={"accounts": [{"address": "test@example.org", "code": SECRETS[1]}]})
    result = store.mutate(request)
    assert store.mutate(request) == result
    assert store.get("settings", "shared")["payload"] == request["payload"]
    assert store.changes(0, 100)["records"][0]["payload"] == request["payload"]
    with store.connect() as db:
        db.execute("PRAGMA wal_checkpoint(TRUNCATE)")
        dumped = "\n".join(db.iterdump())
        for secret in SECRETS:
            assert secret not in dumped
    for data_file in tmp_path.glob("secrets.sqlite*"):
        for secret in SECRETS:
            assert secret.encode() not in data_file.read_bytes()
    reopened = Store(path)
    assert reopened.get_agent_config()["apiKey"] == SECRETS[0]
    assert reopened.get_wecom_config()["secret"] == SECRETS[2]
    assert reopened.get_miniprogram_config()["appSecret"] == SECRETS[3]
    assert reopened.mutate(request) == result


def test_legacy_migration_has_encrypted_recoverable_backup_and_fails_closed(tmp_path, monkeypatch):
    path = tmp_path / "legacy.sqlite"
    Store(path)
    with sqlite3.connect(path) as db:
        db.execute("INSERT INTO meta VALUES('agent_config',?)", (json.dumps({"apiKey": SECRETS[0]}),))
        payload = json.dumps({"accounts": [{"code": SECRETS[1]}]})
        db.execute("INSERT INTO objects VALUES('settings','shared',1,?,0)", (payload,))
        db.execute("INSERT INTO changes VALUES(1,'settings','shared',?,0)", (payload,))
    monkeypatch.setenv("ZTL_CREDENTIAL_KEY", KEY)
    migrated = Store(path)
    assert migrated.get_agent_config()["apiKey"] == SECRETS[0]
    backups = list(tmp_path.glob("*.credentials-backup.fernet"))
    assert len(backups) == 1
    restored = tmp_path / "restored.sqlite"
    restored.write_bytes(Fernet(KEY.encode()).decrypt(backups[0].read_bytes()))
    with sqlite3.connect(restored) as db:
        assert json.loads(db.execute("SELECT value FROM meta WHERE key='agent_config'").fetchone()[0])["apiKey"] == SECRETS[0]
    assert len(list(tmp_path.glob("*.credentials-backup.fernet"))) == 1
    Store(path)
    for data_file in tmp_path.glob("legacy.sqlite*"):
        for secret in SECRETS[:2]:
            assert secret.encode() not in data_file.read_bytes()
    monkeypatch.delenv("ZTL_CREDENTIAL_KEY")
    with pytest.raises(RuntimeError, match="ZTL_CREDENTIAL_KEY"):
        Store(path)
    monkeypatch.setenv("ZTL_CREDENTIAL_KEY", Fernet.generate_key().decode())
    with pytest.raises(RuntimeError, match="ZTL_CREDENTIAL_KEY"):
        Store(path)


def test_missing_key_rejects_secret_write_without_partial_receipt(tmp_path, monkeypatch):
    monkeypatch.delenv("ZTL_CREDENTIAL_KEY", raising=False)
    store = Store(tmp_path / "unconfigured.sqlite")
    request = dict(op="no-key", kind="settings", id="shared", base=0, deleted=False,
                   payload={"accounts": [{"code": SECRETS[1]}]})
    with pytest.raises(RuntimeError, match="ZTL_CREDENTIAL_KEY"):
        store.mutate(request)
    assert store.get("settings", "shared") is None
    with store.connect() as db:
        assert db.execute("SELECT COUNT(*) FROM receipts").fetchone()[0] == 0


def test_failed_backup_prevents_legacy_mutation(tmp_path, monkeypatch):
    path = tmp_path / "backup-failure.sqlite"
    Store(path)
    with sqlite3.connect(path) as db:
        original = json.dumps({"apiKey": SECRETS[0]})
        db.execute("INSERT INTO meta VALUES('agent_config',?)", (original,))

    def fail_backup(self, target):
        raise OSError("synthetic backup failure")

    monkeypatch.setattr(Store, "_encrypted_snapshot", fail_backup)
    with pytest.raises(OSError, match="synthetic backup failure"):
        Store(path)
    with sqlite3.connect(path) as db:
        assert db.execute("SELECT value FROM meta WHERE key='agent_config'").fetchone()[0] == original
