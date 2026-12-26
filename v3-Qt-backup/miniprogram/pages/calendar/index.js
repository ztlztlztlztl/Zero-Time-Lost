const api = require('../../utils/api');
const shanghaiDate = (date) => {
  date = new Date(date.getTime() + 8 * 60 * 60 * 1000);
  const pad = (value) => (value < 10 ? '0' + value : '' + value);
  return `${date.getUTCFullYear()}-${pad(date.getUTCMonth() + 1)}-${pad(date.getUTCDate())}`;
};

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
    today: '',
    followToday: true,
    year: 0,
    month: 0,
    cells: [],
    selectedDate: '',
    selectedLunar: '',
    dayEvents: [],
    monthOccMap: {},
    monthDataKey: '',
    monthStatus: 'idle',
    monthError: '',
    lunarError: false,
    showModal: false,
    formTitle: '',
    formDate: '',
    formTime: '18:00'
  },
  onShow() {
    this.updateToday();
    this.scheduleMidnight();
    this.loadAgenda();
    if (this.data.view === 'month') this.loadMonth();
  },
  onHide() { clearTimeout(this.midnightTimer); },
  onUnload() { clearTimeout(this.midnightTimer); this.monthRequestId = (this.monthRequestId || 0) + 1; },
  updateToday() {
    const today = shanghaiDate(new Date());
    const previous = this.data.today;
    if (today === previous) return false;
    const follow = this.data.followToday;
    const update = { today, cells: this.data.cells.map((cell) => Object.assign({}, cell, { isToday: cell.date === today })) };
    if (follow) {
      update.selectedDate = today;
      update.year = Number(today.slice(0, 4));
      update.month = Number(today.slice(5, 7));
      const key = `${update.year}-${update.month}`;
      if (this.data.monthDataKey === key) {
        update.selectedLunar = (update.cells.find((cell) => cell.date === today) || {}).lunarDay || '';
        update.dayEvents = (this.data.monthOccMap[today] || []).map(formatAgendaItem);
      } else {
        Object.assign(update, { cells: [], monthOccMap: {}, monthDataKey: '',
          selectedLunar: '', dayEvents: [], monthStatus: 'idle', monthError: '', lunarError: false });
      }
    }
    if (!previous) update.formDate = today;
    this.setData(update);
    return true;
  },
  scheduleMidnight() {
    clearTimeout(this.midnightTimer);
    const now = Date.now();
    const day = 24 * 60 * 60 * 1000;
    const delay = day - ((now + 8 * 60 * 60 * 1000) % day) + 50;
    this.midnightTimer = setTimeout(() => {
      this.updateToday();
      if (this.data.view === 'month') this.loadMonth();
      this.scheduleMidnight();
    }, delay);
  },
  onPullDownRefresh() {
    this.updateToday();
    this.scheduleMidnight();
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
    this.updateToday();
    const { year, month } = this.data;
    const key = `${year}-${month}`;
    const requestId = this.monthRequestId = (this.monthRequestId || 0) + 1;
    const cached = this.data.monthDataKey === key;
    this.setData(Object.assign({ monthStatus: 'loading', monthError: '' },
      cached ? {} : { cells: [], monthOccMap: {}, monthDataKey: '', selectedLunar: '', dayEvents: [], lunarError: false }));
    const pad = (n) => (n < 10 ? '0' + n : '' + n);
    const first = new Date(Date.UTC(year, month - 1, 1));
    const offset = (first.getUTCDay() + 6) % 7;
    const start = new Date(Date.UTC(year, month - 1, 1 - offset));
    const end = new Date(Date.UTC(year, month - 1, 1 - offset + 41));
    const fmtDate = (d) => `${d.getUTCFullYear()}-${pad(d.getUTCMonth() + 1)}-${pad(d.getUTCDate())}`;
    const fromStr = fmtDate(start);
    const toStr = fmtDate(end);
    try {
      const [occRes, almanac] = await Promise.all([
        api.getOccurrences(fromStr, toStr),
        api.getAlmanac(fromStr, toStr).then((value) => ({ value }), () => ({ failed: true }))
      ]);
      if (requestId !== this.monthRequestId || this.data.year !== year || this.data.month !== month) return;
      const almRes = almanac.value || {};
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
          isToday: ds === this.data.today,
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
        monthDataKey: key,
        monthStatus: 'success',
        monthError: '',
        lunarError: !!almanac.failed,
        selectedLunar: (cells.find((cell) => cell.date === this.data.selectedDate) || {}).lunarDay || '',
        dayEvents: (occMap[this.data.selectedDate] || []).map(formatAgendaItem)
      });
    } catch (err) {
      if (requestId !== this.monthRequestId || this.data.year !== year || this.data.month !== month) return;
      this.setData({ monthStatus: 'error', monthError: err.message || '月历加载失败' });
    }
  },
  selectDate(e) {
    const date = e.currentTarget.dataset.date;
    this.setData({
      selectedDate: date,
      followToday: date === this.data.today,
      selectedLunar: (this.data.cells.find((cell) => cell.date === date) || {}).lunarDay || '',
      dayEvents: (this.data.monthOccMap[date] || []).map(formatAgendaItem)
    });
  },
  prevMonth() {
    let { year, month } = this.data;
    if (--month < 1) { month = 12; year--; }
    const selectedDate = `${year}-${month < 10 ? '0' : ''}${month}-01`;
    this.setData({ year, month, selectedDate, followToday: false });
    this.loadMonth();
  },
  nextMonth() {
    let { year, month } = this.data;
    if (++month > 12) { month = 1; year++; }
    const selectedDate = `${year}-${month < 10 ? '0' : ''}${month}-01`;
    this.setData({ year, month, selectedDate, followToday: false });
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
    const { id, key, identity } = e.currentTarget.dataset;
    const items = this.data.overdue.concat(...this.data.groups.map((group) => group.items));
    const item = items.find((entry) => String(entry.taskId) === String(id) &&
      String(entry.key || '') === String(key || '') && String(entry.identity) === String(identity));
    if (!item) {
      wx.showToast({ title: '日程已变化，请刷新后重试', icon: 'none' });
      return;
    }
    // Capture the target before opening any dialogs; list refreshes may replace its row.
    const target = { id: item.taskId, key: item.key || '', identity: item.identity,
      title: item.title, date: item.date, repeat: item.repeat };
    if (!target.repeat || (target.repeat !== 'none' && !target.key)) {
      wx.showToast({ title: '日程信息不完整，请刷新后重试', icon: 'none' });
      return;
    }
    const taskKey = String(target.id);
    const instanceKey = JSON.stringify([taskKey, target.key]);
    this.deletingInstances = this.deletingInstances || new Map();
    this.deletingSeries = this.deletingSeries || new Set();
    if (this.deletingInstances.has(instanceKey) || this.deletingSeries.has(taskKey)) return;
    this.deletingInstances.set(instanceKey, taskKey);
    let seriesLocked = false;
    const confirm = (title, content, confirmText) => new Promise((resolve) => {
      wx.showModal({ title, content, confirmText, confirmColor: '#d93025',
        success: (res) => resolve(!!res.confirm), fail: () => resolve(false) });
    });
    try {
      let wholeSeries = target.repeat === 'none';
      if (!wholeSeries) {
        const choice = await new Promise((resolve) => wx.showActionSheet({
          itemList: ['仅删除本次', '删除整个系列'],
          success: (res) => resolve(res.tapIndex), fail: () => resolve(-1)
        }));
        if (choice < 0) return;
        wholeSeries = choice === 1;
        if (wholeSeries) {
          if (this.deletingSeries.has(taskKey) || Array.from(this.deletingInstances.entries())
            .some(([instance, task]) => instance !== instanceKey && task === taskKey)) {
            wx.showToast({ title: '该事务正在删除，请稍后重试', icon: 'none' });
            return;
          }
          this.deletingSeries.add(taskKey);
          seriesLocked = true;
        }
      }
      const label = `${target.date || ''} ${target.title || '该安排'}`.trim();
      const confirmed = await confirm(wholeSeries && target.repeat !== 'none' ? '删除整个系列？' : '删除安排？',
        wholeSeries && target.repeat !== 'none'
          ? `确定删除“${target.title}”整个系列？其他日期的安排也会被删除。`
          : `确定删除“${label}”${wholeSeries ? '？' : '这一次？'}`,
        '删除');
      if (!confirmed) return;
      if (wholeSeries) await api.deleteCalendarItem(target.id);
      else await api.occurrenceAction(target.id, target.key, 'delete_occurrence');
      const detail = this.data.detailItem;
      if (detail && String(detail.taskId) === taskKey && (wholeSeries ||
        (String(detail.key || '') === String(target.key) && String(detail.identity) === String(target.identity)))) {
        this.closeDetail();
      }
      await Promise.all([this.loadAgenda(), ...(this.data.cells.length ? [this.loadMonth()] : [])]);
    } catch (err) {
      wx.showModal({ title: '删除失败', content: err.message || '请稍后重试', showCancel: false });
    } finally {
      this.deletingInstances.delete(instanceKey);
      if (seriesLocked) this.deletingSeries.delete(taskKey);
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
