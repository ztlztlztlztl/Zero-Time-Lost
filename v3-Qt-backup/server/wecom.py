"""Enterprise WeChat (WeCom) bidirectional channel: outbound push + encrypted callback."""

import base64
from concurrent.futures import ThreadPoolExecutor, TimeoutError as FuturesTimeoutError
import hashlib
import hmac
import logging
import os
import secrets
import struct
import time
import xml.etree.ElementTree as ET
import uuid

from .agent import AgentUpstreamError, request_id
from .calendar_engine import reminder_body

from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
import httpx

log = logging.getLogger("ztl.wecom")

WECOM_TOKEN_URL = "https://qyapi.weixin.qq.com/cgi-bin/gettoken"
WECOM_SEND_URL = "https://qyapi.weixin.qq.com/cgi-bin/message/send"


class WeComUpstreamError(Exception):
    """A transport or malformed response from the WeCom upstream."""


def _upstream_response(request, *args):
    try:
        response = request(*args)
        if isinstance(response, dict):  # Injected clients may return decoded JSON.
            data = response
        else:
            if not 200 <= response.status_code < 300:
                raise WeComUpstreamError("企业微信服务返回异常 HTTP 状态")
            data = response.json()
    except (httpx.HTTPError, ValueError) as exc:
        raise WeComUpstreamError("企业微信服务请求或响应解析失败") from exc
    if not isinstance(data, dict) or type(data.get("errcode")) is not int:
        raise WeComUpstreamError("企业微信服务响应格式无效")
    return data


def sha1_signature(token: str, timestamp: str, nonce: str, encrypt_str: str) -> str:
    parts = sorted([str(token), str(timestamp), str(nonce), str(encrypt_str)])
    return hashlib.sha1("".join(parts).encode("utf-8")).hexdigest()


def decode_aes_key(encoding_aes_key: str) -> bytes:
    raw_b64 = (encoding_aes_key or "").strip()
    if len(raw_b64) != 43:
        raise ValueError("EncodingAESKey 长度必须为 43 位")
    key = base64.b64decode(raw_b64 + "=", validate=True)
    if len(key) != 32:
        raise ValueError("EncodingAESKey 解码后必须为 32 字节")
    return key


def encrypt_payload(aes_key: bytes, plain_text: str, corp_id: str) -> str:
    msg = plain_text.encode("utf-8")
    raw = os.urandom(16) + struct.pack(">I", len(msg)) + msg + corp_id.encode("utf-8")
    pad = 32 - (len(raw) % 32)
    if pad == 0:
        pad = 32
    padded = raw + bytes([pad]) * pad
    cipher = Cipher(algorithms.AES(aes_key), modes.CBC(aes_key[:16]))
    enc = cipher.encryptor()
    ct = enc.update(padded) + enc.finalize()
    return base64.b64encode(ct).decode("ascii")


def decrypt_payload(aes_key: bytes, cipher_b64: str, expected_corp_id: str) -> str:
    ct = base64.b64decode(cipher_b64.strip(), validate=True)
    if not ct or len(ct) % 16 != 0:
        raise ValueError("密文长度无效")
    cipher = Cipher(algorithms.AES(aes_key), modes.CBC(aes_key[:16]))
    dec = cipher.decryptor()
    plain = dec.update(ct) + dec.finalize()
    pad = plain[-1]
    if pad < 1 or pad > 32 or plain[-pad:] != bytes([pad]) * pad:
        raise ValueError("PKCS#7 填充校验失败")
    body = plain[:-pad]
    if len(body) < 20:
        raise ValueError("明文结构不完整")
    msg_len = struct.unpack(">I", body[16:20])[0]
    if 20 + msg_len > len(body):
        raise ValueError("消息长度越界")
    msg = body[20 : 20 + msg_len].decode("utf-8")
    corp = body[20 + msg_len :].decode("utf-8")
    if not hmac.compare_digest(corp, expected_corp_id):
        raise ValueError("CorpID 不匹配")
    return msg


def _cdata(text: str) -> str:
    return "<![CDATA[" + str(text).replace("]]>", "]]]]><![CDATA[>") + "]]>"


def build_reply_xml(
    token: str,
    aes_key: bytes,
    corp_id: str,
    to_user: str,
    from_user: str,
    content: str,
    timestamp: str | None = None,
    nonce: str | None = None,
) -> str:
    ts = str(timestamp or int(time.time()))
    nc = str(nonce or secrets.token_hex(6))
    inner = (
        f"<xml>"
        f"<ToUserName>{_cdata(to_user)}</ToUserName>"
        f"<FromUserName>{_cdata(from_user)}</FromUserName>"
        f"<CreateTime>{ts}</CreateTime>"
        f"<MsgType>{_cdata('text')}</MsgType>"
        f"<Content>{_cdata(content)}</Content>"
        f"</xml>"
    )
    enc = encrypt_payload(aes_key, inner, corp_id)
    sig = sha1_signature(token, ts, nc, enc)
    return (
        f"<xml>"
        f"<Encrypt>{_cdata(enc)}</Encrypt>"
        f"<MsgSignature>{_cdata(sig)}</MsgSignature>"
        f"<TimeStamp>{ts}</TimeStamp>"
        f"<Nonce>{_cdata(nc)}</Nonce>"
        f"</xml>"
    )


