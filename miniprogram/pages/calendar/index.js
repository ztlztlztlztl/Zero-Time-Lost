const api = require('../../utils/api');
const shanghaiDate = (date) => {
  date = new Date(date.getTime() + 8 * 60 * 60 * 1000);
  const pad = (value) => (value < 10 ? '0' + value : '' + value);
  return `${date.getUTCFullYear()}-${pad(date.getUTCMonth() + 1)}-${pad(date.getUTCDate())}`;
};

const today = shanghaiDate(new Date());

const agendaPairKey = (item) => JSON.stringify([item.taskId, item.key || '', item.identity]);
const agendaTimeText = (value) => value ? value.slice(0, 16).replace('T', ' ') : '';
const formatAgendaItem = (item) => {
  const displayType = item.type || 'ddl';
  const startText = agendaTimeText(item.start);
  const dueText = agendaTimeText(item.due);
  return Object.assign({}, item, {
    displayType,
    typeText: displayType === 'interval' ? '区间事务' : displayType === 'label' ? '全天标签' : 'DDL',
    startText,
    dueText,
    timeText: displayType === 'interval'
      ? (startText && dueText ? `${startText} — ${dueText}` : startText ? `${startText} 开始` : dueText ? `${dueText} 结束` : '')
      : displayType === 'label' ? '全天标签' : dueText ? `${dueText} 截止` : '',
    canComplete: displayType === 'ddl' && !item.done
  });
};

// Display nodes retain the original occurrence; neither endpoint creates a new instance.
const buildAgendaRows = (items) => {
  const nodes = [];
  const ranges = items.filter((item) => item.displayType === 'interval' &&
    item.start && item.due && Date.parse(item.start) < Date.parse(item.due));
  items.forEach((item, order) => {
    const pairKey = agendaPairKey(item);
    const tracked = ranges.indexOf(item) !== -1;
    const overlapping = tracked && ranges.some((other) => other !== item &&
      Date.parse(other.start) < Date.parse(item.due) && Date.parse(item.start) < Date.parse(other.due));
    const add = (kind, time) => nodes.push({
      item, pairKey, kind, order, tracked, overlapping,
      nodeKey: JSON.stringify([pairKey, kind]),
      timeText: agendaTimeText(time),
      sortTime: time && Number.isFinite(Date.parse(time)) ? Date.parse(time) : Number.MAX_SAFE_INTEGER
    });
    if (item.displayType === 'interval') {
      add('start', item.start || item.due);
      if (tracked) add('end', item.due);
    } else {
      add(item.displayType === 'label' ? 'tag' : 'ddl', item.due);
    }
  });
  const rank = { end: 0, start: 1, ddl: 2, tag: 3 };
  nodes.sort((a, b) => (a.sortTime - b.sortTime) || rank[a.kind] - rank[b.kind] || a.order - b.order);
  const running = new Set();
  const stroke = () => running.size > 1 ? 'overlap' : running.size ? 'busy' : 'idle';
  return nodes.map((node, index) => {
    const topLine = index ? stroke() : 'none';
    if (node.tracked && node.kind === 'start') running.add(node.pairKey);
    if (node.kind === 'end') running.delete(node.pairKey);
    return Object.assign({}, node, { topLine, bottomLine: index === nodes.length - 1 ? 'none' : stroke() });
  });
};

