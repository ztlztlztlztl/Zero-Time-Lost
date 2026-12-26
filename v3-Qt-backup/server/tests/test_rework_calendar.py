import json
import os
from datetime import datetime, timedelta
from pathlib import Path
import subprocess
from zoneinfo import ZoneInfo

from fastapi.testclient import TestClient

from server.app import create_app


def test_miniprogram_calendar_consumes_server_agenda_response(tmp_path):
    token = "calendar-consumer-token-" + "x" * 32
    app = create_app(path=tmp_path / "calendar-consumer.sqlite", token=token, background=False)
    zone = ZoneInfo("Asia/Shanghai")
    now = datetime.now(zone)
    today = now.date().isoformat()
    tomorrow = (now.date() + timedelta(days=1)).isoformat()
    payloads = [
        {"id": "overdue", "title": "逾期事项", "type": "ddl", "hasDue": True,
         "due": (now - timedelta(days=1)).isoformat(), "repeat": "none", "zone": "Asia/Shanghai"},
        {"id": "today", "title": "今日区间行程", "type": "interval", "hasDue": True,
         "start": (now + timedelta(minutes=1)).isoformat(),
         "due": (now + timedelta(minutes=30)).isoformat(), "repeat": "none", "zone": "Asia/Shanghai"},
        {"id": "tomorrow", "title": "明日全天标签", "type": "label", "hasDue": True,
         "due": f"{tomorrow}T00:00:00+08:00", "repeat": "none", "zone": "Asia/Shanghai"},
    ]
    with TestClient(app, headers={"Authorization": "Bearer " + token}) as client:
        for payload in payloads:
            assert client.post("/v1/calendar/items", json=payload).status_code == 200
        agenda = client.get("/v1/calendar/agenda").json()

    script = r"""
    const assert = require('node:assert/strict');
    const path = require('node:path');
    const root = process.argv[1];
    const agenda = JSON.parse(process.argv[2]);
    const today = process.argv[3];
    const tomorrow = process.argv[4];
    const api = {
      getAgenda: async () => agenda,
      getPublicSettings: async () => ({}),
      getMailMessages: async () => ({ unreadCount: 0 })
    };
    const apiPath = require.resolve(path.join(root, 'miniprogram/utils/api.js'));
    require.cache[apiPath] = { id: apiPath, filename: apiPath, loaded: true, exports: api };
    global.Page = (page) => { global.pages = global.pages || {}; global.pages[path.basename(path.dirname(global.currentPage))] = page; };
    global.wx = { showToast: () => {} };
    global.getApp = () => ({ globalData: { deviceToken: 'paired' } });
    global.currentPage = path.join(root, 'miniprogram/pages/calendar/index.js');
    require(global.currentPage);
    const calendar = global.pages.calendar;
    calendar.setData = (patch) => Object.assign(calendar.data, patch);
    global.currentPage = path.join(root, 'miniprogram/pages/home/index.js');
    require(global.currentPage);
    const home = global.pages.home;
    home.setData = (patch) => Object.assign(home.data, patch);
    (async () => {
      await calendar.loadAgenda();
      const RealDate = Date;
      global.Date = class extends RealDate {
        constructor(...args) { return args.length ? new RealDate(...args) : new RealDate(`${today}T12:00:00+08:00`); }
        static now() { return new RealDate(`${today}T12:00:00+08:00`).getTime(); }
      };
      await home.loadData();
      global.Date = RealDate;
      assert.ok(calendar.data.overdue.some((item) => item.taskId === 'overdue'));
      assert.ok(calendar.data.groups.some((group) => group.date === today && group.items.some((item) => item.taskId === 'today')));
      assert.ok(calendar.data.groups.some((group) => group.date === tomorrow && group.items.some((item) => item.taskId === 'tomorrow')));
      assert.ok(home.data.todayItems.some((item) => item.taskId === 'today'));
      api.getAgenda = async () => { throw new Error('agenda request failed'); };
      await calendar.loadAgenda();
      await home.loadData();
      assert.match(calendar.data.agendaError, /agenda request failed/);
      assert.match(home.data.agendaError, /agenda request failed/);
      const fs = require('node:fs');
      assert.match(fs.readFileSync(path.join(root, 'miniprogram/pages/calendar/index.wxml'), 'utf8'), /bindtap="loadAgenda"/);
      assert.match(fs.readFileSync(path.join(root, 'miniprogram/pages/home/index.wxml'), 'utf8'), /bindtap="loadData"/);
    })().catch((error) => { console.error(error); process.exitCode = 1; });
    """
    env = dict(os.environ, TZ="Asia/Shanghai")
    result = subprocess.run([
        "node", "-e", script, str(Path(__file__).resolve().parents[2]), json.dumps(agenda), today, tomorrow,
    ], capture_output=True, text=True, encoding="utf-8", env=env)
    assert result.returncode == 0, result.stderr


def test_miniprogram_local_today_and_almanac_contract():
    script = r"""
    const assert = require('node:assert/strict');
    const path = require('node:path');
    const root = process.argv[1];
    const RealDate = Date;
    global.Date = class extends RealDate {
      constructor(...args) { return args.length ? new RealDate(...args) : new RealDate('2025-01-01T00:30:00+08:00'); }
      static now() { return new RealDate('2025-01-01T00:30:00+08:00').getTime(); }
    };
    const api = {
      getOccurrences: async () => ({ occurrences: [] }),
      getAlmanac: async () => ({ days: [{ date: '2025-01-01', lunarDay: '初二', festivals: ['元旦'], statutory: { isOffDay: true, badge: '休' } }] })
    };
    const apiPath = require.resolve(path.join(root, 'miniprogram/utils/api.js'));
    require.cache[apiPath] = { id: apiPath, filename: apiPath, loaded: true, exports: api };
    global.Page = (page) => { global.pages = page; };
    global.wx = { showToast: () => {} };
    global.currentPage = path.join(root, 'miniprogram/pages/calendar/index.js');
    require(global.currentPage);
    const calendar = global.pages;
    calendar.setData = (patch) => Object.assign(calendar.data, patch);
    assert.equal(calendar.data.selectedDate, '2025-01-01');
    assert.equal(calendar.data.formDate, '2025-01-01');
    calendar.loadMonth().then(() => {
      const janFirst = calendar.data.cells.find((cell) => cell.date === '2025-01-01');
      assert.equal(janFirst.lunar, '元旦');
      assert.equal(janFirst.holiday, 'rest');
    }).catch((error) => { console.error(error); process.exitCode = 1; });
    """;
    env = dict(os.environ, TZ="Asia/Shanghai")
    result = subprocess.run([
        "node", "-e", script, str(Path(__file__).resolve().parents[2]),
    ], capture_output=True, text=True, encoding="utf-8", env=env)
    assert result.returncode == 0, result.stderr
