import base64
from datetime import datetime
import json
import os
import xml.etree.ElementTree as ET
from zoneinfo import ZoneInfo

from fastapi.testclient import TestClient
import pytest

from server.agent import AgentService, AgentUpstreamError
from server.app import CAPABILITIES, create_app
from server.jobs import Jobs
from server.store import Store
from server.wecom import (
    WeComService,
    decode_aes_key,
    decrypt_payload,
    encrypt_payload,
    sha1_signature,
)

CORP_ID = "ww05d28d2a190bb2b7"
TOKEN = "ztlWecomTestToken"
AES_KEY_B64 = base64.b64encode(b"0123456789abcdef0123456789abcdef").decode("ascii").rstrip("=")


def test_wecom_agent_failure_returns_actionable_encrypted_reply(tmp_path, monkeypatch):
    app = create_app(path=tmp_path / "failed-chat.sqlite", token="admin", background=False)
    app.state.store.save_wecom_config({"enabled": True, "corpId": CORP_ID,
        "callbackToken": TOKEN, "encodingAesKey": AES_KEY_B64, "toUser": "user"})
    def fail(*args):
        raise AgentUpstreamError("DeepSeek 余额不足，请检查账户余额", "upstream_balance", 402)
    monkeypatch.setattr(app.state.wecom.agent_svc, "chat", fail)
    key = decode_aes_key(AES_KEY_B64)
    inner = '<xml><ToUserName>' + CORP_ID + '</ToUserName><FromUserName>user</FromUserName><MsgType>text</MsgType><Content>你好</Content><MsgId>failed-1</MsgId></xml>'
    cipher = encrypt_payload(key, inner, CORP_ID)
    response = TestClient(app).post("/v1/wecom/callback", params={"timestamp":"1", "nonce":"n",
        "msg_signature":sha1_signature(TOKEN, "1", "n", cipher)}, content=f"<xml><Encrypt>{cipher}</Encrypt></xml>")
    assert response.status_code == 200
    reply_cipher = ET.fromstring(response.text).findtext("Encrypt")
    reply = ET.fromstring(decrypt_payload(key, reply_cipher, CORP_ID)).findtext("Content")
    assert "余额不足" in reply
    assert not app.state.store.list_chat_messages()


def test_wxbizmsgcrypt_roundtrip_and_rejection():
    key = decode_aes_key(AES_KEY_B64)
    ct = encrypt_payload(key, "hello-ztl-中文", CORP_ID)
    assert decrypt_payload(key, ct, CORP_ID) == "hello-ztl-中文"

    with pytest.raises(ValueError, match="CorpID"):
        decrypt_payload(key, ct, "ww_wrong_corp")

    with pytest.raises(ValueError):
        decrypt_payload(key, ct[:-4] + "AAAA", CORP_ID)


def test_wecom_malformed_xml_returns_client_error(tmp_path):
    app = create_app(path=tmp_path / "malformed-wecom.sqlite", token="admin-tok", background=False)
    app.state.store.save_wecom_config({
        "corpId": CORP_ID,
        "callbackToken": TOKEN,
        "encodingAesKey": AES_KEY_B64,
    })

    response = TestClient(app).post(
        "/v1/wecom/callback",
        params={"msg_signature": "invalid", "timestamp": "1700000000", "nonce": "n"},
        content="<xml><Encrypt>truncated",
    )

    assert response.status_code in (400, 403)


