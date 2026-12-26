const relogins = new Map();
const reloginCooldowns = new Map();
const normalizeServer = (url) => (url || '').replace(/\/+$/, '');

function request(method, path, data, opts = {}) {
  const app = getApp();
  const base = normalizeServer(opts.serverUrl || app.globalData.serverUrl);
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
          const retry = (newToken) => request(method, path, data, Object.assign({}, opts, {
            serverUrl: base, token: newToken, _retried: true
          })).then(resolve, reject);
          if (normalizeServer(app.globalData.serverUrl) !== base) {
            reject(new Error('服务器地址已更改'));
            return;
          }
          if (app.globalData.deviceToken && app.globalData.deviceToken !== token) {
            retry(app.globalData.deviceToken);
            return;
          }
          tryRelogin(base).then((result) => {
            if (normalizeServer(app.globalData.serverUrl) !== base) {
              reject(new Error('服务器地址已更改'));
              return;
            }
            if (app.globalData.deviceToken && app.globalData.deviceToken !== token) {
              retry(app.globalData.deviceToken);
            } else if (result.ok) {
              retry(app.globalData.deviceToken);
            } else if (result.unbound) {
              wx.removeStorageSync('ztl_device_token');
              app.globalData.deviceToken = '';
              app.lockVault();
              wx.reLaunch({ url: '/pages/pair/index' });
              reject(new Error('登录已失效，请重新配对'));
            } else {
              reject(result.error);
            }
          });
          return;
        }
        const detail = (res.data && (res.data.detail || res.data.error)) || ('HTTP ' + res.statusCode);
        const message = Array.isArray(detail) ? detail.map((item) => {
          if (!item || typeof item !== 'object') return String(item);
          const field = Array.isArray(item.loc) ? item.loc.join('.') : '';
          return (field ? field + ': ' : '') + (item.msg || '校验失败');
        }).join('\n') : (typeof detail === 'string' ? detail : JSON.stringify(detail));
        const error = new Error(message || ('HTTP ' + res.statusCode));
        error.statusCode = res.statusCode;
        error.detail = res.data && res.data.detail;
        const headers = res.header || {};
        const requestIdKey = Object.keys(headers).find((key) => key.toLowerCase() === 'x-request-id');
        error.requestId = (res.data && res.data.requestId) || (requestIdKey && headers[requestIdKey]);
        error.errorCode = res.data && res.data.errorCode;
        const retryKey = Object.keys(headers).find((key) => key.toLowerCase() === 'retry-after');
        error.retryAfter = retryKey ? headers[retryKey] : undefined;
        reject(error);
      },
      fail(err) {
        reject(new Error((err && err.errMsg) || '网络请求失败'));
      }
    });
  });
}

function tryRelogin(serverUrl) {
  const app = getApp();
  const base = normalizeServer(serverUrl);
  if (relogins.has(base)) return relogins.get(base);
  const until = reloginCooldowns.get(base) || 0;
  if (until > Date.now()) return Promise.resolve({ ok: false, error: new Error(`登录请求过于频繁，请等待 ${Math.ceil((until - Date.now()) / 1000)} 秒`) });
  reloginCooldowns.delete(base);
  const initialServer = normalizeServer(app.globalData.serverUrl);
  const pending = new Promise((resolve) => {
    wx.login({
      success(loginRes) {
        if (!loginRes.code) { resolve({ ok: false, error: new Error('微信登录失败，请稍后重试') }); return; }
        request('POST', '/v1/devices/relogin', { wxCode: loginRes.code }, { serverUrl: base, token: '', skipRelogin: true })
          .then((res) => {
            const tok = res && (res.token || res.deviceToken);
            if (tok && normalizeServer(app.globalData.serverUrl) === initialServer) {
              app.globalData.deviceToken = tok;
              wx.setStorageSync('ztl_device_token', tok);
              resolve({ ok: true });
            } else {
              resolve({ ok: false, error: new Error('登录响应无效或服务器地址已更改') });
            }
          })
          .catch((error) => {
            if (error.statusCode === 429) {
              const value = String(error.retryAfter || '').trim();
              const seconds = /^\d+$/.test(value) ? Number(value) : NaN;
              const parsedDate = Date.parse(value);
              const deadline = Number.isFinite(seconds) ? Date.now() + seconds * 1000 : parsedDate;
              const until = Number.isFinite(deadline) && deadline > Date.now() ? deadline : Date.now() + 60000;
              reloginCooldowns.set(base, until);
              error.message = `登录请求过于频繁，请等待 ${Math.ceil((until - Date.now()) / 1000)} 秒`;
            }
            resolve({ ok: false, unbound: error.statusCode === 401 && error.detail === '设备未绑定或已被解绑', error });
          });
      },
      fail() { resolve({ ok: false, error: new Error('无法获取微信登录态，请稍后重试') }); }
    });
  });
  relogins.set(base, pending);
  pending.then(() => { if (relogins.get(base) === pending) relogins.delete(base); });
  return pending;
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
  deleteCalendarItem: (id) => request('DELETE', `/v1/calendar/items/${encodeURIComponent(id)}`),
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
  getNotes: () => request('GET', '/v1/notes?includeDesktopOnly=true'),
  createNote: (payload) => request('POST', '/v1/notes', payload),
  updateNote: (id, payload) => request('PUT', `/v1/notes/${id}`, payload),
  deleteNote: (id) => request('DELETE', `/v1/notes/${encodeURIComponent(id)}`),
  getVault: () => request('GET', '/v1/vault'),
  getVaultCatalog: () => request('GET', '/v1/vault/catalog'),
  getVaultItem: (id) => request('GET', `/v1/vault/items/${encodeURIComponent(id)}`),
  putVaultMeta: (meta, base = 0) => request('PUT', '/v1/vault/meta', { meta, base }),
  createVaultItem: (item, base = 0) => request('POST', '/v1/vault/items', { item, base }),
  updateVaultItem: (id, item, base) => request('PUT', `/v1/vault/items/${id}`, { item, base }),
  deleteVaultItem: (id, base) => request('DELETE', `/v1/vault/items/${encodeURIComponent(id)}?base=${base}`),
  getChatCapabilities: () => request('GET', '/v1/agent/capabilities'),
  getChatHistory: (limit = 50) => request('GET', `/v1/agent/history?limit=${limit}`),
  getPendingAction: () => request('GET', '/v1/agent/actions/pending'),
  clearChatHistory: () => request('DELETE', '/v1/agent/history'),
  sendChat: (message) => request('POST', '/v1/agent/chat', { message }, { timeout: 45000 }),
  confirmAction: (id) => request('POST', `/v1/agent/actions/${id}/confirm`, {}),
  cancelAction: (id) => request('POST', `/v1/agent/actions/${id}/cancel`, {}),
  triggerDailyBrief: () => request('POST', '/v1/agent/daily-brief', {}, { timeout: 45000 })
};
