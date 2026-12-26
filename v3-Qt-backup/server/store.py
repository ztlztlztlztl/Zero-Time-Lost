"""Single-user revision log. Every mutation and its retry receipt commit together."""
import hashlib
import json
import os
import secrets
import sqlite3
import time
import uuid
from contextlib import closing, contextmanager
from email.utils import parseaddr
from pathlib import Path

from . import validation
from .credentials import CredentialCipher


def encode(value):
    return json.dumps(value, ensure_ascii=False, sort_keys=True, separators=(",", ":"))


SCHEMA_V3 = """
    CREATE TABLE IF NOT EXISTS vault_meta(id INTEGER PRIMARY KEY CHECK(id=1),kdf TEXT NOT NULL,salt TEXT NOT NULL,
        verifier TEXT NOT NULL,updated_at INTEGER NOT NULL,rev INTEGER NOT NULL);
    CREATE TABLE IF NOT EXISTS vault_items(id TEXT PRIMARY KEY,title TEXT NOT NULL,cipher_payload TEXT NOT NULL,
        created_at INTEGER NOT NULL,updated_at INTEGER NOT NULL,rev INTEGER NOT NULL,deleted INTEGER NOT NULL DEFAULT 0);
    CREATE TABLE IF NOT EXISTS muted_senders(pattern TEXT PRIMARY KEY,kind TEXT NOT NULL,
        reason TEXT NOT NULL DEFAULT '',created_at INTEGER NOT NULL);
    CREATE TABLE IF NOT EXISTS devices(id TEXT PRIMARY KEY,kind TEXT NOT NULL,name TEXT NOT NULL,openid TEXT UNIQUE,
        token_hash TEXT NOT NULL UNIQUE,created_at INTEGER NOT NULL,last_seen INTEGER NOT NULL,revoked INTEGER NOT NULL DEFAULT 0);
    CREATE TABLE IF NOT EXISTS pair_codes(code TEXT PRIMARY KEY,expires_at INTEGER NOT NULL,used INTEGER NOT NULL DEFAULT 0);
    CREATE TABLE IF NOT EXISTS auth_limits(bucket TEXT PRIMARY KEY,attempts INTEGER NOT NULL,expires_at INTEGER NOT NULL);
    CREATE INDEX IF NOT EXISTS auth_limits_expiry ON auth_limits(expires_at);
    CREATE TABLE IF NOT EXISTS holidays(year INTEGER PRIMARY KEY,payload TEXT NOT NULL,updated_at INTEGER NOT NULL,source TEXT NOT NULL);
    CREATE TABLE IF NOT EXISTS reminder_events(event_key TEXT PRIMARY KEY,kind TEXT NOT NULL,target_id TEXT NOT NULL,
        title TEXT NOT NULL DEFAULT '',body TEXT NOT NULL DEFAULT '',created_at INTEGER NOT NULL,
        delivered_at INTEGER NOT NULL DEFAULT 0,status TEXT NOT NULL DEFAULT 'pending');
    CREATE TABLE IF NOT EXISTS chat_messages(id TEXT PRIMARY KEY,role TEXT NOT NULL,content TEXT NOT NULL,
        action_id TEXT NOT NULL DEFAULT '',created_at INTEGER NOT NULL);
    CREATE TABLE IF NOT EXISTS chat_hidden(device_id TEXT NOT NULL,message_id TEXT NOT NULL,
        PRIMARY KEY(device_id,message_id));
    CREATE TABLE IF NOT EXISTS pending_actions(id TEXT PRIMARY KEY,action_type TEXT NOT NULL,params_json TEXT NOT NULL,
        summary TEXT NOT NULL,status TEXT NOT NULL DEFAULT 'pending',created_at INTEGER NOT NULL,updated_at INTEGER NOT NULL);
    CREATE TABLE IF NOT EXISTS wecom_messages(msg_id TEXT PRIMARY KEY,created_at INTEGER NOT NULL);
"""


def token_digest(raw):
    return hashlib.sha256(raw.encode()).hexdigest()


