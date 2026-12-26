"""Credential storage using a deployment-owned Fernet key."""
import json
import os

from cryptography.fernet import Fernet, InvalidToken


class CredentialCipher:
    marker = "$ztlCredentials"
    fields = {"apiKey", "secret", "appSecret", "callbackToken", "encodingAesKey", "weatherKey", "code"}

    def __init__(self):
        key = os.environ.get("ZTL_CREDENTIAL_KEY", "").strip()
        try:
            self.fernet = Fernet(key.encode()) if key else None
        except (ValueError, TypeError):
            raise RuntimeError("ZTL_CREDENTIAL_KEY must be a valid Fernet key") from None

    def required(self):
        if self.fernet is None:
            raise RuntimeError("ZTL_CREDENTIAL_KEY is required for stored credentials")
        return self.fernet

    def contains_secret(self, value):
        if isinstance(value, dict):
            return any((key in self.fields and isinstance(item, str) and bool(item))
                       or self.contains_secret(item) for key, item in value.items())
        return isinstance(value, list) and any(self.contains_secret(item) for item in value)

    def dumps(self, value):
        raw = json.dumps(value, ensure_ascii=False, sort_keys=True, separators=(",", ":"))
        if self.contains_secret(value):
            token = self.required().encrypt(raw.encode()).decode()
            return json.dumps({self.marker: token}, separators=(",", ":"))
        return raw

    def loads(self, raw):
        value = json.loads(raw)
        if isinstance(value, dict) and self.marker in value:
            try:
                return json.loads(self.required().decrypt(value[self.marker].encode()))
            except (InvalidToken, ValueError, AttributeError):
                raise RuntimeError("ZTL_CREDENTIAL_KEY cannot decrypt this database") from None
        return value
