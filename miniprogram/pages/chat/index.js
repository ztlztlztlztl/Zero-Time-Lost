const api = require('../../utils/api');

function showChatError(err, fallback) {
  const content = [err.message || fallback, err.errorCode && `错误码：${err.errorCode}`,
    err.requestId && `参考编号：${err.requestId}`].filter(Boolean).join('\n');
  wx.showModal({
    title: '请求失败', content, showCancel: !!err.requestId, cancelText: '关闭', confirmText: err.requestId ? '复制编号' : '确定',
    success(res) { if (res.confirm && err.requestId) wx.setClipboardData({ data: String(err.requestId) }); }
  });
}

Page({
  data: {
    messages: [],
    pendingAction: null,
    inputText: '',
    busy: false,
    scrollTo: ''
  },
  onShow() { this.loadHistory(); this.loadPendingAction(); },
  async loadHistory() {
    try {
      const res = await api.getChatHistory(50);
      const msgs = res.messages || [];
      this.setData({ messages: msgs, scrollTo: msgs.length ? `msg-${msgs.length - 1}` : '' });
    } catch (_) {}
  },
  async loadPendingAction() {
    try {
      const res = await api.getPendingAction();
      this.setData({ pendingAction: res.pendingAction || null });
    } catch (err) {
      wx.showToast({ title: err.message || '待确认操作加载失败', icon: 'none' });
    }
  },
  onInput(e) { this.setData({ inputText: e.detail.value }); },
  onExampleTap(e) { this.setData({ inputText: e.currentTarget.dataset.text || '' }); },
  async onSend() {
    const text = this.data.inputText.trim();
    if (!text || this.data.busy) return;
    const temporaryId = 'tmp-' + Date.now();
    const optimistic = this.data.messages.concat([{ id: temporaryId, role: 'user', content: text }]);
    this.setData({ inputText: '', messages: optimistic, busy: true, scrollTo: `msg-${optimistic.length - 1}` });
    try {
      const res = await api.sendChat(text);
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
        pendingAction: res.pendingAction || null,
        scrollTo: `msg-${next.length - 1}`
      });
    } catch (err) {
      const messages = this.data.messages.map(message => message.id === temporaryId ? { ...message, unconfirmed: true } : message);
      this.setData({ messages });
      showChatError(err, '发送失败');
    } finally {
      this.setData({ busy: false });
    }
  },
  async onConfirmAction() {
    if (!this.data.pendingAction || this.data.busy) return;
    const id = this.data.pendingAction.id;
    this.setData({ busy: true });
    try {
      await api.confirmAction(id);
      this.setData({ pendingAction: null });
      await this.loadHistory();
      await this.loadPendingAction();
    } catch (err) {
      wx.showToast({ title: err.message || '确认失败，可重试', icon: 'none' });
      await this.loadPendingAction();
    } finally {
      this.setData({ busy: false });
    }
  },
  async onCancelAction() {
    if (!this.data.pendingAction || this.data.busy) return;
    const id = this.data.pendingAction.id;
    this.setData({ busy: true });
    try {
      await api.cancelAction(id);
      this.setData({ pendingAction: null });
      await this.loadHistory();
      await this.loadPendingAction();
    } catch (err) {
      wx.showToast({ title: err.message || '取消失败，可重试', icon: 'none' });
      await this.loadPendingAction();
    } finally {
      this.setData({ busy: false });
    }
  },
  async onDailyBrief() {
    this.setData({ busy: true });
    try {
      const res = await api.triggerDailyBrief();
      const rows = String(res.brief || '').split(/\r?\n/).map(line => line.trim()).filter(Boolean).slice(0, 4).map(line => {
        const split = line.match(/^([^：:]{1,12})[：:](.*)$/);
        return split ? { label: split[1], value: split[2].trim() } : { label: '', value: line };
      });
      const next = this.data.messages.concat([{ id: 'brief-' + Date.now(), role: 'assistant', kind: 'brief', rows }]);
      this.setData({ messages: next, scrollTo: `msg-${next.length - 1}` });
    } catch (err) {
      showChatError(err, '简报获取失败');
    } finally {
      this.setData({ busy: false });
    }
  },
  async onClear() {
    try {
      await api.clearChatHistory();
      this.setData({ messages: [], pendingAction: null });
    } catch (err) {
      wx.showModal({ title: '清空失败', content: '历史记录可能已改变，请刷新后核对。' + (err.message || ''), showCancel: false });
    }
  }
});