Page({
  data: {
    view: 'agenda',
    overdue: [],
    overdueRows: [],
    groups: [],
    agendaError: '',
    detailItem: null,
    activePairKey: '',
    year: Number(today.slice(0, 4)),
    month: Number(today.slice(5, 7)),
    cells: [],
    selectedDate: today,
    selectedLunar: '',
    dayEvents: [],
    monthOccMap: {},
    showModal: false,
    formTitle: '',
    formDate: today,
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
      const byDate = new Map();
      (res.upcoming || []).forEach((item) => {
        const date = item.date;
        if (!date) return;
        if (!byDate.has(date)) byDate.set(date, []);
        byDate.get(date).push(formatAgendaItem(item));
      });
      const groups = Array.from(byDate, ([date, items]) => ({ date, items, rows: buildAgendaRows(items) }));
      const overdue = (res.overdue || []).map(formatAgendaItem);
      this.setData({
        overdue,
        overdueRows: buildAgendaRows(overdue),
        groups,
        agendaError: ''
      });
    } catch (err) {
      this.setData({ agendaError: err.message || '加载失败，请重试' });
    }
  },
  openDetail(e) {
    const { id, key, identity } = e.currentTarget.dataset;
    const items = this.data.overdue.concat(...this.data.groups.map((group) => group.items));
    const item = items.find((entry) => String(entry.taskId) === String(id) &&
      String(entry.key || '') === String(key || '') && String(entry.identity) === String(identity));
    if (item) this.setData({ detailItem: item, activePairKey: agendaPairKey(item) });
  },
  closeDetail() {
    this.setData({ detailItem: null, activePairKey: '' });
  },
  async loadMonth() {
    const { year, month } = this.data;
    const pad = (n) => (n < 10 ? '0' + n : '' + n);
    const first = new Date(Date.UTC(year, month - 1, 1));
    const offset = (first.getUTCDay() + 6) % 7;
    const start = new Date(Date.UTC(year, month - 1, 1 - offset));
    const end = new Date(Date.UTC(year, month - 1, 1 - offset + 41));
    const fmtDate = (d) => `${d.getUTCFullYear()}-${pad(d.getUTCMonth() + 1)}-${pad(d.getUTCDate())}`;
    const fromStr = fmtDate(start);
    const toStr = fmtDate(end);
    try {
      const [occRes, almRes] = await Promise.all([
        api.getOccurrences(fromStr, toStr),
        api.getAlmanac(fromStr, toStr)
      ]);
      const occMap = {};
      (occRes.occurrences || []).forEach((o) => {
        const d = o.date;
        if (d) { (occMap[d] = occMap[d] || []).push(o); }
      });
      const almMap = {};
      (almRes.days || []).forEach((d) => { almMap[d.date] = d; });
      const cells = [];
      for (let i = 0; i < 42; i++) {
        const cur = new Date(Date.UTC(year, month - 1, 1 - offset + i));
        const ds = fmtDate(cur);
        const a = almMap[ds] || {};
        cells.push({
          date: ds,
          day: cur.getUTCDate(),
          inMonth: cur.getUTCMonth() + 1 === month,
          isToday: ds === today,
          lunar: a.solarTerm || (a.festivals || [])[0] || a.lunarDay || '',
          lunarDay: a.lunarDay ? `${a.lunarMonth || ''}${a.lunarDay}` : '',
          holiday: a.statutory ? (a.statutory.isOffDay ? 'rest' : 'work') : '',
          eventCount: (occMap[ds] || []).length,
          eventSymbol: (occMap[ds] || []).length === 1
            ? (occMap[ds][0].type === 'interval' ? '●' : occMap[ds][0].type === 'label' ? '#' : '□') : ''
        });
      }
      this.setData({
        cells,
        monthOccMap: occMap,
        selectedLunar: (cells.find((cell) => cell.date === this.data.selectedDate) || {}).lunarDay || '',
        dayEvents: (occMap[this.data.selectedDate] || []).map(formatAgendaItem)
      });
    } catch (err) {
      wx.showToast({ title: err.message || '月历加载失败', icon: 'none' });
    }
  },
  selectDate(e) {
    const date = e.currentTarget.dataset.date;
    this.setData({
      selectedDate: date,
      selectedLunar: (this.data.cells.find((cell) => cell.date === date) || {}).lunarDay || '',
      dayEvents: (this.data.monthOccMap[date] || []).map(formatAgendaItem)
    });
  },
  prevMonth() {
    let { year, month } = this.data;
    if (--month < 1) { month = 12; year--; }
    const selectedDate = `${year}-${month < 10 ? '0' : ''}${month}-01`;
    this.setData({ year, month });
    this.selectDate({ currentTarget: { dataset: { date: selectedDate } } });
    this.loadMonth();
  },
  nextMonth() {
    let { year, month } = this.data;
    if (++month > 12) { month = 1; year++; }
    const selectedDate = `${year}-${month < 10 ? '0' : ''}${month}-01`;
    this.setData({ year, month });
    this.selectDate({ currentTarget: { dataset: { date: selectedDate } } });
    this.loadMonth();
  },
  async completeItem(e) {
    const { id, key } = e.currentTarget.dataset;
    try {
      await api.occurrenceAction(id, key || '', 'complete');
      this.loadAgenda();
    } catch (err) {
      wx.showModal({ title: '完成操作失败', content: '状态可能已改变，请刷新后核对。' + (err.message || ''), showCancel: false });
    }
  },
  async deleteItem(e) {
    const { id } = e.currentTarget.dataset;
    try {
      await api.deleteCalendarItem(id);
      this.loadAgenda();
    } catch (err) {
      wx.showModal({ title: '删除失败', content: '状态可能已改变，请刷新后核对。' + (err.message || ''), showCancel: false });
    }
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
