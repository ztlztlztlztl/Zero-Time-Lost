import base64
from html.parser import HTMLParser
from pathlib import Path
import subprocess

import pytest

from fastapi.testclient import TestClient

from server.app import create_app


def test_note_template_has_valid_conditional_siblings():
    class Conditions(HTMLParser):
        def __init__(self):
            super().__init__()
            self.previous = [None]

        def handle_starttag(self, tag, attributes):
            attrs = dict(attributes)
            if "wx:else" in attrs or "wx:elif" in attrs:
                assert self.previous[-1] in ("if", "elif"), (tag, self.getpos())
            branch = "if" if "wx:if" in attrs else "elif" if "wx:elif" in attrs else None
            self.previous[-1] = branch
            self.previous.append(None)

        def handle_endtag(self, tag):
            self.previous.pop()

        def handle_startendtag(self, tag, attributes):
            self.handle_starttag(tag, attributes)
            self.handle_endtag(tag)

    source = Path(__file__).resolve().parents[2] / "miniprogram/pages/note/index.wxml"
    Conditions().feed(source.read_text(encoding="utf-8"))


@pytest.mark.parametrize("scenario", ["switch", "lock", "failure", "unlock-hidden", "create-hidden", "unlock-selected", "delete-conflict"])
def test_miniprogram_vault_discards_stale_plaintext(scenario):
    script = r"""
    const assert = require('node:assert/strict');
    const path = require('node:path');
    const root = process.argv[1];
    const scenario = process.argv[2];
    const deferred = () => { let resolve, reject; const promise = new Promise((a, b) => { resolve = a; reject = b; }); return { promise, resolve, reject }; };
    const requests = {};
    const derive = deferred();
    const save = deferred();
    const key = new Uint8Array([1, 2, 3]);
    const crypto = {
      decryptVaultItem: (item) => { if (item.broken) throw Error('broken'); return item; },
      unlockVaultKeyAsync: () => derive.promise,
      sealVaultItemAsync: async (item) => item
    };
    const api = {
      getVaultItem: (id) => { requests[id] = deferred(); return requests[id].promise; },
      createVaultItem: () => save.promise,
      deleteVaultItem: async () => ({ ok: false, conflict: { rev: 3 } }),
      getNotes: async () => ({ notes: [] }),
      getVaultCatalog: async () => ({ meta: {}, items: [{ id: 'a' }, { id: 'b' }] })
    };
    for (const [name, value] of [['api', api], ['vault_crypto', crypto]]) {
      const file = require.resolve(path.join(root, 'miniprogram/utils/' + name + '.js'));
      require.cache[file] = { id: file, filename: file, loaded: true, exports: value };
    }
    global.wx = { showToast: () => {} };
    const app = { globalData: { vaultKey: key },
      registerVaultLockListener(fn) { this.listener = fn; },
      unregisterVaultLockListener(fn) { if (this.listener === fn) this.listener = null; },
      lockVault() { this.globalData.vaultKey = null; if (this.listener) this.listener(); }
    };
    global.getApp = () => app;
    let page;
    global.Page = (value) => { page = value; };
    require(path.join(root, 'miniprogram/pages/note/index.js'));
    page.setData = (patch) => Object.assign(page.data, patch);
    page.onLoad();
    page.data.vaultUnlocked = true;
    page.data.vaultMeta = {};
    (async () => {
      if (scenario === 'delete-conflict') {
        page.data.vaultItems = [{ id: 'a', body: 'keep local' }];
        await page.deleteSecret({ currentTarget: { dataset: { id: 'a', rev: 2 } } });
        assert.deepEqual(page.data.vaultItems, [{ id: 'a', body: 'keep local' }]);
      } else if (scenario === 'unlock-selected') {
        page.data.vaultUnlocked = false;
        page.data.vaultTitles = Array.from({ length: 100 }, (_, i) => ({ id: String(i), title: 'title ' + i }));
        page.data.selectedVaultId = '0';
        page.data.masterPass = 'master-password';
        const pending = page.submitUnlock();
        derive.resolve(key);
        await Promise.resolve();
        requests['0'].resolve({ item: { id: '0', body: 'body zero' } });
        await pending;
        assert.deepEqual(Object.keys(requests), ['0']);
        assert.deepEqual(page.data.vaultItems, [{ id: '0', body: 'body zero' }]);
        assert.equal(page.data.unlockBusy, false);
        const next = page.openSecret('99');
        requests['99'].resolve({ item: { id: '99', body: 'body ninety nine' } });
        await next;
        assert.deepEqual(page.data.vaultItems, [{ id: '99', body: 'body ninety nine' }]);
        assert.equal(page.data.masterPass, '');
        page.onUnload();
        assert.deepEqual(page.data.vaultItems, []);
        assert.equal(app.listener, null);
      } else if (scenario === 'unlock-hidden') {
        page.data.masterPass = 'master-password';
        const pending = page.submitUnlock();
        page.onHide();
        derive.resolve(new Uint8Array([4, 5, 6]));
        await pending;
        assert.equal(app.globalData.vaultKey, null);
        assert.equal(page.data.vaultUnlocked, false);
        assert.equal(page.data.masterPass, '');
      } else if (scenario === 'create-hidden') {
        page.data.tab = 'secret';
        page.data.formTitle = 'new secret';
        page.data.formBody = 'new body';
        const pending = page.submitCreate();
        await Promise.resolve();
        page.onHide();
        save.resolve({ rev: 1 });
        await pending;
        assert.deepEqual(page.data.vaultItems, []);
        assert.equal(page.data.formBody, '');
      } else {
        page.data.vaultItems = [{ id: 'previous', body: 'old body' }];
        const a = page.openSecret('a');
        if (scenario === 'switch') {
          assert.deepEqual(page.data.vaultItems, [], 'switch must clear previous body immediately');
          const b = page.openSecret('b');
          requests.b.resolve({ item: { id: 'b', body: 'body b' } });
          await b;
          requests.a.resolve({ item: { id: 'a', body: 'body a' } });
          await a;
          assert.deepEqual(page.data.vaultItems, [{ id: 'b', body: 'body b' }]);
        } else if (scenario === 'lock') {
          page.onHide();
          requests.a.resolve({ item: { id: 'a', body: 'body a' } });
          await a;
          assert.deepEqual(page.data.vaultItems, []);
          assert.equal(page.data.selectedVaultId, '');
        } else {
          requests.a.resolve({ item: { id: 'a', broken: true } });
          await a;
          assert.deepEqual(page.data.vaultItems, []);
        }
      }
    })().catch((error) => { console.error(error); process.exitCode = 1; });
    """
    result = subprocess.run(["node", "-e", script, str(Path(__file__).resolve().parents[2]), scenario],
                            capture_output=True, text=True, encoding="utf-8")
    assert result.returncode == 0, result.stderr