def test_wecom_callback_verify_and_chat_confirm_cancel(tmp_path):
    db_path = tmp_path / "wecom.sqlite"
    app = create_app(path=db_path, token="admin-tok", background=False)
    store = app.state.store
    store.save_agent_config({"apiKey": "sk-test-1234"})
    store.save_wecom_config({
        "enabled": True,
        "corpId": CORP_ID,
        "agentId": 1000002,
        "secret": "sec-123456",
        "toUser": "YiGeZuoMengDeRen",
        "callbackToken": TOKEN,
        "encodingAesKey": AES_KEY_B64,
    })

    def fake_chat(api_key, model, messages, json_mode=True):
        return json.dumps({
            "reply": "已为您准备好创建纸条。",
            "action": "create_note",
            "params": {"kind": 2, "title": "企微指令测试", "body": "来自微信"},
            "summary": "创建纸条：企微指令测试",
        })

    app.state.wecom.agent_svc = AgentService(store, chat_caller=fake_chat)
    client = TestClient(app)

    # 1. GET handshake
    key = decode_aes_key(AES_KEY_B64)
    echo = encrypt_payload(key, "echo-ok-123", CORP_ID)
    ts, nonce = "1700000000", "n123"
    sig = sha1_signature(TOKEN, ts, nonce, echo)
    r = client.get("/v1/wecom/callback", params={"msg_signature": sig, "timestamp": ts, "nonce": nonce, "echostr": echo})
    assert r.status_code == 200
    assert r.text == "echo-ok-123"

    # 2. POST chat -> pendingAction preview
    inner = (
        f"<xml><ToUserName><![CDATA[{CORP_ID}]]></ToUserName>"
        f"<FromUserName><![CDATA[YiGeZuoMengDeRen]]></FromUserName>"
        f"<CreateTime>1700000001</CreateTime><MsgType><![CDATA[text]]></MsgType>"
        f"<Content><![CDATA[记个纸条：企微指令测试]]></Content><MsgId>msg-1</MsgId></xml>"
    )
    enc = encrypt_payload(key, inner, CORP_ID)
    sig2 = sha1_signature(TOKEN, ts, nonce, enc)
    outer = f"<xml><ToUserName><![CDATA[{CORP_ID}]]></ToUserName><Encrypt><![CDATA[{enc}]]></Encrypt></xml>"
    r2 = client.post("/v1/wecom/callback", params={"msg_signature": sig2, "timestamp": ts, "nonce": nonce}, content=outer)
    assert r2.status_code == 200
    reply_enc = ET.fromstring(r2.text).findtext("Encrypt")
    reply_inner = ET.fromstring(decrypt_payload(key, reply_enc, CORP_ID))
    assert "待确认" in reply_inner.findtext("Content")
    assert len(store.list_objects("note")) == 0

    # 3. Duplicate MsgId deduplication
    r_dup = client.post("/v1/wecom/callback", params={"msg_signature": sig2, "timestamp": ts, "nonce": nonce}, content=outer)
    assert r_dup.status_code == 200
    assert r_dup.text == "success"

    # 4. POST "确认" -> executes pendingAction
    inner_ok = (
        f"<xml><ToUserName><![CDATA[{CORP_ID}]]></ToUserName>"
        f"<FromUserName><![CDATA[YiGeZuoMengDeRen]]></FromUserName>"
        f"<CreateTime>1700000002</CreateTime><MsgType><![CDATA[text]]></MsgType>"
        f"<Content><![CDATA[确认]]></Content><MsgId>msg-2</MsgId></xml>"
    )
    enc_ok = encrypt_payload(key, inner_ok, CORP_ID)
    sig_ok = sha1_signature(TOKEN, ts, nonce, enc_ok)
    outer_ok = f"<xml><ToUserName><![CDATA[{CORP_ID}]]></ToUserName><Encrypt><![CDATA[{enc_ok}]]></Encrypt></xml>"
    r3 = client.post("/v1/wecom/callback", params={"msg_signature": sig_ok, "timestamp": ts, "nonce": nonce}, content=outer_ok)
    assert r3.status_code == 200
    assert len(store.list_objects("note")) == 1

    restarted = create_app(path=db_path, token="admin-tok", background=False)
    older, error = restarted.state.wecom.agent_svc.prepare_action(
        "create_note", {"kind": 2, "title": "旧待确认项", "body": "仍待确认"}, "创建纸条"
    )
    assert error is None and older
    latest, error = restarted.state.wecom.agent_svc.prepare_action(
        "create_note", {"kind": 2, "title": "最新待确认项", "body": "应由确认执行"}, "创建纸条"
    )
    assert error is None and latest
    replay = TestClient(restarted).post(
        "/v1/wecom/callback", params={"msg_signature": sig_ok, "timestamp": ts, "nonce": nonce}, content=outer_ok
    )
    assert replay.status_code == 200
    assert replay.text == "success"
    assert len(restarted.state.store.list_objects("note")) == 1
    assert restarted.state.store.get_pending_action(older["id"])["status"] == "pending"
    assert restarted.state.store.get_pending_action(latest["id"])["status"] == "pending"

    inner_latest = (
        f"<xml><ToUserName><![CDATA[{CORP_ID}]]></ToUserName>"
        f"<FromUserName><![CDATA[YiGeZuoMengDeRen]]></FromUserName>"
        f"<CreateTime>1700000003</CreateTime><MsgType><![CDATA[text]]></MsgType>"
        f"<Content><![CDATA[确认]]></Content><MsgId>msg-3</MsgId></xml>"
    )
    enc_latest = encrypt_payload(key, inner_latest, CORP_ID)
    sig_latest = sha1_signature(TOKEN, ts, nonce, enc_latest)
    outer_latest = f"<xml><ToUserName><![CDATA[{CORP_ID}]]></ToUserName><Encrypt><![CDATA[{enc_latest}]]></Encrypt></xml>"
    confirmed_latest = TestClient(restarted).post(
        "/v1/wecom/callback", params={"msg_signature": sig_latest, "timestamp": ts, "nonce": nonce}, content=outer_latest
    )
    assert confirmed_latest.status_code == 200
    assert restarted.state.store.get_pending_action(older["id"])["status"] == "pending"
    assert restarted.state.store.get_pending_action(latest["id"])["status"] == "confirmed"
    assert {item["payload"]["title"] for item in restarted.state.store.list_objects("note")} == {
        "企微指令测试", "最新待确认项"
    }


