# Z.T.L 界面变量与原生映射

[桌面 D](../report/desktop.html) 对应 Qt Widgets，[手机 M](../report/miniprogram.html) 对应微信。以 [本轮批注](../report/ADJUSTMENT.md) 和实际渲染的组件为准。查找顺序为首个 `:root` → 共用控件 → 文件尾同名规则与媒体条件。只移植产品内容，排除手机外框、系统栏模拟、测试按钮及样例数据。执行入口见 [分阶段清单](UI_EXECUTION_PLAN.md)。

## T1 色板

下表自动对照两份 HTML 的根声明整理。左列是原 CSS 名，— 表示该端没有声明，不能按同名直接引用。D 的 canvas 和 M 的 desk-bg 只用于外层衬底。

| 名称 | D 深色 | M 浅色 |
|---|---|---|
| `--bg-canvas` | #0c0e12 | — |
| `--bg-sidebar` | #111318 | — |
| `--bg-window` | #14171c | — |
| `--bg-card` | #1a1e25 | #ffffff |
| `--bg-elevated` | #20252e | — |
| `--bg-input` | #13161b | — |
| `--bg-hover` | #232933 | — |
| `--border` | #262c36 | #e4e8f0 |
| `--border-strong` | #343c4a | #d3d9e4 |
| `--text-primary` | #edf0f5 | — |
| `--text-secondary` | #9ba3b0 | — |
| `--text-muted` | #636c7a | #939ca9 |
| `--c-home` | #62ace6 | #3b8ed0 |
| `--c-home-soft` | rgba(98, 172, 230, 0.14) | #edf5fc |
| `--c-home-border` | rgba(98, 172, 230, 0.42) | #bedbf4 |
| `--c-mail` | #dfa96e | #c78a47 |
| `--c-mail-soft` | rgba(223, 169, 110, 0.14) | #fdf5eb |
| `--c-mail-border` | rgba(223, 169, 110, 0.42) | #f0d6b6 |
| `--c-cal` | #dc87aa | #c9688e |
| `--c-cal-bright` | #efb3cc | — |
| `--c-cal-soft` | rgba(220, 135, 170, 0.14) | #fdf0f5 |
| `--c-cal-border` | rgba(220, 135, 170, 0.42) | #f2c4d6 |
| `--c-note` | #92c47b | #6da353 |
| `--c-note-bright` | #add998 | — |
| `--c-note-soft` | rgba(146, 196, 123, 0.14) | #f1f8ed |
| `--c-note-border` | rgba(146, 196, 123, 0.42) | #c5e0b8 |
| `--c-chat` | #5db8a6 | #3fa08e |
| `--c-chat-bright` | #7dd3c2 | — |
| `--c-chat-soft` | rgba(93, 184, 166, 0.14) | #ecf8f5 |
| `--c-chat-border` | rgba(93, 184, 166, 0.42) | #b3dfd7 |
| `--c-cloud` | #9488dc | #7669c7 |
| `--c-cloud-soft` | rgba(148, 136, 220, 0.14) | #f2f0fc |
| `--c-cloud-border` | rgba(148, 136, 220, 0.42) | — |
| `--c-app` | #7e94ab | — |
| `--c-app-soft` | rgba(126, 148, 171, 0.14) | — |
| `--success` | #7bc482 | — |
| `--success-soft` | rgba(123, 196, 130, 0.14) | — |
| `--danger` | #e06c75 | #d1535f |
| `--danger-soft` | rgba(224, 108, 117, 0.14) | #fdf0f1 |
| `--desk-bg` | — | #e7ebf2 |
| `--bg-page` | — | #f4f6fa |
| `--bg-soft` | — | #edf0f5 |
| `--text-main` | — | #181d26 |
| `--text-sub` | — | #5b6473 |

- 主色 `--a` / 柔底 `--t` 分别取 `--c-{模块}` 与其 `-soft`。Home 用 home，日历用 cal，邮件用 mail，Note 用 note，Chat 用 chat，个人云和配对用 cloud，本机设置用 app。描边用模块 `-border`，未定义时原生实现回退到 `--border-strong`。提示沿用 home，警告沿用 mail，错误用 danger，逾期仍为 cal。
- `--fg` 依次取 text-primary、text-main，`--sub` 取 text-secondary、text-sub，`--well` 取 bg-input、bg-soft。`--ok` 取 success，M 回退到 `#31896c`。次按钮 D 用 bg-elevated，M 用白底。通栏背景 D 用 bg-window，M 用 bg-page。
- `.b.hot` 为模块底、D `#10161c` 字、M `.phone-frame .hot` 覆盖为白字、透明边，`.b.flat` 透明底配 sub，`.bad` 用 danger。分段选中用柔底与模块字，边透明。邮件阅读浅纸 `.paper` 用 `#faf9f4` / `#242931`，独立于窗口主题。

