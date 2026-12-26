import json
from datetime import date, datetime, timezone
from pathlib import Path

import pytest

from server import calendar_engine as engine
from fastapi.testclient import TestClient
from server.app import create_app


CASES = json.loads((Path(__file__).resolve().parents[2] / "shared/calendar_contract.json").read_text(encoding="utf-8"))


def instant(value):
    return datetime.fromisoformat(value.replace("Z", "+00:00"))


def utc_text(value):
    return value.astimezone(timezone.utc).isoformat().replace("+00:00", "Z") if value else ""


@pytest.mark.parametrize("case", CASES, ids=lambda case: case["name"])
def test_shared_calendar_contract(case):
    task = case["task"]
    now = instant(case["now"])
    display = engine.zone_of(case.get("displayZone", "Asia/Shanghai"))
    for index, expected in enumerate(case.get("nth", []), 1):
        assert engine.nth_date(task, index).isoformat() == expected
    if "last" in case:
        assert engine.last_date(task).isoformat() == case["last"]
    if "remaining" in case:
        assert engine.remaining_count(task, now) == case["remaining"]
    for day, scheduled, ordinal in case.get("schedule", []):
        assert engine.scheduled(task, date.fromisoformat(day)) == scheduled
        assert engine.ordinal(task, date.fromisoformat(day)) == ordinal
    for at, expected in case.get("boundaryRemaining", []):
        assert engine.remaining_count(task, instant(at)) == expected
    for expected in case.get("occurrences", []):
        occurrence = engine.build_occurrence(task, expected["key"], None, now, display)
        actual = dict(occurrence)
        actual.update(dueUTC=utc_text(occurrence["_due"]), startUTC=utc_text(occurrence["_start"]),
                      dueWall=occurrence["due"][11:16], startWall=occurrence["start"][11:16])
        assert {key: actual[key] for key in expected} == expected


def test_dst_contract_through_http_and_reminder_consumer(tmp_path):
    token = "calendar-dst-contract-" * 3
    app = create_app(tmp_path / "calendar.sqlite", token, background=False)
    with TestClient(app, headers={"Authorization": "Bearer " + token}) as client:
        for case in CASES[-3:]:
            task = dict(case["task"], id=case["name"], advanceMinutes=0)
            response = client.post("/v1/calendar/items", json=task)
            assert response.status_code == 200, response.text
            expected = case["occurrences"][0]
            response = client.get("/v1/calendar/occurrences", params={
                "from": expected["key"], "to": expected["key"],
                "at": case["now"], "tz": case["displayZone"],
            })
            assert response.status_code == 200, response.text
            occurrence = next(o for o in response.json()["occurrences"] if o["taskId"] == task["id"])
            assert utc_text(instant(occurrence["due"])) == expected["dueUTC"]
            if task["type"] == "interval":
                assert utc_text(instant(occurrence["start"])) == expected["startUTC"]
                assert instant(occurrence["start"]) < instant(occurrence["due"])
        now = instant("2027-03-14T08:29:59Z")
        assert not any(e["targetId"].startswith("root/2027-03-14") for e in app.state.jobs.scan_reminders(now.timestamp()))
        events = app.state.jobs.scan_reminders(now.timestamp() + 1)
        assert any(e["targetId"] == "root/2027-03-14" for e in events)
        assert app.state.jobs.scan_reminders(now.timestamp() + 1) == []
