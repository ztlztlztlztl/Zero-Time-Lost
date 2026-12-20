const api = require('../../utils/api');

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
  async onSend() {
    const text = this.data.inputText.trim();
    if (!text || this.data.busy) return;
    const optimistic = this.data.messages.concat([{ id: 'tmp-' + Date.now(), role: 'user', content: text }]);
    this.setData({ inputText: '', messages: optimistic, busy: true, scrollTo: `msg-${optimistic.length - 1}` });
    try {
      const res = await api.sendChat(text);
      const next = optimistic.concat([res.assistantMessage]);
      this.setData({
        messages: next,
        pendingAction: res.pendingAction || null,
        scrollTo: `msg-${next.length - 1}`
      });
    } catch (err) {
      wx.showToast({ title: err.message || '发送失败', icon: 'none' });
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
      const next = this.data.messages.concat([{ id: 'brief-' + Date.now(), role: 'assistant', content: res.brief }]);
      this.setData({ messages: next, scrollTo: `msg-${next.length - 1}` });
    } finally {
      this.setData({ busy: false });
    }
  },
  async onClear() {
    await api.clearChatHistory();
    this.setData({ messages: [], pendingAction: null });
  }
});
