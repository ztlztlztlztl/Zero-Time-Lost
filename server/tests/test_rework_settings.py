import json

import pytest
from fastapi.testclient import TestClient

from server.app import create_app
from server.store import Store


@pytest.mark.parametrize("group,field,env_name", [
    ("miniprogram", "appSecret", "ZTL_WX_SECRET"),
    ("wecom", "secret", "ZTL_WECOM_SECRET"),
    ("wecom", "callbackToken", "ZTL_WECOM_TOKEN"),
    ("wecom", "encodingAesKey", "ZTL_WECOM_AES_KEY"),
])
def test_explicit_clear_overrides_environment_and_survives_restart(tmp_path, monkeypatch, group, field, env_name):
    monkeypatch.setenv(env_name, "synthetic-environment-secret")
    path = tmp_path / "settings.sqlite"
    store = Store(path)
    load = getattr(store, "get_" + group + "_config")
    save = getattr(store, "save_" + group + "_config")
    assert load()[field] == "synthetic-environment-secret"
    cleared = save({field: ""})
    assert cleared[field] == ""
    assert load()[field] == ""
    assert getattr(Store(path), "get_" + group + "_config")()[field] == ""
    assert cleared["credentialStatus"][field]["source"] == "cleared"
    assert isinstance(cleared["credentialStatus"][field]["updatedAt"], int)
    replaced = save({field: "replacement-secret"})
    assert replaced[field] == "replacement-secret"
    assert load()["credentialStatus"][field]["source"] == "stored"


@pytest.mark.parametrize("group,field,env_name", [
    ("miniprogram", "appSecret", "ZTL_WX_SECRET"),
    ("wecom", "secret", "ZTL_WECOM_SECRET"),
])
def test_legacy_empty_credentials_keep_environment_fallback(tmp_path, monkeypatch, group, field, env_name):
    monkeypatch.setenv(env_name, "legacy-environment-secret")
    store = Store(tmp_path / "legacy.sqlite")
    with store.connect() as db:
        db.execute("INSERT OR REPLACE INTO meta VALUES(?,?)", (group + "_config", json.dumps({field: ""})))
    config = getattr(store, "get_" + group + "_config")()
    assert config[field] == "legacy-environment-secret"
    assert config["credentialStatus"][field] == {"source": "environment", "updatedAt": None}


@pytest.mark.parametrize("group,field,flag", [
    ("agent", "apiKey", "hasApiKey"),
    ("miniprogram", "appSecret", "hasAppSecret"),
    ("wecom", "secret", "hasSecret"),
    ("wecom", "callbackToken", "hasCallbackToken"),
    ("wecom", "encodingAesKey", "hasEncodingAesKey"),
])
def test_credentials_api_metadata_and_blank_omission(tmp_path, monkeypatch, group, field, flag):
    monkeypatch.setattr("server.store.time.time", lambda: 1800000000)
    token = "settings-test-token-" + "x" * 32
    app = create_app(path=tmp_path / "api.sqlite", token=token, background=False)
    with TestClient(app, headers={"Authorization": "Bearer " + token}) as client:
        path = "/v1/" + group + "/config"
        saved = client.put(path, json={field: "synthetic-secret-9876"})
        assert saved.status_code == 200
        body = saved.json()
        assert body[flag] is True
        assert body[field] == "***9876"
        metadata = {"source": "stored", "updatedAt": 1800000000}
        assert body["credentialStatus"][field] == metadata
        monkeypatch.setattr("server.store.time.time", lambda: 1800000100)
        kept = client.put(path, json={}).json()
        assert kept[field] == "***9876"
        assert kept["credentialStatus"][field] == metadata
        assert client.get(path).json()["credentialStatus"][field] == metadata
        cleared = client.put(path, json={field: ""}).json()
        assert cleared[flag] is False
        assert cleared["credentialStatus"][field] == {"source": "cleared", "updatedAt": 1800000100}
        assert client.get(path).json()[flag] is False
        assert "synthetic-secret" not in json.dumps(body)
        assert "_credentials" not in body
