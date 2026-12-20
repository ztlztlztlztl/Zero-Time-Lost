const api = require('../../utils/api');

Page({
  data: {
    serverUrl: 'https://ztl08.cn',
    code: '',
    deviceName: '我的微信',
    busy: false
  },
  onLoad() {
    const app = getApp();
    if (app.globalData.serverUrl) this.setData({ serverUrl: app.globalData.serverUrl });
    if (app.globalData.deviceToken) {
      wx.switchTab({ url: '/pages/home/index' });
      return;
    }
    api.tryRelogin(this.data.serverUrl).then((ok) => {
      if (ok) wx.switchTab({ url: '/pages/home/index' });
    });
  },
  onUrlInput(e) { this.setData({ serverUrl: e.detail.value.trim() }); },
  onCodeInput(e) { this.setData({ code: e.detail.value.trim() }); },
  onNameInput(e) { this.setData({ deviceName: e.detail.value }); },
  onPair() {
    const { serverUrl, code, deviceName } = this.data;
    if (!/^https:\/\/.+/.test(serverUrl)) {
      wx.showToast({ title: '请填写 https:// 开头的域名', icon: 'none' });
      return;
    }
    if (!/^\d{6}$/.test(code)) {
      wx.showToast({ title: '请输入 6 位数字配对码', icon: 'none' });
      return;
    }
    this.setData({ busy: true });
    wx.login({
      success: (loginRes) => {
        if (!loginRes.code) {
          this.setData({ busy: false });
          wx.showToast({ title: '微信登录失败', icon: 'none' });
          return;
        }
        api.pairDevice(serverUrl, code, loginRes.code, deviceName || '我的微信')
          .then((res) => {
            const app = getApp();
            const tok = res.token || res.deviceToken;
            app.globalData.serverUrl = serverUrl;
            app.globalData.deviceToken = tok;
            wx.setStorageSync('ztl_server_url', serverUrl);
            wx.setStorageSync('ztl_device_token', tok);
            wx.switchTab({ url: '/pages/home/index' });
          })
          .catch((err) => {
            wx.showToast({ title: err.message || '配对失败', icon: 'none', duration: 2500 });
          })
          .finally(() => this.setData({ busy: false }));
      },
      fail: () => {
        this.setData({ busy: false });
        wx.showToast({ title: '无法获取微信登录态', icon: 'none' });
      }
    });
  }
});
