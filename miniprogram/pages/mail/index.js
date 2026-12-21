const api = require('../../utils/api');

Page({
  data: {
    category: 'all',
    includeMuted: false,
    messages: [],
    reading: null,
    bodyHtml: '',
    bodyError: '',
    loadingBody: false,
    snapshot: null,
    nextCursor: '',
    more: false,
    loadingMessages: false
  },
  onShow() { this.loadMessages(); },
  onReachBottom() { if (this.data.more) this.loadMessages(false); },
  onPullDownRefresh() { this.loadMessages().finally(() => wx.stopPullDownRefresh()); },
  switchCat(e) {
    this.setData({ category: e.currentTarget.dataset.c });
    this.loadMessages();
  },
  toggleMuted() {
    this.setData({ includeMuted: !this.data.includeMuted });
    this.loadMessages();
  },
  async loadMessages(reset = true) {
    if (this.data.loadingMessages || (!reset && !this.data.more)) return;
    this.setData({ loadingMessages: true });
    const page = reset ? {} : { snapshot: this.data.snapshot, before: this.data.nextCursor };
    try {
      const res = await api.getMailMessages(this.data.category, this.data.includeMuted, page);
      this.setData({
        messages: reset ? (res.messages || []) : this.data.messages.concat(res.messages || []),
        snapshot: res.snapshot,
        nextCursor: res.nextCursor || '',
        more: !!res.more
      });
    } catch (err) {
      wx.showToast({ title: err.message || '加载邮件失败', icon: 'none' });
    } finally {
      this.setData({ loadingMessages: false });
    }
  },
  async openMail(e) {
    const mail = this.data.messages[e.currentTarget.dataset.idx];
    if (!mail) return;
    this.setData({ reading: mail, bodyHtml: '', bodyError: '', loadingBody: false });
    if (!mail.read && !mail.readOnly) {
      api.updateMailFlags(mail.account, mail.id, { read: true }).catch(() => {});
    }
    if (mail.readOnly) {
      this.setData({ bodyHtml: mail.body || '<p>旧账号邮件归档为只读，服务器未缓存正文。</p>' });
      return;
    }
    await this.loadMailBody(mail);
  },
  async loadMailBody() {
    const mail = this.data.reading;
    if (!mail) return;
    this.setData({ bodyHtml: '', bodyError: '', loadingBody: true });
    try {
      const res = await api.fetchMailBody(mail.account, mail.id);
      if (res && res.ok === false) throw new Error(res.error || '正文加载失败');
      this.setData({ bodyHtml: (res.data && res.data.body) || '<p>（正文为空）</p>' });
    } catch (err) {
      this.setData({ bodyError: err.message || '正文加载失败' });
    } finally {
      this.setData({ loadingBody: false });
    }
  },
  closeMail() {
    this.setData({ reading: null, bodyHtml: '' });
    this.loadMessages();
  },
  async toggleStar() {
    const m = this.data.reading;
    try {
      await api.updateMailFlags(m.account, m.id, { starred: !m.starred });
      m.starred = !m.starred;
      this.setData({ reading: m });
    } catch (err) {
      wx.showModal({ title: '收藏操作失败', content: '状态可能已改变，请刷新后核对。' + (err.message || ''), showCancel: false });
    }
  },
  async muteSender() {
    const m = this.data.reading;
    let addr = (m.from || '').trim().toLowerCase();
    const match = addr.match(/<([^>]+)>/);
    if (match) addr = match[1].trim();
    if (!addr) { wx.showToast({ title: '无法获取发件人', icon: 'none' }); return; }
    try {
      await api.addMute(addr, '小程序静音');
      wx.showToast({ title: '已静音该发件人', icon: 'success' });
      this.closeMail();
    } catch (err) {
      wx.showModal({ title: '静音失败', content: '规则可能已改变，请刷新后核对。' + (err.message || ''), showCancel: false });
    }
  },
  async deleteMail() {
    const m = this.data.reading;
    try {
      await api.updateMailFlags(m.account, m.id, { hidden: true });
      this.closeMail();
    } catch (err) {
      wx.showModal({ title: '隐藏邮件失败', content: '状态可能已改变，请刷新后核对。' + (err.message || ''), showCancel: false });
    }
  }
});