## T2 字体

| HTML 锚点 | 字号 px / 字重 | 其他 |
|---|---|---|
| body 最后一次 font | 13 / 400 | 行高 1.6，两端相同 |
| .mod-title-wrap h1 / h1 | 18 / 600，21 / 600 | 前者用于桌面模块标题 |
| .set-subnav h3 / .set-nav-item | 15 / 粗体，13 / 500 | 普通 h3 为 14 |
| .b / .b.hot | 12 / 500，12 / 600 | 行高 1.45 |
| .pill / .week-ev-block | 11.5 / 常规，11.5 / 常规 | 周块时间 10.5 等宽，窄列仅起时 |
| D .clock-main / .clock-sec | 86 / 300，20 / 300 | 主时钟行高 1.05，字距 3，窗口高度 ≤720 时 70，≤570 时 56 |
| M .hero-clock | 44 / 300 | 行高 1.08，字距 1 |
| .reader | 继承正文 | 行高 2，保留换行，长串可断 |

D 的 `--font` 为 `-apple-system, BlinkMacSystemFont, "Segoe UI", "PingFang SC", "Microsoft YaHei", sans-serif`。M 将 PingFang SC 放到 Segoe UI 前。两端 `--mono` 均为 `"Cascadia Code", "JetBrains Mono", Consolas, monospace`。时钟用等宽数字，中文按系统回退。

## T3 尺寸与圆角

除 D 的 `--radius-sm/md/lg` 为 6 / 10 / 14 外，以下名称为跨端实施别名。按实际选择器取值，不把 11 或 13 强制取整到 12。单位为逻辑 px，内边距按 CSS 上右下左缩写。

- 间距阶梯 `s2 / s4 / s6 / s8 / s10 / s12 / s14 / s16 / s18 / s20 / s24 / s28 / s32`，数字就是 px。分段间隔 2，侧栏分页 4，手机行 6，磁贴内部 8，桌面行 10，纵向 stack 12。
- 细边 1，选中底线 2，主导航指示条 3，模块标题色条 4×19、角 2。圆角补充值为周块 5，品牌 8，分段槽及阅读器 9，气泡 12，手机头图 16，底部弹层上角 18，胶囊 99，圆点与今日日期 50%。

| 组件 | D | M |
|---|---|---|
| .b、输入框 | 内距 7 11，角 6 | 输入沿用 D，按钮 6 9，角 9，分段按钮最小高 32，宽 ≤380 时分段 5 6 |
| .segments / .pill | 内距 3，角 9 / 内距 2 9，角 99 | 同 D |
| .box、.tile | 内距 16，角 11 | 内距 12，角 13 |
| .entry | 13 6 | 11 3 |
| #screen .tools | 最小高 61，内距 12 24，间隔 10，宽 ≤980 时 10 14、间隔 6 | 10 0，间隔 5，宽 ≤365 时 2 并隐藏日期长标题 |
| 内容 | #screen > .stack 内距 16 24 20 | .phone-frame #screen 内距 0 13 15，Chat 下距 10 |
| .pop | 宽 min(510px,94%)，最大高 90%，内距 22，角 14 | 满宽贴底，内距 17 15 28，仅上角 18 |
| .bubble | 内距 12 15，角 12，最大宽 95%，阅读列净宽上限 760 | 同气泡，随屏收窄 |

## T4 组件与动效

- **D 外壳**　.app-sidebar 宽 204 / 64，内距 16 10 14 / 16 8 14，切换 200ms，曲线 cubic-bezier(.2,.8,.2,1)。.set-subnav 宽 196，.set-scroll 内距 20 28 32，宽 ≤980 时改为 166 和 15。导航项 .side-item 内距 9 11、间隔 11、角 8、字号 13.5/500，选中用模块柔底和主文字。标题与右侧操作贴边，中间用伸缩空间。
- **D 首页**　.glass-pill 字号 12.5，内距 7 14、间隔 8、角 99，底 rgba(21,25,31,.64)，1px 白色 8% 边，背景模糊 14。Qt 用半透明底与细边，模糊仅采样背景层。
- **日程**　.axis-col 宽 D 18 / M 14。空闲 1，忙碌 2，交叠总宽 5、两边各 1.5。上下线都收在同一节点中心。开始实心、结束空心，直径 D 9 / M 8。联动缩放 D 1.38 / M 1.3，150ms，节点不带阴影。D 区间底和边分别为 cal 的 10% 和 25%，悬停底 17%，左边 3。卡片内距 10 14、角 6。M .mp-cal-card 内距 9 11、角 11，区间底 #fff9fb。DDL 用方框，全天用虚线胶囊。
- **周月**　D 小时高 46，短块最小高 22。月格高 <63 时用符号，检查栏宽 min(28%,280px)，列距 16。M 月格高 44、角 10、间隔 3，月卡内距 10、角 12。今日圆 D 20 / M 24，选中底独立。
- **Note**　纸条、书签、秘密最小高分别 112 / 72 / 92。长按进度条高 2，450ms 线性填满。D 抽屉宽 min(350px,100%)，内距 18、间隔 14、标题输入高 36，200ms ease-out。保留网格原色，删除靠左，取消和保存靠右。
- **M 今日**　.hero-card 内距 16 16 52，边 #dde8f4，165deg 渐变从白色 35% 到 #eef6fd 100%。波浪留在底部。

