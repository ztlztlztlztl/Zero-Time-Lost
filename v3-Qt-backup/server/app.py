import base64
import hmac
import os
import hashlib
import json
import uuid
import logging
import time
from datetime import date, datetime, timedelta
from pathlib import Path
from contextlib import asynccontextmanager
from typing import Literal, Optional
from zoneinfo import ZoneInfo

import httpx
from fastapi import APIRouter, Depends, FastAPI, Header, HTTPException, Query, Request
from pydantic import BaseModel, Field, model_validator

from .jobs import Jobs, worker
from .store import Store, encode
from . import almanac, calendar_engine, validation, record_service

from fastapi.responses import HTMLResponse, PlainTextResponse, Response, JSONResponse
from . import landing
from .agent import AgentService, AgentUpstreamError, request_id
from .wecom import WeComService, WeComUpstreamError

CAPABILITIES = ["sync", "mail", "weather", "cloud-v3", "calendar-engine", "almanac", "vault", "pairing", "mute", "reminders", "desktop-reminders", "agent", "wecom"]


class ReminderAck(BaseModel):
    eventKey: str = Field(min_length=1)


class Mutation(BaseModel):
    op: str = Field(min_length=1, max_length=128)
    kind: Literal["calendar", "note", "order", "settings", "mailflag"]
    id: str = Field(min_length=1, max_length=256)
    base: int = Field(ge=0)
    deleted: bool = False
    payload: dict

    @model_validator(mode="after")
    def check_payload(self):
        if len(encode(self.payload).encode()) > 4 * 1024 * 1024:
            raise ValueError("记录超过 4 MiB")
        if not self.deleted:
            if self.kind in ("calendar", "note") and self.payload.get("id") != self.id:
                raise ValueError("记录 ID 不匹配")
            if self.kind == "calendar":
                validation.calendar(self.payload)
            if self.kind == "note" and not (self.payload.get("kind") == 2 or
                    self.payload.get("kind") == 1 and self.payload.get("targetType") == "website" or
                    self.payload.get("kind") == 1 and self.payload.get("desktopOnly") is True):
                raise ValueError("只同步普通纸条和网站书签")
            if self.kind == "note":
                validation.note(self.payload)
            if self.kind == "settings":
                p = self.payload
                if self.id != "shared" or not all(k in p for k in ("weather", "mail", "calendar", "noteTags", "weatherKey", "accounts")):
                    raise ValueError("共享设置字段不完整")
                if not all(isinstance(p[k], dict) for k in ("weather", "mail", "calendar")) or not isinstance(p["accounts"], list) or not isinstance(p["noteTags"], list):
                    raise ValueError("共享设置格式无效")
                interval = p["mail"].get("pollingInterval", 5)
                if type(interval) is not int or interval != -1 and not 1 <= interval <= 1440:
                    raise ValueError("邮件轮询间隔无效")
                if len(p["accounts"]) > 100:
                    raise ValueError("邮箱数量超过限制")
                for account in p["accounts"]:
                    if not isinstance(account, dict) or not all(isinstance(account.get(k), str) and account[k] for k in ("address", "server", "port", "code")):
                        raise ValueError("邮箱任务设置不完整")
                    if not account["port"].isdigit() or not 1 <= int(account["port"]) <= 65535:
                        raise ValueError("邮箱端口无效")
                validation.settings(p)
            if self.kind == "order" and (self.id not in ("1", "2") or not isinstance(self.payload.get("ids"), list) or
                    not all(isinstance(i, str) and i for i in self.payload["ids"])):
                raise ValueError("排序数据无效")
            if self.kind == "mailflag":
                address, uid = self.payload.get("address", ""), self.payload.get("uid", "")
                if not isinstance(address, str) or not isinstance(uid, str) or not address or not uid or self.id != hashlib.sha256((address + "\0" + uid).encode()).hexdigest():
                    raise ValueError("邮件状态标识无效")
                if not all(isinstance(self.payload.get(k), bool) for k in ("read", "starred", "hidden")):
                    raise ValueError("邮件状态无效")
        return self


class MailRequest(BaseModel):
    address: str = Field(min_length=1, max_length=320)
    command: Literal["sync", "history", "body", "restore"]
    id: str = ""
    cursor: int = Field(default=0, ge=0)
    validity: str = ""
    before: int = Field(default=0, ge=0)
    force: bool = False
    retryUids: list[int] = Field(default_factory=list, max_length=200)


class PairRequest(BaseModel):
    code: str = Field(default="", max_length=16)
    wxCode: str = Field(min_length=1, max_length=256)
    name: str = Field(default="WeChat MiniProgram", max_length=64)


