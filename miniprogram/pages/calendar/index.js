const api = require('../../utils/api');
const localDate = (date) => {
  const pad = (value) => (value < 10 ? '0' + value : '' + value);
  return `${date.getFullYear()}-${pad(date.getMonth() + 1)}-${pad(date.getDate())}`;
};

Page({
  data: {
    view: 'agenda',
    overdue: [],
    groups: [],
    agendaError: '',
    year: new Date().getFullYear(),
    month: new Date().getMonth() + 1,
    cells: [],
    selectedDate: localDate(new Date()),
    dayEvents: [],
    monthOccMap: {},
    showModal: false,
    formTitle: '',
    formDate: localDate(new Date()),
    formTime: '18:00'
  },
  onShow() {
    this.loadAgenda();
    if (this.data.view === 'month') this.loadMonth();
  },
  onPullDownRefresh() {
    const p = this.data.view === 'agenda' ? this.loadAgenda() : this.loadMonth();
    p.finally(() => wx.stopPullDownRefresh());
  },
  switchView(e) {
    const view = e.currentTarget.dataset.v;
    this.setData({ view });
    if (view === 'month') this.loadMonth();
    else this.loadAgenda();
  },
  async loadAgenda() {
    try {
      const res = await api.getAgenda(false);
      const fmt = (it) => Object.assign({}, it, { dueText: it.due ? it.due.slice(0, 16).replace('T', ' ') : '' });
      const byDate = new Map();
      (res.upcoming || []).forEach((item) => {
        const date = item.date || (item.due || item.start || '').slice(0, 10);
        if (!date) return;
        if (!byDate.has(date)) byDate.set(date, []);
        byDate.get(date).push(fmt(item));
      });
      const groups = Array.from(byDate, ([date, items]) => ({ date, items }));
      this.setData({
        overdue: (res.overdue || []).map(fmt),
        groups,
        agendaError: ''
      });
    } catch (err) {
      this.setData({ agendaError: err.message || '加载失败，请重试' });
    }
  },
  async loadMonth() {
    const { year, month } = this.data;
    const pad = (n) => (n < 10 ? '0' + n : '' + n);
    const first = new Date(year, month - 1, 1);
    const offset = (first.getDay() + 6) % 7;
    const start = new Date(year, month - 1, 1 - offset);
    const end = new Date(start.getFullYear(), start.getMonth(), start.getDate() + 41);
    const fmtDate = (d) => `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())}`;
    const fromStr = fmtDate(start);
    const toStr = fmtDate(end);
    try {
      const [occRes, almRes] = await Promise.all([
        api.getOccurrences(fromStr, toStr),
        api.getAlmanac(fromStr, toStr)
      ]);
      const occMap = {};
      (occRes.occurrences || []).forEach((o) => {
        const d = (o.due || o.labelDate || o.start || '').slice(0, 10);
        if (d) { (occMap[d] = occMap[d] || []).push(o); }
      });
      const almMap = {};
      (almRes.days || []).forEach((d) => { almMap[d.date] = d; });
      const cells = [];
      for (let i = 0; i < 42; i++) {
        const cur = new Date(start.getFullYear(), start.getMonth(), start.getDate() + i);
        const ds = fmtDate(cur);
        const a = almMap[ds] || {};
        cells.push({
          date: ds,
          day: cur.getDate(),
          inMonth: cur.getMonth() + 1 === month,
          lunar: a.solarTerm || (a.festivals || [])[0] || a.lunarDay || '',
          holiday: a.statutory ? (a.statutory.isOffDay ? 'rest' : 'work') : '',
          hasEvents: !!(occMap[ds] && occMap[ds].length)
        });
      }
      this.setData({
        cells,
        monthOccMap: occMap,
        dayEvents: occMap[this.data.selectedDate] || []
      });
    } catch (err) {
      wx.showToast({ title: err.message || '月历加载失败', icon: 'none' });
    }
  },
  selectDate(e) {
    const date = e.currentTarget.dataset.date;
    this.setData({ selectedDate: date, dayEvents: this.data.monthOccMap[date] || [] });
  },
  prevMonth() {
    let { year, month } = this.data;
    if (--month < 1) { month = 12; year--; }
    this.setData({ year, month });
    this.loadMonth();
  },
  nextMonth() {
    let { year, month } = this.data;
    if (++month > 12) { month = 1; year++; }
    this.setData({ year, month });
    this.loadMonth();
  },
  async completeItem(e) {
    const { id, key } = e.currentTarget.dataset;
    await api.occurrenceAction(id, key || '', 'complete');
    this.loadAgenda();
  },
  async deleteItem(e) {
    const { id } = e.currentTarget.dataset;
    await api.deleteCalendarItem(id);
    this.loadAgenda();
  },
  openCreate() { this.setData({ showModal: true, formTitle: '' }); },
  closeCreate() { this.setData({ showModal: false }); },
  onFormTitle(e) { this.setData({ formTitle: e.detail.value }); },
  onFormDate(e) { this.setData({ formDate: e.detail.value }); },
  onFormTime(e) { this.setData({ formTime: e.detail.value }); },
  async submitCreate() {
    const title = this.data.formTitle.trim();
    if (!title) return;
    const due = `${this.data.formDate.trim()}T${this.data.formTime.trim()}:00+08:00`;
    try {
      await api.createCalendarItem({
        title,
        type: 'ddl',
        repeat: 'none',
        hasDue: true,
        due,
        remind: true
      });
      this.setData({ showModal: false });
      this.loadAgenda();
    } catch (err) {
      wx.showToast({ title: err.message || '创建失败', icon: 'none' });
    }
  }
});