## T5 阴影与反馈

| 源控件 | CSS 值 |
|---|---|
| D .brand-emblem | `inset 0 1px 0 rgba(255,255,255,.05), 0 4px 12px rgba(0,0,0,.35)` |
| D .sync-dot-live | `0 0 6px rgba(123,196,130,.6)` |
| D .clock-main 文字 | `0 8px 32px rgba(0,0,0,.45)` |
| M .hero-card | `0 4px 16px rgba(59,142,208,.08)` |
| .pop / D #veil .drawer | `0 16px 80px #0003` / `-16px 0 45px #0003` |
| .mailrow.chosen / .tile.selected | `inset 0 -2px var(--c-mail)` / `0 0 0 1px var(--a)` |

普通卡片用细边。hover 或按压只改变整块背景，正文保持 fg。无框小操作只改变文字。状态颜色与动作文字同时出现。以下行为补足 Demo 未统一定义的状态，不新增业务字段。

| 状态及来源 | 外观与绑定 |
|---|---|
| 加载中，#loadstate、busy | sub 色文本放在原操作区，沿用现有忙碌锁和加载文案。刷新保留旧值，首次读取期间不显示零条。 |
| 空数据，empty() | 白卡或深卡内居中，内容区 padding 34。区分成功为空、筛选无结果和只读限制，只展示可用入口。 |
| 禁用，button:disabled、fieldset:disabled | 不透明度 .45，停止高亮，绑定实际 disabled / setEnabled(false)，避免父子重复降透明。只读内容仍允许既有复制。 |
| 错误，.bad、#loadstate | danger 文字，成组错误可用 danger-soft 底。保留输入、旧值和已有重试路径，校验错误跟随字段，不把失败画成空态。 |

## T6 平台转换

**Web**　只在 `server/landing.py` 的样式块映射 M 浅色。示意 CSS 为 `:root { --page:#f4f6fa; --card:#fff; --line:#e4e8f0; --ink:#181d26; --sub:#5b6473 }`，复用 .wrap、article 和 footer，Python f-string 里花括号写双份。D 的 landing() 预览给出三白卡、角 12、内距 12、外距 9 0。生产页保留 760 居中栏、标题 28/600、副题 15、文章标题 18/600、正文 14.5、页脚 13、行高 1.75。预览弹窗、按钮和模拟配置不进入网页。

**微信**　以 375 逻辑 px 对应 750rpx，间距和字号乘 2，例如 13px → 26rpx，12px 卡内距 → 24rpx，1px 细线保留 px。页面根类或 page 声明变量，公共类可写 `.ui-card { padding:24rpx; border:1px solid #e4e8f0; border-radius:26rpx; background:#fff }`。组件隔离时在组件样式内引入或展开值。使用 view、text、button、scroll-view 和显式状态类，七列用等宽 flex 行。将 :hover 换成 hover-class，:has、:is、容器查询、DOM 访问和伪元素内容改为现有绑定、条件块或实体节点。保留原生导航、安全区和键盘避让。

**Qt Widgets**　布局用逻辑 px，交给系统缩放。横排、纵排、七列分别用 QHBoxLayout、QVBoxLayout、QGridLayout，flex:1 用 stretch 与 Expanding，换行用已有流式布局或按宽度重排。工具栏示例为 `setContentsMargins(24,12,24,12)` 和 `setSpacing(10)`。固定头尾放在 QScrollArea 外，分页用 QStackedWidget。QSS 用对象名或动态属性限定范围，如 `QFrame[role="card"] { background:#1a1e25; border:1px solid #262c36; border-radius:11px; }`。字体走 QFont，半像素按实际字面高度校准。QSS 不直接解释 CSS 变量、flex 或 box-shadow。外阴影用 QGraphicsDropShadowEffect 校准偏移和模糊，内边、节点、波线和选中底线用 QPainter，勿给每个列表项装阴影效果。天气继续走原生 shader，抽屉用子控件定位，缩放与过渡只改绘制属性。
