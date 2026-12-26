import logging
import re

from server.jobs import Jobs
from server.store import Store


def test_tick_failures_share_correlation_without_sensitive_values(tmp_path, monkeypatch, caplog):
    jobs = Jobs(Store(tmp_path / "jobs.sqlite"))

    def fail():
        raise ValueError("private-key-secret@example.test")

    monkeypatch.setattr(jobs, "scan_reminders", fail)
    monkeypatch.setattr(jobs, "scan_daily_brief", fail)
    monkeypatch.setattr(jobs, "sync_holidays", lambda: None)
    monkeypatch.setattr(jobs, "deliver_pending", lambda: None)
    try:
        with caplog.at_level(logging.WARNING, logger="ztl.jobs"):
            jobs.tick()
        messages = [record.getMessage() for record in caplog.records if record.name == "ztl.jobs"]
        assert len(messages) == 2
        ids = [re.search(r"jobId=([0-9a-f]{32})", message) for message in messages]
        assert all(ids), messages
        assert len({match.group(1) for match in ids}) == 1
        assert all("category=ValueError" in message for message in messages)
        assert "private-key" not in caplog.text
        assert "secret@example.test" not in caplog.text
    finally:
        jobs.close()
