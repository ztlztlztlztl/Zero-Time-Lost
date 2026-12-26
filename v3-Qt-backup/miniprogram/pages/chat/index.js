const api = require('../../utils/api');

function showChatError(err, fallback) {
  const content = [err.message || fallback, err.errorCode && `错误码：${err.errorCode}`,
    err.requestId && `参考编号：${err.requestId}`].filter(Boolean).join('\n');
  wx.showModal({
    title: '请求失败', content, showCancel: !!err.requestId, cancelText: '关闭', confirmText: err.requestId ? '复制编号' : '确定',
    success(res) { if (res.confirm && err.requestId) wx.setClipboardData({ data: String(err.requestId) }); }
  });
}

function prepareMessage(message) {
  const b = message.brief;
  if (!b || typeof b !== 'object' || !Array.isArray(b.labels) || !b.ddl ||
      !['total', 'unfinished', 'overdueBeforeToday'].every(k => typeof b.ddl[k] === 'number') ||
      typeof b.unreadCount !== 'number') return message;
  let weather = b.weather;
  if (weather && typeof weather === 'object') {
    weather = [weather.city, weather.weather, weather.temperature == null ? '' : `${weather.temperature}°C`].filter(Boolean).join(' · ');
  }
  if (typeof weather !== 'string' || !weather.trim() || !b.labels.every(x => typeof x === 'string' && x)) return message;
  return { ...message, rows: [
    { label: '天气', value: weather },
    { label: '今日标签', value: b.labels.join('、') || '无' },
    { label: 'DDL', value: `今日共 ${b.ddl.total} 个，未完成 ${b.ddl.unfinished} 个，另有 ${b.ddl.overdueBeforeToday} 个往日逾期` },
    { label: '邮件', value: `还有 ${b.unreadCount} 封非静音未读邮件` }
  ] };
}

