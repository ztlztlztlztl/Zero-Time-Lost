# Z.T.L UI 自动化执行计划

依据 [最终桌面稿](../report/desktop.html)、[最终手机稿](../report/miniprogram.html)、[截图批注](../report/ADJUSTMENT.md)、[确认单](CONFIRM.md)、[项目地图](PROJECT_MAP.md) 和 [接口规范](API_SPEC.md)。[原计划](UI_PLAN.md) 中 Q、M、W 编号用于追溯业务约束。布局冲突以 report 为准，尤其是设置分页搜索、周格单击、日期圆、笔记抽屉与 Chat 胶囊。M02 保留原生导航，M10、M16 不恢复。

共 7 个阶段、74 个复选框，含 1 项只读导航回归。第一阶段的 Qt、微信基础项可分别执行。Web 使用现有页面内联样式，基础变量在 Step 2.1 落地。

## 单次执行契约

1. 从仓库根目录执行一个复选框，先打开该行所链 HTML、[UI_TOKENS](UI_TOKENS.md) 对应 T 节和目标文件。多个步骤共用文件时按序串行。所有目标均已存在，复用现有样式入口，无需新建源文件。HTML 内函数名用于查找生成的 DOM，不能移植样例脚本或数据。
2. 先记录原控件标识、信号槽、事件、状态字段和请求位置。仅调整布局、样式与展示派生值。Qt 复用控件、父子所有权及原连接，微信保留 wx:key、wx:if 条件语义、data-*、事件冒泡和处理函数，Web 保留渲染函数及转义。新导航与搜索只接本地视图。取消的入口可从布局收起，原处理器保持不变。
3. 只执行目标文件内本项。缺依赖时完成独立视觉部分，记录缺少的真实字段或绑定，保留未勾选并转至无依赖项。不得伪造成功、时间、在线、配对或授权状态。业务工作按[原计划的技术依赖](UI_PLAN.md#已授权的技术工作)另行交付，不在这些步骤修改服务、存储或调用协议。
4. 每步运行指定检查并核对本步差异。报告编号、文件、命令结果和待验项。阶段末按各项人工标准验收，自动检查通过且人工通过后才勾选。里程碑分别看基础控件、375/1280 网页、微信窄屏与常规屏、桌面常规与窄窗。用测试账号和可丢弃记录，备份恢复、解绑和推送只在隔离环境验收。

### 依赖表

| 代号 | 真实能力与缺口 |
|---|---|
| A | Q05、Q07、M04 共用天气实况。风向、风级、湿度与发布时间缺项需先扩展缓存和响应。沿用既有高德数据链，禁止客户端为背景另取一次。 |
| B | Q09 需要收信成功时间。Q34 的轮询字段和账号列表可直接实施，逐账号检测结果与时间按 Step 7.5 的后续联调接入。Q10、Q11 需要发件人过滤和读态写入。Q13、M13 的格式选择依赖现有正文解析或另行补齐的显示模型。 |
| C | Q22 修改时间、Q24 整库会话和 Q26 抽屉保存冲突依赖真实保存与锁定路径。M14–M19 及 M20 的只读限制还须服务端覆盖直接写入、排序、通用变更及助手代写，M17 需要已同步的书签。 |
| D | Q28、Q28a、M20 依赖帮助意图、结构化 brief、历史去重与每日调度。Q29 依赖待确认参数。普通消息继续绑定 content。 |
| E | Q36 设置界面可用现有单值验收。Q36a 的桌面通知可先消费本地扫描生成的真实事件。多提醒点、取消日历静默和双渠道验收依赖 `calendar.advanceMinutesList` 与分渠道回执，按实例、版本及提前量区分。技术入口见 Step 7.7 的后续联调待办和 Step 7.8。 |
| F | Q40a 在 Step 7.13 用已有 GET 实现自动读取和草稿保护。Q42–45 复用该绑定及各卡原保存入口。Q41 的配对与设备列表独立执行。 |
| G | Q16 在本步骤接入空白格单击创建，并保留双击查看；Q17、M08 需要实例级命中和显示节点。首尾配对或编辑绑定缺失时，另开交互任务接入。 |

统计沿用原计划“计数规则”。桌面角标 today + overdue，服务端 todayRemaining + overdue，首页只把往日逾期另列一次。未读使用过滤静音后的全账号 unreadCount。实例操作始终按 taskId 与 key 定位。

## 可复制的非 GUI 检查

使用 PowerShell 7，在仓库根运行。以下代码块可独立执行，退出非零即失败。各步引用同名检查。另执行 `git diff --check -- <本步实际文件路径列表>` 并核对 `git status --short`，只比较本步新增差异。未跟踪文件需直接检查内容。

### W · 真实函数渲染

无需 npm 或启动服务器。检查默认值、五个配置字段、转义、三篇文章与两个链接。

```powershell
@'
from server.landing import render_landing_html as render
a=render({})
b=render(dict(siteTitle='<Test>',siteSubtitle='A&B',ownerName='<owner>',icpNumber='ICP123',mpsNumber='公网安备456号'))
assert 'ICP备案信息待配置' in a and '个人自用' in a
for s in (a,b):
    assert s.count('<article>')==s.count('</article>')==3
    assert '760px' in s and '<footer>' in s and '<script' not in s
assert all(x in b for x in ('&lt;Test&gt;', 'A&amp;B', '&lt;owner&gt;', 'https://beian.miit.gov.cn/', 'https://beian.mps.gov.cn/#/query/webSearch?code=456'))
assert b.count('rel="noopener noreferrer"')==2
print('landing OK')
'@ | python -X utf8 -B -
if ($LASTEXITCODE) { throw 'W failed' }
```

### M · 小程序静态检查

运行全部注册页的 JSON 解析、JS 语法、WXML 标签栈与静态处理器名检查、WXSS 括号计数。沿用项目自闭合标签写法。此检查不执行表达式，也不替代微信编译和真机验收。

```powershell
@'
from pathlib import Path
from html.parser import HTMLParser
import json, re, subprocess
class Check(HTMLParser):
    def handle_starttag(self, tag, attrs):
        self.stack.append(tag)
        for key, value in attrs:
            if key.startswith(('bind','catch')) and value and '{{' not in value:
                assert re.search(r'\b'+re.escape(value)+r'\b', js), (page,value)
    def handle_endtag(self, tag):
        assert self.stack and self.stack.pop()==tag, (page,tag)
root=Path('miniprogram')
read=lambda p:p.read_text(encoding='utf-8-sig')
app=json.loads(read(root/'app.json'))
assert len(app['tabBar']['list'])==5
for page in app['pages']:
    p=root/page
    json.loads(read(p.with_suffix('.json')))
    js=read(p.with_suffix('.js'))
    subprocess.run(['node','--check',str(p.with_suffix('.js'))],check=True)
    parser=Check()
    parser.stack=[]
    parser.feed(read(p.with_suffix('.wxml')))
    parser.close()
    assert not parser.stack,(page,parser.stack)
    for f in (root/'app.wxss',p.with_suffix('.wxss')):
        css=re.sub(r'/\*.*?\*/','',read(f),flags=re.S)
        assert css.count('{')==css.count('}'),f
    print(page,'OK')
'@ | python -X utf8 -B -
if ($LASTEXITCODE) { throw 'M failed' }
```

### Q · Qt 增量编译

使用仓库脚本的 Desktop Release 配置，依赖 Qt、MinGW、CMake、Ninja。首次配置后复用 `build/Desktop/Release` 缓存。只编译，不启动、安装或打包。着色器画面、QSS 和信号触发次数仍需人工检查。

```powershell
& ./scripts/build.ps1 -Component Desktop -Configuration Release
if ($LASTEXITCODE) { throw 'Q failed' }
```

## Phase 1　共享基础与布局外壳（7 项）

本阶段勾选表示实现与自动化检查完成；按本轮执行要求，人工视觉验收在阶段结束后统一进行，以下人工标准仍待确认。

- [x] Step 1.1: 主题色板（Q01）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`:root · --bg-window / --c-cal`
  - **目标文件**　`desktop/help/uipalette.h`
  - **实现指南**　T1–T3、T5。按色表统一 Base、Surface、Raised、Line 和三档文字。统一六个模块色和状态色，区间和标签映射为 Calendar。保留 UiPalette::style 替换入口，核对旧色常量的调用者。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 切换六模块核对强调色。② 同日三类事件均无蓝紫混色。

- [x] Step 1.2: 基础控件（Q02）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`.b.hot / .b.flat / .segments / button:disabled`
  - **目标文件**　`desktop/help/uistyle.h`
  - **实现指南**　T3–T5。按钮分主、次、幽灵、危险四级，去字符装饰。输入框用凹底、6px 圆角，明确焦点与禁用边界。仅改 UiStyle::sheet 的角色规则，不覆盖 enabled 和 focusPolicy。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① Tab 遍历表单可见焦点。② 禁用按钮不响应点击。

- [x] Step 1.3: 模块标题栏（HDR）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`header() · .tools.mod-topbar / .mod-title-wrap`
  - **目标文件**　`desktop/help/pageheader.h`、`desktop/mail/mailwidget.cpp`、`desktop/mail/mailsimpledisplaywidget.cpp`、`desktop/deadline/deadlinewidget.cpp`、`desktop/note/notewidget.cpp`、`desktop/chat/chatwidget.cpp`、`desktop/setting/settingwidget.cpp`（已授权扩展必要调用方布局）
  - **实现指南**　T3–T5。色条与标题置左，伸缩区后放操作，内容从下一行开始，避免旧渐变横条与新色条叠加。保留 addPageHeader 的原调用形式与 pageTitle 对象名，扩展可选右侧布局，不重建操作按钮。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① Mail 和 Calendar 标题距左 24，右侧按钮距右 24。② 缩到 980 宽后标题不被截断。

- [x] Step 1.4: 侧栏品牌（Q03）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`#appSidebar .brand-block / .brand-emblem / .brand-wave`
  - **目标文件**　`desktop/app/navigationrail.cpp`
  - **实现指南**　T3–T5。绘制 30px 渐变 Z、字标和版本。卡底放六色微点及波浪，收起仅留居中图标。沿用现有折叠状态和版本来源。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 宽态品牌不遮折叠键。② 收起后仍能展开。

- [x] Step 1.5: 导航轨道（Q04）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`.side-nav .side-item / .side-badge / .side-footer`
  - **目标文件**　`desktop/app/navigationrail.cpp`、`desktop/app/navigationrail.h`、`desktop/mainwindow.cpp`
  - **实现指南**　T3–T5。展开时 Mail、Calendar 显示非零数量，收起到 64px 时只在图标右上角画对应色点。展开宽 204px，200ms 过渡，选中项加 3px 竖线，保留底部同步状态。复用 MainWindow::refreshHomeSummary 的全账号未读与待办，保留页面切换与同步信号。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 一封未读和两个待办时展开显示 1、2，折叠显示两个点。② 清零后数字和点都消失，模块仍能切换。

- [x] Step 1.6: 页面基础样式（M01）
  - **HTML Demo 参考**　[report/miniprogram.html](../report/miniprogram.html)　`:root / .phone-frame #screen / .box / .segments`
  - **目标文件**　`miniprogram/app.wxss`
  - **实现指南**　T1–T3、T5。雾白背景、白卡和浅灰输入底，统一圆角。分段、按钮、空态与禁用态按共享变量设置。只改公共类，不改 app.js 和路由。
  - **自动化检查**　M · 六页静态检查，退出码为 0。
  - **人工验收标准**　① 今日与 Note 卡片边距一致。② 配对忙碌按钮仍不可重复点击。

- [x] Step 1.7: 原生导航回归检查（M02）
  - **HTML Demo 参考**　[report/miniprogram.html](../report/miniprogram.html)　`.wx-navbar / .wx-tabbar`
  - **目标文件**　只读核对 `miniprogram/app.json`，不修改文件
  - **实现指南**　T3–T5。保留微信原生标题栏、胶囊、现有五个 Tab 的名称及顺序。沿用现有图标与选中色，不增加模块色点、动态角标或自定义导航栏。只核对位置，不复制模拟系统组件。
  - **自动化检查**　M · 六页静态检查，退出码为 0。
  - **人工验收标准**　① 五个 Tab 仍跳转到原页面。② 比对改版前后导航，标题、图标和选中态一致。

## Phase 2　Web 公开备案页（3 项）

本阶段勾选表示实现与自动化检查完成；按本轮执行要求，人工视觉验收在阶段结束后统一进行，以下人工标准仍待确认。

- [x] Step 2.1: 备案页基础色与版心（WEB）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`landing() · .paper.reader / h2`
  - **目标文件**　`server/landing.py`
  - **实现指南**　T1、T6。在现有样式块定义 T6 浅色变量，保留 760 居中栏、原有标题副题层级和窄屏留白。保持 render_landing_html(cfg) 及 GET / 调用链，CSS 变量只在现有 style 内声明。
  - **自动化检查**　W · 备案页渲染，退出码为 0。
  - **人工验收标准**　① 375 宽长标题可换行。② 1280 宽居中，空配置仍有默认标题。

- [x] Step 2.2: 公开文章卡（W01）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`landing() · .paper.reader 内三个白色 div`
  - **目标文件**　`server/landing.py`
  - **实现指南**　T1、T6。按预览把三篇文章排成独立白卡，圆角 12，细边框，标题与正文按 T6 分层。仅映射至原 main 下三个 article，保留 HTML 转义与文章内容。
  - **自动化检查**　W · 备案页渲染，退出码为 0。
  - **人工验收标准**　① 375 宽三卡无横向滚动。② 1280 宽原文与顺序不变，卡间间隔一致。

- [x] Step 2.3: 署名与备案链接（FOOT）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`landing() · 署名 / ICP 备案号 / 公安备案号`
  - **目标文件**　`server/landing.py`
  - **实现指南**　T1、T6。页脚用次级文字，长编号可断行，链接保留下划线和可见键盘焦点。保留原 footer 的条件分支、数字提取、链接和 rel 属性。
  - **自动化检查**　W · 备案页渲染，退出码为 0。
  - **人工验收标准**　① 空配置显示占位，无多余分隔符。② 双备案号在窄屏可换行，Tab 聚焦后目标地址正确。

## Phase 3　微信小程序页面（17 项）

本阶段勾选表示实现与自动化检查完成；按本轮执行要求，人工视觉验收在阶段结束后统一进行，以下人工标准仍待确认。

- [x] Step 3.1: 配对页（M03）
  - **HTML Demo 参考**　[report/miniprogram.html](../report/miniprogram.html)　`pairPage() · #url / #code / #device`
  - **目标文件**　`miniprogram/pages/pair/index.wxml`、`miniprogram/pages/pair/index.wxss`
  - **实现指南**　T1–T3、T5。按云服务紫色排品牌和白色表单卡。地址、六位码、设备名分行，保留计数与忙碌提示。保留 onUrlInput、onCodeInput、onNameInput、onPair。
  - **自动化检查**　M · 六页静态检查，退出码为 0。
  - **人工验收标准**　① 前导零可输入。② 提交中按钮禁用。

- [x] Step 3.2: 今日头图（M04）
  - **HTML Demo 参考**　[report/miniprogram.html](../report/miniprogram.html)　`#hero .hero-card / .hero-clock / #mpWeatherVal`
  - **目标文件**　`miniprogram/pages/home/index.wxml`、`miniprogram/pages/home/index.wxss`
  - **实现指南**　T2、T4、T5。左排公历、星期、农历和 44px 时钟，右侧展示设置中的城市、天气、温度和风力，不提供切换。下沿浅蓝双浪和暖阳，缺少风况或农历时隐藏对应文字，保留缓存提示。保留 loadData、缓存状态和原时间来源。 前置 A。
  - **自动化检查**　M · 六页静态检查，退出码为 0。
  - **人工验收标准**　① 长城市名与风力不覆盖时钟。② 桌面更改城市后重新加载显示新城市。

- [x] Step 3.3: 今日待办（M05）
  - **HTML Demo 参考**　[report/miniprogram.html](../report/miniprogram.html)　`homePage() · 往日逾期 / 今日待办 / .entry`
  - **目标文件**　`miniprogram/pages/home/index.wxml`、`miniprogram/pages/home/index.wxss`、`miniprogram/pages/home/index.js`（经确认扩展，仅本地显示映射）
  - **实现指南**　T1–T3、T5。逾期粉条置于待办卡上方，右侧保留全部日程。区间用时间段，未完成 DDL 才显示完成框。保留 completeDdl、goCalendar 和原 dataset。
  - **自动化检查**　M · 六页静态检查，退出码为 0。
  - **人工验收标准**　① 点逾期条进入日历。② 勾选测试 DDL 后刷新状态正确。

- [x] Step 3.4: 今日未读卡（M06）
  - **HTML Demo 参考**　[report/miniprogram.html](../report/miniprogram.html)　`homePage() · 未读邮件 / 重新配对`
  - **目标文件**　`miniprogram/pages/home/index.wxml`、`miniprogram/pages/home/index.wxss`
  - **实现指南**　T1–T3、T5。琥珀标志、未读数字与箭头同排，点击沿用 goMail。加载失败与零封分开，保留页面底部原有重新配对入口。保留 goMail、unpair 及确认流程。
  - **自动化检查**　M · 六页静态检查，退出码为 0。
  - **人工验收标准**　① 点击未读卡到邮件。② 加载失败不显示为零封。

- [x] Step 3.5: 日历工具栏（M07）
  - **HTML Demo 参考**　[report/miniprogram.html](../report/miniprogram.html)　`calendarPage() · .tools / .date-nav`
  - **目标文件**　`miniprogram/pages/calendar/index.wxml`、`miniprogram/pages/calendar/index.wxss`
  - **实现指南**　T1–T3、T5。只保留日程与月历两段，选中项用粉色柔底。移除新增入口和创建面板，不放筛选键或周视图，日期切换保持原样。保留 switchView、prevMonth、nextMonth，只调整入口可见性。
  - **自动化检查**　M · 六页静态检查，退出码为 0。
  - **人工验收标准**　① 切换日程与月历时高亮正确。② 两种视图都没有新增或筛选入口。

- [x] Step 3.6: 日程列表（M08）
  - **HTML Demo 参考**　[report/miniprogram.html](../report/miniprogram.html)　`agenda() · .axis-col / .mp-cal-card / .mp-end-tick`
  - **目标文件**　`miniprogram/pages/calendar/index.wxml`、`miniprogram/pages/calendar/index.wxss`、`miniprogram/pages/calendar/index.js`（经确认先补齐实例只读详情交互，再调整本地显示状态；保留原 API 与写操作处理器）
  - **实现指南**　T3–T5。逾期单独分组。按 T4 画贯穿圆心的单轴与双线，结束行弱化，重叠区间保留时间。删除靠右，完成框只给 DDL。保留 loadAgenda、completeItem、deleteItem 与原实例键。 前置 G。
  - **自动化检查**　M · 六页静态检查，退出码为 0。
  - **人工验收标准**　① 两个交叉区间共用一条轴，结束节点可区分。② 勾选只完成目标实例，删除不触发详情。

- [x] Step 3.7: 月历（M09）
  - **HTML Demo 参考**　[report/miniprogram.html](../report/miniprogram.html)　`month() · .month-cell / .m-cal-ov / .month-inspector`
  - **目标文件**　`miniprogram/pages/calendar/index.wxml`、`miniprogram/pages/calendar/index.wxss`、`miniprogram/pages/calendar/index.js`（仅本地显示状态）
  - **实现指南**　T3–T5。等宽七列，今日圆和选中底分离。单项显示符号，多项显示总数减一的 +N。下方按日期、农历、数量和完整列表排列。沿用 selectDate 和 dayEvents，保留现有日期键。
  - **自动化检查**　M · 六页静态检查，退出码为 0。
  - **人工验收标准**　① 六项显示 +5，下方能读完六项。② 切月选日同步刷新，今日圆不跟着移动。

- [x] Step 3.8: 邮件工具栏（M11）
  - **HTML Demo 参考**　[report/miniprogram.html](../report/miniprogram.html)　`mailPage() · .tools .segments`
  - **目标文件**　`miniprogram/pages/mail/index.wxml`、`miniprogram/pages/mail/index.wxss`
  - **实现指南**　T1–T3、T5。全部、未读、收藏、已删四段占一行。选中用琥珀柔底，不再预留筛选占位。保留 switchCat 及原分类值，隐藏额外筛选。
  - **自动化检查**　M · 六页静态检查，退出码为 0。
  - **人工验收标准**　① 窄屏四段不截字。② 切换到收藏只显示对应类别。

- [x] Step 3.9: 邮件摘要卡（M12）
  - **HTML Demo 参考**　[report/miniprogram.html](../report/miniprogram.html)　`mailPage() · .mailrow / .round / .stamp`
  - **目标文件**　`miniprogram/pages/mail/index.wxml`、`miniprogram/pages/mail/index.wxss`
  - **实现指南**　T1–T3、T5。琥珀圆头像用发件人首字，未读点与粗主题同排。下行显示发件人、账号及只读状态，时间靠右。保留 openMail 和原邮件标识。
  - **自动化检查**　M · 六页静态检查，退出码为 0。
  - **人工验收标准**　① 长主题不挤掉时间和星标。② 点不同卡打开对应邮件。

- [x] Step 3.10: 邮件详情层（M13）
  - **HTML Demo 参考**　[report/miniprogram.html](../report/miniprogram.html)　`detail() · .reader / 返回 / 纯文本`
  - **目标文件**　`miniprogram/pages/mail/index.wxml`、`miniprogram/pages/mail/index.wxss`、`miniprogram/pages/mail/index.js`（仅本地显示状态）
  - **实现指南**　T1–T3、T5。现有弹层铺为阅读页，返回复用 closeMail，不显示转事务和保存纸条。新增自动、HTML、纯文本三段，保留收藏、静音、删除和正文重试，归档只读。保留 closeMail、toggleStar、muteSender、deleteMail、loadMailBody。 前置 B。
  - **自动化检查**　M · 六页静态检查，退出码为 0。
  - **人工验收标准**　① 切换 HTML 与纯文本不露源码、不重发正文请求。② 只读归档隐藏写操作，返回保留分类。

- [x] Step 3.11: Note 分段栏（M14）
  - **HTML Demo 参考**　[report/miniprogram.html](../report/miniprogram.html)　`notesPage() · .segments / switchNote()`
  - **目标文件**　`miniprogram/pages/note/index.wxml`、`miniprogram/pages/note/index.wxss`
  - **实现指南**　T1–T3、T5。分段只留纸条、书签、秘密，不增加筛选或标签栏。纸条与书签标只读，秘密显示解锁或上锁，不展示新增、编辑和删除入口。保留 switchTab、openUnlock、lockNow，仅收起写入口。 前置 C。
  - **自动化检查**　M · 六页静态检查，退出码为 0。
  - **人工验收标准**　① 三段均无写入口。② 切换类别仍能查看已同步内容。

- [x] Step 3.12: 纸条列表（M15）
  - **HTML Demo 参考**　[report/miniprogram.html](../report/miniprogram.html)　`notesPage() · .tile.interval / nt===0`
  - **目标文件**　`miniprogram/pages/note/index.wxml`、`miniprogram/pages/note/index.wxss`、`miniprogram/pages/note/index.js`（仅本地显示状态）
  - **实现指南**　T1–T3、T5。白卡左绿线，标题、两行摘要、标签及时间分层。点击只读全文，保留原换行。复用原列表键和正文，不显示写入口。 前置 C。
  - **自动化检查**　M · 六页静态检查，退出码为 0。
  - **人工验收标准**　① 长文列表不撑高，详情可读末行。② 无标签无空条，返回仍在纸条分类。

- [x] Step 3.13: 书签行（M17）
  - **HTML Demo 参考**　[report/miniprogram.html](../report/miniprogram.html)　`notesPage() · nt===1 / 复制`
  - **目标文件**　`miniprogram/pages/note/index.wxml`、`miniprogram/pages/note/index.wxss`、`miniprogram/utils/api.js`（只读请求包含桌面书签）
  - **实现指南**　T1–T3、T5。所有书签均为单行目标配“复制”，包括网址、文件与文件夹路径。点击复制完整原值，不打开链接或本地文件，不提供新增与删除。沿用 copyUrl 及原始目标值。 前置 C。
  - **自动化检查**　M · 六页静态检查，退出码为 0。
  - **人工验收标准**　① 长路径显示省略但复制值完整。② 网址与目录均只触发复制。

- [x] Step 3.14: 秘密目录（M18）
  - **HTML Demo 参考**　[report/miniprogram.html](../report/miniprogram.html)　`notesPage() · nt===2 / locked`
  - **目标文件**　`miniprogram/pages/note/index.wxml`、`miniprogram/pages/note/index.wxss`
  - **实现指南**　T1–T3、T5。锁定只展示标题和锁徽，移除新增、编辑、删除。解锁后只可查看、复制和立即上锁，保留切后台自动锁定。保留 onVaultTitleTap、copySecret、lockNow 和后台清理。 前置 C。
  - **自动化检查**　M · 六页静态检查，退出码为 0。
  - **人工验收标准**　① 锁定时仅见目录。② 复制测试内容后立即锁定，正文与复制入口消失。

- [x] Step 3.15: 秘密解锁面板（M19）
  - **HTML Demo 参考**　[report/miniprogram.html](../report/miniprogram.html)　`unlock() · #veil .pop / notesPage() 未初始化分支`
  - **目标文件**　`miniprogram/pages/note/index.wxml`、`miniprogram/pages/note/index.wxss`
  - **实现指南**　T1–T3、T5。已有密库显示密码验证底部面板，未初始化只提示前往桌面设置。保留验证进度与忙碌态，禁止重复提交。保留 onPassInput、submitUnlock、closeUnlock。 前置 C。
  - **自动化检查**　M · 六页静态检查，退出码为 0。
  - **人工验收标准**　① 未初始化看不到初始化按钮。② 取消验证后无正文泄露。

- [x] Step 3.16: Chat 消息流（M20）
  - **HTML Demo 参考**　[report/miniprogram.html](../report/miniprogram.html)　`chatPage() · .bubble / .box.interval / brief()`
  - **目标文件**　`miniprogram/pages/chat/index.wxml`、`miniprogram/pages/chat/index.wxss`、`miniprogram/pages/chat/index.js`（仅示例填入）
  - **实现指南**　T1–T3、T5。顶部简报与清空用小胶囊，气泡左右分列，空态显示示例及帮助入口。按四行卡显示简报，普通消息显示文本，待确认卡只展示允许的操作。保留 onDailyBrief、onClear、onConfirmAction、onCancelAction。 前置 C、D。
  - **自动化检查**　M · 六页静态检查，退出码为 0。
  - **人工验收标准**　① 点击示例不直接提交，帮助回复可读。② 与桌面同日简报四行一致且不重复。

- [x] Step 3.17: Chat 输入条（M21）
  - **HTML Demo 参考**　[report/miniprogram.html](../report/miniprogram.html)　`chatPage() · .dock / #msg`
  - **目标文件**　`miniprogram/pages/chat/index.wxml`、`miniprogram/pages/chat/index.wxss`
  - **实现指南**　T1–T3、T5。输入框占剩余宽度，发送按钮按文字收窄。底边留安全区，忙碌态保留输入内容。保留 onInput 和 onSend 的 bindconfirm、bindtap。
  - **自动化检查**　M · 六页静态检查，退出码为 0。
  - **人工验收标准**　① 小屏弹键盘仍见发送。② 键盘确认只发送一次。

## Phase 4　Qt 首页与邮件（9 项）

- [x] Step 4.1: 天气背景（Q05）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`#page-home #shaderCanvas · celestial() / conditions() / applyLive()`
  - **目标文件**　`desktop/home/shaders/weather.frag`、`desktop/home/homebackgroundshader.cpp`
  - **实现指南**　T1–T3、T5。仅将高德实况映射到云雾、雨雪和风，按系统时间循环日月，保留四层蓝浪。避让文字，移除天气和昼夜测试开关。保留原生时钟、天气服务、着色器 uniform 契约与降级路径。 前置 A。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 对照晴昼、雨夜，日月位置和遮挡正确。② 午夜缩窗不压天气，时钟下无测试开关。

- [x] Step 4.2: 首页时钟（Q06）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`.home-chip / .hero-stage .date-line / #clockMain / #clockSec`
  - **目标文件**　`desktop/home/homeinfowidget.cpp`
  - **实现指南**　T2、T4、T5。左上胶囊只写 Home。公历、星期和农历置于时钟上方，秒靠右，按窗口高度切换 T2 字号。保留定时刷新和原日程提示，不新增计时器。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 跨分钟数字不跳位。② 高度 560 时主时钟为 56，天气胶囊完整。

- [x] Step 4.3: 天气胶囊（Q07）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`.info-dock · #cityName / #weatherText / #weatherSubline`
  - **目标文件**　`desktop/home/homewidget.cpp`
  - **实现指南**　T1–T3、T5。将设置中当前城市、天气、温度合成蓝点胶囊，不提供城市切换。下方依次排风向风级、湿度、发布时间，缺项不占位，失败沿用不可用提示。沿用 HomeWidget::updateWeather 的实况和错误分支。 前置 A。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 完整实况显示四个附加字段，缺测无多余分隔线。② 在设置换城市后首页按原流程更新。

- [x] Step 4.4: 首页摘要（Q08）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`.glass-pill · #todayCount / #homeMailCnt`
  - **目标文件**　`desktop/home/homewidget.cpp`
  - **实现指南**　T1–T3、T5。粉点胶囊分别列今日未完成与往日逾期，琥珀点显示非静音未读。点击整颗胶囊直达 Calendar 或 Mail，不弹速览，窄窗换行。保留 setSummary、updateSummaryText 与模块跳转，今日未完成和往日逾期不重复相加。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 今日含一项已过时且未完成的 DDL 时不重复计入往日。② 点击两颗胶囊分别进入正确模块。

- [x] Step 4.5: 邮件列表工具栏（Q09）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`mailPage() · .tools / .mail-list + .bar`
  - **目标文件**　`desktop/mail/mailsimpledisplaywidget.cpp`、`desktop/mail/mailstyle.h`
  - **实现指南**　T1–T3、T5。标题及上次成功时间贴左，筛选和收取贴右。第二行放四分类与未读数。列表底部固定数量和加载入口，保留收取更早邮件。固定头尾，仅列表滚动，保留 reload 和收取按钮的忙碌状态。 前置 B。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 滚到底部两个操作区仍可见。② 切换分类后能继续加载，失败不刷新成功时间。

- [x] Step 4.6: 发件人筛选行（Q10）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`mailPage() · query / 发件人`
  - **目标文件**　`desktop/mail/mailsimpledisplaywidget.cpp`、`desktop/mail/mailsimpledisplaywidget.h`、`desktop/mail/mailstyle.h`、`desktop/manager/mailmanager.cpp`、`desktop/manager/mailmanager.h`、`desktop/help/advancedfilter.h`
  - **实现指南**　T1–T3、T5。筛选按钮选中后展开内联输入、应用和重置，其他模块的筛选保持原布局。沿用 openFilter 和 toggleFilter，限定 Mail 实例。将发件人条件单独传给 MailManager::queryFiltered，并在本地查询分页前应用，保留主题关键词筛选语义。 前置 B。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 相同词只在主题出现时不命中。② 清空条件后回原分类。
  - **补充意见**　`MailMessage.from` 与桌面本地邮件记录中的发件人字段已存在，当前查询也在分页前组合分类、账号和主题条件，因此无需新增服务端字段或 API。发件人条件应与主题关键词分开，确保发件人筛选只检查发件人，并在结果分页前生效。

- [x] Step 4.7: 邮件摘要行（Q11）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`mailPage() · .mailrow.chosen / .stamp / .quick`
  - **目标文件**　`desktop/mail/mailsimpledisplaywidget.cpp`
  - **实现指南**　T1–T3、T5。不提取广告。未读加琥珀点和粗主题，单击只亮行底细线，不画选中框，双击或 Enter 打开。悬停或键盘聚焦显示读态切换、收藏、删除，离开恢复时间。归档只读，已删除行保留恢复。整行悬停换底，复用行标识和原读信、收藏、恢复流程。 前置 B。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 单击不改已读状态，双击打开对应邮件。② 点快捷操作只改变目标行且不进入正文。

- [x] Step 4.8: 邮件详情操作栏（Q12）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`detail() · 返回收件箱 / 转为事务 / 保存纸条`
  - **目标文件**　`desktop/mail/mailwidget.cpp`
  - **实现指南**　T1–T3、T5。返回贴左，转为事务和保存纸条贴右，收藏、静音、删除紧随发件人资料，窄窗换行。保留 arrangeToolbar 和当前邮件标识。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 点返回保留分类。② 归档不露写按钮，正常邮件收藏后星标同步。

- [x] Step 4.9: 正文阅读器（Q13）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`detail() · .reader / .paper`
  - **目标文件**　`desktop/mail/mailbodyreader.cpp`、`desktop/mail/mailbodyreader.h`
  - **实现指南**　T1–T3、T5。发件人和账号位于通栏，格式分自动、HTML、纯文本，旁边独立切换浅纸和深色。自动沿用现有判定，HTML 显式渲染，纯文本从同一正文提取。换纸色不改格式，保留资源限制与重试。保留正文资源限制、编码、重试及缓存，不因换肤重新请求。 前置 B。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 带表格邮件在 HTML 下保留表格，纯文本无标签。② 切换纸色后格式不变且没有重新下载。

## Phase 5　Qt 日历（7 项）

- [x] Step 5.1: 日历工具栏（Q14）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`calendarPage() · .date-nav / .segments / #undo`
  - **目标文件**　`desktop/deadline/deadlinewidget.cpp`
  - **实现指南**　T3–T5。Calendar、日期范围和前后、今天靠左。三段视图、筛选与新增靠右，保留已完成切换和撤销区。日程、周、月在日期与右侧动作之间，保留日期偏移、筛选与撤销槽。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 周翻页与日期范围一致。② 今天回到当前周期，窄窗按钮均可达。

- [x] Step 5.2: 日程主轴（Q15）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`agenda() · .axis-row / .axis-node / .pair-active`
  - **目标文件**　`desktop/deadline/deadlineagendawidget.cpp`
  - **实现指南**　T3–T5。按 T4 将单线、双线与首尾圆心连续连接。正在进行的起始卡排在现在线后，结束按实际时间排列，成对悬停放大，编辑仅文字变色。使用同一实例键关联两端，保留 setOccurrences、焦点与完成信号。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 14–16 与 15–17 交叠时无断线，悬停仅同一对圆点变大。② 15:30 截止项仍可单独完成，卡面全宽同色。

- [x] Step 5.3: 周视图时间网格（Q16）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`week() · #hours / .week-allday-row / .hour-cell · newAt()`
  - **目标文件**　`desktop/deadline/deadlinecalendarwidget.cpp`
  - **实现指南**　T3–T5。固定星期表头和独立全天行，七列铺满，保留 24 小时。悬停仅一格亮 #ffffff0c。空白小时格单击后按该格日期和小时发出 createRequested，已有块不触发新建；拖拽创建继续沿用 intervalDraftRequested，双击查看保持原样。沿用 minuteAtViewportPos，滚动时固定星期与全天行。 前置 G。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 09:00 空格预填当天 09:00–10:00，23 点格按原型预填 23:59 截止。② 从零点滚到末行表头仍在，点击已有块不新建。
  - **补充意见**　当前空白格释放只在拖动时发出 intervalDraftRequested，普通单击不会创建；全天标签文本存放在日期表头数据中。Q16 在同一控件内接入普通单击创建并将全天内容显示为独立行，不需要新增 API，也不改变已有块的双击查看路径。

- [x] Step 5.4: 周视图重叠块（Q17）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`week() · .week-ev-block / .week-ddl-chip · groupOf()`
  - **目标文件**　`desktop/deadline/deadlinecalendarwidget.cpp`
  - **实现指南**　T3–T5。同段最多两列，三项起右侧斜纹 +N。短块高至少 22，窄列仅放起时。截止数量胶囊按分钟偏移并避开标题，弹出整组明细。沿用 rebuildWeekBlocks 和 showItems，按实例映射 completeRequested。 前置 G。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 三项重叠见主卡和 +2，全部可查。② 同小时勾第二条只完成目标实例，时间不被胶囊遮住。

- [x] Step 5.5: 月历格（Q18）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`month() · .month-cells / .month-cell.today / .m-overflow-badge`
  - **目标文件**　`desktop/deadline/deadlinecalendarwidget.cpp`
  - **实现指南**　T3–T5。按周一首列排满实际周数，今日用圆，选日另着底。按顺序显示前两项和余数，高度不足 63 时用符号。沿用 setDate 和 setMonthView，绘制层读取原排序。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 四项显示前两项及 +2。② 选中其他日期后今日圆保留，缩窗无文字溢出。

- [x] Step 5.6: 当日检查面板（Q19）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`month() · .month-inspector .agenda-items`
  - **目标文件**　`desktop/deadline/deadlinecalendarwidget.cpp`
  - **实现指南**　T3–T5。右侧按 T4 月历列宽布局，日期与农历同组，完整列表独立滚动。保留 updateInspector 和 updateInspectorVisibility。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 选繁忙日可滚到末项。② 换日后点击条目打开对应详情。

- [x] Step 5.7: 事务编辑器（Q20）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`editor() · #extra / #reminder · changeType()`
  - **目标文件**　`desktop/deadline/deadlineeditor.cpp`
  - **实现指南**　T3–T5。三段类别，日期时间同行，全天收起不适用项。标签流显示已选数 / 3，标星、提醒、循环保持原约束。编辑时类别固定，区间不显示提醒。复用原表单控件、分类信号和提交校验。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 新增全天不显示循环。② 选满三标签后第四个不能加入。

## Phase 6　Qt Note 与 Chat（11 项）

- [x] Step 6.1: Note 工具栏（Q21）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`notesPage() · switchNote() / .tools`
  - **目标文件**　`desktop/note/notewidget.cpp`
  - **实现指南**　T3–T5。纸条、书签、秘密仅显示名称，秘密页单独显示锁态与上锁入口。筛选、新增随类别变化，空态保留清除条件入口。保留 filterCards、openFilter 和离页校验。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 切到秘密不显示纸条操作。② 清除筛选后列表恢复。

- [x] Step 6.2: 纸条卡（Q22）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`notesPage() · .tile.interval / .tile.selected`
  - **目标文件**　`desktop/note/notecard.cpp`、`desktop/note/notestyle.h`、`desktop/note/notewidget.cpp`
  - **实现指南**　T3–T5。纸条最小高 112，3px 绿线、标题和两行摘要。标签靠左，修改时间靠右，选中柔底描边。复用卡片 ID 与 relayout，整卡柔底且标题颜色不变。 前置 C。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 新建纸条的创建与修改时间一致。② 修改测试纸条后重开，时间与保存结果相符。

- [x] Step 6.3: 书签磁贴（Q23）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`notesPage() · nt===1 / 编辑 · openNote()`
  - **目标文件**　`desktop/note/notecard.cpp`、`desktop/note/notewidget.cpp`
  - **实现指南**　T3–T5。标题与独立编辑笔头并列，下方等宽目标单行省略，保留原定位操作。笔头单独命中，保留原目标打开与编辑槽。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 长路径不遮编辑入口。② 点编辑不打开目标，双击目标沿用打开方式。

- [x] Step 6.4: 秘密卡（Q24）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`notesPage() · nt===2 / locked · lock()`
  - **目标文件**　`desktop/note/notecard.cpp`、`desktop/note/notewidget.cpp`
  - **实现指南**　T3–T5。锁定时标题加锁徽与固定掩码，一次验证成功后显示各条正文前几个字符，不生成摘要。双击开详情卡，提供立即上锁。切离秘密页、应用切后台或闲置到期即锁，收起详情并清除预览。仅消费真实会话状态，保留 ensureUnlocked 与后台锁定。 前置 C。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 一次验证后双击两张卡不再重复询问。② 手动锁定和切屏返回均无正文残留。

- [x] Step 6.5: 卡片拖动反馈（Q25）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`hold() · .tile.dragging`
  - **目标文件**　`desktop/note/notewidget.cpp`、`desktop/note/notecard.cpp`
  - **实现指南**　T3–T5。按住纸条或书签时底部 2px 进度条线性填满，450ms 后进入虚线拖动态，透明度 .6，释放或取消清除反馈。复用 startCardDrag、dropTarget 和 moveCard，反馈不执行排序。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 短按只选中。② 长按移动后顺序保留，取消不残留虚线。

- [x] Step 6.6: 纸条与书签右侧编辑栏（Q26）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`noteEdit() · #veil .drawer / #title / #saved`
  - **目标文件**　`desktop/note/notewidget.cpp`、`desktop/note/notewidget.h`、`desktop/note/notecard.cpp`、`desktop/note/notecard.h`
  - **实现指南**　T3–T5。双击纸条或点击书签笔头，右侧滑入 350px 编辑栏。窄窗覆盖在网格上，不撑开卡片。双击书签仍打开目标。标题和关闭键置顶，字段区独立滚动，保存状态、冲突提示和操作固定在底部。关闭后恢复选中卡片与原滚动位置。标题高 36，网格无蒙层，删除靠左、取消保存靠右，复用 edit 和 prepareLeave 及现有保存槽。 前置 C。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 打开纸条后网格不跳动，关闭再点书签笔头只打开编辑栏。② 模拟保存冲突后切换卡片，原草稿和错误提示仍在。③ 抽屉无蓝色遮罩，标题高 36，底部三键左右分组。

- [x] Step 6.7: 密库验证框（Q27）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`unlock() / initVault() · #veil .pop`
  - **目标文件**　`desktop/note/notewidget.cpp`
  - **实现指南**　T3–T5。14px 圆角，标题写“解锁私人信息”，说明解锁后本次会话可查看全部秘密。确认主按钮、取消次按钮，初始化分支保留二次输入。沿用 ensureUnlocked、密码验证和取消分支。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 输入保持掩码。② 取消后不打开秘密正文。

- [ ] Step 6.8: [BLOCKED: 缺少真实聊天帮助意图，不能保证返回示例且不产生待确认操作] Chat 阅读流（Q28）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`chatPage() · .tools > .pill / .bubble`
  - **目标文件**　`desktop/chat/chatwidget.cpp`
  - **实现指南**　T3–T5。阅读列最大 760，用户右侧青碧柔底，助手左排，顶部保留简报与清空。空态按功能各放一句可照写的示例，纯文字，不自动发送。显示 DeepSeek 名称，不显示实时在线状态。保留 appendBubble、refreshHistory、clearHistory，DeepSeek 用青色胶囊，圆点不代表在线。 前置 D。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 空对话可读全部示例，点击文字不发消息。② 发送“帮助”收到示例且不出现确认卡。③ 青色胶囊显示 DeepSeek，清空后仍保留。
  - **依赖缺口**　现有 /v1/agent/chat 将“帮助”交由 DeepSeek 模型，未保证固定示例回复或无待确认操作。界面独立实现与 Q 构建已通过，本项保留未勾选；补齐真实帮助意图后再验收该行为。

- [ ] Step 6.9: [BLOCKED: 简报接口缺少四类结构化字段和自动简报历史标记] 每日简报卡（Q28a）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`brief() / briefData() · autoBrief()`
  - **目标文件**　`desktop/chat/chatwidget.cpp`
  - **实现指南**　T3–T5。简报卡按天气、今日标签、DDL、邮件四行对齐，使用模块色点，长标签换行。手动与 08:00 自动简报共用排版，普通对话仍按正文显示。保留 requestDailyBrief 与历史装载，视图不启动调度器。 前置 D。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 已完成一项、未完成两项时显示总数 3 和未完成 2。② 同一日自动简报重连后只出现一次。
  - **依赖缺口**　桌面手动简报响应仅含 `brief` 字符串，历史消息仅含 `role` 与 `content`，没有可复用的四行结构化字段或自动简报类型标记。无法安全地生成天气、今日标签、DDL、邮件行，也无法让自动历史装载复用卡片视图。保留普通消息正文显示；补齐真实结构化响应与历史标记后再实施并验收，本项保持未勾选。

- [x] Step 6.10: 待确认操作卡（Q29）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`chatPage() · .box.interval · decide()`
  - **目标文件**　`desktop/chat/chatwidget.cpp`
  - **实现指南**　T3–T5。模块色左线与摘要区分操作。只留确认、取消，忙碌时禁用，不加查看或撤销。复用 showPendingCard、handleActionDecision、setBusy 和原操作 ID。 前置 D。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 取消后不执行写入。② 确认测试动作只执行一次。

- [x] Step 6.11: Chat 输入坞（Q30）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`chatPage() · .dock / #msg`
  - **目标文件**　`desktop/chat/chatwidget.cpp`
  - **实现指南**　T3–T5。底部单行输入框与 760px 阅读列对齐，Enter 发送。发送按钮靠右，不放联网开关与多行提示。保留 sendMessage 与 setBusy，避免重复连接回车。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 回车只发一次。② 请求期间不可重复发送。

## Phase 7　Qt 设置与通知（20 项）

- [x] Step 7.1: 设置分页外壳（Q31）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`settingsPage() · .set-subnav / .set-content · showSetting()`
  - **目标文件**　`desktop/setting/settingwidget.cpp`、`desktop/setting/settingwidget.h`
  - **实现指南**　T3–T5。左侧分功能模块、系统与服务，底部版本。右侧固定标题、独立滚动。原 general 的 CloudSettings 和本机 GeneralSettings 分页放置，合计六页，不重复实例化。复用原设置页对象，保留 resetUI、showEvent 及 applied、noteAction、saveStatus 连接。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 连续切六页仅显示目标页，选中标记同步。② 切回原页未提交输入仍在，窄窗不截尾。

- [x] Step 7.2: 设置搜索（SEARCH）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`settingsPage() · input[type=search] / #noResults · searchSettings()`
  - **目标文件**　`desktop/setting/settingwidget.cpp`
  - **实现指南**　T3–T5。导航顶部放搜索框，按名称及关键词过滤并定位首个结果。云端子段按关键词定位，无匹配显示提示，清空恢复六项。只过滤本地导航项，复用已挂载页和分段，禁止改配置或触发请求。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 搜备案定位云端集成，搜迁移定位数据维护。② 无匹配后清空恢复全部页，输入不丢失。

- [x] Step 7.3: 设置控件（Q32）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`.set-scroll .set-sec / .set-row / .box > .bar`
  - **目标文件**　`desktop/setting/settingcontrols.cpp`
  - **实现指南**　T1–T3、T5。统一标签宽度、按钮焦点框和下拉控件边界。窄数值框与操作按钮按内容对齐，保留键盘操作。保留 SettingControls 现有工厂、键盘顺序和信号。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① Tab 可达控件。② 关闭再打开下拉选项值不变。

- [x] Step 7.4: 天气设置（Q33）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`weatherSettings() / settingCards() · 收藏的城市`
  - **目标文件**　`desktop/setting/generalsettings.cpp`、`desktop/setting/settinghomepage.cpp`
  - **实现指南**　T1–T3、T5。Key 与动效置顶，输入框限宽。城市行用当前徽章、等宽编码和紧凑操作。保留原 Key 读写、城市选择和应用路径。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 选择城市后当前徽章一致。② 重复编码仍报错。

- [x] Step 7.5: 邮件设置界面（Q34）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`settingCards() · 邮件轮询 / accounts`
  - **目标文件**　`desktop/setting/settingmailpage.cpp`
  - **实现指南**　T1–T3、T5。把轮询间隔和三项数量、容量字段排成短控件，间隔沿用已有单位和“从不”选项，保留现有数值、校验和保存连接。账号行沿用 `SettingMailPage::resetUI()` 和 `MailAccountManager::getMailAccounts()`，展示名称和地址，以 `Qt::UserRole` 中的地址恢复选中项及定位修改、删除操作。继续通过 `mailBasicalChanged` 和 `mailAccountChanged` 刷新。当前 `pollingInterval == -1` 时显示“轮询已停用”，其余显示“检测状态暂不可用”，省略检查时间。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 四项设置回显正确，改值后沿用原保存行为。② 两个账号的名称和地址可辨认，刷新后选中项按地址恢复，修改、删除仍指向所选账号。③ 切换“从不”与有效间隔，状态提示随设置变化。
  - **补充意见**　完成本步的 Q 检查和上述人工验收后即可勾选 7.5。逐账号检测由下述待办交付，7.6 可独立使用现有对话框的测试、保存和取消流程。
  - **后续联调待办（Q34 逐账号检测）**　`server/jobs.py` 的后台 `poll_one` 和手动强制收信已把结果写入 `job_status[mail:<address>]`，其中 `updated` 为 Unix 秒，`error` 记录异常或警告。按[原计划的技术工作](UI_PLAN.md#已授权的技术工作)第 2 项，在服务端复用这些记录，为已配置账号实现管理端 `GET /v1/mail/account-status`，返回 `accounts[].address/checkedAt/status/error`。`checkedAt` 取该账号本次轮询尝试结束的时间，未检查时可空，错误信息需脱敏。停轮询优先显示停用，缺记录或结果过期显示待检查，有效记录再按结果显示正常或异常。已有 `/health.jobs` 用于诊断，账号设置页以专用接口为展示契约。
    - **桌面绑定**　接口实现后，通过 `CloudConnection::requestMethod` 在进入邮件设置页和账号或轮询配置变化后读取状态。后台结果更新可复用 `CloudSync::synced` 作为页面可见时的刷新入口，状态请求仅查询记录。按 `Qt::UserRole` 中的地址更新账号行，保留当前选中项和配置输入，忽略配置变化前发出的旧响应。未启用云端或请求失败时显示不可用，轮询停用时优先显示停用。检测字段只消费该接口，收信时间及 `SettingMailAccountsWidget::ckeckLinkable()` 的草稿测试反馈各自沿用原用途。
    - **联调验收**　用两个测试账号分别产生成功和失败，确认异常和检测时间只落到对应账号。停轮询后刷新确认停用，恢复后等真实轮询结果再更新。接口和桌面绑定均通过后记录 Q34 逐账号检测已交付。

- [x] Step 7.6: 邮箱账号对话框（Q35）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`manage() · accounts / #veil .pop`
  - **目标文件**　`desktop/setting/settingmailaccountswidget.cpp`
  - **实现指南**　T1–T3、T5。类型、地址、授权码分行，服务器与端口并排。底部区分测试、保存与取消，保留验证提示。原样保留测试、验证、保存和取消信号。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 授权码掩码显示。② 非法端口不能通过验证。

- [x] Step 7.7: 全局提前提醒设置界面（Q36）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`settingCards() · 全局提前提醒 / #mins`
  - **目标文件**　`desktop/setting/generalsettings.cpp`、`desktop/setting/settingdeadlinepage.cpp`
  - **实现指南**　T1–T3、T5。先整理 Calendar 页的提醒区。`SettingDeadlinePage` 沿用 `defaultAdvance`、`DeadlineBasicalConfig::remindTime` 和 `resetUI()`，当前显示一个真实的默认提前量，保留秒数读写及 `-1` 的“从不”选项。`GeneralSettings::DDL` 将静默起止控件收在同一组，继续显示和保存实际生效的时段，直到桌面与服务端取消静默判断后再移除。保持原 Calendar 和 Note 标签库及单项提醒开关的行为。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 改为现有有效提前量，重开后回显，切换“从不”也能保存和回显。② 静默起止项仍可读取和修改，Calendar 与 Note 页均可按原流程操作各自的常用标签。
  - **补充意见**　Q 检查和上述人工验收通过后即可勾选 7.7，继续 7.8。多值保存、凌晨通知和渠道回执在下述待办中验收。当前设置页只编辑真实单值，复选标签和移除操作随列表模型一起上线。
  - **后续联调待办（Q36 与 Q36a）**　按[原计划的技术工作](UI_PLAN.md#已授权的技术工作)第 5 项实施。
    1. **列表模型与设置绑定**　从 `desktop/manager/configmanager.*` 的 `DeadlineBasicalConfig` 入手，在 `desktop/app/cloudsync.cpp` 接通 `settings/shared.calendar.advanceMinutesList` 的上传、下发和回显。在 `server/validation.py` 的共享设置校验限制为不重复的 1–10080 整数分钟。列表是唯一的提前量来源，空列表没有提前点。`SettingDeadlinePage` 读取真实列表并按降序显示可移除标签，增删走同一保存路径。`desktop/deadline/deadlineeditor.cpp` 的 `remind` 开关继续控制单项是否参与调度，调度停止消费单项 `advanceMinutes`。
    2. **静默与触发入口**　同时清理 `desktop/app/appcontext.cpp` 和 `desktop/app/cloudsync.cpp` 的 `setQuiet`、静默值上传及回填，以及 `desktop/department/ddldepartment.cpp::checkReminders`、`server/jobs.py::scan_reminders` 的静默判断。两端使用每个提前点计算触发时间，保留完成、暂停、截止和稍后提醒规则，以及邮件发件人静音。事件键保留实例和版本，并用提前分钟数区分各提前点。静默判断退出后再移除设置控件。
    3. **渠道与回执**　`server/store.py` 与 `server/app.py` 将企微投递和桌面待收分开记录。现有 `GET /v1/reminders/pending` 读取共享待发状态，企微投递成功后的事件需要仍可供桌面拉取并按 `eventKey` 回执。桌面使用事件自带的标题、截止时间和本次提前量。云端模式需避免本地扫描和云端补拉为同一事件各弹一次。
    4. **联调验收**　保存 60、15 分钟，重开并同步后仍得到两项。创建业务时区 02:00 截止的测试 DDL，确认 01:00、01:45 两个提前点分别送达桌面和企微各一次。重连补收桌面未回执事件，已回执事件不再弹出。完整链路通过后记录 Q36 与 Q36a 对应验收结果。

- [ ] Step 7.8: 桌面 DDL 通知（Q36a）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`notifyDDL() · 提醒预览`
  - **桌面阶段目标文件**　`desktop/department/ddldepartment.h`、`desktop/department/ddldepartment.cpp`、`desktop/mainwindow.cpp`
  - **实现指南**　T1–T3、T5。先接通本地单事件载荷与托盘，桌面阶段可用现有单值调度执行。随后按依赖 E 接入服务端事件，用同一套展示逻辑完成双渠道联调。
    1. **从本地扫描发出真实载荷**　`DDLDepartment::checkReminders()` 在 `TaskRepository::recordReminder(event)` 成功的分支逐条构造事件，取现成的事件键、`o.title`、`o.due` 和本次触发分支。约定字段为 `eventKey`、`title`、`dueAt`（Unix 秒）、`timezone`、`triggerKind`（`advance`、`due`、`snooze`）和 `advanceMinutes`（仅 `advance` 有值，取实际用于该事件的分钟数）。保留现有调度、回执和 `reminder(QString)` 的既有调用，通过逐条事件信号接入 `MainWindow`，将原拼接文本信号从托盘槽移开以免重复弹出。
    2. **接入桌面托盘**　`MainWindow` 使用事件标题作 `QSystemTrayIcon::showMessage` 的标题，正文按事件时区显示截止日期与时间。提前提醒显示配置的实际提前量，到期和稍后提醒用各自文案。最小化或后台时也使用该事件的内容，点击仍进入 Calendar。同轮触发的 DDL 各自提交给系统托盘，长标题的换行与截断由系统通知控制。
    3. **接入服务端和企微**　按 7.7 的后续联调，在 `server/jobs.py::scan_reminders` 生成同样的字段并经 `server/store.py` 持久化。`server/wecom.py::format_reminder` 使用同一事件的标题、截止时间和提前量。`server/app.py` 在现有待发接口增加桌面查询 `GET /v1/reminders/pending?channel=desktop`，仅返回桌面未回执的 DDL。新增管理端 `POST /v1/reminders/ack`，接收 `{eventKey}`，按事件键幂等记录桌面回执。企微投递成功只更新企微状态。桌面在 `desktop/app/cloudsync.cpp` 的现有同步入口拉取，经同一托盘展示逻辑消费。托盘可用时展示，按 `eventKey` 持久去重并提交回执。重复拉到已展示事件时只重试回执。在 `desktop/app/appcontext.cpp` 按云端启用状态选择云端或本地通知来源，连接恢复后补拉桌面未回执事件。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **桌面人工验收**　在启用系统通知的隔离桌面配置中关闭云端，选择静默时段外的测试时间。先选 10 分钟提前，再新建两条标题不同、同一分钟截止且开启提醒的测试 DDL，截止时间设在约 12 分钟后。等本地调度实际触发，核对两条各自的标题、截止时间和提前量。用新测试记录覆盖前台、最小化和后台，点击通知确认进入 Calendar。
  - **双渠道人工验收**　使用隔离云端和测试企微账号，保存 60、15 分钟后确认同一 DDL 的两个提前点在桌面、企微各收到一次。覆盖两个 DDL 同时触发、最小化、企微先送达而桌面随后重连、桌面回执重试。分别核对事件键和两端内容。桌面验收通过后记录结果，两段人工验收及编译均通过后勾选 7.8。
  - **补充意见**　`0fb3d6d` 记录了 Desktop Release 增量编译和原托盘路径的静态核对。桌面阶段从 `checkReminders()` 的实际事件接入开始，人工交互仍待执行。
  - **桌面实施结果**　本地扫描已在成功记录回执后逐条向托盘发送真实 DDL 事件，Desktop Release 增量编译通过。桌面人工验收与双渠道联调仍待完成，本项保留未勾选。

- [x] Step 7.9: 常用标签控件（Q37）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`settingCards() · tagbox() / manage()`
  - **目标文件**　`desktop/setting/settingdeadlinepage.cpp`
  - **实现指南**　T1–T3、T5。共用标签列表改紧凑 Chip 排列，按模块着色。选中项保持修改、删除、上下移入口。保留标签 ID、原顺序和移动信号。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 两类标签切换不串色。② 重复标签仍被拒绝。

- [x] Step 7.10: 密库偏好（Q38）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`settingCards() · 秘密与常用标签 / backup()`
  - **目标文件**　`desktop/setting/generalsettings.cpp`
  - **实现指南**　T1–T3、T5。闲置关闭数值带分钟和零值说明。密码、备份与恢复分级，保留初始化分支。沿用初始化判断、锁定时长及备份入口。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 未初始化显示初始化。② 已初始化显示修改密码。

- [x] Step 7.11: 个人云分段栏（Q39）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`settingCards() · cloud / #loadstate / section`
  - **目标文件**　`desktop/setting/cloudsettings.cpp`
  - **实现指南**　T1–T3、T5。连接与设备、云端集成、数据维护三段导航。按现有 section 分组，切换只改变可见区域。只切换已创建的子容器，不重复连接 CloudSettings。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 逐段切换，标题与卡片组匹配。② 返回时未提交输入仍在。

- [x] Step 7.12: 连接表单（Q40）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`settingCards() · 个人云连接 / #token · wizard()`
  - **目标文件**　`desktop/setting/cloudsettings.cpp`
  - **实现指南**　T1–T3、T5。配置向导与测试并应用分级，地址和短端口同行。令牌用遮罩徽章，证书选择与清除分开。保留测试并应用、证书选择和导入校验。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 保存过的令牌不露全文。② 取消证书选择不改变原路径。

- [x] Step 7.13: 云配置读取状态（Q40a）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`refreshConfig() · #loadstate / integrations`
  - **目标文件**　`desktop/setting/cloudsettings.cpp`、`desktop/setting/cloudsettings.h`、`desktop/setting/settingwidget.cpp`
  - **实现指南**　T1–T3、T5。在 `cloudsettings.cpp` 的公共 `bindConfig` 中实现读取回调保护，本步即可修改该绑定和 `CredentialField`。小程序、AI、备案主页、企业微信分别复用现有 `/v1/miniprogram/config`、`/v1/agent/config`、`/v1/site/config`、`/v1/wecom/config`，各自显示未读取、读取中、读取成功或失败可重试。读失败时保留当前连接上次成功的数据和未保存输入。
    1. **记录用户编辑**　在四个 `bindConfig` 调用处登记可编辑的普通字段，覆盖文本和复选框。用 `textEdited` 和用户点击等信号按字段记录未保存修改，程序回填不记为编辑。主动删空文本和修改复选框同样算编辑。GET 回调应用结果时检查当时的标记，保留请求发起前和等待期间的用户修改，只回填未编辑的字段。
    2. **拆开凭据展示与草稿复位**　把 `CredentialField::apply` 中的遮罩、配置状态、来源、修改时间和占位提示更新，与清空输入框、取消“清除此凭据”的操作分开。自动和手动 GET 都只走展示更新，保留凭据输入及清除勾选。继续用 `appendTo` 组装显式保存的请求，空输入代表保留，勾选清除沿用原确认弹窗。PUT 成功后才回填保存结果并复位本次已提交的草稿和编辑标记，失败保留草稿以供重试。
    3. **合并请求并保护连接状态**　沿用每卡的 `QPointer` 和 `operation`，同卡进行中的 GET 供自动和手动读取共用，PUT 期间跳过刷新。GET 期间只禁用该卡的重复读取和保存操作，表单仍可编辑。刷新失败时沿用当前连接上次成功的 `loaded` 状态，首次未读成功仍禁用保存。`settingsChanged` 使旧请求失效。已应用的连接指向不同服务器时，清理旧服务器的草稿与编辑标记，重置读取状态，待新服务器首次读取成功后才恢复保存。旧响应到达时直接退出回调。
    4. **接入触发点**　通过 `CloudSettings` 的统一读取入口调用四张卡原有 GET。控件构造完成且已启用云端时触发首次读取，连接设置应用后在本地状态重置完成后刷新。`SettingWidget::showEvent` 调用现有 `CloudSettings` 实例的同一入口。手动读取仍走同一绑定。自动刷新只发送 GET。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 启动后首次打开无需点读取即可见已存信息，凭据只显示遮罩与状态。② 延迟 GET，在发起前和等待期间分别编辑普通字段、删空一个文本、修改一个复选框，再填写凭据或勾选清除，响应后草稿均保留，未编辑字段照常回填。③ 让一张卡读取失败，其他卡照常更新，失败卡保留上次数据且可手动重试。④ 快速重复打开设置时同一卡只发一个进行中的 GET，切换服务器后延迟的旧响应不生效。⑤ 显式保存失败时草稿保留，成功后清理已提交的草稿。
  - **补充意见**　原回调对 GET 和 PUT 都直接执行 `apply(result)` 和 `CredentialField::apply(result)`，其中后者会清空凭据和取消清除勾选。以上改动可使用现有接口完成，验收通过即可勾选 7.13。7.14 的配对码和设备列表由独立请求处理，可继续执行。

- [x] Step 7.14: 配对与设备列表（Q41）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`settingCards() · 已绑定设备 / 生成配对码`
  - **目标文件**　`desktop/setting/cloudsettings.cpp`
  - **实现指南**　T1–T3、T5。`cloudGeneratePairCode` 沿用 `POST /v1/devices/pair-code`。将 `code` 按六位字符串等宽显示，沿用 `expiresAt` 驱动倒计时与过期清理。`loadDevices` 沿用 `GET /v1/devices`，按 `name` 和 `lastSeen` 展示设备名与最近活动时间，时间按 Unix 秒转换，缺值时省略。继续过滤 `revoked` 设备，设备 ID 仍存于 `Qt::UserRole`，保留独立的危险操作按钮。
    1. **补上解绑确认**　从 `cloudRevokeDevice` 的点击回调读取所选设备的名称和 ID。云端未启用、未选中设备或 ID 为空时直接返回。调用现有 Qt `QMessageBox` 弹出“解绑设备”，以纯文本显示设备名及“解绑后，此设备将无法访问当前云端”。默认选中“取消”。只有明确点击“解绑”才继续，取消、Esc 和关闭均不发请求。
    2. **提交已确认的设备**　弹窗打开前复制设备名和 ID，确认后用该 ID 调用原 `DELETE /v1/devices/{device_id}`，避免按刷新后的行号或选中项重新取目标。连接切换时清空旧设备列表，使打开中的确认和未完成的设备列表请求失效。确认后检查连接仍有效，请求期间禁用解绑按钮，回调结束后恢复与当前选择相符的可用状态。
    3. **处理实际结果**　仅 `{ok: true}` 提示“设备已解绑”，随后复用 `loadDevices` 刷新。`{ok: false}` 提示“本次无变更”并回读列表。请求失败或响应无效时显示实际错误。列表以服务端返回的状态为准。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 含前导零的配对码完整，倒计时归零后隐藏。② 在隔离环境选择测试设备，弹窗显示正确名称，取消或关闭后没有 DELETE 请求，设备仍可用。③ 确认后只发送一次针对该设备 ID 的 DELETE，成功刷新后已撤销设备不显示为活跃。④ 请求失败时列表保留，切换连接后旧设备的确认和迟到响应均不影响当前列表。
  - **补充意见**　现有按钮直接发送 DELETE，本步在 `cloudsettings.cpp` 的现有回调内新增确认框并复用设备接口。可以在本步完成和验收，之后继续 7.15。

- [x] Step 7.15: 小程序接入卡（Q42）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`settingCards() · 小程序接入 / AppID`
  - **目标文件**　`desktop/setting/cloudsettings.cpp`
  - **实现指南**　T1–T3、T5。卡头放读取与保存，AppID 等宽，密钥只显示遮罩，保留已有清除路径。绑定原读取、保存与清除，遮罩不回写。 前置 F。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 读到 AppID 后可完整查看。② 未修改密钥时保存不会提交遮罩值。

- [x] Step 7.16: 助手设置卡（Q43）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`settingCards() · AI 与简报 / #web`
  - **目标文件**　`desktop/setting/cloudsettings.cpp`
  - **实现指南**　T1–T3、T5。测试、读取、保存靠右，Key 只显示遮蔽状态。简报开关与时间同行，目标为每日 08:00，按实际读取值回显，联网权限仅在设置内展示。保留测试、联网权限与真实简报时间。 前置 F。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 保存 08:00 后重读仍为该时间。② 联网开关与保存配置一致。

- [x] Step 7.17: 企微通知卡（Q44）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`settingCards() · 企业微信通知 / #wxfields`
  - **目标文件**　`desktop/setting/cloudsettings.cpp`
  - **实现指南**　T1–T3、T5。主开关放卡头，关闭时弱化从属表单。凭据分行，保留测试与保存状态。沿用启用状态、回调配置、测试和保存动作。 前置 F。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 关闭时仍能操作总开关。② 重新开启保留输入和遮罩。

- [x] Step 7.18: 个人主页配置卡（Q45）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`settingCards() · 个人主页 / landing()`
  - **目标文件**　`desktop/setting/cloudsettings.cpp`
  - **实现指南**　T1–T3、T5。标题、副标题和署名分行。两类备案号并列或换行，读取保存靠右。保留 SiteConfig 的五字段和保存路径，仅对照预览排版。 前置 F。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 读取后两类号码不混淆。② 长标题仍可定位光标。

- [x] Step 7.19: 数据维护卡组（Q46）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`settingCards() · maintenance / resolveConflict()`
  - **目标文件**　`desktop/setting/cloudsettings.cpp`
  - **实现指南**　T1–T3、T5。只留“立即同步”“处理冲突”“迁移上云”三个短按钮，按此顺序横排。窄窗换行，保留说明、确认与进度区，不用 2×2 网格。保留同步、冲突选择、迁移确认与进度信号。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 三键均可见，无重新协商键。② 进入迁移后取消，不发起导入。

- [x] Step 7.20: 应用与备份（Q47）
  - **HTML Demo 参考**　[report/desktop.html](../report/desktop.html)　`settingCards() · 本机设置 / backup()`
  - **目标文件**　`desktop/setting/generalsettings.cpp`
  - **实现指南**　T1–T3、T5。托盘和自启动用灰蓝开关行。目录、完整备份、恢复和统计独立成组。保留托盘、自启、目录、备份及恢复槽。
  - **自动化检查**　Q · Desktop 增量编译，退出码为 0。
  - **人工验收标准**　① 打开目录仍定位原位置。② 取消恢复不更改文件。