class ReloginRequest(BaseModel):
    wxCode: str = Field(min_length=1, max_length=256)


class OccurrenceAction(BaseModel):
    itemId: str = Field(min_length=1, max_length=256)
    key: str = Field(min_length=1, max_length=64)
    action: Literal["complete", "uncomplete", "delete_occurrence", "snooze", "override"]
    values: dict = Field(default_factory=dict)


class OrderBody(BaseModel):
    ids: list[str] = Field(max_length=100000)


class VaultMetaBody(BaseModel):
    meta: dict
    base: Optional[int] = Field(default=None, ge=0)
    items: Optional[list[dict]] = None
    op: Optional[str] = Field(default=None, max_length=128)


class VaultItemBody(BaseModel):
    item: dict
    base: Optional[int] = Field(default=None, ge=0)
    op: Optional[str] = Field(default=None, max_length=128)


class MuteBody(BaseModel):
    pattern: str = Field(min_length=1, max_length=330)
    reason: str = Field(default="", max_length=200)


def create_app(path=None, token=None, background=True, wx_resolver=None):
    store = Store(path or os.environ.get("ZTL_DB", "server/data/ztl.sqlite"))
    token = token if token is not None else os.environ.get("ZTL_TOKEN", "")
    jobs = Jobs(store, holiday_sync=background)
    agent_svc = AgentService(store)
    wecom_svc = WeComService(store, agent_svc)
    jobs.notifier = wecom_svc.notify_event

    @asynccontextmanager
    async def lifespan(app):
        if not token or len(token) < 32:
            raise RuntimeError("Set a random ZTL_TOKEN (at least 32 characters)")
        if background:
            jobs.start()
        yield
        jobs.close()

    def principal(authorization: str = Header(default="")):
        if token and hmac.compare_digest(authorization.encode(), ("Bearer " + token).encode()):
            return {"role": "admin"}
        if authorization.startswith("Bearer "):
            device = store.authenticate_device(authorization[7:])
            if device:
                return {"role": "device", "device": device}
        raise HTTPException(401, "访问令牌无效")

    def require_client(who=Depends(principal)):
        return who

    def require_admin(who=Depends(principal)):
        if who["role"] != "admin":
            raise HTTPException(403, "该操作仅限管理令牌")
        return who

    app = FastAPI(title="Z.T.L personal cloud", lifespan=lifespan, docs_url=None, redoc_url=None, openapi_url=None)
    @app.middleware("http")
    async def correlate_request(request: Request, call_next):
        request.state.request_id = uuid.uuid4().hex
        context = request_id.set(request.state.request_id)
        try:
            response = await call_next(request)
            response.headers["X-Request-ID"] = request.state.request_id
            return response
        finally:
            request_id.reset(context)

    @app.exception_handler(AgentUpstreamError)
    async def agent_error(request: Request, exc: AgentUpstreamError):
        identity = request.state.request_id
        logging.getLogger("ztl.agent").warning("requestId=%s errorCode=%s upstreamStatus=%s", identity, exc.code, exc.status)
        return JSONResponse(status_code=502, content={"detail": str(exc), "errorCode": exc.code, "requestId": identity})
    app.state.store, app.state.jobs = store, jobs
    app.state.wecom = wecom_svc
    public_router = APIRouter()
    client = APIRouter(dependencies=[Depends(require_client)])
    admin = APIRouter(dependencies=[Depends(require_admin)])

    # ----------------------------------------------------------- helpers
    def zone_param(name):
        try:
            return ZoneInfo(name)
        except Exception:
            raise HTTPException(422, "时区无效") from None

    def instant_param(at):
        if not at:
            return None
        try:
            value = datetime.fromisoformat(at.replace("Z", "+00:00"))
        except ValueError:
            raise HTTPException(422, "时间无效") from None
        if value.tzinfo is None:
            raise HTTPException(422, "时间需要时区")
        return value

    def now_in(tz_name, at=None):
        return instant_param(at) or datetime.now(zone_param(tz_name))

    def calendar_tasks():
        return [r["payload"] for r in store.list_objects("calendar")]

    def write(kind, identity, payload, base, deleted=False):
        result = store.mutate(dict(op=str(uuid.uuid4()), kind=kind, id=identity, base=base, deleted=deleted, payload=payload))
        if not result["ok"]:
            raise HTTPException(409, "记录已被其他设备修改，请刷新后重试")
        return result["record"]

    def order_ids(category):
        record = store.get("order", category)
        return list(record["payload"]["ids"]) if record and not record["deleted"] else []

    def set_order(category, ids):
        record = store.get("order", category)
        if record and record["payload"].get("ids") == ids and not record["deleted"]:
            return
        write("order", category, {"ids": ids}, record["rev"] if record else 0)

    def validate_failure(error):
        raise HTTPException(422, str(error)) from error

    def mail_accounts():
        return {
            item["address"]
            for item in jobs.config().get("accounts", [])
            if isinstance(item, dict) and isinstance(item.get("address"), str)
        }

    def require_writable_mail(address, uid):
        if address not in mail_accounts() or uid.startswith("legacy:"):
            raise HTTPException(409, "旧账号归档邮件为只读")

    def matching_mail_ids(db, address, uid):
        return [row[0] for row in db.execute(
            "SELECT id FROM mail WHERE address=? AND substr(id,instr(id,':')+1)=? LIMIT 2",
            (address, uid),
        )]

    async def resolve_openid(wx_code):
        if wx_resolver:
            return wx_resolver(wx_code)
        mp_cfg = store.get_miniprogram_config()
        legacy_cfg = jobs.config().get("miniProgram", {})
        app_id = mp_cfg.get("appId") or legacy_cfg.get("appId") or ""
        app_secret = mp_cfg.get("appSecret") or legacy_cfg.get("appSecret") or ""
        if app_id and app_secret:
            try:
                async with httpx.AsyncClient(timeout=10) as http:
                    response = await http.get("https://api.weixin.qq.com/sns/jscode2session", params=dict(
                        appid=app_id, secret=app_secret, js_code=wx_code, grant_type="authorization_code"))
                response.raise_for_status()
                data = response.json()
            except (httpx.HTTPError, ValueError):
                raise HTTPException(502, "微信登录服务暂不可用") from None
            if not isinstance(data, dict):
                raise HTTPException(502, "微信登录服务暂不可用")
            errcode = data.get("errcode", 0)
            if type(errcode) is int and errcode in (40029, 40163):  # Invalid or already used login code.
                raise HTTPException(401, "微信登录凭证无效")
            openid = data.get("openid")
            if type(errcode) is not int or errcode != 0 or not isinstance(openid, str) or not openid.strip():
                raise HTTPException(502, "微信登录服务暂不可用")
            return openid
        raise HTTPException(400, "尚未配置小程序 AppID / AppSecret")

    # ------------------------------------------------------ v2 endpoints
    @client.get("/health")
    def health():
        with store.connect() as db:
            states = {r[0]: json.loads(r[1]) for r in db.execute("SELECT * FROM job_status")}
            head = db.execute("SELECT COALESCE(MAX(rev),0) FROM changes").fetchone()[0]
            usage = {table: db.execute("SELECT COUNT(*) FROM " + table).fetchone()[0] for table in ("objects", "changes", "receipts", "mail")}
        release = Path(__file__).with_name("release.json")
        version = json.loads(release.read_text()).get("version", "development") if release.exists() else "development"
        return {"ok": True, "protocol": 1, "schemaVersion": 3, "serverVersion": version, "capabilities": CAPABILITIES,
                "dataset": store.dataset, "head": head, "jobs": states, "storage": usage, "databaseBytes": Path(store.path).stat().st_size}

    @client.post("/v1/mutate")
    def mutate(request: Mutation, who=Depends(principal)):
        if request.kind == "settings" and who["role"] != "admin":
            raise HTTPException(403, "共享设置仅限管理令牌修改")
        if request.kind in ("note", "order") and who["role"] != "admin":
            raise HTTPException(403, "小程序端 Note 与书签为只读")
        if request.kind == "mailflag":
            existing = store.get("mailflag", request.id) if request.deleted else None
            payload = existing["payload"] if existing else request.payload
            if payload.get("address") and payload.get("uid"):
                require_writable_mail(payload["address"], payload["uid"])
        try:
            return store.mutate(request.model_dump())
        except ValueError as error:
            raise HTTPException(409, str(error)) from error

    @admin.get("/v1/changes")
    def changes(cursor: int = Query(0, ge=0), limit: int = Query(100, ge=1, le=500)):
        try:
            return store.changes(cursor, limit)
        except ValueError as error:
            raise HTTPException(409, str(error)) from error

    @client.post("/v1/mail")
    def mail(request: MailRequest):
        try:
            return {"ok": True, "data": jobs.mail_request(request.model_dump())}
        except Exception as error:
            return {"ok": False, "error": worker.failure_message(error)}

    @client.get("/v1/weather/{city}")
    def weather(city: str, refresh: bool = False):
        if not city.isascii() or not city.isdigit() or len(city) != 6:
            raise HTTPException(422, "城市编码无效")
        return jobs.weather(city, refresh)

    # ------------------------------------------------ pairing and devices
    def auth_budget(buckets):
        retry_after = store.reserve_auth_attempt(buckets)
        if retry_after:
            raise HTTPException(429, "尝试过于频繁，请稍后重试", headers={"Retry-After": str(retry_after)})

    @admin.post("/v1/devices/pair-code")
    def pair_code():
        return store.create_pair_code()

    @public_router.post("/v1/devices/pair")
    async def pair(request: PairRequest, http_request: Request):
        address = http_request.client.host if http_request.client else "unknown"
        auth_budget([("auth:ip:" + address, 30), ("pair:code:" + request.code, 10)])
        openid = await resolve_openid(request.wxCode)
        auth_budget([("pair:openid:" + openid, 10), ("pair:identity-code:" + openid + "\0" + request.code, 5)])
        try:
            return store.pair_device(request.code, openid, request.name)
        except PermissionError as error:
            raise HTTPException(401, str(error)) from error
        except ValueError as error:
            raise HTTPException(409, str(error)) from error

    @public_router.post("/v1/devices/relogin")
    async def relogin(request: ReloginRequest, http_request: Request):
        address = http_request.client.host if http_request.client else "unknown"
        auth_budget([("auth:ip:" + address, 30)])
        openid = await resolve_openid(request.wxCode)
        auth_budget([("relogin:openid:" + openid, 5)])
        try:
            return store.relogin_device(openid)
        except PermissionError as error:
            raise HTTPException(401, str(error)) from error

    @admin.get("/v1/devices")
    def devices():
        return {"devices": store.list_devices()}

    @admin.delete("/v1/devices/{device_id}")
    def revoke(device_id: str):
        return {"ok": store.revoke_device(device_id)}

    # ------------------------------------------------ calendar and almanac
    @client.get("/v1/calendar/agenda")
    def agenda(tz: str = calendar_engine.DEFAULT_TZ, showCompleted: bool = False, at: str = ""):
        return calendar_engine.agenda_view(calendar_tasks(), now_in(tz, at), tz, showCompleted)

    @client.get("/v1/calendar/occurrences")
    def occurrences(from_: date = Query(alias="from"), to: date = Query(), tz: str = calendar_engine.DEFAULT_TZ, at: str = ""):
        if to < from_ or (to - from_).days > 400:
            raise HTTPException(422, "日期范围无效（最多 401 天）")
        return {"occurrences": calendar_engine.range_occurrences(calendar_tasks(), from_, to, now_in(tz, at), tz)}

    @client.get("/v1/calendar/items")
    def calendar_items():
        return {"items": calendar_tasks()}

    @client.post("/v1/calendar/items")
    def calendar_create(payload: dict):
        identity = payload.get("id")
        if identity and store.get("calendar", identity):
            raise HTTPException(409, "事务 ID 已存在")
        try:
            task = record_service.prepare_calendar(payload, datetime.now(ZoneInfo(calendar_engine.DEFAULT_TZ)))
        except ValueError as error:
            validate_failure(error)
        record = store.get("calendar", task["id"])
        return write("calendar", task["id"], task, record["rev"] if record else 0)

    @client.put("/v1/calendar/items/{item_id}")
    def calendar_update(item_id: str, payload: dict):
        record = store.get("calendar", item_id)
        if not record or record["deleted"]:
            raise HTTPException(404, "事务不存在")
        merged = dict(record["payload"])
        for key, value in payload.items():
            if value is None:
                merged.pop(key, None)
            else:
                merged[key] = value
        merged["id"] = item_id
        try:
            task = record_service.prepare_calendar(merged, datetime.now(ZoneInfo(calendar_engine.DEFAULT_TZ)), record["payload"])
        except ValueError as error:
            validate_failure(error)
        return write("calendar", item_id, task, record["rev"])

    @client.delete("/v1/calendar/items/{item_id}")
    def calendar_delete(item_id: str):
        record = store.get("calendar", item_id)
        if not record or record["deleted"]:
            raise HTTPException(404, "事务不存在")
        return write("calendar", item_id, {}, record["rev"], True)

    @client.post("/v1/calendar/occurrences/action")
    def occurrence_action(request: OccurrenceAction):
        record = store.get("calendar", request.itemId)
        if not record or record["deleted"]:
            raise HTTPException(404, "事务不存在")
        try:
            task = calendar_engine.apply_occurrence_action(record["payload"], request.key, request.action, request.values,
                                                           datetime.now(ZoneInfo(calendar_engine.DEFAULT_TZ)))
        except ValueError as error:
            validate_failure(error)
        return write("calendar", request.itemId, task, record["rev"])

    @client.get("/v1/calendar/almanac")
    def calendar_almanac(from_: date = Query(alias="from"), to: date = Query()):
        try:
            return {"days": almanac.range_info(from_, to, store)}
        except ValueError as error:
            validate_failure(error)

    # ------------------------------------------------------ notes
    @client.get("/v1/notes")
    def notes(includeDesktopOnly: Optional[bool] = None, who=Depends(principal)):
        include = includeDesktopOnly if includeDesktopOnly is not None else who["role"] == "admin"
        entries = [r["payload"] for r in store.list_objects("note") if include or not r["payload"].get("desktopOnly")]
        orders = {c: order_ids(c) for c in ("1", "2")}
        def position(entry):
            ids = orders.get(str(entry.get("kind")), [])
            return (ids.index(entry["id"]) if entry["id"] in ids else len(ids), entry.get("title", ""))
        return {"notes": sorted(entries, key=position), "orders": orders}

    def checked_note(payload, existing_id=None):
        try:
            return record_service.prepare_note(payload, existing_id)
        except ValueError as error:
            validate_failure(error)

    @admin.post("/v1/notes")
    def note_create(payload: dict):
        note = checked_note(payload)
        if store.get("note", note["id"]):
            raise HTTPException(409, "纸条 ID 已存在")
        record = write("note", note["id"], note, 0)
        category = str(note["kind"])
        set_order(category, order_ids(category) + [note["id"]])
        return record

    @admin.put("/v1/notes/order/{category}")
    def note_order(category: Literal["1", "2"], body: OrderBody):
        set_order(category, body.ids)
        return {"ok": True, "ids": body.ids}

    @admin.put("/v1/notes/{note_id}")
    def note_update(note_id: str, payload: dict):
        record = store.get("note", note_id)
        if not record or record["deleted"]:
            raise HTTPException(404, "纸条不存在")
        merged = dict(record["payload"])
        merged.update({k: v for k, v in payload.items() if v is not None})
        if merged.get("kind") != record["payload"].get("kind"):
            raise HTTPException(422, "不能更改条目类别")
        return write("note", note_id, checked_note(merged, note_id), record["rev"])

    @admin.delete("/v1/notes/{note_id}")
    def note_delete(note_id: str):
        record = store.get("note", note_id)
        if not record or record["deleted"]:
            raise HTTPException(404, "纸条不存在")
        result = write("note", note_id, {}, record["rev"], True)
        category = str(record["payload"].get("kind"))
        set_order(category, [i for i in order_ids(category) if i != note_id])
        return result

    # ------------------------------------------------------------ vault
    @client.get("/v1/vault")
    def vault():
        return store.get_vault()

    @client.get("/v1/vault/catalog")
    def vault_catalog():
        return {"meta": store.get_vault_meta(), "items": store.list_vault_items()}

    @client.get("/v1/vault/items/{item_id}")
    def vault_item(item_id: str):
        item = store.get_vault_item(item_id)
        if item is None:
            raise HTTPException(404, "密库条目不存在")
        return {"item": item}

    def vault_call(function, *args, **kwargs):
        try:
            return function(*args, **kwargs)
        except ValueError as error:
            validate_failure(error)

    @admin.put("/v1/vault/meta")
    def vault_meta(body: VaultMetaBody):
        return vault_call(store.put_vault_meta, body.meta, body.base, body.items, body.op)

    @admin.post("/v1/vault/items")
    def vault_create(body: VaultItemBody):
        return vault_call(store.put_vault_item, body.item, body.base if body.base is not None else 0, body.op)

    @admin.put("/v1/vault/items/{item_id}")
    def vault_update(item_id: str, body: VaultItemBody):
        if body.item.get("id") != item_id:
            raise HTTPException(422, "密库条目 ID 不匹配")
        return vault_call(store.put_vault_item, body.item, body.base, body.op)

    @admin.delete("/v1/vault/items/{item_id}")
    def vault_delete(item_id: str, base: Optional[int] = Query(default=None, ge=0), op: Optional[str] = None):
        return vault_call(store.delete_vault_item, item_id, base, op)

    # ------------------------------------------------- mail and mute rules
    @client.get("/v1/mail/messages")
    def mail_messages(account: str = "", category: Literal["all", "unread", "starred", "deleted"] = "all",
                      includeMuted: bool = True, includeDeleted: bool = False,
                      limit: int = Query(100, ge=1, le=500), offset: int = Query(0, ge=0),
                      snapshot: Optional[int] = Query(default=None, ge=0),
                      before: Optional[str] = None, after: int = Query(default=0, ge=0),
                      uidFormat: Literal["numeric", "full"] = "numeric"):
        configured_accounts = mail_accounts()
        cursor_tuple = None
        if before:
            try:
                cursor_payload = base64.urlsafe_b64decode(before + "=" * (-len(before) % 4))
                cursor_values = json.loads(cursor_payload)
                if (not isinstance(cursor_values, list) or len(cursor_values) != 6 or
                        type(cursor_values[0]) is not int or not isinstance(cursor_values[1], str) or
                        not isinstance(cursor_values[2], str) or type(cursor_values[3]) is not int or
                        type(cursor_values[4]) is not int or type(cursor_values[5]) is not int):
                    raise ValueError
                cursor_tuple = tuple(cursor_values)
            except (ValueError, TypeError, json.JSONDecodeError):
                raise HTTPException(400, "邮件分页游标无效") from None
        page, total, unread, page_snapshot, more = store.mail_page(
            account, category, includeMuted, includeDeleted, limit, offset, snapshot, after, cursor_tuple)
        for message in page:
            legacy = message["account"] not in configured_accounts
            identity = message["id"]
            message.update(uid=("legacy:" + identity if legacy else
                                identity if uidFormat == "full" else identity.rsplit(":", 1)[-1]),
                           legacy=legacy, readOnly=legacy)
        next_cursor = ""
        if page:
            last = page[-1]
            cursor_data = [last["_receivedAt"],
                           last["account"], last["id"], last["_mailRowId"], total, unread]
            next_cursor = base64.urlsafe_b64encode(
                json.dumps(cursor_data, separators=(",", ":")).encode()
            ).decode().rstrip("=")
        for message in page:
            message.pop("_mailRowId", None)
            message.pop("_receivedAt", None)
        return {"messages": page, "total": total, "unreadCount": unread, "snapshot": page_snapshot,
                "more": more, "nextCursor": next_cursor}

    @client.post("/v1/mail/flags")
    def mail_flag_update(body: dict):
        address = str((body or {}).get("address") or "").strip()
        uid = str((body or {}).get("uid") or "").strip()
        if not address or not uid:
            raise HTTPException(422, "需要邮箱地址与邮件 UID")
        require_writable_mail(address, uid)
        if uid.isascii() and uid.isdecimal():
            with store.connect() as db:
                matches = matching_mail_ids(db, address, uid)
            if not matches:
                raise HTTPException(404, "未找到对应邮件")
            if len(matches) != 1:
                raise HTTPException(409, "邮件 UID 对应多个记录，请刷新后重试")
            uid = matches[0]
        identity = hashlib.sha256((address + "\0" + uid).encode()).hexdigest()
        existing = store.get("mailflag", identity)
        previous = existing
        if previous is None and ":" in uid:
            uid_suffix = uid.rsplit(":", 1)[-1]
            legacy_identity = hashlib.sha256((address + "\0" + uid_suffix).encode()).hexdigest()
            legacy_record = store.get("mailflag", legacy_identity)
            if legacy_record:
                with store.connect() as db:
                    if matching_mail_ids(db, address, uid_suffix) == [uid]:
                        previous = legacy_record
        cur = dict(previous["payload"]) if previous and not previous["deleted"] else {
            "address": address, "uid": uid, "read": False, "starred": False, "hidden": False
        }
        for k in ("read", "starred", "hidden"):
            if k in body and isinstance(body[k], bool):
                cur[k] = body[k]
        cur["address"], cur["uid"] = address, uid
        return write("mailflag", identity, cur, existing["rev"] if existing else 0)

    @admin.get("/v1/miniprogram/config")
    def get_miniprogram_config():
        cfg = dict(store.get_miniprogram_config())
        sec = cfg.get("appSecret") or ""
        cfg["hasAppSecret"] = bool(sec)
        cfg["appSecret"] = ("***" + sec[-4:]) if len(sec) > 4 else ("***" if sec else "")
        return cfg

    @admin.put("/v1/miniprogram/config")
    def put_miniprogram_config(body: dict):
        patch = {}
        if "appId" in body and body["appId"] is not None:
            patch["appId"] = str(body["appId"]).strip()
        if "appSecret" in body and isinstance(body["appSecret"], str) and not body["appSecret"].startswith("***"):
            patch["appSecret"] = body["appSecret"].strip()
        cfg = dict(store.save_miniprogram_config(patch))
        sec = cfg.get("appSecret") or ""
        cfg["hasAppSecret"] = bool(sec)
        cfg["appSecret"] = ("***" + sec[-4:]) if len(sec) > 4 else ("***" if sec else "")
        return cfg

    @client.get("/v1/mail/mutes")
    def mutes():
        return {"mutes": store.list_mutes()}

    @client.post("/v1/mail/mutes")
    def mute_add(body: MuteBody):
        try:
            return store.add_mute(body.pattern, body.reason)
        except ValueError as error:
            validate_failure(error)

    @client.delete("/v1/mail/mutes")
    def mute_remove(pattern: str):
        try:
            return {"ok": store.remove_mute(pattern)}
        except ValueError as error:
            validate_failure(error)

    # ----------------------------------------- settings, migration, outbox
    @client.get("/v1/settings/public")
    def public_settings():
        config = jobs.config()
        weather_config = config.get("weather", {})
        return {"weather": {"savedCities": weather_config.get("savedCities", []),
                            "currentCityIndex": weather_config.get("currentCityIndex", -1)},
                "mail": config.get("mail", {}), "calendar": config.get("calendar", {}), "noteTags": config.get("noteTags", []),
                "accounts": [{"name": a.get("name", ""), "address": a.get("address", "")} for a in config.get("accounts", [])],
                "aiEnabled": bool(config.get("ai", {}).get("enabled"))}

    @admin.post("/v1/migration/import")
    def migration_import(bundle: dict):
        try:
            return {"ok": True, "imported": store.import_v2_bundle(bundle)}
        except ValueError as error:
            validate_failure(error)

    @admin.get("/v1/reminders/pending")
    def reminders_pending(channel: Literal["wecom", "desktop"] = "wecom"):
        return {"events": jobs.pending_reminders(channel=channel)}

    @admin.post("/v1/reminders/ack")
    def reminders_ack(body: ReminderAck):
        if not store.acknowledge_desktop_reminder(body.eventKey, int(time.time())):
            raise HTTPException(404, "桌面提醒不存在")
        return {"ok": True}

    @admin.get("/v1/agent/config")
    def get_agent_config():
        cfg = dict(store.get_agent_config())
        key = cfg.get("apiKey") or ""
        cfg["hasApiKey"] = bool(key)
        cfg["apiKey"] = ("***" + key[-4:]) if len(key) > 4 else ("***" if key else "")
        return cfg

    @admin.put("/v1/agent/config")
    def put_agent_config(body: dict):
        if "dailyBriefTime" in body:
            try:
                validation.daily_brief_time(body["dailyBriefTime"])
            except ValueError as error:
                raise HTTPException(422, str(error)) from error
        patch = {}
        for k in ("model", "dailyBriefEnabled", "dailyBriefTime", "webSearchEnabled"):
            if k in body:
                patch[k] = body[k]
        if "apiKey" in body and isinstance(body["apiKey"], str) and not body["apiKey"].startswith("***"):
            patch["apiKey"] = body["apiKey"].strip()
        cfg = dict(store.save_agent_config(patch))
        key = cfg.get("apiKey") or ""
        cfg["hasApiKey"] = bool(key)
        cfg["apiKey"] = ("***" + key[-4:]) if len(key) > 4 else ("***" if key else "")
        return cfg

    @client.get("/v1/agent/capabilities")
    def get_agent_capabilities(who=Depends(principal)):
        return agent_svc.capabilities(who["role"] == "admin")

    @client.get("/v1/agent/history")
    def get_agent_history(limit: int = 50, who=Depends(principal)):
        device_id = who["device"]["id"] if who["role"] == "device" else None
        return {"messages": store.list_chat_messages(limit=limit, device_id=device_id)}

    @client.get("/v1/agent/actions/pending")
    def get_pending_agent_action(who=Depends(principal)):
        return {"pendingAction": store.get_latest_pending_action() if who["role"] == "admin" else None}

    @client.delete("/v1/agent/history")
    def clear_agent_history(who=Depends(principal)):
        device_id = who["device"]["id"] if who["role"] == "device" else None
        store.clear_chat_messages(device_id=device_id)
        return {"ok": True}

    @client.post("/v1/agent/chat")
    def post_agent_chat(body: dict, who=Depends(principal)):
        message = (body or {}).get("message")
        if message is not None and not isinstance(message, str):
            raise HTTPException(422, "message: 需要字符串")
        message = message or ""
        try:
            return agent_svc.chat(message) if who["role"] == "admin" else agent_svc.chat_readonly(message)
        except AgentUpstreamError as exc:
            raise
        except ValueError as exc:
            raise HTTPException(400, str(exc))

    @admin.post("/v1/agent/test")
    def test_agent_connection():
        return agent_svc.test_connection()

    @client.post("/v1/agent/actions/{action_id}/confirm")
    def confirm_agent_action(action_id: str, who=Depends(principal)):
        try:
            return agent_svc.confirm_action(action_id) if who["role"] == "admin" else agent_svc.confirm_action_readonly(action_id)
        except PermissionError as exc:
            raise HTTPException(403, str(exc)) from exc
        except LookupError as exc:
            raise HTTPException(404, str(exc))
        except ValueError as exc:
            raise HTTPException(400, str(exc))

    @client.post("/v1/agent/actions/{action_id}/cancel")
    def cancel_agent_action(action_id: str, who=Depends(principal)):
        try:
            return agent_svc.cancel_action(action_id, allow_write_actions=who["role"] == "admin")
        except PermissionError as exc:
            raise HTTPException(403, str(exc)) from exc
        except LookupError as exc:
            raise HTTPException(404, str(exc))
        except ValueError as exc:
            raise HTTPException(400, str(exc))

    @client.post("/v1/agent/daily-brief")
    def trigger_daily_brief(who=Depends(principal)):
        brief = agent_svc.build_daily_brief()
        device_id = who["device"]["id"] if who["role"] == "device" else None
        message = store.save_daily_brief(brief, agent_svc.render_daily_brief(brief), device_id)
        return {"brief": message["brief"], "content": message["content"], "message": message}

    @public_router.get("/", response_class=HTMLResponse)
    def landing_page():
        return HTMLResponse(content=landing.render_landing_html(store.get_site_config()), status_code=200)

    @public_router.get("/v1/wecom/callback", response_class=PlainTextResponse)
    def wecom_verify(msg_signature: str, timestamp: str, nonce: str, echostr: str):
        try:
            return wecom_svc.verify_url(msg_signature, timestamp, nonce, echostr)
        except ValueError as exc:
            raise HTTPException(403, str(exc))

    @public_router.post("/v1/wecom/callback")
    async def wecom_callback(request: Request, msg_signature: str, timestamp: str, nonce: str):
        raw_xml = (await request.body()).decode("utf-8", errors="replace")
        try:
            kind, body = wecom_svc.handle_callback(msg_signature, timestamp, nonce, raw_xml)
        except ValueError as exc:
            raise HTTPException(403, str(exc))
        media = "application/xml; charset=utf-8" if kind == "xml" else "text/plain; charset=utf-8"
        return Response(content=body, media_type=media)

    @admin.get("/v1/wecom/config")
    def get_wecom_config():
        cfg = dict(store.get_wecom_config())
        for k, hk in (("secret", "hasSecret"), ("callbackToken", "hasCallbackToken"), ("encodingAesKey", "hasEncodingAesKey")):
            val = cfg.get(k) or ""
            cfg[hk] = bool(val)
            cfg[k] = ("***" + val[-4:]) if len(val) > 4 else ("***" if val else "")
        return cfg

    @admin.put("/v1/wecom/config")
    def put_wecom_config(body: dict):
        patch = {}
        for k in ("enabled", "corpId", "agentId", "toUser"):
            if k in body:
                patch[k] = body[k]
        for k in ("secret", "callbackToken", "encodingAesKey"):
            if k in body and isinstance(body[k], str) and not body[k].startswith("***"):
                patch[k] = body[k].strip()
        if patch.get("agentId") is not None:
            try:
                patch["agentId"] = int(patch["agentId"]) if str(patch["agentId"]).strip() else 0
            except (ValueError, TypeError, OverflowError):
                raise HTTPException(422, "agentId: 需要整数") from None
        cfg = dict(store.save_wecom_config(patch))
        for k, hk in (("secret", "hasSecret"), ("callbackToken", "hasCallbackToken"), ("encodingAesKey", "hasEncodingAesKey")):
            val = cfg.get(k) or ""
            cfg[hk] = bool(val)
            cfg[k] = ("***" + val[-4:]) if len(val) > 4 else ("***" if val else "")
        return cfg

    @admin.post("/v1/wecom/test")
    def test_wecom_push(body: dict = None):
        msg = (body or {}).get("message")
        if msg is not None and not isinstance(msg, str):
            raise HTTPException(422, "message: 需要字符串")
        msg = (msg or "").strip() or "Z.T.L 企业微信推送测试成功 🎉"
        try:
            return {"ok": True, "result": wecom_svc.send_text(msg)}
        except WeComUpstreamError as exc:
            raise HTTPException(502, str(exc))
        except ValueError as exc:
            raise HTTPException(400, str(exc))

    @client.get("/v1/site/config")
    def get_site_config():
        return store.get_site_config()

    @admin.put("/v1/site/config")
    def put_site_config(body: dict):
        patch = {}
        for k in ("siteTitle", "siteSubtitle", "ownerName", "icpNumber", "mpsNumber"):
            if k in body and body[k] is not None:
                val = str(body[k]).strip()
                if len(val) > 120:
                    raise HTTPException(422, f"{k} 长度不能超过 120 个字符")
                patch[k] = val
        return store.save_site_config(patch)

    app.include_router(public_router)
    app.include_router(client)
    app.include_router(admin)
    return app


app = create_app()
