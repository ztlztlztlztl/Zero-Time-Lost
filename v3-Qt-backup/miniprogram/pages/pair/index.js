const api = require('../../utils/api');

Page({
  data: {
    serverUrl: 'https://ztl08.cn',
    code: '',
    deviceName: '我的微信',
    deviceNameLength: 4,
    busy: false
  },
  onLoad(options) {
    const app = getApp();
    if (app.globalData.serverUrl) this.setData({ serverUrl: app.globalData.serverUrl });
    if (options.manual === '1') return;
    if (app.globalData.deviceToken) {
      wx.switchTab({ url: '/pages/home/index' });
      return;
    }
    api.tryRelogin(this.data.serverUrl).then((result) => {
      if (result.ok) wx.switchTab({ url: '/pages/home/index' });
      else if (!result.unbound) wx.showToast({ title: result.error.message, icon: 'none', duration: 2500 });
    });
  },
  onUrlInput(e) { this.setData({ serverUrl: e.detail.value.trim() }); },
  onCodeInput(e) { this.setData({ code: e.detail.value.trim() }); },
  onNameInput(e) {
    const chars = Array.from(e.detail.value);
    const deviceName = chars.slice(0, 64).join('');
    this.setData({ deviceName, deviceNameLength: Math.min(chars.length, 64) });
    if (chars.length > 64) wx.showToast({ title: '设备名称最多 64 个字符', icon: 'none' });
    return deviceName;
  },
  onPair() {
    const { serverUrl, code, deviceName } = this.data;
    if (Array.from(deviceName).length > 64) {
      wx.showToast({ title: '设备名称最多 64 个字符', icon: 'none' });
      return;
    }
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
            const tok = [res && res.token, res && res.deviceToken]
              .find((value) => typeof value === 'string' && value.trim());
            if (!tok) throw new Error('配对响应缺少有效令牌');
            const app = getApp();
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
