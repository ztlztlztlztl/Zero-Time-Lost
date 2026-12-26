from fastapi.testclient import TestClient

from server.app import create_app


def test_landing_page_default_and_non_interactive(tmp_path):
    app = create_app(path=tmp_path / "landing.sqlite", token="admin-tok", background=False)
    client = TestClient(app)

    r = client.get("/")
    assert r.status_code == 200
    assert "text/html" in r.headers["content-type"]
    assert "个人自用" in r.text
    assert "<form" not in r.text.lower()
    assert "<input" not in r.text.lower()
    assert "ICP备2026090311号" in r.text


def test_landing_page_site_config_and_escaping(tmp_path):
    app = create_app(path=tmp_path / "landing2.sqlite", token="admin-tok", background=False)
    client = TestClient(app)
    headers = {"Authorization": "Bearer admin-tok"}

    # Unauthenticated PUT rejected
    assert client.put("/v1/site/config", json={"siteTitle": "x"}).status_code == 401

    res = client.put(
        "/v1/site/config",
        json={
            "siteTitle": "林间笔记 <测试>",
            "icpNumber": "京ICP备20260001号-1",
            "mpsNumber": "京公网安备 11010802012345号",
        },
        headers=headers,
    )
    assert res.status_code == 200
    assert res.json()["icpNumber"] == "京ICP备20260001号-1"

    page = client.get("/")
    assert page.status_code == 200
    assert "林间笔记 &lt;测试&gt;" in page.text
    assert "https://beian.miit.gov.cn/" in page.text
    assert "京ICP备20260001号-1" in page.text
    assert "https://beian.mps.gov.cn/#/query/webSearch?code=11010802012345" in page.text
