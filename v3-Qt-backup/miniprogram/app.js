App({
  globalData: {
    serverUrl: 'https://ztl08.cn',
    deviceToken: '',
    vaultKey: null,
    vaultLockListeners: []
  },
  onLaunch() {
    const savedUrl = wx.getStorageSync('ztl_server_url');
    const savedToken = wx.getStorageSync('ztl_device_token');
    if (savedUrl) this.globalData.serverUrl = savedUrl;
    if (savedToken) this.globalData.deviceToken = savedToken;
  },
  onHide() {
    this.lockVault();
  },
  lockVault() {
    const k = this.globalData.vaultKey;
    if (k && typeof k.length === 'number') {
      for (let i = 0; i < k.length; i++) k[i] = 0;
    }
    this.globalData.vaultKey = null;
    (this.globalData.vaultLockListeners || []).forEach((fn) => {
      try { fn(); } catch (_) {}
    });
  },
  registerVaultLockListener(fn) {
    if (typeof fn === 'function' && this.globalData.vaultLockListeners.indexOf(fn) === -1) {
      this.globalData.vaultLockListeners.push(fn);
    }
  },
  unregisterVaultLockListener(fn) {
    this.globalData.vaultLockListeners = this.globalData.vaultLockListeners.filter((listener) => listener !== fn);
  }
});
