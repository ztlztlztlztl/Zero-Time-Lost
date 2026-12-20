import json
import io
import urllib.error

import pytest

from fastapi.testclient import TestClient

from server.agent import AgentService, AgentUpstreamError
from server.app import create_app


def test_upstream_failure_is_an_http_error_not_assistant_success(tmp_path, monkeypatch):
    app = create_app(path=tmp_path / "agent-error.sqlite", token="agent-error-token", background=False)
    app.state.store.save_agent_config({"apiKey": "sk-test"})

    def fail_chat(self, message):
        raise AgentUpstreamError("DeepSeek 服务暂时不可用，请检查 API Key 与网络后重试")

    monkeypatch.setattr(AgentService, "chat", fail_chat)
    client = TestClient(app, raise_server_exceptions=False)
    response = client.post(
        "/v1/agent/chat", json={"message": "测试"}, headers={"Authorization": "Bearer agent-error-token"}
    )

    assert response.status_code == 502
    assert response.json()["detail"] == "DeepSeek 服务暂时不可用，请检查 API Key 与网络后重试"


def test_non_object_model_json_is_reported_as_bad_gateway(tmp_path, monkeypatch):
    app = create_app(path=tmp_path / "agent-shape.sqlite", token="agent-error-token", background=False)
    app.state.store.save_agent_config({"apiKey": "sk-test"})
    service = AgentService(app.state.store, chat_caller=lambda *args, **kwargs: json.dumps(["unexpected"]))
    monkeypatch.setattr(AgentService, "chat", service.chat)
    client = TestClient(app, raise_server_exceptions=False)
    response = client.post(
        "/v1/agent/chat", json={"message": "测试"}, headers={"Authorization": "Bearer agent-error-token"}
    )

    assert response.status_code == 502
    assert response.json()["detail"] == "DeepSeek 响应格式无效，请重试"


@pytest.mark.parametrize("failure,code", [
    (401, "upstream_auth"), (402, "upstream_balance"), (429, "upstream_rate_limit"),
    (500, "upstream_unavailable"), ("timeout", "upstream_timeout"),
    ("empty", "upstream_format"), ("fields", "upstream_format"),
    ("action", "upstream_format"), ("params", "upstream_format"),
])
def test_classified_failures_are_safe_http_errors(tmp_path, monkeypatch, caplog, failure, code):
    app = create_app(path=tmp_path / "classified.sqlite", token="admin", background=False)
    app.state.store.save_agent_config({"apiKey": "sk-must-never-be-logged"})

    def caller(*args, **kwargs):
        if isinstance(failure, int):
            raise urllib.error.HTTPError("https://api.deepseek.com", failure,
                "sk-must-never-be-logged", {}, io.BytesIO(b"secret upstream body"))
        if failure == "timeout":
            raise TimeoutError("sk-must-never-be-logged")
        return {"empty": "", "fields": '{}', "action": '{"reply":"x","action":"delete_all","params":{}}',
                "params": '{"reply":"x","action":"create_note","params":{"kind":"bad"}}'}[failure]

    monkeypatch.setattr(app.state.wecom.agent_svc, "chat_caller", caller)
    response = TestClient(app, raise_server_exceptions=False).post("/v1/agent/chat",
        headers={"Authorization": "Bearer admin"}, json={"message": "test"})
    assert response.status_code == 502
    assert response.json()["errorCode"] == code
    assert response.json()["requestId"] == response.headers["X-Request-ID"]
    assert response.json()["requestId"] in caplog.text
    assert "sk-must-never-be-logged" not in caplog.text + response.text
    assert "secret upstream body" not in caplog.text + response.text
    assert not any(m["role"] == "assistant" for m in app.state.store.list_chat_messages())


def test_missing_key_and_connection_probe(tmp_path, monkeypatch):
    monkeypatch.delenv("DEEPSEEK_API_KEY", raising=False)
    app = create_app(path=tmp_path / "probe.sqlite", token="admin", background=False)
    client = TestClient(app)
    headers = {"Authorization": "Bearer admin"}
    missing = client.post("/v1/agent/chat", headers=headers, json={"message": "test"})
    assert missing.status_code == 502
    assert missing.json()["errorCode"] == "missing_key"
    app.state.store.save_agent_config({"apiKey": "sk-hidden"})
    monkeypatch.setattr(app.state.wecom.agent_svc, "chat_caller",
        lambda *args: '{"reply":"connected","action":"none","params":{}}')
    before = app.state.store.list_chat_messages()
    response = client.post("/v1/agent/test", headers=headers, json={})
    assert response.status_code == 200
    assert response.json()["ok"] is True
    assert "sk-hidden" not in response.text
    assert app.state.store.list_chat_messages() == before
    assert client.post("/v1/agent/test", json={}).status_code == 401


def test_search_errors_use_same_error_channel(tmp_path, monkeypatch):
    app = create_app(path=tmp_path / "search-error.sqlite", token="admin", background=False)
    app.state.store.save_agent_config({"apiKey": "sk-test"})
    monkeypatch.setattr(app.state.wecom.agent_svc, "chat_caller",
        lambda *args: '{"reply":"","action":"web_search","params":{"query":"x"}}')
    def fail(*args):
        raise TimeoutError("secret")
    monkeypatch.setattr(app.state.wecom.agent_svc, "search_caller", fail)
    response = TestClient(app).post("/v1/agent/chat", headers={"Authorization":"Bearer admin"}, json={"message":"search"})
    assert response.status_code == 502
    assert response.json()["errorCode"] == "upstream_timeout"
