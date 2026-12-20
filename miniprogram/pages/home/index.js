const api = require('../../utils/api');
const localDate = (date) => {
  const pad = (value) => (value < 10 ? '0' + value : '' + value);
  return `${date.getFullYear()}-${pad(date.getMonth() + 1)}-${pad(date.getDate())}`;
};

Page({
  data: {
    dateText: '',
    timeText: '',
    weather: {},
    overdueCount: 0,
    todayItems: [],
    agendaError: '',
    unreadMail: 0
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
    this.loadData().finally(() => wx.stopPullDownRefresh());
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
  async loadData() {
    try {
      const [pub, agenda, mail] = await Promise.all([
        api.getPublicSettings().catch(() => ({})),
        api.getAgenda(false).catch((error) => ({ agendaError: error.message || '日程加载失败，请重试' })),
        api.getMailMessages('unread', false).catch(() => ({ unreadCount: 0 }))
      ]);
      const todayStr = localDate(new Date());
      const todayItems = (agenda.upcoming || []).filter((item) =>
        (item.date || (item.due || item.start || '').slice(0, 10)) === todayStr).map((it) => Object.assign({}, it, {
        dueText: it.due ? it.due.slice(11, 16) : ''
      }));
      this.setData({
        overdueCount: (agenda.overdue || []).length,
        todayItems,
        agendaError: agenda.agendaError || '',
        unreadMail: mail.unreadCount || 0
      });
      const w = pub.weather || {};
      const cities = w.savedCities || [];
      const idx = w.currentCityIndex;
      if (cities.length > 0 && idx >= 0 && idx < cities.length) {
        const city = cities[idx];
        const wRes = await api.getWeather(city.code).catch(() => null);
        if (wRes && wRes.ok !== false) {
          this.setData({
            weather: {
              city: city.name,
              temp: wRes.temperature || (wRes.data && wRes.data.temperature) || '--',
              text: wRes.weather || (wRes.data && wRes.data.weather) || ''
            }
          });
        }
      }
    } catch (err) {
      wx.showToast({ title: err.message || '加载失败', icon: 'none' });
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
          wx.reLaunch({ url: '/pages/pair/index' });
        }
      }
    });
  }
});
