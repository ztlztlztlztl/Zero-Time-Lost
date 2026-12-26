const api = require('../../utils/api');
const shanghaiDate = (date) => {
  date = new Date(date.getTime() + 8 * 60 * 60 * 1000);
  const pad = (value) => (value < 10 ? '0' + value : '' + value);
  return `${date.getUTCFullYear()}-${pad(date.getUTCMonth() + 1)}-${pad(date.getUTCDate())}`;
};

Page({
  data: {
    dateText: '',
    timeText: '',
    weather: {},
    overdueCount: 0,
    todayItems: [],
    agendaError: '',
    unreadMail: 0,
    mailStatus: 'loading'
  },
  onShow() {
    if (!getApp().globalData.deviceToken) {
      wx.reLaunch({ url: '/pages/pair/index' });
      return;
    }
    this.updateClock();
    this.loadData();
  },
  onPullDownRefresh() {
    this.loadData(true).finally(() => wx.stopPullDownRefresh());
  },
  updateClock() {
    const d = new Date();
    const pad = (n) => (n < 10 ? '0' + n : '' + n);
    const days = ['Sunday', 'Monday', 'Tuesday', 'Wednesday', 'Thursday', 'Friday', 'Saturday'];
    this.setData({
      dateText: `${d.getFullYear()}.${pad(d.getMonth() + 1)}.${pad(d.getDate())} ${days[d.getDay()]}`,
      timeText: `${pad(d.getHours())}:${pad(d.getMinutes())}`
    });
  },
  async loadData(refreshWeather = false) {
    const weatherRequest = this._weatherRequest = (this._weatherRequest || 0) + 1;
    const mailRequest = this._mailRequest = (this._mailRequest || 0) + 1;
    this.setData({ weather: { text: '天气不可用' }, mailStatus: 'loading' });
    const mailPromise = api.getMailMessages('unread', false, { limit: 1 }).then((mail) => {
      if (mailRequest !== this._mailRequest) return;
      if (mail && Number.isInteger(mail.unreadCount) && mail.unreadCount >= 0) {
        this.setData({ unreadMail: mail.unreadCount, mailStatus: 'success' });
      } else {
        this.setData({ mailStatus: 'error' });
      }
    }).catch(() => {
      if (mailRequest === this._mailRequest) this.setData({ mailStatus: 'error' });
    });
    try {
      const [pub, agenda] = await Promise.all([
        api.getPublicSettings().catch(() => ({})),
        api.getAgenda(false).catch((error) => ({ agendaError: error.message || '日程加载失败，请重试' }))
      ]);
      const todayStr = shanghaiDate(new Date());
      const todayItems = (agenda.upcoming || []).filter((item) =>
        item.date === todayStr).map((it) => {
        const type = it.type || 'ddl';
        const dueText = it.due ? it.due.slice(11, 16) : '';
        const startText = it.start ? it.start.slice(11, 16) : '';
        return Object.assign({}, it, {
          dueText,
          canComplete: type === 'ddl' && !it.done,
          kindText: type === 'interval' ? '区间' : type === 'label' ? '标记' : it.done ? '已完成' : 'DDL',
          timeText: type === 'interval' ? [startText, dueText].filter(Boolean).join('–') : dueText
        });
      });
      this.setData({
        overdueCount: (agenda.overdue || []).length,
        todayItems,
        agendaError: agenda.agendaError || ''
      });
      const w = pub.weather || {};
      const cities = w.savedCities || [];
      const idx = w.currentCityIndex;
      if (cities.length > 0 && idx >= 0 && idx < cities.length) {
        const city = cities[idx];
        const wRes = await api.getWeather(city.code, refreshWeather).catch(() => null);
        if (weatherRequest !== this._weatherRequest) return;
        const temp = wRes && wRes.temperature;
        const hasTemp = (typeof temp === 'number' && Number.isFinite(temp)) ||
          (typeof temp === 'string' && temp.trim() !== '');
        const text = wRes && typeof wRes.weather === 'string' ? wRes.weather.trim() : '';
        const hasObservation = hasTemp || !!text;
        const direction = wRes && typeof wRes.winddirection === 'string' ? wRes.winddirection.trim() : '';
        const power = wRes && wRes.windpower != null ? String(wRes.windpower).trim() : '';
        const wind = [direction ? (direction.endsWith('风') ? direction : direction + '风') : '', power ? power + '级' : ''].filter(Boolean).join(' ');
        this.setData({
          weather: {
            city: city.name,
            temp: hasTemp ? temp : '',
            hasTemp,
            wind,
            text: hasObservation ? text : '天气不可用',
            cached: !!(wRes && wRes.error && hasObservation)
          }
        });
      }
    } catch (err) {
      wx.showToast({ title: err.message || '加载失败', icon: 'none' });
    } finally {
      await mailPromise;
    }
  },
  async completeDdl(e) {
    const { id, key } = e.currentTarget.dataset;
    try {
      await api.occurrenceAction(id, key || '', 'complete');
      this.loadData();
    } catch (err) {
      wx.showToast({ title: err.message || '操作失败', icon: 'none' });
    }
  },
  goCalendar() { wx.switchTab({ url: '/pages/calendar/index' }); },
  goMail() { wx.switchTab({ url: '/pages/mail/index' }); },
  unpair() {
    wx.showModal({
      title: '重新配对',
      content: '确认清除本机设备令牌并返回配对页？',
      success(res) {
        if (res.confirm) {
          wx.removeStorageSync('ztl_device_token');
          getApp().globalData.deviceToken = '';
          getApp().lockVault();
          wx.reLaunch({ url: '/pages/pair/index?manual=1' });
        }
      }
    });
  }
});
