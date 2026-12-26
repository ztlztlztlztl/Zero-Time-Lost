"""Isolated deployment key for server fixtures that persist credentials."""
import pytest
from cryptography.fernet import Fernet


@pytest.fixture(autouse=True)
def credential_storage_key(monkeypatch):
    monkeypatch.setenv("ZTL_CREDENTIAL_KEY", Fernet.generate_key().decode())
