"""DeepSeek shallow Agent: parameter extraction, web search, confirmation cards, and Daily Brief."""

import datetime as dt
import json
import logging
import os
import pathlib
import urllib.error
import urllib.request
import uuid
from contextvars import ContextVar

from . import validation
from . import calendar_engine, record_service

log = logging.getLogger("ztl.agent")

DEEPSEEK_CHAT_URL = "https://api.deepseek.com/chat/completions"
DEEPSEEK_SEARCH_URL = "https://api.deepseek.com/v1/tools/search"
GUIDE_PATH = pathlib.Path(__file__).with_name("agent_guide.md")
request_id = ContextVar("request_id", default="")


class AgentUpstreamError(ValueError):
    def __init__(self, message, code="upstream_unavailable", status=None):
        super().__init__(message)
        self.code = code
        self.status = status


def upstream_failure(exc):
    if isinstance(exc, AgentUpstreamError):
        return exc
    if isinstance(exc, urllib.error.HTTPError):
        messages = {
            401: ("upstream_auth", "DeepSeek API Key 无效，请在设置中更新"),
            402: ("upstream_balance", "DeepSeek 余额不足，请检查账户余额"),
            429: ("upstream_rate_limit", "DeepSeek 请求过于频繁，请稍后重试"),
        }
        code, message = messages.get(exc.code, ("upstream_unavailable", "DeepSeek 服务暂时不可用，请稍后重试"))
        return AgentUpstreamError(message, code, exc.code)
    if isinstance(exc, TimeoutError) or isinstance(exc, urllib.error.URLError) and isinstance(exc.reason, TimeoutError):
        return AgentUpstreamError("DeepSeek 连接超时，请检查网络后重试", "upstream_timeout")
    if isinstance(exc, (ValueError, KeyError, IndexError, TypeError)):
        return AgentUpstreamError("DeepSeek 响应格式无效，请重试", "upstream_format")
    return AgentUpstreamError("DeepSeek 服务暂时不可用，请检查 API Key 与网络后重试")


def validate_reply(raw):
    parsed = json.loads(raw) if isinstance(raw, str) else raw
    if not isinstance(parsed, dict) or not isinstance(parsed.get("reply"), str) or not isinstance(parsed.get("params"), dict):
        raise ValueError("reply schema")
    if parsed.get("action") not in ("none", "create_calendar", "create_note", "mute_sender", "web_search"):
        raise ValueError("action schema")
    if "summary" in parsed and not isinstance(parsed["summary"], str):
        raise ValueError("summary schema")
    params = parsed["params"]
    strings = ("title", "type", "repeat", "due", "endAt", "startAt", "start", "note", "tags", "target", "body", "content", "pattern", "reason", "query")
    if any(k in params and not isinstance(params[k], str) for k in strings):
        raise ValueError("params schema")
    if "kind" in params:
        expected = str if parsed["action"] == "mute_sender" else int
        if type(params["kind"]) is not expected:
            raise ValueError("kind schema")
    if "remind" in params and type(params["remind"]) is not bool:
        raise ValueError("remind schema")
    return parsed


def load_guide():
    if GUIDE_PATH.exists():
        return GUIDE_PATH.read_text(encoding="utf-8")
    return "你是 Z.T.L 智能助手，请输出 JSON: {\"reply\": \"...\", \"action\": \"none\", \"params\": {}, \"summary\": \"\"}."


def _post_json(url, api_key, payload, timeout=25):
    data = json.dumps(payload, ensure_ascii=False).encode("utf-8")
    req = urllib.request.Request(
        url,
        data=data,
        headers={
            "Content-Type": "application/json",
            "Authorization": f"Bearer {api_key}",
        },
        method="POST",
    )
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        return json.loads(resp.read().decode("utf-8"))