Page({
  data: {
    messages: [],
    examples: [],
    pendingAction: null,
    inputText: '',
    busy: false,
    scrollTo: ''
  },
  onShow() {
    const app = getApp();
    const identity = `${app.globalData.serverUrl}|${app.globalData.deviceToken}`;
    if (this._identity !== identity) {
      this._identity = identity;
      this._session = (this._session || 0) + 1;
      this._historySeq = 0; this._pendingSeq = 0; this._operation = 0;
      this.setData({ messages: [], pendingAction: null, busy: false });
    }
    this.loadHistory(); this.loadPendingAction(); this.loadCapabilities();
  },
  onUnload() { this._session++; },
  valid(session) {
    const app = getApp();
    return this._session === session && this._identity.split('|')[0] === app.globalData.serverUrl && !!app.globalData.deviceToken;
  },
  async loadCapabilities() {
    const session = this._session;
    try { const res = await api.getChatCapabilities(); if (this.valid(session)) this.setData({ examples: res.examples || [] }); } catch (_) {}
  },
  async loadHistory() {
    const session = this._session, sequence = ++this._historySeq;
    const before = new Set(this.data.messages.map(m => m.id));
    try {
      const res = await api.getChatHistory(50);
      if (!this.valid(session) || sequence !== this._historySeq) return;
      const msgs = (res.messages || []).map(prepareMessage);
      for (const current of this.data.messages) {
        if ((!before.has(current.id) || String(current.id).startsWith('tmp-')) && !msgs.some(m => m.id === current.id)) msgs.push(current);
      }
      this.setData({ messages: msgs, scrollTo: msgs.length ? `msg-${msgs.length - 1}` : '' });
    } catch (_) {}
  },
  async loadPendingAction() {
    const session = this._session, sequence = ++this._pendingSeq;
    try {
      const res = await api.getPendingAction();
      if (this.valid(session) && sequence === this._pendingSeq) this.setData({ pendingAction: res.pendingAction || null });
    } catch (err) {
      if (this.valid(session) && sequence === this._pendingSeq) wx.showToast({ title: err.message || '待确认操作加载失败', icon: 'none' });
    }
  },
  onInput(e) { this.setData({ inputText: e.detail.value }); },
  onExampleTap(e) { this.setData({ inputText: e.currentTarget.dataset.text || '' }); },
  async onSend() {
    const text = this.data.inputText.trim();
    if (!text || this.data.busy) return;
    const session = this._session, operation = ++this._operation;
    ++this._pendingSeq;
    const temporaryId = 'tmp-' + Date.now() + '-' + operation;
    const optimistic = this.data.messages.concat([{ id: temporaryId, role: 'user', content: text }]);
    this.setData({ inputText: '', messages: optimistic, busy: true, scrollTo: `msg-${optimistic.length - 1}` });
    try {
      const res = await api.sendChat(text);
      if (!this.valid(session) || operation !== this._operation) return;
      const current = this.data.messages;
      const hasUserMessage = current.some(message => message.id === res.userMessage.id);
      const next = current.flatMap(message => {
        if (message.id === temporaryId) return hasUserMessage ? [] : [res.userMessage];
        return [message];
      });
      if (!next.some(message => message.id === res.userMessage.id)) next.push(res.userMessage);
      if (!next.some(message => message.id === res.assistantMessage.id)) next.push(res.assistantMessage);
      this.setData({
        messages: next,
        pendingAction: res.pendingAction || this.data.pendingAction,
        scrollTo: `msg-${next.length - 1}`
      });
    } catch (err) {
      if (!this.valid(session) || operation !== this._operation) return;
      const messages = this.data.messages.map(message => message.id === temporaryId ? { ...message, unconfirmed: true } : message);
      this.setData({ messages });
      showChatError(err, '发送失败');
    } finally {
      if (this.valid(session) && operation === this._operation) this.setData({ busy: false });
    }
  },
  async onConfirmAction() {
    if (!this.data.pendingAction || this.data.busy) return;
    const session = this._session, operation = ++this._operation;
    ++this._pendingSeq;
    const id = this.data.pendingAction.id;
    this.setData({ busy: true });
    try {
      await api.confirmAction(id);
      if (!this.valid(session) || operation !== this._operation) return;
      this.setData({ pendingAction: null });
      await this.loadHistory();
      await this.loadPendingAction();
    } catch (err) {
      if (!this.valid(session) || operation !== this._operation) return;
      if ([400, 403, 404].includes(err.statusCode)) this.setData({ pendingAction: null });
      wx.showToast({ title: err.message || '确认失败，可重试', icon: 'none' });
    } finally {
      if (this.valid(session) && operation === this._operation) this.setData({ busy: false });
    }
  },
  async onCancelAction() {
    if (!this.data.pendingAction || this.data.busy) return;
    const session = this._session, operation = ++this._operation;
    ++this._pendingSeq;
    const id = this.data.pendingAction.id;
    this.setData({ busy: true });
    try {
      await api.cancelAction(id);
      if (!this.valid(session) || operation !== this._operation) return;
      this.setData({ pendingAction: null });
      await this.loadHistory();
      await this.loadPendingAction();
    } catch (err) {
      if (!this.valid(session) || operation !== this._operation) return;
      if ([400, 403, 404].includes(err.statusCode)) this.setData({ pendingAction: null });
      wx.showToast({ title: err.message || '取消失败，可重试', icon: 'none' });
    } finally {
      if (this.valid(session) && operation === this._operation) this.setData({ busy: false });
    }
  },
  async onDailyBrief() {
    if (this.data.busy) return;
    const session = this._session, operation = ++this._operation;
    this.setData({ busy: true });
    try {
      const res = await api.triggerDailyBrief();
      if (!this.valid(session) || operation !== this._operation) return;
      const message = prepareMessage(res.message || { id: res.brief && res.brief.id, role: 'assistant',
        kind: 'daily_brief', brief: res.brief, content: res.content || (typeof res.brief === 'string' ? res.brief : '') });
      const next = this.data.messages.filter(m => !message.id || m.id !== message.id).concat([message]);
      this.setData({ messages: next, scrollTo: `msg-${next.length - 1}` });
    } catch (err) {
      if (!this.valid(session) || operation !== this._operation) return;
      showChatError(err, '简报获取失败');
    } finally {
      if (this.valid(session) && operation === this._operation) this.setData({ busy: false });
    }
  },
  async onClear() {
    if (this.data.busy) return;
    ++this._session; ++this._historySeq; ++this._pendingSeq;
    const session = this._session, operation = ++this._operation;
    this.setData({ busy: true });
    try {
      await api.clearChatHistory();
      if (!this.valid(session) || operation !== this._operation) return;
      ++this._historySeq;
      this.setData({ messages: [], scrollTo: '' });
    } catch (err) {
      if (!this.valid(session) || operation !== this._operation) return;
      wx.showModal({ title: '清空失败', content: '历史记录可能已改变，请刷新后核对。' + (err.message || ''), showCancel: false });
    } finally {
      if (this.valid(session) && operation === this._operation) this.setData({ busy: false });
    }
  }
});