def _block(value):
    return {"nonce": base64.b64encode(b"n" * 12).decode(),
            "tag": base64.b64encode(b"t" * 16).decode(),
            "cipher": base64.b64encode(value).decode()}


def test_vault_catalog_exposes_titles_and_item_endpoint_returns_only_selected_cipher(tmp_path):
    app = create_app(path=tmp_path / "vault-catalog.sqlite", token="vault-token", background=False)
    client = TestClient(app)
    headers = {"Authorization": "Bearer vault-token"}
    meta = {"kdf": "PBKDF2-SHA256-600000", "salt": base64.b64encode(b"s" * 16).decode(),
            "verifier": _block(b"verify")}
    assert client.put("/v1/vault/meta", headers=headers, json={"meta": meta, "base": 0}).json()["ok"]
    for identity, title in (("secret-a", "标题 A"), ("secret-b", "标题 B")):
        item = {"id": identity, "title": title, "cipher": _block(identity.encode())}
        assert client.post("/v1/vault/items", headers=headers, json={"item": item, "base": 0}).json()["ok"]

    catalog = client.get("/v1/vault/catalog", headers=headers)
    assert catalog.status_code == 200
    assert [item["title"] for item in catalog.json()["items"]] == ["标题 A", "标题 B"]
    assert all("cipher" not in item for item in catalog.json()["items"])
    selected = client.get("/v1/vault/items/secret-a", headers=headers)
    assert selected.status_code == 200
    assert selected.json()["item"]["id"] == "secret-a"
    assert selected.json()["item"]["cipher"] == _block(b"secret-a")