class Store:
    def __init__(self, path):
        self.path = str(path)
        self.credentials = CredentialCipher()
        Path(path).parent.mkdir(parents=True, exist_ok=True)
        with self.connect() as db:
            db.executescript("""
                PRAGMA journal_mode=WAL;
                CREATE TABLE IF NOT EXISTS meta(key TEXT PRIMARY KEY,value TEXT);
                CREATE TABLE IF NOT EXISTS objects(kind TEXT,id TEXT,rev INTEGER,payload TEXT,
                    deleted INTEGER NOT NULL,PRIMARY KEY(kind,id));
                CREATE TABLE IF NOT EXISTS changes(rev INTEGER PRIMARY KEY AUTOINCREMENT,
                    kind TEXT,id TEXT,payload TEXT,deleted INTEGER);
                CREATE TABLE IF NOT EXISTS receipts(op TEXT PRIMARY KEY,request TEXT,response TEXT);
                CREATE TABLE IF NOT EXISTS mail(address TEXT,id TEXT,payload TEXT,seen INTEGER DEFAULT 0,
                    PRIMARY KEY(address,id));
                CREATE TABLE IF NOT EXISTS mail_state(address TEXT PRIMARY KEY,payload TEXT);
                CREATE TABLE IF NOT EXISTS job_status(key TEXT PRIMARY KEY,payload TEXT);
                CREATE TABLE IF NOT EXISTS weather(city TEXT PRIMARY KEY,payload TEXT);
            """)
            db.execute("INSERT OR IGNORE INTO meta VALUES('dataset',?)", (str(uuid.uuid4()),))
            upgraded = db.execute("SELECT 1 FROM meta WHERE key='schema_version'").fetchone() is None
            populated = upgraded and (db.execute("SELECT COUNT(*) FROM objects").fetchone()[0]
                                      or db.execute("SELECT COUNT(*) FROM mail").fetchone()[0])
        self._migrate_credentials()
        if populated:
            self._snapshot_v2()
        with self.connect() as db:
            db.executescript(SCHEMA_V3)
            db.execute("BEGIN IMMEDIATE")
            chat_columns = {row["name"] for row in db.execute("PRAGMA table_info(chat_messages)")}
            if "kind" not in chat_columns:
                db.execute("ALTER TABLE chat_messages ADD COLUMN kind TEXT NOT NULL DEFAULT ''")
            if "brief_json" not in chat_columns:
                db.execute("ALTER TABLE chat_messages ADD COLUMN brief_json TEXT")
            reminder_columns = {row["name"] for row in db.execute("PRAGMA table_info(reminder_events)")}
            if "ddl_payload" not in reminder_columns:
                db.execute("ALTER TABLE reminder_events ADD COLUMN ddl_payload TEXT")
            if "invalidated_at" not in reminder_columns:
                db.execute("ALTER TABLE reminder_events ADD COLUMN invalidated_at INTEGER")
            if "desktop_received_at" not in reminder_columns:
                db.execute("ALTER TABLE reminder_events ADD COLUMN desktop_received_at INTEGER")
            db.execute("""CREATE INDEX IF NOT EXISTS reminders_desktop_pending
                ON reminder_events(created_at,event_key)
                WHERE kind='ddl' AND ddl_payload IS NOT NULL AND desktop_received_at IS NULL""")
            db.executescript("""
                CREATE INDEX IF NOT EXISTS mail_received_order ON mail(
                    COALESCE(CAST(json_extract(payload,'$.date') AS INTEGER),0) DESC,address,id DESC);
                CREATE INDEX IF NOT EXISTS mail_account_received_order ON mail(address,
                    COALESCE(CAST(json_extract(payload,'$.date') AS INTEGER),0) DESC,id DESC);
                CREATE INDEX IF NOT EXISTS mail_uid_suffix ON mail(address,substr(id,instr(id,':')+1));
                CREATE INDEX IF NOT EXISTS mailflag_lookup ON objects(
                    json_extract(payload,'$.address'),json_extract(payload,'$.uid'),id DESC)
                    WHERE kind='mailflag' AND deleted=0;
            """)
            db.execute("INSERT OR REPLACE INTO meta VALUES('schema_version','3')")

    def _encrypted_snapshot(self, target):
        """Capture a consistent SQLite backup without creating a plaintext file."""
        cipher = self.credentials.required()
        if target.exists():
            cipher.decrypt(target.read_bytes())
            return
        with closing(sqlite3.connect(self.path, timeout=15)) as source, closing(sqlite3.connect(":memory:")) as copy:
            source.backup(copy)
            encrypted = cipher.encrypt(copy.serialize())
        temporary = target.with_name(target.name + "." + uuid.uuid4().hex + ".tmp")
        try:
            with temporary.open("xb") as output:
                output.write(encrypted)
                output.flush()
                os.fsync(output.fileno())
            temporary.replace(target)
        finally:
            temporary.unlink(missing_ok=True)

    def _migrate_credentials(self):
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            check = db.execute("SELECT value FROM meta WHERE key='credential_check'").fetchone()
            if check:
                self.credentials.loads(check[0])
                if not db.execute("SELECT 1 FROM meta WHERE key='credential_cleanup'").fetchone():
                    return
            updates = []
            protected = False
            sources = (("meta", "value", "key IN ('agent_config','wecom_config','miniprogram_config')"),
                       ("objects", "payload", "kind='settings'"),
                       ("changes", "payload", "kind='settings'"),
                       ("receipts", "request", "1"), ("receipts", "response", "1"))
            for table, column, where in sources:
                for row in db.execute(f"SELECT rowid,{column} FROM {table} WHERE {where}"):
                    value = self.credentials.loads(row[1])
                    if isinstance(json.loads(row[1]), dict) and self.credentials.marker in json.loads(row[1]):
                        protected = True
                    elif self.credentials.contains_secret(value):
                        updates.append((table, column, row[0], self.credentials.dumps(value)))
            if updates:
                self._encrypted_snapshot(Path(self.path + ".credentials-backup.fernet"))
                db.execute("INSERT OR REPLACE INTO meta VALUES('credential_cleanup','1')")
                for table, column, rowid, value in updates:
                    db.execute(f"UPDATE {table} SET {column}=? WHERE rowid=?", (value, rowid))
            if updates or protected:
                # Keep old migration snapshots recoverable with the same deployment key.
                previous = Path(self.path + ".v2-backup.sqlite")
                if previous.exists():
                    target = previous.with_name(previous.name + ".fernet")
                    encrypted = self.credentials.required().encrypt(previous.read_bytes())
                    temporary = target.with_name(target.name + ".tmp")
                    with temporary.open("wb") as output:
                        output.write(encrypted)
                        output.flush()
                        os.fsync(output.fileno())
                    temporary.replace(target)
                    previous.unlink()
                db.execute("INSERT OR REPLACE INTO meta VALUES('credential_check',?)",
                           (self.credentials.dumps({"apiKey": "credential-key-check"}),))
            cleanup = db.execute("SELECT 1 FROM meta WHERE key='credential_cleanup'").fetchone()
        if cleanup:
            with self.connect() as db:
                db.execute("PRAGMA wal_checkpoint(TRUNCATE)")
                db.execute("VACUUM")
                db.execute("PRAGMA wal_checkpoint(TRUNCATE)")
            with self.connect() as db:
                db.execute("DELETE FROM meta WHERE key='credential_cleanup'")

    def _snapshot_v2(self):
        target = Path(self.path + ".v2-backup.sqlite")
        if target.exists():
            return
        temporary = target.with_suffix(".tmp")
        source, copy = sqlite3.connect(self.path, timeout=15), sqlite3.connect(temporary)
        try:
            source.backup(copy)
        finally:
            copy.close()
            source.close()
        temporary.replace(target)

    @contextmanager
    def connect(self):
        db = sqlite3.connect(self.path, timeout=15)
        db.row_factory = sqlite3.Row
        db.execute("PRAGMA secure_delete=ON")
        try:
            with db:
                yield db
        finally:
            db.close()

    @property
    def dataset(self):
        with self.connect() as db:
            return db.execute("SELECT value FROM meta WHERE key='dataset'").fetchone()[0]

    def record(self, row):
        return dict(kind=row["kind"], id=row["id"], rev=row["rev"],
                    payload=self.credentials.loads(row["payload"]), deleted=bool(row["deleted"]))

    def get(self, kind, identity):
        with self.connect() as db:
            row = db.execute("SELECT * FROM objects WHERE kind=? AND id=?", (kind, identity)).fetchone()
            return self.record(row) if row else None

    def list_objects(self, kind, include_deleted=False):
        with self.connect() as db:
            rows = db.execute("SELECT * FROM objects WHERE kind=?" + ("" if include_deleted else " AND deleted=0")
                              + " ORDER BY id", (kind,)).fetchall()
            return [self.record(r) for r in rows]

    def mutate(self, request):
        canonical = encode(request)
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            receipt = db.execute("SELECT request,response FROM receipts WHERE op=?", (request["op"],)).fetchone()
            if receipt:
                if encode(self.credentials.loads(receipt["request"])) != canonical:
                    raise ValueError("operation ID reused with different content")
                return self.credentials.loads(receipt["response"])
            row = db.execute("SELECT * FROM objects WHERE kind=? AND id=?",
                             (request["kind"], request["id"])).fetchone()
            actual = row["rev"] if row else 0
            if actual != request["base"]:
                result = {"ok": False, "conflict": self.record(row) if row else None}
            else:
                result = {"ok": True, "record": self._put(db, request["kind"], request["id"], request["payload"],
                                                          request["deleted"])}
            db.execute("INSERT INTO receipts VALUES(?,?,?)", (request["op"], self.credentials.dumps(request), self.credentials.dumps(result)))
            return result

    def _put(self, db, kind, identity, payload, deleted=False):
        encoded = self.credentials.dumps(payload) if kind == "settings" else encode(payload)
        args = (kind, identity, encoded, int(deleted))
        revision = db.execute("INSERT INTO changes(kind,id,payload,deleted) VALUES(?,?,?,?)", args).lastrowid
        db.execute("INSERT INTO objects(kind,id,payload,deleted,rev) VALUES(?,?,?,?,?) "
                   "ON CONFLICT(kind,id) DO UPDATE SET payload=excluded.payload,deleted=excluded.deleted,rev=excluded.rev",
                   (*args, revision))
        return dict(kind=kind, id=identity, rev=revision, payload=payload, deleted=bool(deleted))

    def changes(self, cursor, limit):
        with self.connect() as db:
            high = db.execute("SELECT COALESCE(MAX(rev),0) FROM changes").fetchone()[0]
            if cursor > high:
                raise ValueError("cursor is ahead of server; restore requires reconnect review")
            rows = db.execute("SELECT * FROM changes WHERE rev>? ORDER BY rev LIMIT ?", (cursor, limit)).fetchall()
            end = rows[-1]["rev"] if rows else cursor
            return {"records": [self.record(r) for r in rows], "cursor": end, "more": end < high,
                    "dataset": self.dataset}

    def mail_page(self, account, category, include_muted, include_deleted, limit, offset,
                  snapshot, after, cursor):
        """Filter and paginate in SQLite, decoding only the returned message payloads."""
        received_at = "COALESCE(CAST(json_extract(m.payload,'$.date') AS INTEGER),0)"
        mail_index = "mail_account_received_order" if account else "mail_received_order"
        scope = ["m.rowid<=?", "m.rowid>?"]
        selected = []
        if not include_muted:
            selected.append("muted=0")
        if category == "deleted":
            selected.append("hidden<>0")
        else:
            if not include_deleted:
                selected.append("hidden=0")
            if category == "unread":
                selected.append("read=0")
            elif category == "starred":
                selected.append("starred<>0")
        selected_where = " AND ".join(selected) or "1"
        with self.connect() as db:
            db.execute("BEGIN")
            page_snapshot = (db.execute("SELECT COALESCE(MAX(rowid),0) FROM mail").fetchone()[0]
                             if snapshot is None else snapshot)
            params = [page_snapshot, after]
            if account:
                scope.append("m.address=?")
                params.append(account)
            rules = [(r["pattern"], r["kind"]) for r in db.execute("SELECT pattern,kind FROM muted_senders")]
            db.create_function("sender_muted", 1,
                               lambda sender: int(self.sender_muted_in(rules, sender)) if rules else 0,
                               deterministic=True)
            # Unary + removes column affinity so SQLite can seek the JSON expression index.
            base_query = f"""
                WITH flagged AS (
                    SELECT m.rowid AS mail_rowid,m.address,m.id,m.payload,{received_at} AS received_at,
                        COALESCE(
                            (SELECT f.payload FROM objects f INDEXED BY mailflag_lookup
                             WHERE f.kind='mailflag' AND f.deleted=0
                               AND json_extract(f.payload,'$.address')=+m.address
                               AND json_extract(f.payload,'$.uid')=+m.id ORDER BY f.id DESC LIMIT 1),
                            (SELECT f.payload FROM objects f INDEXED BY mailflag_lookup
                             WHERE f.kind='mailflag' AND f.deleted=0
                               AND json_extract(f.payload,'$.address')=+m.address
                               AND json_extract(f.payload,'$.uid')=substr(m.id,instr(m.id,':')+1)
                               AND NOT EXISTS(SELECT 1 FROM mail other INDEXED BY mail_uid_suffix WHERE other.address=m.address
                                   AND substr(other.id,instr(other.id,':')+1)=substr(m.id,instr(m.id,':')+1)
                                   AND other.id<>m.id)
                             ORDER BY f.id DESC LIMIT 1), '{{}}') AS state
                    FROM mail m INDEXED BY {mail_index} WHERE {" AND ".join(scope)}
                ), scope AS (
                    SELECT *,COALESCE(json_extract(state,'$.read'),0) AS read,
                        COALESCE(json_extract(state,'$.starred'),0) AS starred,
                        COALESCE(json_extract(state,'$.hidden'),0) AS hidden,
                        sender_muted(json_extract(payload,'$.from')) AS muted FROM flagged
                )
            """
            if cursor is None:
                counts = db.execute(base_query + f"""
                    SELECT COALESCE(SUM(CASE WHEN {selected_where} THEN 1 ELSE 0 END),0),
                           COALESCE(SUM(CASE WHEN hidden=0 AND muted=0 AND read=0 THEN 1 ELSE 0 END),0)
                    FROM scope
                """, params).fetchone()
                total, unread = counts
            else:
                total, unread = cursor[4:6]
            page_where = [selected_where]
            if cursor is not None:
                page_where.append("""(received_at<? OR (received_at=? AND
                    (address>? OR (address=? AND (id<? OR (id=? AND mail_rowid>?))))))""")
                date, address, identity, rowid = cursor[:4]
                params.extend([date, date, address, address, identity, identity, rowid])
            rows = db.execute(base_query + "SELECT * FROM scope WHERE " + " AND ".join(page_where)
                              + " ORDER BY received_at DESC,address,id DESC,mail_rowid LIMIT ? OFFSET ?",
                              [*params, limit + 1, offset]).fetchall()
            more = len(rows) > limit
            messages = []
            for row in rows[:limit]:
                message = json.loads(row["payload"])
                message.update(id=row["id"], account=row["address"], read=bool(row["read"]),
                               starred=bool(row["starred"]), hidden=bool(row["hidden"]), muted=bool(row["muted"]),
                               _mailRowId=row["mail_rowid"], _receivedAt=row["received_at"])
                messages.append(message)
            return messages, total, unread, page_snapshot, more

    # ------------------------------------------------------------- receipts
    def _replay(self, db, op, request):
        if not op:
            return None
        canonical = encode(request)
        row = db.execute("SELECT request,response FROM receipts WHERE op=?", (op,)).fetchone()
        if row:
            if encode(self.credentials.loads(row["request"])) != canonical:
                raise ValueError("operation ID reused with different content")
            return self.credentials.loads(row["response"])
        return False

    def _remember(self, db, op, request, result):
        if op:
            db.execute("INSERT INTO receipts VALUES(?,?,?)", (op, self.credentials.dumps(request), self.credentials.dumps(result)))
        return result

    # ---------------------------------------------------------------- vault
    @staticmethod
    def _vault_rev(db):
        row = db.execute("SELECT value FROM meta WHERE key='vault_rev'").fetchone()
        value = int(row[0]) + 1 if row else 1
        db.execute("INSERT OR REPLACE INTO meta VALUES('vault_rev',?)", (str(value),))
        return value

    @staticmethod
    def _vault_item_view(row):
        return dict(id=row["id"], title=row["title"], cipher=json.loads(row["cipher_payload"]),
                    createdAt=row["created_at"], updatedAt=row["updated_at"], rev=row["rev"])

    @staticmethod
    def _vault_meta_view(row):
        return dict(kdf=row["kdf"], salt=row["salt"], verifier=json.loads(row["verifier"]),
                    updatedAt=row["updated_at"], rev=row["rev"]) if row else None

    def get_vault(self):
        with self.connect() as db:
            meta = db.execute("SELECT * FROM vault_meta WHERE id=1").fetchone()
            items = db.execute("SELECT * FROM vault_items WHERE deleted=0 ORDER BY created_at,id").fetchall()
            return {"meta": self._vault_meta_view(meta), "items": [self._vault_item_view(r) for r in items]}

    def list_vault_items(self):
        with self.connect() as db:
            rows = db.execute("SELECT id,title,created_at,updated_at,rev FROM vault_items WHERE deleted=0 ORDER BY created_at,id").fetchall()
            return [dict(id=row["id"], title=row["title"], createdAt=row["created_at"],
                         updatedAt=row["updated_at"], rev=row["rev"]) for row in rows]

    def get_vault_meta(self):
        with self.connect() as db:
            row = db.execute("SELECT * FROM vault_meta WHERE id=1").fetchone()
            return self._vault_meta_view(row)

    def get_vault_item(self, item_id):
        with self.connect() as db:
            row = db.execute("SELECT * FROM vault_items WHERE id=? AND deleted=0", (item_id,)).fetchone()
            return self._vault_item_view(row) if row else None

    def put_vault_meta(self, meta, base_rev=None, rekeyed_items=None, op=None):
        validation.vault_meta(meta)
        for item in rekeyed_items or []:
            validation.vault_item(item)
        request = dict(kind="vault.meta", meta=meta, base=base_rev, items=rekeyed_items)
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            replay = self._replay(db, op, request)
            if replay:
                return replay
            row = db.execute("SELECT * FROM vault_meta WHERE id=1").fetchone()
            actual = row["rev"] if row else 0
            if base_rev is not None and base_rev != actual:
                return self._remember(db, op, request, {"ok": False, "conflict": self._vault_meta_view(row)})
            live = {r["id"] for r in db.execute("SELECT id FROM vault_items WHERE deleted=0")}
            if rekeyed_items is not None:
                if {i["id"] for i in rekeyed_items} != live or len(rekeyed_items) != len(live):
                    raise ValueError("更换主密码必须同时提交全部秘密")
            elif row and row["salt"] != meta["salt"] and live:
                raise ValueError("更换盐值必须同时重新加密全部秘密")
            now = int(time.time())
            revision = self._vault_rev(db)
            db.execute("INSERT OR REPLACE INTO vault_meta VALUES(1,?,?,?,?,?)",
                       (meta["kdf"], meta["salt"], encode(meta["verifier"]), now, revision))
            for item in rekeyed_items or []:
                db.execute("UPDATE vault_items SET title=?,cipher_payload=?,updated_at=?,rev=? WHERE id=?",
                           (item["title"], encode(item["cipher"]), now, revision, item["id"]))
            result = {"ok": True, "meta": self._vault_meta_view(db.execute("SELECT * FROM vault_meta WHERE id=1").fetchone())}
            return self._remember(db, op, request, result)

    def put_vault_item(self, item, base_rev=None, op=None):
        validation.vault_item(item)
        request = dict(kind="vault.item", item=item, base=base_rev)
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            replay = self._replay(db, op, request)
            if replay:
                return replay
            if db.execute("SELECT 1 FROM vault_meta WHERE id=1").fetchone() is None:
                raise ValueError("密库尚未初始化")
            row = db.execute("SELECT * FROM vault_items WHERE id=?", (item["id"],)).fetchone()
            actual = row["rev"] if row and not row["deleted"] else 0
            if (base_rev if base_rev is not None else actual) != actual:
                return self._remember(db, op, request, {"ok": False, "conflict": self._vault_item_view(row)})
            now = int(time.time())
            revision = self._vault_rev(db)
            created = row["created_at"] if row else now
            db.execute("INSERT OR REPLACE INTO vault_items VALUES(?,?,?,?,?,?,0)",
                       (item["id"], item["title"], encode(item["cipher"]), created, now, revision))
            result = {"ok": True, "item": self._vault_item_view(db.execute(
                "SELECT * FROM vault_items WHERE id=?", (item["id"],)).fetchone())}
            return self._remember(db, op, request, result)

    def delete_vault_item(self, item_id, base_rev=None, op=None):
        request = dict(kind="vault.delete", id=item_id, base=base_rev)
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            replay = self._replay(db, op, request)
            if replay:
                return replay
            row = db.execute("SELECT * FROM vault_items WHERE id=? AND deleted=0", (item_id,)).fetchone()
            if row is None:
                return self._remember(db, op, request, {"ok": True, "deleted": False})
            if base_rev is not None and base_rev != row["rev"]:
                return self._remember(db, op, request, {"ok": False, "conflict": self._vault_item_view(row)})
            db.execute("UPDATE vault_items SET deleted=1,updated_at=?,rev=? WHERE id=?",
                       (int(time.time()), self._vault_rev(db), item_id))
            return self._remember(db, op, request, {"ok": True, "deleted": True})

    # ----------------------------------------------------------- mute rules
    @staticmethod
    def normalize_mute(raw):
        value = (raw or "").strip().lower()
        if value.startswith("@"):
            value = value[1:]
            kind = "domain"
        elif "@" in value:
            kind = "address"
        else:
            kind = "domain"
        valid = len(value) <= 320 and all(c.isalnum() or c in ".-_+@" for c in value) and value
        if not valid or (kind == "domain" and "." not in value) or (kind == "address" and value.count("@") != 1):
            raise ValueError("屏蔽规则无效，请填写邮箱地址或 @域名")
        return value, kind

    def list_mutes(self):
        with self.connect() as db:
            return [dict(pattern=r["pattern"], kind=r["kind"], reason=r["reason"], createdAt=r["created_at"])
                    for r in db.execute("SELECT * FROM muted_senders ORDER BY created_at,pattern")]

    def add_mute(self, raw_pattern, reason=""):
        pattern, kind = self.normalize_mute(raw_pattern)
        with self.connect() as db:
            db.execute("INSERT OR REPLACE INTO muted_senders VALUES(?,?,?,?)", (pattern, kind, reason[:200], int(time.time())))
        return dict(pattern=pattern, kind=kind, reason=reason[:200])

    def remove_mute(self, raw_pattern):
        pattern, _ = self.normalize_mute(raw_pattern)
        with self.connect() as db:
            return db.execute("DELETE FROM muted_senders WHERE pattern=?", (pattern,)).rowcount > 0

    @staticmethod
    def sender_muted_in(rules, from_header):
        address = parseaddr(from_header or "")[1].strip().lower()
        if "@" not in address:
            return False
        domain = address.rsplit("@", 1)[1]
        for pattern, kind in rules:
            if kind == "address" and pattern == address:
                return True
            if kind == "domain" and (domain == pattern or domain.endswith("." + pattern)):
                return True
        return False

    def is_sender_muted(self, from_header):
        with self.connect() as db:
            rules = [(r["pattern"], r["kind"]) for r in db.execute("SELECT pattern,kind FROM muted_senders")]
        return self.sender_muted_in(rules, from_header)

    # -------------------------------------------------------------- devices
    def reserve_auth_attempt(self, buckets, window_seconds=300):
        """Reserve one attempt atomically, returning seconds until a blocked bucket expires."""
        now = int(time.time())
        limits = [(token_digest(name), limit) for name, limit in buckets]
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            db.execute("DELETE FROM auth_limits WHERE expires_at<=?", (now,))
            retry_after = 0
            for key, limit in limits:
                row = db.execute("SELECT attempts,expires_at FROM auth_limits WHERE bucket=?", (key,)).fetchone()
                if row and row["attempts"] >= limit:
                    retry_after = max(retry_after, row["expires_at"] - now)
            if retry_after:
                return retry_after
            for key, _ in limits:
                db.execute("INSERT INTO auth_limits VALUES(?,1,?) ON CONFLICT(bucket) DO UPDATE SET attempts=attempts+1",
                           (key, now + window_seconds))
        return 0

    def create_pair_code(self, ttl_seconds=300):
        now = int(time.time())
        with self.connect() as db:
            db.execute("DELETE FROM pair_codes WHERE used=1 OR expires_at<=?", (now,))
            for _ in range(20):
                code = f"{secrets.randbelow(1000000):06d}"
                if db.execute("SELECT 1 FROM pair_codes WHERE code=?", (code,)).fetchone() is None:
                    db.execute("INSERT INTO pair_codes VALUES(?,?,0)", (code, now + ttl_seconds))
                    return {"code": code, "expiresAt": now + ttl_seconds}
        raise RuntimeError("无法生成配对码")

    @staticmethod
    def _device_view(row):
        return dict(id=row["id"], kind=row["kind"], name=row["name"], openid=row["openid"],
                    createdAt=row["created_at"], lastSeen=row["last_seen"], revoked=bool(row["revoked"]))

    def pair_device(self, code, openid, name="WeChat MiniProgram", kind="miniprogram"):
        if not isinstance(openid, str) or not openid:
            raise ValueError("缺少微信身份")
        now = int(time.time())
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            row = db.execute("SELECT * FROM pair_codes WHERE code=?", (code,)).fetchone()
            if row is None or row["used"] or row["expires_at"] <= now:
                raise PermissionError("配对码无效或已过期")
            other = db.execute("SELECT 1 FROM devices WHERE revoked=0 AND kind=? AND openid IS NOT ?", (kind, openid)).fetchone()
            if other:
                raise ValueError("已绑定其他微信账号，请先在桌面端解绑")
            db.execute("UPDATE pair_codes SET used=1 WHERE code=?", (code,))
            raw = secrets.token_urlsafe(36)
            existing = db.execute("SELECT * FROM devices WHERE openid=?", (openid,)).fetchone()
            if existing:
                identity = existing["id"]
                db.execute("UPDATE devices SET token_hash=?,revoked=0,last_seen=?,name=? WHERE id=?",
                           (token_digest(raw), now, name, identity))
            else:
                identity = str(uuid.uuid4())
                db.execute("INSERT INTO devices VALUES(?,?,?,?,?,?,?,0)", (identity, kind, name, openid, token_digest(raw), now, now))
            return {"deviceId": identity, "token": raw, "openid": openid, "name": name}

    def relogin_device(self, openid):
        now = int(time.time())
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            row = db.execute("SELECT * FROM devices WHERE openid=? AND revoked=0", (openid,)).fetchone() if openid else None
            if row is None:
                raise PermissionError("设备未绑定或已被解绑")
            raw = secrets.token_urlsafe(36)
            db.execute("UPDATE devices SET token_hash=?,last_seen=? WHERE id=?", (token_digest(raw), now, row["id"]))
            return {"deviceId": row["id"], "token": raw, "openid": openid, "name": row["name"]}

    def authenticate_device(self, raw_token):
        if not raw_token:
            return None
        now = int(time.time())
        with self.connect() as db:
            row = db.execute("SELECT * FROM devices WHERE token_hash=? AND revoked=0", (token_digest(raw_token),)).fetchone()
            if row is None:
                return None
            if now - row["last_seen"] >= 60:
                db.execute("UPDATE devices SET last_seen=? WHERE id=?", (now, row["id"]))
            return self._device_view(row)

    def list_devices(self):
        with self.connect() as db:
            return [self._device_view(r) for r in db.execute("SELECT * FROM devices ORDER BY created_at")]

    def revoke_device(self, device_id):
        with self.connect() as db:
            return db.execute("UPDATE devices SET revoked=1 WHERE id=? AND revoked=0", (device_id,)).rowcount > 0

    # ------------------------------------------------------------- holidays
    def get_holidays(self, years):
        with self.connect() as db:
            result = {}
            for year in years:
                row = db.execute("SELECT payload FROM holidays WHERE year=?", (year,)).fetchone()
                if row:
                    result[year] = json.loads(row[0])
            return result

    def save_holidays(self, year, days_map, source):
        with self.connect() as db:
            db.execute("INSERT OR REPLACE INTO holidays VALUES(?,?,?,?)", (year, encode(days_map), int(time.time()), source))

    # ------------------------------------------------------------ reminders
    def record_ddl_reminder(self, event, now_ts, suppressed_due_key=None):
        with self.connect() as db:
            payload = {key: event[key] for key in ("dueAt", "timezone", "triggerKind", "advanceMinutes", "taskId", "instanceKey", "taskRevision", "instanceRevision", "triggerAt", "snoozeVersion") if key in event}
            created = db.execute(
                "INSERT OR IGNORE INTO reminder_events(event_key,kind,target_id,title,body,created_at,ddl_payload) "
                "VALUES(?,'ddl',?,?,?,?,?)",
                (event["eventKey"], event["targetId"], event["title"], event["body"], now_ts, encode(payload)),
            ).rowcount == 1
            if suppressed_due_key is not None:
                db.execute(
                    "INSERT OR IGNORE INTO reminder_events(event_key,kind,target_id,created_at,status) "
                    "VALUES(?,'ddl',?,?,'suppressed')", (suppressed_due_key, event["targetId"], now_ts),
                )
            return created

    def claim_daily_brief(self, event_key, today, now_ts):
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            cursor = db.execute(
                "INSERT OR IGNORE INTO reminder_events(event_key,kind,target_id,title,body,created_at,status) "
                "VALUES(?,?,?,?,?,?,?)",
                (event_key, "daily_brief", today, f"Z.T.L 每日简报 ({today})", "", now_ts, "generating"),
            )
            if cursor.rowcount == 1:
                return True
            expired = db.execute(
                "UPDATE reminder_events SET created_at=?,body='' WHERE event_key=? AND status='generating' AND created_at<?",
                (now_ts, event_key, now_ts - 900),
            )
            return expired.rowcount == 1

    @staticmethod
    def _insert_brief(db, brief, body, now):
        db.execute("INSERT OR IGNORE INTO chat_messages(id,role,content,action_id,created_at,kind,brief_json) VALUES(?, 'assistant', ?, '', ?, 'daily_brief', ?)",
                   (brief["id"], body, now, encode(brief)))
        row = db.execute("SELECT * FROM chat_messages WHERE id=?", (brief["id"],)).fetchone()
        return {"id": row["id"], "role": row["role"], "content": row["content"], "actionId": row["action_id"],
                "createdAt": row["created_at"], "kind": row["kind"], "brief": json.loads(row["brief_json"])}

    def save_daily_brief(self, brief, body, device_id=None):
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            message = self._insert_brief(db, brief, body, int(time.time()))
            if device_id:
                db.execute("DELETE FROM chat_hidden WHERE device_id=? AND message_id=?", (device_id, brief["id"]))
            return message

    def finish_daily_brief(self, event_key, brief, body):
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            row = db.execute("SELECT status FROM reminder_events WHERE event_key=?", (event_key,)).fetchone()
            if not row or row["status"] != "generating":
                return False
            message = self._insert_brief(db, brief, body, int(time.time()))
            db.execute("UPDATE reminder_events SET body=?,status='pending' WHERE event_key=?", (message["content"], event_key))
            return True

    def release_daily_brief(self, event_key):
        with self.connect() as db:
            db.execute("DELETE FROM reminder_events WHERE event_key=? AND status='generating'", (event_key,))

    @staticmethod
    def _event_view(r):
        event = dict(eventKey=r["event_key"], kind=r["kind"], targetId=r["target_id"], title=r["title"],
                     body=r["body"], createdAt=r["created_at"], status=r["status"])
        if r["ddl_payload"] is not None:
            event.update(json.loads(r["ddl_payload"]))
        return event

    def pending_reminders(self, limit=50, *, channel="wecom", validate=None):
        where = ("kind='ddl' AND ddl_payload IS NOT NULL AND desktop_received_at IS NULL"
                 if channel == "desktop" else "status='pending'")
        events = []
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            # Invalid rows are retained as deduplication keys and do not consume the limit.
            rows = db.execute(f"SELECT * FROM reminder_events WHERE ({where}) AND invalidated_at IS NULL ORDER BY created_at,event_key")
            for row in rows:
                event = self._event_view(row)
                if event["kind"] == "ddl" and validate and not validate(event):
                    db.execute("UPDATE reminder_events SET invalidated_at=? WHERE event_key=?", (int(time.time()), event["eventKey"]))
                    continue
                if channel == "desktop":
                    event["status"] = "pending"
                events.append(event)
                if len(events) >= limit:
                    break
        return events

    def acknowledge_desktop_reminder(self, event_key, now_ts):
        with self.connect() as db:
            return db.execute(
                "UPDATE reminder_events SET desktop_received_at=COALESCE(desktop_received_at, ?) "
                "WHERE event_key=? AND kind='ddl' AND ddl_payload IS NOT NULL", (now_ts, event_key),
            ).rowcount == 1

    def mark_reminder_delivered(self, event_key, now_ts, status="delivered"):
        with self.connect() as db:
            db.execute("UPDATE reminder_events SET delivered_at=?,status=? WHERE event_key=?", (now_ts, status, event_key))

    # ------------------------------------------------------------ migration
    def import_v2_bundle(self, bundle):
        counts = dict(vaultItems=0, desktopBookmarks=0, calendarItems=0, notes=0, orders=0, mailFlags=0, sharedSettings=0)
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            def exists(kind, identity):
                return db.execute("SELECT 1 FROM objects WHERE kind=? AND id=?", (kind, identity)).fetchone() is not None
            def add_order(category, ids):
                row = db.execute("SELECT payload FROM objects WHERE kind='order' AND id=?", (category,)).fetchone()
                current = json.loads(row[0])["ids"] if row else []
                missing = [i for i in ids if i not in current]
                if missing or not row:
                    self._put(db, "order", category, {"ids": current + missing})
                return len(missing)
            if bundle.get("vaultMeta"):
                meta = bundle["vaultMeta"]
                validation.vault_meta(meta)
                row = db.execute("SELECT * FROM vault_meta WHERE id=1").fetchone()
                if row and row["salt"] != meta["salt"]:
                    raise ValueError("云端密库已存在且与本机密库不是同一把主密码")
                if not row:
                    db.execute("INSERT INTO vault_meta VALUES(1,?,?,?,?,?)",
                               (meta["kdf"], meta["salt"], encode(meta["verifier"]), int(time.time()), self._vault_rev(db)))
                now = int(time.time())
                for item in bundle.get("vaultItems", []):
                    validation.vault_item(item)
                    if db.execute("SELECT 1 FROM vault_items WHERE id=?", (item["id"],)).fetchone():
                        continue
                    db.execute("INSERT INTO vault_items VALUES(?,?,?,?,?,?,0)", (item["id"], item["title"], encode(item["cipher"]),
                               item.get("createdAt", now), now, self._vault_rev(db)))
                    counts["vaultItems"] += 1
            elif bundle.get("vaultItems"):
                raise ValueError("导入秘密需要同时提供密库元数据")
            marked = []
            for note in bundle.get("desktopBookmarks", []):
                note = dict(note, desktopOnly=True)
                validation.note(note)
                if note.get("kind") != 1 or note.get("targetType") not in ("file", "folder") or not note.get("id"):
                    raise ValueError("本地书签格式无效")
                if not exists("note", note["id"]):
                    self._put(db, "note", note["id"], note)
                    counts["desktopBookmarks"] += 1
                marked.append(note["id"])
            if marked:
                add_order("1", marked)
            for kind, field in (("calendar", "calendarItems"), ("note", "notes")):
                added = {"1": [], "2": []}
                for payload in bundle.get(field, []):
                    if not isinstance(payload, dict) or not payload.get("id"):
                        raise ValueError(field + " 记录缺少 ID")
                    (validation.calendar if kind == "calendar" else validation.note)(payload)
                    if not exists(kind, payload["id"]):
                        self._put(db, kind, payload["id"], payload)
                        counts[field] += 1
                    if kind == "note":
                        added[str(payload["kind"])].append(payload["id"])
                for category, ids in added.items():
                    if ids:
                        add_order(category, ids)
            for category, ids in (bundle.get("orders") or {}).items():
                if category not in ("1", "2") or not all(isinstance(i, str) and i for i in ids):
                    raise ValueError("排序数据无效")
                counts["orders"] += add_order(category, ids)
            for flags in bundle.get("mailFlags", []):
                address, uid = flags.get("address", ""), flags.get("uid", "")
                identity = hashlib.sha256((address + "\0" + uid).encode()).hexdigest()
                if not address or not uid or not all(type(flags.get(k)) is bool for k in ("read", "starred", "hidden")):
                    raise ValueError("邮件状态无效")
                if not exists("mailflag", identity):
                    self._put(db, "mailflag", identity, flags)
                    counts["mailFlags"] += 1
            if not exists("settings", "shared"):
                settings = bundle.get("sharedSettings")
                if settings is not None and settings != {}:
                    validation.settings(settings)
                    self._put(db, "settings", "shared", settings)
                    counts["sharedSettings"] += 1
        return counts

    # ---------------------------------------------------------------- agent / chat
    _DEFAULT_AGENT_CONFIG = {
        "apiKey": "",
        "model": "deepseek-chat",
        "dailyBriefEnabled": True,
        "dailyBriefTime": validation.DEFAULT_DAILY_BRIEF_TIME,
        "webSearchEnabled": True,
    }

    @staticmethod
    def _record_credential_changes(cfg, patch, fields):
        metadata = cfg.setdefault("_credentials", {})
        for field in fields:
            if field in patch and patch[field] is not None:
                metadata[field] = {"cleared": not bool(cfg[field]), "updatedAt": int(time.time())}

    @staticmethod
    def _resolve_credentials(cfg, fields):
        cfg = dict(cfg)
        metadata = cfg.pop("_credentials", {})
        status = {}
        for field, env_name in fields.items():
            saved = metadata.get(field, {})
            source = "stored" if cfg.get(field) else "unset"
            if saved.get("cleared"):
                cfg[field] = ""
                source = "cleared"
            elif not cfg.get(field) and env_name:
                value = os.environ.get(env_name, "").strip()
                if value:
                    cfg[field] = value
                    source = "environment"
            status[field] = {"source": source, "updatedAt": None if source == "environment" else saved.get("updatedAt")}
        cfg["credentialStatus"] = status
        return cfg

    _AGENT_CREDENTIALS = {"apiKey": "DEEPSEEK_API_KEY"}
    _MINIPROGRAM_CREDENTIALS = {"appSecret": "ZTL_WX_SECRET"}
    _WECOM_CREDENTIALS = {"secret": "ZTL_WECOM_SECRET", "callbackToken": "ZTL_WECOM_TOKEN", "encodingAesKey": "ZTL_WECOM_AES_KEY"}

    @staticmethod
    def _agent_config_view(cfg):
        cfg = dict(cfg)
        try:
            validation.daily_brief_time(cfg.get("dailyBriefTime"))
        except ValueError:
            cfg["dailyBriefTime"] = validation.DEFAULT_DAILY_BRIEF_TIME
            cfg["dailyBriefTimeWarning"] = "保存的简报时间无效，暂按 08:00 执行；请重新保存设置"
        return Store._resolve_credentials(cfg, Store._AGENT_CREDENTIALS)

    def get_agent_config(self):
        with self.connect() as db:
            row = db.execute("SELECT value FROM meta WHERE key='agent_config'").fetchone()
            cfg = dict(self._DEFAULT_AGENT_CONFIG)
            if row:
                try:
                    cfg.update(self.credentials.loads(row[0]))
                except json.JSONDecodeError:
                    pass
            return self._agent_config_view(cfg)

    def save_agent_config(self, patch):
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            row = db.execute("SELECT value FROM meta WHERE key='agent_config'").fetchone()
            cfg = dict(self._DEFAULT_AGENT_CONFIG)
            if row:
                try:
                    cfg.update(self.credentials.loads(row[0]))
                except json.JSONDecodeError:
                    pass
            for key in ("apiKey", "model", "dailyBriefEnabled", "dailyBriefTime", "webSearchEnabled"):
                if key in patch and patch[key] is not None:
                    cfg[key] = patch[key]
            self._record_credential_changes(cfg, patch, self._AGENT_CREDENTIALS)
            db.execute("INSERT OR REPLACE INTO meta VALUES('agent_config',?)", (self.credentials.dumps(cfg),))
            return self._agent_config_view(cfg)

    _DEFAULT_SITE_CONFIG = {
        "siteTitle": "个人自用",
        "siteSubtitle": "阅读笔记 · 时间管理 · 日常技术记录",
        "ownerName": "",
        "icpNumber": "ICP备2026090311号",
        "mpsNumber": "",
    }

    def get_site_config(self):
        with self.connect() as db:
            row = db.execute("SELECT value FROM meta WHERE key='site_config'").fetchone()
            cfg = dict(self._DEFAULT_SITE_CONFIG)
            if row:
                try:
                    cfg.update(json.loads(row[0]))
                except Exception:
                    pass
        env_map = {
            "siteTitle": "ZTL_SITE_TITLE",
            "siteSubtitle": "ZTL_SITE_SUBTITLE",
            "icpNumber": "ZTL_ICP_NUMBER",
            "mpsNumber": "ZTL_MPS_NUMBER",
        }
        for key, env_name in env_map.items():
            val = os.environ.get(env_name, "").strip()
            if val and (not cfg.get(key) or cfg.get(key) == self._DEFAULT_SITE_CONFIG.get(key)):
                cfg[key] = val
        return cfg

    def save_site_config(self, patch):
        with self.connect() as db:
            row = db.execute("SELECT value FROM meta WHERE key='site_config'").fetchone()
            cfg = dict(self._DEFAULT_SITE_CONFIG)
            if row:
                try:
                    cfg.update(json.loads(row[0]))
                except Exception:
                    pass
            for key in ("siteTitle", "siteSubtitle", "ownerName", "icpNumber", "mpsNumber"):
                if key in patch and patch[key] is not None:
                    cfg[key] = str(patch[key]).strip()
            db.execute("INSERT OR REPLACE INTO meta VALUES('site_config',?)", (json.dumps(cfg, ensure_ascii=False),))
            return cfg

    def append_chat_message(self, role, content, action_id=""):
        msg_id = uuid.uuid4().hex
        now = int(time.time())
        with self.connect() as db:
            db.execute(
                "INSERT INTO chat_messages(id,role,content,action_id,created_at) VALUES(?,?,?,?,?)",
                (msg_id, str(role), str(content), str(action_id or ""), now),
            )
        return {"id": msg_id, "role": role, "content": content, "actionId": action_id or "", "createdAt": now}

    def list_chat_messages(self, limit=50, device_id=None):
        with self.connect() as db:
            rows = db.execute(
                "SELECT m.id,m.role,m.content,m.action_id,m.created_at,m.kind,m.brief_json FROM chat_messages m "
                "WHERE NOT EXISTS (SELECT 1 FROM chat_hidden h WHERE h.device_id=? AND h.message_id=m.id) "
                "ORDER BY m.created_at DESC, m.rowid DESC LIMIT ?",
                (device_id or "", max(1, int(limit))),
            ).fetchall()
        rows = list(reversed(rows))
        return [
            dict({"id": r["id"], "role": r["role"], "content": r["content"], "actionId": r["action_id"], "createdAt": r["created_at"]}, **({"kind": r["kind"], "brief": json.loads(r["brief_json"])} if r["kind"] == "daily_brief" and r["brief_json"] else {}))
            for r in rows
        ]

    def clear_chat_messages(self, device_id=None):
        with self.connect() as db:
            if device_id:
                db.execute("INSERT OR IGNORE INTO chat_hidden(device_id,message_id) "
                           "SELECT ?,id FROM chat_messages", (device_id,))
            else:
                db.execute("DELETE FROM chat_messages")
                db.execute("DELETE FROM chat_hidden")

    def create_pending_action(self, action_type, params, summary):
        action_id = uuid.uuid4().hex
        now = int(time.time())
        with self.connect() as db:
            db.execute(
                "INSERT INTO pending_actions(id,action_type,params_json,summary,status,created_at,updated_at) VALUES(?,?,?,?,?,?,?)",
                (action_id, str(action_type), json.dumps(params or {}, ensure_ascii=False), str(summary), "pending", now, now),
            )
        return {
            "id": action_id,
            "actionType": action_type,
            "params": params or {},
            "summary": summary,
            "status": "pending",
            "createdAt": now,
            "updatedAt": now,
        }

    def get_pending_action(self, action_id):
        with self.connect() as db:
            row = db.execute("SELECT * FROM pending_actions WHERE id=?", (action_id,)).fetchone()
        if not row:
            return None
        return {
            "id": row["id"],
            "actionType": row["action_type"],
            "params": json.loads(row["params_json"]),
            "summary": row["summary"],
            "status": row["status"],
            "createdAt": row["created_at"],
            "updatedAt": row["updated_at"],
        }

    def update_pending_action(self, action_id, status):
        now = int(time.time())
        with self.connect() as db:
            db.execute("UPDATE pending_actions SET status=?, updated_at=? WHERE id=?", (str(status), now, action_id))
            row = db.execute("SELECT * FROM pending_actions WHERE id=?", (action_id,)).fetchone()
        if not row:
            return None
        return {
            "id": row["id"],
            "actionType": row["action_type"],
            "params": json.loads(row["params_json"]),
            "summary": row["summary"],
            "status": row["status"],
            "createdAt": row["created_at"],
            "updatedAt": row["updated_at"],
        }

    def execute_pending_action(self, action_id, apply, wecom_msg_id=""):
        """Apply an action and transition it out of pending in one transaction."""
        now = int(time.time())
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            if wecom_msg_id:
                inserted = db.execute(
                    "INSERT OR IGNORE INTO wecom_messages(msg_id,created_at) VALUES(?,?)",
                    (str(wecom_msg_id), now),
                ).rowcount
                if not inserted:
                    return None, "duplicate"

            row = db.execute("SELECT * FROM pending_actions WHERE id=?", (action_id,)).fetchone()
            if not row:
                return None, "missing"
            if row["status"] != "pending":
                return self._pending_action(row), "already"

            action = self._pending_action(row)
            apply(db, action)
            db.execute("UPDATE pending_actions SET status='confirmed',updated_at=? WHERE id=? AND status='pending'",
                       (now, action_id))
            db.execute(
                "INSERT INTO chat_messages(id,role,content,action_id,created_at) VALUES(?,?,?,?,?)",
                (uuid.uuid4().hex, "assistant", f"已确认并执行：{action['summary']}", action_id, now),
            )
            updated = db.execute("SELECT * FROM pending_actions WHERE id=?", (action_id,)).fetchone()
            return self._pending_action(updated), "executed"

    @staticmethod
    def _pending_action(row):
        if not row:
            return None
        return {
            "id": row["id"], "actionType": row["action_type"],
            "params": json.loads(row["params_json"]), "summary": row["summary"],
            "status": row["status"], "createdAt": row["created_at"], "updatedAt": row["updated_at"],
        }

    def claim_wecom_message(self, msg_id):
        if not msg_id:
            return True
        with self.connect() as db:
            cursor = db.execute("INSERT OR IGNORE INTO wecom_messages(msg_id,created_at) VALUES(?,?)",
                                (str(msg_id), int(time.time())))
            return cursor.rowcount == 1

    def get_latest_pending_action(self):
        with self.connect() as db:
            row = db.execute(
                "SELECT * FROM pending_actions WHERE status='pending' ORDER BY created_at DESC, rowid DESC LIMIT 1"
            ).fetchone()
        if not row:
            return None
        return {
            "id": row["id"],
            "actionType": row["action_type"],
            "params": json.loads(row["params_json"]),
            "summary": row["summary"],
            "status": row["status"],
            "createdAt": row["created_at"],
            "updatedAt": row["updated_at"],
        }

    _DEFAULT_WECOM_CONFIG = {
        "enabled": False,
        "corpId": "ww05d28d2a190bb2b7",
        "agentId": 1000002,
        "secret": "",
        "toUser": "YiGeZuoMengDeRen",
        "callbackToken": "",
        "encodingAesKey": "",
    }

    def get_wecom_config(self):
        with self.connect() as db:
            row = db.execute("SELECT value FROM meta WHERE key='wecom_config'").fetchone()
            cfg = dict(self._DEFAULT_WECOM_CONFIG)
            if row:
                try:
                    cfg.update(self.credentials.loads(row[0]))
                except json.JSONDecodeError:
                    pass
        env_map = {
            "corpId": "ZTL_WECOM_CORP_ID",
            "agentId": "ZTL_WECOM_AGENT_ID",
            "toUser": "ZTL_WECOM_TO_USER",
        }
        for key, env_name in env_map.items():
            val = os.environ.get(env_name, "").strip()
            if val and not cfg.get(key):
                cfg[key] = int(val) if key == "agentId" else val
        return self._resolve_credentials(cfg, self._WECOM_CREDENTIALS)

    def save_wecom_config(self, patch):
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            row = db.execute("SELECT value FROM meta WHERE key='wecom_config'").fetchone()
            cfg = dict(self._DEFAULT_WECOM_CONFIG)
            if row:
                try:
                    cfg.update(self.credentials.loads(row[0]))
                except json.JSONDecodeError:
                    pass
            for key in ("enabled", "corpId", "agentId", "secret", "toUser", "callbackToken", "encodingAesKey"):
                if key in patch and patch[key] is not None:
                    if key == "enabled":
                        cfg[key] = bool(patch[key])
                    elif key == "agentId":
                        cfg[key] = int(patch[key]) if str(patch[key]).strip() else 0
                    else:
                        cfg[key] = str(patch[key]).strip()
            self._record_credential_changes(cfg, patch, self._WECOM_CREDENTIALS)
            db.execute("INSERT OR REPLACE INTO meta VALUES('wecom_config',?)", (self.credentials.dumps(cfg),))
            return self._resolve_credentials(cfg, self._WECOM_CREDENTIALS)

    _DEFAULT_MINIPROGRAM_CONFIG = {"appId": "", "appSecret": ""}

    def get_miniprogram_config(self):
        with self.connect() as db:
            row = db.execute("SELECT value FROM meta WHERE key='miniprogram_config'").fetchone()
            cfg = dict(self._DEFAULT_MINIPROGRAM_CONFIG)
            if row:
                try:
                    cfg.update(self.credentials.loads(row[0]))
                except json.JSONDecodeError:
                    pass
        for key, env_name in (("appId", "ZTL_WX_APPID"),):
            val = os.environ.get(env_name, "").strip()
            if val and not cfg.get(key):
                cfg[key] = val
        return self._resolve_credentials(cfg, self._MINIPROGRAM_CREDENTIALS)

    def save_miniprogram_config(self, patch):
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            row = db.execute("SELECT value FROM meta WHERE key='miniprogram_config'").fetchone()
            cfg = dict(self._DEFAULT_MINIPROGRAM_CONFIG)
            if row:
                try:
                    cfg.update(self.credentials.loads(row[0]))
                except json.JSONDecodeError:
                    pass
            for key in ("appId", "appSecret"):
                if key in patch and patch[key] is not None:
                    cfg[key] = str(patch[key]).strip()
            self._record_credential_changes(cfg, patch, self._MINIPROGRAM_CREDENTIALS)
            db.execute("INSERT OR REPLACE INTO meta VALUES('miniprogram_config',?)", (self.credentials.dumps(cfg),))
            return self._resolve_credentials(cfg, self._MINIPROGRAM_CREDENTIALS)