class AgentService:
    def __init__(self, store, chat_caller=None, search_caller=None):
        self.store = store
        self.chat_caller = chat_caller or self._default_chat_caller
        self.search_caller = search_caller or self._default_search_caller

    @staticmethod
    def _default_chat_caller(api_key, model, messages, json_mode=True):
        payload = {
            "model": model or "deepseek-chat",
            "messages": messages,
            "temperature": 0.2,
        }
        if json_mode:
            payload["response_format"] = {"type": "json_object"}
        data = _post_json(DEEPSEEK_CHAT_URL, api_key, payload, timeout=30)
        return data["choices"][0]["message"]["content"]

    @staticmethod
    def _default_search_caller(api_key, query, count=5):
        data = _post_json(
            DEEPSEEK_SEARCH_URL,
            api_key,
            {"query": query, "count": count, "need_content": False},
            timeout=20,
        )
        return data.get("results", [])

    def _resolve_api_key(self):
        cfg = self.store.get_agent_config()
        return (cfg.get("apiKey") or "").strip(), cfg

    def test_connection(self):
        api_key, cfg = self._resolve_api_key()
        if not api_key:
            raise AgentUpstreamError("尚未配置 DeepSeek API Key，请在设置中保存后重试", "missing_key")
        try:
            validate_reply(self.chat_caller(api_key, cfg.get("model", "deepseek-chat"), [
                {"role": "user", "content": '请返回 JSON {"reply":"连接成功","action":"none","params":{}}'}], True))
        except Exception as exc:
            raise upstream_failure(exc) from exc
        return {"ok": True, "message": "DeepSeek 连接成功"}

    def build_context(self):
        now = dt.datetime.now().strftime("%Y-%m-%d %H:%M (%A)")
        calendars = [r["payload"] for r in self.store.list_objects("calendar")][:15]
        notes = [r["payload"] for r in self.store.list_objects("note")][:15]
        mutes = self.store.list_mutes()[:10]
        return (
            f"当前时间: {now}\n"
            f"近期日程/DDL({len(calendars)}): {json.dumps(calendars, ensure_ascii=False)}\n"
            f"纸条/书签({len(notes)}): {json.dumps(notes, ensure_ascii=False)}\n"
            f"已静音发件人({len(mutes)}): {json.dumps(mutes, ensure_ascii=False)}"
        )

    def prepare_action(self, action_type, params, summary):
        if action_type == "create_calendar":
            title = (params.get("title") or "").strip()
            if not title:
                return None, "创建日程/DDL需要提供标题，请补充一下。"
            cal_type = str(params.get("type") or "ddl").strip()
            repeat = str(params.get("repeat") or "none").strip()
            due = (params.get("due") or params.get("endAt") or params.get("startAt") or "").strip()
            start = (params.get("start") or params.get("startAt") or "").strip()
            has_due = bool(due)
            payload = {
                "title": title,
                "type": cal_type,
                "repeat": repeat,
                "hasDue": has_due,
                "done": False,
                "paused": False,
                "remind": bool(params.get("remind", True)) if (cal_type == "ddl" and has_due) else False,
                "note": "" if cal_type == "label" else str(params.get("note") or ""),
                "tags": "" if cal_type == "label" else str(params.get("tags") or ""),
                "instances": {},
                "excluded": [],
                "consumed": [],
                "templateHistory": [],
            }
            if has_due:
                payload["due"] = due
            if cal_type == "label" and has_due:
                payload["labelDate"] = due[:10]
            if cal_type == "interval" and start:
                payload["start"] = start
            try:
                validation.calendar(payload)
            except ValueError as exc:
                return None, f"日程参数不完整或无效（{exc}），请确认时间或类型。"
            return self.store.create_pending_action(action_type, payload, summary or f"创建日程：{title}"), None

        if action_type == "create_note":
            title = (params.get("title") or "").strip()
            if not title:
                return None, "创建纸条或书签需要标题，请告诉我具体内容。"
            target = str(params.get("target") or "").strip()
            kind = int(params.get("kind", 1 if target.startswith(("http://", "https://")) else 2))
            if kind == 1:
                payload = {
                    "kind": 1,
                    "targetType": "website",
                    "title": title,
                    "target": target,
                    "tags": str(params.get("tags") or ""),
                }
            else:
                kind = 2
                payload = {
                    "kind": 2,
                    "title": title,
                    "body": str(params.get("body") or params.get("content") or ""),
                    "tags": str(params.get("tags") or ""),
                }
            try:
                validation.note(payload)
            except ValueError as exc:
                return None, f"笔记/书签参数无效（{exc}），请补充。"
            label = "书签" if kind == 1 else "纸条"
            return self.store.create_pending_action(action_type, payload, summary or f"创建{label}：{title}"), None

        if action_type == "mute_sender":
            pattern = (params.get("pattern") or "").strip().lower()
            kind = (params.get("kind") or ("email" if "@" in pattern else "domain")).strip()
            if not pattern or kind not in ("email", "domain"):
                return None, "静音发件人需要提供有效的邮箱地址或域名。"
            clean = {"pattern": pattern, "kind": kind, "reason": params.get("reason") or ""}
            return self.store.create_pending_action(action_type, clean, summary or f"静音发件人：{pattern}"), None

        return None, None

    def capabilities(self, allow_write_actions):
        examples = ["今天有哪些日程？", "帮我查看近期待办"]
        descriptions = ["询问已有日程和待办等信息"]
        if allow_write_actions:
            examples += ["明天下午五点前交报告", "记一条纸条，标题是读书清单", "收藏网址 https://example.org", "静音来自 news@example.org 的邮件"]
            descriptions += ["创建日程或截止事项", "创建纸条或书签", "静音邮件发件人（以上写入操作需要确认）"]
        else:
            descriptions.append("设备端只能查询，写入操作请在桌面端完成")
        if self.store.get_agent_config().get("webSearchEnabled", True):
            examples.append("联网查一下今天的科技新闻")
            descriptions.append("联网搜索（普通对话和搜索需要配置 API Key）")
        else:
            descriptions.append("联网搜索当前已关闭（普通对话需要配置 API Key）")
        return {"examples": examples, "help": "可用能力：\n" + "\n".join("• " + item for item in descriptions)}

    def chat(self, user_text):
        return self._chat(user_text, allow_write_actions=True)

    def chat_readonly(self, user_text):
        return self._chat(user_text, allow_write_actions=False)

    def _chat(self, user_text, allow_write_actions):
        text = (user_text or "").strip()
        if not text:
            raise ValueError("消息内容不能为空")

        user_msg = self.store.append_chat_message("user", text)
        if text == "帮助":
            reply = self.capabilities(allow_write_actions)["help"]
            bot_msg = self.store.append_chat_message("assistant", reply)
            return {"userMessage": user_msg, "assistantMessage": bot_msg, "pendingAction": None}
        api_key, cfg = self._resolve_api_key()
        if not api_key:
            raise AgentUpstreamError("尚未配置 DeepSeek API Key，请在设置中保存后重试", "missing_key")

        guide = load_guide()
        ctx = self.build_context()
        history = self.store.list_chat_messages(limit=10)
        messages = [
            {"role": "system", "content": f"{guide}\n\n## 当前用户上下文\n{ctx}"},
        ]
        for item in history[:-1]:
            if item["role"] in ("user", "assistant"):
                messages.append({"role": item["role"], "content": item["content"]})
        messages.append({"role": "user", "content": text})

        try:
            raw = self.chat_caller(api_key, cfg.get("model", "deepseek-chat"), messages, True)
            parsed = validate_reply(raw)
        except Exception as exc:
            raise upstream_failure(exc) from exc

        action = str(parsed.get("action") or "none").strip()
        params = parsed.get("params") if isinstance(parsed.get("params"), dict) else {}
        summary = str(parsed.get("summary") or "").strip()
        reply = str(parsed.get("reply") or "").strip() or "好的，已收到。"

        if action == "web_search":
            query = str(params.get("query") or text).strip()
            if not cfg.get("webSearchEnabled", True):
                reply = "联网搜索功能当前已在设置中关闭。"
                bot_msg = self.store.append_chat_message("assistant", reply)
                return {"userMessage": user_msg, "assistantMessage": bot_msg, "pendingAction": None}
            try:
                results = self.search_caller(api_key, query, 5)
                if not isinstance(results, list) or any(not isinstance(r, dict) for r in results):
                    raise ValueError("search schema")
                snippets = "\n".join(
                    f"- [{r.get('title', '无标题')}]({r.get('url', '')}): {r.get('snippet') or r.get('summary') or ''}"
                    for r in results[:5]
                )
                synth_messages = [
                    {"role": "system", "content": "请基于以下联网搜索结果，用简洁中文直接回答用户问题，并在末尾附上参考链接。"},
                    {"role": "user", "content": f"问题：{text}\n\n搜索结果：\n{snippets or '无结果'}"},
                ]
                reply = self.chat_caller(api_key, cfg.get("model", "deepseek-chat"), synth_messages, False)
                if not isinstance(reply, str) or not reply.strip():
                    raise ValueError("empty search reply")
            except Exception as exc:
                raise upstream_failure(exc) from exc
            bot_msg = self.store.append_chat_message("assistant", reply)
            return {"userMessage": user_msg, "assistantMessage": bot_msg, "pendingAction": None}

        if not allow_write_actions and action in ("create_calendar", "create_note", "mute_sender"):
            reply = "小程序端为只读设备，不能发起写入操作；请在桌面端完成。"
            action = "none"

        pending = None
        if action in ("create_calendar", "create_note", "mute_sender"):
            pending, err_reply = self.prepare_action(action, params, summary)
            if err_reply:
                reply = err_reply

        bot_msg = self.store.append_chat_message("assistant", reply, pending["id"] if pending else "")
        return {"userMessage": user_msg, "assistantMessage": bot_msg, "pendingAction": pending}

    def confirm_action(self, action_id, wecom_msg_id=""):
        return self._confirm_action(action_id, wecom_msg_id, allow_write_actions=True)

    def confirm_action_readonly(self, action_id):
        return self._confirm_action(action_id, allow_write_actions=False)

    def _confirm_action(self, action_id, wecom_msg_id="", allow_write_actions=True):
        def apply(db, action):
            atype = action["actionType"]
            if not allow_write_actions:
                raise PermissionError("小程序端为只读设备，不能确认写入操作")
            params = action["params"]
            if atype == "create_calendar":
                now = dt.datetime.now(dt.timezone.utc).astimezone(calendar_engine.zone_of(calendar_engine.DEFAULT_TZ))
                payload = record_service.prepare_calendar(params, now)
                self.store._put(db, "calendar", payload["id"], payload, False)
            elif atype == "create_note":
                kind = int(params.get("kind", 2))
                if kind == 1 and "targetType" not in params:
                    params = {**params, "targetType": "website"}
                note = record_service.prepare_note(params)
                self.store._put(db, "note", note["id"], note, False)
                order_id = str(kind)
                order = db.execute("SELECT * FROM objects WHERE kind='order' AND id=?", (order_id,)).fetchone()
                order_payload = json.loads(order["payload"]) if order and not order["deleted"] else {"ids": []}
                ids = list(order_payload.get("ids") or [])
                if note["id"] not in ids:
                    ids.append(note["id"])
                self.store._put(db, "order", order_id, {"ids": ids}, False)
            elif atype == "mute_sender":
                pattern, kind = self.store.normalize_mute(params["pattern"])
                db.execute("INSERT OR REPLACE INTO muted_senders(pattern,kind,reason,created_at) VALUES(?,?,?,?)",
                           (pattern, kind, str(params.get("reason") or "")[:200], int(dt.datetime.now().timestamp())))
            else:
                raise ValueError(f"不支持的操作类型: {atype}")

        updated, outcome = self.store.execute_pending_action(action_id, apply, wecom_msg_id)
        if outcome == "duplicate":
            return {"id": action_id, "status": "duplicate", "summary": ""}
        if outcome == "missing":
            raise LookupError("待确认操作不存在")
        if outcome != "executed":
            raise ValueError(f"操作状态为 {updated['status']}，无法重复确认")
        return updated

    def cancel_action(self, action_id, allow_write_actions=True):
        action = self.store.get_pending_action(action_id)
        if not action:
            raise LookupError("待确认操作不存在")
        if not allow_write_actions:
            raise PermissionError("小程序端为只读设备，不能取消写入操作")
        if action["status"] != "pending":
            return action
        updated = self.store.update_pending_action(action_id, "cancelled")
        if updated is None:
            raise LookupError("待确认操作不存在")
        self.store.append_chat_message("assistant", f"已取消操作：{action['summary']}")
        return updated

    def build_daily_brief(self, now=None):
        settings = self.store.get("settings", "shared")
        config = settings["payload"] if settings and not settings["deleted"] else {}
        zone_name = config.get("calendar", {}).get("zone") or calendar_engine.DEFAULT_TZ
        zone = calendar_engine.zone_of(zone_name)
        now = now or dt.datetime.now(zone)
        now = now.replace(tzinfo=zone) if now.tzinfo is None else now.astimezone(zone)
        today = now.date().isoformat()
        tasks = [r["payload"] for r in self.store.list_objects("calendar")]
        occurrences = calendar_engine.range_occurrences(tasks, now.date(), now.date(), now, zone_name)
        valid = [o for o in occurrences if not o.get("paused") and not o.get("deleted")]
        ddls = [o for o in valid if o.get("type") == "ddl" and o.get("due")]
        overdue = calendar_engine.agenda_view(tasks, now, zone_name)["overdue"]
        labels = [o["title"] for o in valid if o.get("type") == "label" and o.get("title")]
        weather_config = config.get("weather", {})
        cities = weather_config.get("savedCities", [])
        index = weather_config.get("currentCityIndex", -1)
        weather = "天气不可用"
        if type(index) is int and 0 <= index < len(cities):
            city = cities[index]
            with self.store.connect() as db:
                row = db.execute("SELECT payload FROM weather WHERE city=?", (city.get("code", ""),)).fetchone()
            cached = json.loads(row[0]) if row else {}
            if cached.get("weather") and cached.get("temperature") is not None:
                weather = {"city": city.get("name", ""), "weather": cached["weather"], "temperature": cached["temperature"]}
        unread = self.store.mail_page("", "", False, False, 1, 0, None, 0, None)[2]
        return {"id": "daily_brief:" + today, "date": today, "timezone": zone_name, "weather": weather,
                "labels": labels, "ddl": {"total": len(ddls), "unfinished": sum(not o.get("done") for o in ddls),
                "overdueBeforeToday": sum(o.get("date", "") < today for o in overdue)}, "unreadCount": unread}

    @staticmethod
    def render_daily_brief(brief):
        weather = brief["weather"]
        if isinstance(weather, dict):
            weather = " · ".join(str(weather[k]) + ("°C" if k == "temperature" else "") for k in ("city", "weather", "temperature") if weather.get(k) not in (None, ""))
        ddl = brief["ddl"]
        return (f"【Z.T.L 每日简报 · {brief['date']}】\n天气：{weather}\n"
                f"今日标签：{'、'.join(brief['labels']) or '无'}\n"
                f"DDL：今日共 {ddl['total']} 个，未完成 {ddl['unfinished']} 个，另有 {ddl['overdueBeforeToday']} 个往日逾期\n"
                f"邮件：还有 {brief['unreadCount']} 封非静音未读邮件")

    def generate_daily_brief(self, now=None):
        return self.render_daily_brief(self.build_daily_brief(now))
