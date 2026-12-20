function request(method, path, data, opts = {}) {
  const app = getApp();
  const base = (opts.serverUrl || app.globalData.serverUrl || '').replace(/\/+$/, '');
  const token = opts.token !== undefined ? opts.token : app.globalData.deviceToken;
  if (!base) return Promise.reject(new Error('请先配置服务器地址'));

  const header = { 'Content-Type': 'application/json' };
  if (token) header.Authorization = 'Bearer ' + token;

  return new Promise((resolve, reject) => {
    wx.request({
      url: base + path,
      method: method.toUpperCase(),
      data,
      header,
      timeout: opts.timeout || 20000,
      success(res) {
        if (res.statusCode >= 200 && res.statusCode < 300) {
          resolve(res.data || {});
          return;
        }
        if (res.statusCode === 401 && !opts._retried && !opts.skipRelogin) {
          tryRelogin(base).then((ok) => {
            if (ok) {
              request(method, path, data, Object.assign({}, opts, { _retried: true })).then(resolve, reject);
            } else {
              wx.removeStorageSync('ztl_device_token');
              app.globalData.deviceToken = '';
              app.lockVault();
              wx.reLaunch({ url: '/pages/pair/index' });
              reject(new Error('登录已失效，请重新配对'));
            }
          });
          return;
        }
        const detail = (res.data && (res.data.detail || res.data.error)) || ('HTTP ' + res.statusCode);
        reject(new Error(typeof detail === 'string' ? detail : JSON.stringify(detail)));
      },
      fail(err) {
        reject(new Error((err && err.errMsg) || '网络请求失败'));
      }
    });
  });
}

function tryRelogin(serverUrl) {
  const app = getApp();
  return new Promise((resolve) => {
    wx.login({
      success(loginRes) {
        if (!loginRes.code) { resolve(false); return; }
        request('POST', '/v1/devices/relogin', { wxCode: loginRes.code }, { serverUrl, token: '', skipRelogin: true })
          .then((res) => {
            const tok = res && (res.token || res.deviceToken);
            if (tok) {
              app.globalData.deviceToken = tok;
              wx.setStorageSync('ztl_device_token', tok);
              resolve(true);
            } else {
              resolve(false);
            }
          })
          .catch(() => resolve(false));
      },
      fail() { resolve(false); }
    });
  });
}

module.exports = {
  request,
  tryRelogin,
  pairDevice: (serverUrl, code, wxCode, name) =>
    request('POST', '/v1/devices/pair', { code, wxCode, name }, { serverUrl, token: '', skipRelogin: true }),
  getPublicSettings: () => request('GET', '/v1/settings/public'),
  getWeather: (cityCode, refresh = false) => request('GET', `/v1/weather/${cityCode}${refresh ? '?refresh=true' : ''}`),
  getAgenda: (showCompleted = false) => request('GET', `/v1/calendar/agenda?showCompleted=${showCompleted}`),
  getOccurrences: (from, to) => request('GET', `/v1/calendar/occurrences?from=${from}&to=${to}`),
  getAlmanac: (from, to) => request('GET', `/v1/calendar/almanac?from=${from}&to=${to}`),
  createCalendarItem: (payload) => request('POST', '/v1/calendar/items', payload),
  deleteCalendarItem: (id) => request('DELETE', `/v1/calendar/items/${id}`),
  occurrenceAction: (itemId, key, action, values = {}) =>
    request('POST', '/v1/calendar/occurrences/action', { itemId, key, action, values }),
  getMailMessages: (category = 'all', includeMuted = false, page = {}) => {
    const params = Object.assign({ category, includeMuted, limit: 80 }, page);
    const query = Object.keys(params).filter((key) => params[key] !== undefined && params[key] !== null)
      .map((key) => encodeURIComponent(key) + '=' + encodeURIComponent(String(params[key]))).join('&');
    return request('GET', `/v1/mail/messages?${query}`);
  },
  fetchMailBody: (address, uid) => request('POST', '/v1/mail', { command: 'body', address, id: uid }),
  updateMailFlags: (address, uid, flags) => request('POST', '/v1/mail/flags', Object.assign({ address, uid }, flags)),
  addMute: (pattern, reason = '') => request('POST', '/v1/mail/mutes', { pattern, reason }),
  getNotes: () => request('GET', '/v1/notes'),
  createNote: (payload) => request('POST', '/v1/notes', payload),
  updateNote: (id, payload) => request('PUT', `/v1/notes/${id}`, payload),
  deleteNote: (id) => request('DELETE', `/v1/notes/${id}`),
  getVault: () => request('GET', '/v1/vault'),
  getVaultCatalog: () => request('GET', '/v1/vault/catalog'),
  getVaultItem: (id) => request('GET', `/v1/vault/items/${encodeURIComponent(id)}`),
  putVaultMeta: (meta, base = 0) => request('PUT', '/v1/vault/meta', { meta, base }),
  createVaultItem: (item, base = 0) => request('POST', '/v1/vault/items', { item, base }),
  updateVaultItem: (id, item, base) => request('PUT', `/v1/vault/items/${id}`, { item, base }),
  deleteVaultItem: (id, base) => request('DELETE', `/v1/vault/items/${id}?base=${base}`),
  getChatHistory: (limit = 50) => request('GET', `/v1/agent/history?limit=${limit}`),
  getPendingAction: () => request('GET', '/v1/agent/actions/pending'),
  clearChatHistory: () => request('DELETE', '/v1/agent/history'),
  sendChat: (message) => request('POST', '/v1/agent/chat', { message }, { timeout: 45000 }),
  confirmAction: (id) => request('POST', `/v1/agent/actions/${id}/confirm`, {}),
  cancelAction: (id) => request('POST', `/v1/agent/actions/${id}/cancel`, {}),
  triggerDailyBrief: () => request('POST', '/v1/agent/daily-brief', {}, { timeout: 45000 })
};