def test_wecom_outbound_push_token_refresh_and_60020(tmp_path):
    store = Store(tmp_path / "push.sqlite")
    store.save_wecom_config({"enabled": True, "corpId": CORP_ID, "agentId": 1000002, "secret": "sec-1"})
    agent_svc = AgentService(store)
    calls = {"token": 0, "send": 0}

    def getter(url, params):
        calls["token"] += 1
        return {"errcode": 0, "access_token": f"tok-{calls['token']}", "expires_in": 7200}

    def poster(url, params, body):
        calls["send"] += 1
        if calls["send"] == 1:
            return {"errcode": 40014, "errmsg": "invalid access_token"}
        return {"errcode": 0, "errmsg": "ok"}

    svc = WeComService(store, agent_svc, http_getter=getter, http_poster=poster)
    assert svc.notify_event({"kind": "ddl", "title": "测试", "body": "测试 · 截止 12-19 18:00"}) is True
    assert calls["token"] == 2 and calls["send"] == 2

    def poster_60020(url, params, body):
        return {"errcode": 60020, "errmsg": "not allow to access from your ip"}

    svc2 = WeComService(store, agent_svc, http_getter=getter, http_poster=poster_60020)
    with pytest.raises(ValueError, match="60020"):
        svc2.send_text("hi")


def test_wecom_config_routes_and_no_default_quiet_hours(tmp_path):
    assert "wecom" in CAPABILITIES
    app = create_app(path=tmp_path / "cfg.sqlite", token="admin-tok", background=False)
    client = TestClient(app)
    headers = {"Authorization": "Bearer admin-tok"}

    r = client.get("/v1/wecom/config", headers=headers)
    assert r.status_code == 200
    assert r.json()["corpId"] == CORP_ID
    assert r.json()["agentId"] == 1000002
    assert r.json()["toUser"] == "YiGeZuoMengDeRen"

    r2 = client.put("/v1/wecom/config", json={"enabled": True, "secret": "my-secret-9999"}, headers=headers)
    assert r2.status_code == 200
    assert r2.json()["hasSecret"] is True
    assert r2.json()["secret"] == "***9999"

    # Unconfigured push keeps events pending
    store = app.state.store
    store.save_wecom_config({"enabled": False})
    assert app.state.wecom.notify_event({"kind": "ddl", "title": "t", "body": "b"}) is False

    # No default quiet hours in scan_reminders
    jobs = Jobs(store, holiday_sync=False)
    sh = ZoneInfo("Asia/Shanghai")
    store.mutate({
        "op": "advance-setting", "kind": "settings", "id": "shared", "base": 0, "deleted": False,
        "payload": {"calendar": {"advanceMinutesList": [30]}},
    })
    store.mutate({
        "op": "t1", "kind": "calendar", "id": "t1", "base": 0, "deleted": False,
        "payload": {"id": "t1", "title": "凌晨提醒", "type": "ddl", "repeat": "none", "hasDue": True,
                    "due": "2030-11-05T02:20:00+08:00", "remind": True, "advanceMinutes": 30, "createdAt": 1},
    })
    ts_2am = int(datetime(2030, 11, 5, 2, 0, tzinfo=sh).timestamp())
    assert len(jobs.scan_reminders(ts_2am)) == 1
