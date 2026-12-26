const api = require('../../utils/api');
const vaultCrypto = require('../../utils/vault_crypto');

function validVaultMeta(meta) {
  return !!(meta && typeof meta === 'object' && meta.kdf === 'PBKDF2-SHA256-600000' &&
    typeof meta.salt === 'string' && meta.salt && meta.verifier &&
    ['nonce', 'tag', 'cipher'].every((field) => typeof meta.verifier[field] === 'string' && meta.verifier[field]) &&
    Number.isInteger(meta.rev) && meta.rev > 0 && Number.isInteger(meta.updatedAt));
}

Page({
  data: {
    tab: 'paper',
    papers: [],
    openPaperId: '',
    bookmarks: [],
    vaultMeta: null,
    vaultTitles: [],
    vaultUnlocked: false,
    vaultItems: [],
    selectedVaultId: '',
    showUnlock: false,
    masterPass: '',
    unlockBusy: false,
    kdfProgress: 0,
    showCreate: false,
    formTitle: '',
    formBody: ''
  },
  onLoad() {
    this.vaultGeneration = 0;
    this.vaultLockListener = () => {
      this.vaultGeneration++;
      this.setData({ vaultUnlocked: false, vaultItems: [], selectedVaultId: '', masterPass: '',
        formTitle: '', formBody: '', showCreate: false, showUnlock: false, unlockBusy: false, kdfProgress: 0 });
    };
    getApp().registerVaultLockListener(this.vaultLockListener);
  },
  onShow() { this.loadAll(); },
  onHide() { getApp().lockVault(); },
  onUnload() {
    getApp().lockVault();
    getApp().unregisterVaultLockListener(this.vaultLockListener);
  },
  onPullDownRefresh() { this.loadAll().finally(() => wx.stopPullDownRefresh()); },
  switchTab(e) {
    const tab = e.currentTarget.dataset.t;
    if (this.data.tab === 'secret' && tab !== 'secret') getApp().lockVault();
    this.setData({ tab });
  },
  togglePaper(e) {
    const id = e.currentTarget.dataset.id;
    this.setData({ openPaperId: this.data.openPaperId === id ? '' : id });
  },
  async loadAll() {
    try {
      const [notesRes, vaultRes] = await Promise.all([api.getNotes(), api.getVaultCatalog()]);
      const all = notesRes.notes || [];
      this.setData({
        papers: all.filter((n) => n.kind === 2).map((n) => {
          const createdAt = n.createdAt;
          let timeLabel = '';
          if (createdAt) {
            const timestamp = typeof createdAt === 'number'
              ? (createdAt < 100000000000 ? createdAt * 1000 : createdAt)
              : Date.parse(createdAt);
            if (Number.isFinite(timestamp)) {
              const date = new Date(timestamp);
              timeLabel = `${date.getFullYear()}-${String(date.getMonth() + 1).padStart(2, '0')}-${String(date.getDate()).padStart(2, '0')} ${String(date.getHours()).padStart(2, '0')}:${String(date.getMinutes()).padStart(2, '0')}`;
            }
          }
          return Object.assign({}, n, {
            tags: typeof n.tags === 'string' ? n.tags.split(',').map((tag) => tag.trim()).filter(Boolean) : [],
            timeLabel
          });
        }),
        bookmarks: all.filter((n) => n.kind === 1),
        vaultMeta: vaultRes.meta || null,
        vaultTitles: vaultRes.items || []
      });
    } catch (err) {
      wx.showToast({ title: err.message || '加载失败', icon: 'none' });
    }
  },
  copyUrl(e) {
    wx.setClipboardData({ data: e.currentTarget.dataset.url });
  },
  copySecret(e) {
    wx.setClipboardData({ data: e.currentTarget.dataset.text || '' });
  },
  async deleteNote(e) {
    try {
      await api.deleteNote(e.currentTarget.dataset.id);
      this.loadAll();
    } catch (err) {
      wx.showModal({ title: '删除失败', content: '状态可能已改变，请刷新后核对。' + (err.message || ''), showCancel: false });
    }
  },
  openUnlock(e) { this.setData({ showUnlock: true, masterPass: '', kdfProgress: 0, vaultItems: [],
    selectedVaultId: e && e.currentTarget.dataset.id || '' }); },
  closeUnlock() { this.setData({ showUnlock: false, masterPass: '' }); },
  onPassInput(e) { this.setData({ masterPass: e.detail.value }); },
  async submitUnlock() {
    if (this.data.unlockBusy) return;
    const pass = this.data.masterPass;
    if (!pass || (!this.data.vaultMeta && pass.length < 10)) {
      wx.showToast({ title: '主密码至少 10 位', icon: 'none' });
      return;
    }
    const generation = this.vaultGeneration;
    const progress = (p) => {
      if (generation === this.vaultGeneration) this.setData({ kdfProgress: p });
    };
    let derivedKey = null;
    this.setData({ unlockBusy: true, kdfProgress: 1, masterPass: '' });
    try {
      if (!this.data.vaultMeta) {
        const created = await vaultCrypto.createVaultMetaAsync(pass, progress);
        derivedKey = created.key;
        if (generation !== this.vaultGeneration) return;
        const result = await api.putVaultMeta(created.meta, 0);
        if (generation !== this.vaultGeneration) return;
        if (result && result.ok === false) {
          let meta = result.conflict;
          let items;
          if (!validVaultMeta(meta)) {
            const catalog = await api.getVaultCatalog();
            if (generation !== this.vaultGeneration) return;
            meta = catalog.meta;
            items = catalog.items;
          }
          if (!validVaultMeta(meta)) throw new Error('无法获取云端密库信息，请刷新后重试');
          const update = { vaultMeta: meta, vaultUnlocked: false, vaultItems: [] };
          if (Array.isArray(items)) update.vaultTitles = items;
          this.setData(update);
          wx.showToast({ title: '请使用云端主密码重新解锁', icon: 'none' });
          return;
        }
        if (!result || result.ok !== true || !validVaultMeta(result.meta)) {
          throw new Error('密库初始化响应无效，请刷新后重试');
        }
        getApp().globalData.vaultKey = created.key;
        this.setData({ vaultMeta: result.meta, vaultUnlocked: true, vaultItems: [], showUnlock: false, masterPass: '' });
      } else {
        const key = await vaultCrypto.unlockVaultKeyAsync(this.data.vaultMeta, pass, progress);
        derivedKey = key;
        if (generation !== this.vaultGeneration) return;
        if (!key) {
          wx.showToast({ title: '主密码错误', icon: 'none' });
        } else {
          getApp().globalData.vaultKey = key;
          this.setData({ vaultUnlocked: true, vaultItems: [], showUnlock: false, masterPass: '', unlockBusy: false, kdfProgress: 0 });
          if (this.data.selectedVaultId) await this.openSecret(this.data.selectedVaultId);
        }
      }
    } catch (err) {
      if (generation === this.vaultGeneration) wx.showToast({ title: err.message || '解锁失败', icon: 'none' });
    } finally {
      if (derivedKey && getApp().globalData.vaultKey !== derivedKey) derivedKey.fill(0);
      if (generation === this.vaultGeneration) this.setData({ unlockBusy: false, kdfProgress: 0 });
    }
  },
  lockNow() { getApp().lockVault(); },
  async openSecret(id) {
    const key = getApp().globalData.vaultKey;
    if (!key) { this.openUnlock({ currentTarget: { dataset: { id } } }); return; }
    const generation = ++this.vaultGeneration;
    this.setData({ vaultItems: [], selectedVaultId: id });
    try {
      const response = await api.getVaultItem(id);
      if (generation !== this.vaultGeneration || key !== getApp().globalData.vaultKey) return;
      const item = vaultCrypto.decryptVaultItem(response.item, key);
      this.setData({ vaultItems: [item], selectedVaultId: id });
    } catch (err) {
      if (generation === this.vaultGeneration) wx.showToast({ title: err.message || '解密失败', icon: 'none' });
    }
  },
  onVaultTitleTap(e) {
    const id = e.currentTarget.dataset.id;
    if (this.data.vaultUnlocked) this.openSecret(id);
    else this.openUnlock(e);
  },
  async deleteSecret(e) {
    const { id, rev } = e.currentTarget.dataset;
    const generation = this.vaultGeneration;
    try {
      const result = await api.deleteVaultItem(id, rev);
      if (!result.ok) throw new Error('秘密已被其他端修改，请刷新后核对再删除');
      if (generation !== this.vaultGeneration) return;
      this.setData({ vaultItems: this.data.vaultItems.filter((x) => x.id !== id) });
      await this.loadAll();
    } catch (err) {
      if (generation === this.vaultGeneration) wx.showToast({ title: err.message || '删除失败', icon: 'none' });
    }
  },
  openCreate() { this.setData({ showCreate: true, formTitle: '', formBody: '' }); },
  closeCreate() { this.setData({ showCreate: false, formTitle: '', formBody: '' }); },
  onFormTitle(e) { this.setData({ formTitle: e.detail.value }); },
  onFormBody(e) { this.setData({ formBody: e.detail.value }); },
  async submitCreate() {
    const generation = this.vaultGeneration;
    const title = this.data.formTitle.trim();
    const body = this.data.formBody.trim();
    if (!title) return;
    try {
      if (this.data.tab === 'paper') {
        await api.createNote({ kind: 2, title, body, tags: '' });
      } else if (this.data.tab === 'bookmark') {
        await api.createNote({ kind: 1, targetType: 'website', title, target: body, tags: '' });
      } else {
        const key = getApp().globalData.vaultKey;
        if (!key) { wx.showToast({ title: '请先解锁密库', icon: 'none' }); return; }
        const id = 'mp-' + Date.now().toString(36) + Math.random().toString(36).slice(2, 8);
        const sealed = await vaultCrypto.sealVaultItemAsync({ id, title, body, createdAt: new Date().toISOString() }, key);
        if (generation !== this.vaultGeneration || key !== getApp().globalData.vaultKey) return;
        const saved = await api.createVaultItem(sealed, 0);
        if (generation !== this.vaultGeneration || key !== getApp().globalData.vaultKey) return;
        if (!saved || saved.ok !== true || !saved.item ||
            typeof saved.item.id !== 'string' || !saved.item.id ||
            !Number.isInteger(saved.item.rev) || saved.item.rev <= 0) {
          throw new Error('保存失败，请刷新后重试');
        }
        const nextItems = [{ id: saved.item.id, title, body, rev: saved.item.rev }];
        this.setData({ vaultItems: nextItems, selectedVaultId: saved.item.id });
      }
      this.closeCreate();
      this.loadAll();
    } catch (err) {
      wx.showToast({ title: err.message || '保存失败', icon: 'none' });
    }
  }
});
