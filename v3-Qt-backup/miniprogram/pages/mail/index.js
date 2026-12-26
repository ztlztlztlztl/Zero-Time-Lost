const api = require('../../utils/api');

// Derive the text view from the same cached HTML body; switching views is local.
function readableBody(html) {
  const entities = {
    amp: '&', lt: '<', gt: '>', quot: '"', apos: "'", nbsp: ' ',
    ensp: ' ', emsp: ' ', thinsp: ' ', ndash: '–', mdash: '—',
    hellip: '…', middot: '·', bull: '•', copy: '©', reg: '®',
    laquo: '«', raquo: '»'
  };
  return String(html || '')
    .replace(/<!--[^]*?-->/g, '')
    .replace(/<(script|style|head)\b[^>]*>[^]*?<\/\1\s*>/gi, '')
    .replace(/<(?:[^>"']|"[^"]*"|'[^']*')*>/g, tag => {
      if (/^<br\b/i.test(tag) || /^<\/(p|div|section|article|header|footer|h[1-6]|li|tr|blockquote|pre)\b/i.test(tag)) return '\n';
      if (/^<\/(td|th)\b/i.test(tag)) return '\t';
      return '';
    })
    .replace(/&(#x[0-9a-f]+|#\d+|[a-z]+);/gi, (entity, code) => {
      if (code[0] !== '#') return entities[code.toLowerCase()] || entity;
      const hex = code[1].toLowerCase() === 'x';
      const value = parseInt(code.slice(hex ? 2 : 1), hex ? 16 : 10);
      return value > 0 && value <= 0x10ffff && !(value >= 0xd800 && value <= 0xdfff)
        ? String.fromCodePoint(value) : '�';
    })
    .replace(/\r\n?/g, '\n')
    .replace(/[ \t]+\n/g, '\n')
    .replace(/\n{3,}/g, '\n\n')
    .trim();
}

Page({
  data: {
    category: 'all',
    includeMuted: false,
    messages: [],
    reading: null,
    bodyHtml: '',
    bodyText: '',
    bodyHasHtml: false,
    bodyMode: 'auto',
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
    this.setData({ reading: mail, bodyHtml: '', bodyText: '', bodyHasHtml: false, bodyMode: 'auto', bodyError: '', loadingBody: false });
    if (!mail.read && !mail.readOnly) {
      api.updateMailFlags(mail.account, mail.id, { read: true }).catch(() => {});
    }
    if (mail.readOnly) {
      this.setBodyDisplay(mail.body || '<p>旧账号邮件归档为只读，服务器未缓存正文。</p>');
      return;
    }
    await this.loadMailBody(mail);
  },
  async loadMailBody() {
    const mail = this.data.reading;
    if (!mail) return;
    this.setData({ bodyHtml: '', bodyText: '', bodyHasHtml: false, bodyError: '', loadingBody: true });
    try {
      const res = await api.fetchMailBody(mail.account, mail.id);
      if (res && res.ok === false) throw new Error(res.error || '正文加载失败');
      this.setBodyDisplay((res.data && res.data.body) || '<p>（正文为空）</p>');
    } catch (err) {
      this.setData({ bodyError: err.message || '正文加载失败' });
    } finally {
      this.setData({ loadingBody: false });
    }
  },
  setBodyDisplay(bodyHtml) {
    this.setData({
      bodyHtml,
      bodyText: readableBody(bodyHtml),
      bodyHasHtml: /<[a-z][^>]*>/i.test(bodyHtml)
    });
  },
  switchBodyMode(e) {
    const bodyMode = e.currentTarget.dataset.mode;
    if (['auto', 'html', 'text'].indexOf(bodyMode) !== -1) this.setData({ bodyMode });
  },
  closeMail() {
    this.setData({ reading: null, bodyHtml: '', bodyText: '', bodyHasHtml: false });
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