class WeComService:
    def __init__(self, store, agent_svc, http_getter=None, http_poster=None):
        self.store = store
        self.agent_svc = agent_svc
        self.http_getter = http_getter or (lambda url, params: httpx.get(url, params=params, timeout=15, trust_env=False))
        self.http_poster = http_poster or (lambda url, params, json_body: httpx.post(url, params=params, json=json_body, timeout=15, trust_env=False))
        self._token = ""
        self._token_expires = 0.0
        self._executor = ThreadPoolExecutor(max_workers=2)

    def is_push_enabled(self) -> bool:
        cfg = self.store.get_wecom_config()
        return bool(cfg.get("enabled") and cfg.get("corpId") and cfg.get("agentId") and cfg.get("secret"))

    def get_access_token(self, force: bool = False) -> str:
        now = time.time()
        if not force and self._token and now < self._token_expires - 60:
            return self._token
        cfg = self.store.get_wecom_config()
        corp_id = cfg.get("corpId") or ""
        secret = cfg.get("secret") or ""
        if not corp_id or not secret:
            raise ValueError("尚未配置企业微信 CorpID 或 Secret")
        data = _upstream_response(self.http_getter, WECOM_TOKEN_URL, {"corpid": corp_id, "corpsecret": secret})
        if data["errcode"] != 0:
            raise ValueError(f"获取企业微信 access_token 失败 ({data.get('errcode')}): {data.get('errmsg', '')}")
        if not isinstance(data.get("access_token"), str) or not data["access_token"].strip():
            raise WeComUpstreamError("企业微信服务返回的 access_token 无效")
        try:
            expires_in = int(data.get("expires_in") or 7200)
        except (ValueError, TypeError, OverflowError) as exc:
            raise WeComUpstreamError("企业微信服务返回的令牌有效期无效") from exc
        self._token = data["access_token"]
        self._token_expires = now + expires_in
        return self._token

    def send_text(self, content: str, to_user: str | None = None) -> dict:
        cfg = self.store.get_wecom_config()
        agent_id = int(cfg.get("agentId") or 0)
        if not agent_id:
            raise ValueError("尚未配置企业微信 AgentId")
        target = (to_user or cfg.get("toUser") or "@all").strip()
        payload = {
            "touser": target,
            "msgtype": "text",
            "agentid": agent_id,
            "text": {"content": str(content)[:2000]},
            "safe": 0,
        }
        token = self.get_access_token(force=False)
        data = _upstream_response(self.http_poster, WECOM_SEND_URL, {"access_token": token}, payload)
        if data.get("errcode") in (40014, 42001):
            token = self.get_access_token(force=True)
            data = _upstream_response(self.http_poster, WECOM_SEND_URL, {"access_token": token}, payload)
        code = data["errcode"]
        if code == 60020:
            raise ValueError(
                "企业微信未放行服务器可信 IP (60020)：请在企微应用管理中将服务器公网 IP 填入「企业可信 IP」。"
                f"原始信息：{data.get('errmsg', '')}"
            )
        if code != 0:
            raise ValueError(f"企业微信发送失败 ({code}): {data.get('errmsg', '')}")
        return data

    @staticmethod
    def format_reminder(event: dict) -> str:
        kind = event.get("kind")
        if kind == "daily_brief":
            return f"☀️ {event.get('title', '每日简报')}\n\n{event.get('body', '')}"
        if kind == "ddl":
            if "triggerKind" in event:
                return f"{event['title']}\n{reminder_body(event)}"
            return f"⏰ DDL 提醒\n{event.get('body', '')}"
        if kind == "mail":
            return f"📬 新邮件到达\n主题：{event.get('title', '')}\n发件人：{event.get('body', '')}"
        return f"🔔 {event.get('title', 'Z.T.L 通知')}\n{event.get('body', '')}"

    def notify_event(self, event: dict) -> bool:
        if not self.is_push_enabled():
            return False
        self.send_text(self.format_reminder(event))
        return True

    def verify_url(self, msg_signature: str, timestamp: str, nonce: str, echostr: str) -> str:
        cfg = self.store.get_wecom_config()
        token = cfg.get("callbackToken") or ""
        aes_raw = cfg.get("encodingAesKey") or ""
        corp_id = cfg.get("corpId") or ""
        if not token or not aes_raw or not corp_id:
            raise ValueError("尚未配置企业微信回调 Token / EncodingAESKey / CorpID")
        expected = sha1_signature(token, timestamp, nonce, echostr)
        if not hmac.compare_digest(expected, msg_signature):
            raise ValueError("企业微信回调签名校验失败")
        return decrypt_payload(decode_aes_key(aes_raw), echostr, corp_id)

    @staticmethod
    def _format_agent_res(res: dict) -> str:
        reply = res.get("assistantMessage", {}).get("content", "")
        pending = res.get("pendingAction")
        if pending:
            reply += (
                f"\n\n📋 待确认：{pending.get('summary', '')}\n"
                "👉 回复「确认」(或 1) 执行，回复「取消」(或 0) 放弃。"
            )
        return reply

    def handle_callback(
        self,
        msg_signature: str,
        timestamp: str,
        nonce: str,
        raw_xml: str,
        async_timeout: float = 4.0,
    ) -> tuple[str, str]:
        cfg = self.store.get_wecom_config()
        token = cfg.get("callbackToken") or ""
        aes_raw = cfg.get("encodingAesKey") or ""
        corp_id = cfg.get("corpId") or ""
        if not token or not aes_raw or not corp_id:
            raise ValueError("尚未配置企业微信回调参数")
        try:
            outer = ET.fromstring(raw_xml)
        except ET.ParseError as error:
            raise ValueError("企业微信回调 XML 格式无效") from error
        enc_node = outer.find("Encrypt")
        if enc_node is None or not enc_node.text:
            raise ValueError("缺少 Encrypt 节点")
        enc_text = enc_node.text.strip()
        expected_sig = sha1_signature(token, timestamp, nonce, enc_text)
        if not hmac.compare_digest(expected_sig, msg_signature):
            raise ValueError("企业微信消息签名校验失败")
        aes_key = decode_aes_key(aes_raw)
        inner_xml = decrypt_payload(aes_key, enc_text, corp_id)
        try:
            inner = ET.fromstring(inner_xml)
        except ET.ParseError as error:
            raise ValueError("企业微信消息 XML 格式无效") from error

        msg_id = (inner.findtext("MsgId") or "").strip()
        msg_type = (inner.findtext("MsgType") or "").strip()
        from_user = (inner.findtext("FromUserName") or "").strip()
        to_user_corp = (inner.findtext("ToUserName") or corp_id).strip()
        if msg_type != "text":
            return ("text", "success")
        allowed_user = (cfg.get("toUser") or "").strip()
        if allowed_user and from_user != allowed_user:
            return ("text", "success")

        text = (inner.findtext("Content") or "").strip()
        low = text.lower()
        if low in ("确认", "1", "yes", "ok"):
            pending = self.store.get_latest_pending_action()
            reply = "当前没有待确认的操作。"
            if not pending:
                if not self.store.claim_wecom_message(msg_id):
                    return ("text", "success")
            else:
                try:
                    done = self.agent_svc.confirm_action(pending["id"], wecom_msg_id=msg_id)
                except LookupError:
                    pass
                else:
                    if done["status"] == "duplicate":
                        return ("text", "success")
                    reply = f"✅ 已确认并执行：{done['summary']}"
            return ("xml", build_reply_xml(token, aes_key, corp_id, from_user, to_user_corp, reply, timestamp, nonce))

        if not self.store.claim_wecom_message(msg_id):
            return ("text", "success")

        if low in ("取消", "0", "no", "cancel"):
            pending = self.store.get_latest_pending_action()
            reply = "当前没有待取消的操作。"
            if pending:
                try:
                    done = self.agent_svc.cancel_action(pending["id"])
                except LookupError:
                    pass
                else:
                    reply = f"❎ 已取消操作：{done['summary']}"
            return ("xml", build_reply_xml(token, aes_key, corp_id, from_user, to_user_corp, reply, timestamp, nonce))

        if text in ("简报", "日报", "每日简报"):
            reply = self.agent_svc.generate_daily_brief()
            return ("xml", build_reply_xml(token, aes_key, corp_id, from_user, to_user_corp, reply, timestamp, nonce))

        identity = request_id.get() or uuid.uuid4().hex
        def chat_reply():
            try:
                return self._format_agent_res(self.agent_svc.chat(text))
            except AgentUpstreamError as exc:
                log.warning("requestId=%s errorCode=%s upstreamStatus=%s", identity, exc.code, exc.status)
                return f"{exc}\n参考编号 {identity}"
        future = self._executor.submit(chat_reply)
        try:
            reply = future.result(timeout=async_timeout)
            return ("xml", build_reply_xml(token, aes_key, corp_id, from_user, to_user_corp, reply, timestamp, nonce))
        except FuturesTimeoutError:
            def _push_later(f):
                try:
                    msg = f.result()
                    if self.is_push_enabled():
                        self.send_text(msg, to_user=from_user)
                        status = "企业微信已接受发送请求（不代表已送达）"
                    else:
                        status = "推送未启用或配置不完整，未发送"
                except Exception as exc:
                    log.warning("WeCom async reply failed: %s", exc)
                    status = "异步回复处理或发送失败"
                self.store.append_chat_message("assistant", f"企业微信慢回复 {identity}：{status}。")
            future.add_done_callback(_push_later)
            reply = (f"回复仍在处理中。推送启用且配置完整时会尝试发送，"
                     f"结果可在桌面或小程序的聊天历史中查看，参考编号 {identity}。")
            return ("xml", build_reply_xml(token, aes_key, corp_id, from_user, to_user_corp, reply, timestamp, nonce))
