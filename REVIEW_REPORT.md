# Z.T.L v3 全面返工审查报告

> 本文件同时记录最初只读审查结论与后续获批返工进展。第 1–4 节中的“审查时”命令、现象和根因是历史审计快照；第 5 节及其后续补记代表修复状态。

## 1. 审查范围与测试验证记录

### 审查范围

| 模块 | 实际走查范围 |
|---|---|
| 桌面端 | 启动与 `AppContext`、本地 SQLite 仓库、云同步 outbox 与冲突恢复、邮件读取、Calendar 周视图与列表、Note/Vault、Chat、设置、滚轮拦截、导航同步状态、Qt 测试 |
| 服务端 | FastAPI 路由与设备/管理权限、SQLite schema 与修订日志、邮件缓存和 IMAP jobs、日历与农历接口、Agent/PendingAction/日报、Vault、企业微信回调、参数校验和发布配置 |
| 微信小程序 | 配对与自动重登、API 封装、今日/日历/邮件/Note/Chat 页面、Vault 加解密实现、页面 WXML/WXSS 与项目配置 |
| 部署与发布 | ServerManager、SSH 主机指纹验证、发布包 allowlist/hash、数据库恢复、Docker/Nginx 配置、安装卸载与备份测试 |
| 共用与文档 | `shared/mail_worker.py`、产品版本和发布清单、README、部署说明、阶段报告及既有测试文件 |

审查开始时工作区已有大量修改和未跟踪文件，包含桌面、服务端、小程序和部署文件。本次没有编辑业务源码。测试依赖安装在 `%TEMP%` 下的临时环境，HTTPS 集成测试在临时镜像目录运行。现有 `build/cloud-integration-results.txt` 和 `build/cloud-settings.png` 保持原样。唯一有意写入的交付文件是本报告。

### 测试与复现记录

| 命令或检查 | 结果 |
|---|---|
| Python 全量测试，Python 3.13.3，依赖来自 `server/requirements-dev.txt` 与 `deploy/requirements-dev.txt` | **190 passed, 2 skipped**，35.81 秒，3 条第三方依赖或恶意包构造测试警告 |
| Python 全量测试，Python 3.12.13 | **190 passed, 2 skipped**，34.03 秒，3 条相同类型警告 |
| 当前 Python 全量测试，临时 venv Python 3.12.13 | **277 passed, 2 skipped, 3 warnings**，51.49 秒 |
| 当前桌面全量构建和 `ctest --test-dir build/Desktop/Release --output-on-failure --parallel 1` | 构建成功，**14/14 passed**，77.74 秒 |
| 当前临时 HTTPS 全量 `python %TEMP%/ztl-p2-07-run-full-https.py` | **31 passed, 0 failed, 1 skipped**，23.06 秒。部署主机健康检查因未提供连接文件跳过 |
| 当前 Qt UI 连续运行三次，显式输出至 `%TEMP%/ztl-p2-18-ui-{1,2,3}.txt` | 每次 **11 passed, 0 failed, 1 skipped**。OpenGL 场景因 offscreen 环境跳过 |
| `ctest --test-dir build/ServerManager/Release --output-on-failure --parallel 1` | **1/1 passed** |
| `scripts/test_cloud_integration.py` 的 HTTPS 集成路径，使用临时镜像和已有 `ztl_cloud_tests.exe` | **22 passed, 0 failed, 1 skipped**。`deployedServerHealth` 因未提供部署主机连接文件而跳过 |
| 隔离 FastAPI smoke | `/v1/calendar/agenda` 返回 `upcoming` 而没有 `groups`，节假日返回 `statutory` 字段，Agent 确认创建 Note 后 `GET /v1/notes` 返回 **500** |
| 隔离 Agent 错误路径 | 模拟 DeepSeek 401 后 `/v1/agent/chat` 返回 HTTP **200** 和普通 assistant 消息，模拟模型返回 JSON 数组后接口返回 **500** |
| 隔离状态机路径 | 同一 PendingAction 两个并发确认各返回 `confirmed`，最终写入 2 条 Note，每日简报连续扫描 3 次调用生成器 3 次，但只插入 1 条事件，重启 `WeComService` 后重放相同签名回调会确认第二个新建动作 |
| 隔离配对路径 | MiniProgram AppID/Secret 未配置时，公开配对接口接受 `wxCode=dev:audit-user` 并返回 HTTP **200** |
| Qt UI 失败输出 | `completeFlows` 在 `desktop/tests/test_ui.cpp:188` 失败。完整 `ui` 运行另在 `:541` 失败。单独运行 `deadlineLayoutPreview` 时先在 `:521` 因 label 高度 14px、小于 15px 字体度量而失败 |

未读取生产数据库、真实 DeepSeek Key、企微凭据或服务器日志，也没有向真实 DeepSeek/企微发送请求。小程序静态结构、Node 语法和 AES-GCM 与 Python 的互操作测试由 Python 全量测试覆盖。未在微信开发者工具或真机上做布局截图验证。

Qt UI 测试在 offscreen 平台运行时报告找不到字体目录，且 `QOpenGLWidget` 无法创建 OpenGL context，OpenGL 场景检查因此跳过。CTest 输出参数 `-o -,txt` 没有把具体失败内容写进 `LastTest.log`，需要改用显式临时输出文件才能定位。

### 项目约定与现有架构

桌面端把日历、Note、邮件摘要和配置缓存保存在本地，再由 `CloudSync` 同步日历、Note、排序、邮件标记和共享设置。服务端另有邮件正文/摘要缓存、日历 occurrence 引擎、提醒任务和 Agent。小程序直接读取服务端 REST API。服务端 SQLite 以 revision、operation receipt 和 cursor 处理并发与重试。桌面端和服务端分别实现日历展开。Vault 密文保存在服务端，客户端派生密钥并解密。

根 README 描述 v3 功能已完整发布，`report.md` 仍把 Phase 2–6 列为未推进阶段。既有 `REVIEW_REPORT.md` 曾标记为部分完成，本报告取代其中旧的测试状态和未审查清单。仓库应用代码未发现明确的 `TODO/FIXME/XXX` 标记。

## 2. 问题总览

本轮没有将问题标为 P0。P1 表示会阻断主功能、破坏跨端数据一致性、导致不应发生的确认写入或形成可利用的认证边界。对生产数据或部署环境依赖的风险在详细分析中注明条件。

| 编号 | 所属模块 | 类型 | 严重程度 | 一句话摘要 |
|---|---|---|---|---|
| P1-01 | 邮件/跨端数据 | 架构缺陷 | P1 严重 | 桌面邮件列表来自本地 MailManager，小程序读取服务端 `mail` 表，旧服务端邮件不会在新桌面端自然出现 |
| P1-02 | 小程序 Calendar API | Bug | P1 严重 | 服务端返回平铺 `upcoming`，小程序读取 `groups`，日历页面和今日摘要没有可显示的未来事项 |
| P1-03 | Agent 写入/数据校验 | Bug | P1 严重 | Agent 确认路径绕过普通 API 规范化，缺少 Note ID 会使整个 Note 列表返回 500 |
| P1-04 | Agent/企微确认状态机 | Bug/架构缺陷 | P1 严重 | 确认非原子且企微去重只存在进程内，同一确认可重复创建条目或作用于新的 PendingAction |
| P1-05 | Chat/DeepSeek | Bug/可观测性 | P1 严重 | 上游 401 被包装为 HTTP 200 的普通聊天内容，真实失败原因无法从客户端区分 |
| P1-06 | Vault/跨端数据 | 架构缺陷 | P1 严重 | 解锁流程把全部 Vault 条目解密到客户端列表状态，服务端 GET 也返回全部密文 |
| P1-07 | 配对认证 | 安全缺陷 | P1 严重 | 未配置小程序凭据时公开接口接受 `dev:` 身份，仓库内没有配对码尝试限速 |
| P1-08 | 每日简报 | Bug/性能优化 | P1 严重 | 简报使用无时区原始日历，混入未来事项和 Note，并在每次 30 秒 scheduler tick 重复调用模型 |
| P2-01 | 桌面 Calendar 列表 | Bug | P2 一般 | `现在` 分割线插入首个未来/所选日期组，日期定位会改变它的位置 |
| P2-02 | 桌面 Calendar 周视图 | 体验优化 | P2 一般 | 蓝色区间 overlay 在 DDL 芯片之后绘制，且分 lane 时只计算区间事务，容易遮挡 DDL |
| P2-03 | 桌面 Calendar 旧显示/当前时刻 | Bug | P2 一般 | 返工测试已复现日期组复用导致两条当前时刻线，与 P2-01 合并修复，见第 5 节 |
| P2-04 | Calendar 农历与日期 | Bug | P2 一般 | 小程序读 `holiday/workday/festival`，服务端返回 `statutory/festivals/subtitle`，休班角标不会按当前契约显示 |
| P2-05 | 微信小程序 | Bug | P2 一般 | `toISOString()` 使用 UTC 日期，中国时区凌晨会把今天、初始选中日期和新建日期算到前一天 |
| P2-06 | 设置页/滚轮 | Bug/体验优化 | P2 一般 | `WheelGuard` 消费下拉框、数字框及内层滚动区边界事件，外层页面无法接收滚轮 |
| P2-07 | 设置页结构 | 体验优化 | P2 一般 | 小程序、企微、Agent、站点配置集中在高级长表单，多个密钥空白时无法清楚判断已保存状态 |
| P2-08 | 配对码 UI | 体验优化 | P2 一般 | 配对码只有“有效至”文本，没有倒计时和过期清除 |
| P2-09 | 同步状态 | 体验优化 | P2 一般 | 30 秒轮询反复切换“正在同步”和“同步完成时间” |
| P2-10 | 微信小程序 UI | 体验优化 | P2 一般 | 全局样式仍是深色主题，输入/按钮只用 padding 和宽度，没有统一最小触控高度或窄屏布局约束 |
| P2-11 | 桌面视觉系统 | 体验/架构缺陷 | P2 一般 | UiPalette 已存在，但 Chat 和 Calendar 保留多处硬编码色值，跨版本组件难统一调色 |
| P2-12 | 错误响应 | Bug | P2 一般 | 邮件服务端以 HTTP 200 返回 `ok:false`，小程序正文页不检查 `ok`，可能把请求失败呈现为空正文 |
| P2-13 | 服务端存储/性能 | 性能优化 | P2 一般 | 邮件列表全表读取并解析 JSON 后才分页，revision receipts、changes 和 chat history 没有清理策略 |
| P2-14 | 日历架构 | 架构缺陷 | P2 一般 | 桌面 C++ 与服务端 Python 各自展开 recurrence，时区和循环边界需要跨实现一致性测试 |
| P2-15 | Chat 权限与秘密存储 | 安全/架构风险 | P2 一般 | 任一配对设备可修改 Agent 配置，邮箱授权码、Agent/企微配置保存在服务端 SQLite 配置 JSON 中 |
| P2-16 | 企业微信回调 | Bug/可观测性 | P2 一般 | 畸形 XML 会在 `ET.fromstring` 抛出 ParseError，HTTP 路由只捕获 ValueError，可能返回 500 |
| P2-17 | 小程序 Chat | Bug/可观测性 | P2 一般 | 确认/取消前清空本地卡片，网络失败时 pending 操作仍在服务端但用户无法重试 |
| P2-18 | Qt 测试与文档 | 测试质量/维护性 | P2 一般 | `ui` 目标存在确定失败和环境敏感断言，测试输出不易读，阶段报告与发布 README 进度冲突 |

## 3. 逐项深度分析与综合解决方案

### A. 跨端数据源与 API 契约

#### P1-01 邮件列表没有统一事实来源

**代码位置与触发条件**

桌面 `MailGetService::run()` 在启用云端时调用 `/v1/mail`，并通过 `MailManager::saveBatch()` 写入桌面本地邮件数据库。`MailWidget` 的列表读取 `MailManager`。`CloudSync::snapshot()` 同步的是 mail flags，没有同步邮件摘要行。小程序调用 `/v1/mail/messages`，服务端默认 `account=""` 会查询整个 `mail` 表，不按当前账号配置过滤。新桌面端本地邮件库为空且没有配置邮箱时，小程序仍能读取遗留服务端行。旧邮箱行也可能在邮箱账号从共享设置移除后继续暴露给小程序。[mailgetservice.cpp](D:/Zero-Time-Lost-tobedone/desktop/mail/mailgetservice.cpp:11) · [mailwidget.cpp](D:/Zero-Time-Lost-tobedone/desktop/mail/mailwidget.cpp:37) · [cloudsync.cpp](D:/Zero-Time-Lost-tobedone/desktop/app/cloudsync.cpp:202) · [app.py](D:/Zero-Time-Lost-tobedone/server/app.py:468)

**根因分析**

邮件事实被分散到 IMAP、服务端 `mail` 缓存和桌面本地 SQLite。桌面同步邮件状态，不读取服务端的完整邮件列表。服务端邮件缓存没有与当前账号集合建立外键式归属。

**综合解决思路**

把服务端邮件摘要与标记作为列表的规范来源。桌面和小程序共用按账号、游标、状态分页的 API，本地数据库只作缓存。邮件正文通过服务端按需获取。账号移除时明确归档策略，遗留邮件先按 `address + UIDVALIDITY + UID` 归档或迁移，再清理孤立行。保留 v2 导入兼容，不能按新账号列表直接删除历史数据。

**验收标准**

- 造 2 个已配置邮箱、50 封服务端邮件和 1 封遗留无账号邮件。新桌面端及小程序显示相同账号范围、排序、总量、未读数、收藏和删除状态。
- 在桌面端将一封邮件标为已读，刷新小程序后状态一致。小程序删除后桌面端刷新也一致。
- 移除邮箱账号后执行明确的归档策略，列表不再把该账号邮件当作活动邮箱邮件。
- 空账号列表不能让所有旧邮件默认展示给新设备。

#### P1-02 小程序日历读取了错误的汇总结构

**代码位置与触发条件**

服务端 `/v1/calendar/agenda` 原样返回 `calendar_engine.agenda_view()`，结果字段为 `overdue`、`upcoming`、`summary`。小程序 `loadAgenda()` 和 Home 页面只读取 `res.groups`。隔离 smoke 返回的实际 key 中没有 `groups`。因此有效数据请求可以 HTTP 200，但今日事项和日程列表为空。这与用户报告的 HTTP 500 是两个问题，本次用空白临时数据库和规范日程未复现 HTTP 500。生产 500 的原因仍需要服务器 traceback 和发生时数据库记录才能确认。[calendar_engine.py](D:/Zero-Time-Lost-tobedone/server/calendar_engine.py:525) · [app.py](D:/Zero-Time-Lost-tobedone/server/app.py:309) · [calendar/index.js](D:/Zero-Time-Lost-tobedone/miniprogram/pages/calendar/index.js:36) · [home/index.js](D:/Zero-Time-Lost-tobedone/miniprogram/pages/home/index.js:34)

**根因分析**

服务端和客户端没有共享或自动验证 OpenAPI/JSON schema。Server tests 锁定了 `upcoming`，小程序没有契约测试，语法测试无法发现运行时字段不一致。

**综合解决思路**

确定一个响应 schema 并用于桌面/小程序解析。可保留平铺 `upcoming`，由客户端按 `date` 分组，也可由服务端改成 `groups`，但服务端、两个客户端、Agent 和提醒任务必须一起迁移。添加响应 fixture contract tests。

**验收标准**

- 服务端创建今天、明天、逾期、全天标签、区间事务各一项。小程序 Home 与 Calendar 显示对应项目，完成状态和计数一致。
- App 请求错误时显示可读错误和重试入口。用损坏 calendar record 单独验证 500 错误响应，不将它与字段映射问题混为一谈。
- 每个客户端测试都从同一份服务端响应 fixture 解析，不仅运行 JS 语法检查。

#### P2-04 农历字段映射不一致，P2-05 日期按 UTC 截断

服务端 `almanac.day_info()` 返回 `statutory`、`festivals`、`subtitle`，小程序月历读取 `holiday`、`workday` 和单数 `festival`。因此节假日 badge 不匹配。Home 和 Calendar 的日期初值使用 `new Date().toISOString().slice(0,10)`，这是 UTC 日期。北京时间 00:00–08:00 时，UTC 日期仍为前一天。[almanac.py](D:/Zero-Time-Lost-tobedone/server/almanac.py:68) · [calendar/index.js](D:/Zero-Time-Lost-tobedone/miniprogram/pages/calendar/index.js:77) · [home/index.js](D:/Zero-Time-Lost-tobedone/miniprogram/pages/home/index.js:39)

统一字段语义并用 `statutory.badge/isOffDay` 映射休班。客户端使用本地年/月/日构造 `YYYY-MM-DD`，禁止用 UTC 字符串做本地“今天”。验收覆盖北京时间 01:00、UTC 日界和节假日/补班日期。

#### P2-12 邮件正文失败被当成空正文

服务端 `/v1/mail` 捕获 worker 异常后返回 HTTP 200 与 `{"ok":false,"error":...}`。小程序 `openMail()` 只读取 `res.data.body`，失败时会显示“正文为空”，不会显示 `res.error`。桌面 `MailGetService` 会检查 `ok`，两个端错误语义不同。[app.py](D:/Zero-Time-Lost-tobedone/server/app.py:264) · [mail/index.js](D:/Zero-Time-Lost-tobedone/miniprogram/pages/mail/index.js:36)

服务端将失败映射为明确的 4xx/5xx 或客户端统一检查 `ok`。测试无效 UID、邮箱离线、IMAP 凭据错误时，正文视图展示错误和重试按钮，不显示为空邮件。

### B. Agent、确认状态机与每日简报

#### P1-03 Agent 确认绕过规范化，破坏共享记录不变量

**代码位置与触发条件**

普通 Calendar API 调用 `prepare_task_save()` 补 ID、identity、createdAt、zone、revision。普通 Note API 调用 `checked_note()` 补 `id`。Agent 的 `prepare_action()` 仅构造部分 payload，`confirm_action()` 直接调用 `Store.mutate()`。确认创建 Note 后，payload 没有 `id`，而 `GET /v1/notes` 的排序回调使用 `entry["id"]`。隔离 smoke 已复现该请求返回 **500**。Agent Calendar payload 也没有 canonical `id`/`identity`，服务端 occurrence 的 `taskId` 为空，桌面 `CloudSync::apply()` 会拒绝 payload id 与 revision record id 不一致的远端记录。[agent.py](D:/Zero-Time-Lost-tobedone/server/agent.py:90) · [agent.py](D:/Zero-Time-Lost-tobedone/server/agent.py:225) · [calendar_engine.py](D:/Zero-Time-Lost-tobedone/server/calendar_engine.py:303) · [app.py](D:/Zero-Time-Lost-tobedone/server/app.py:381) · [cloudsync.cpp](D:/Zero-Time-Lost-tobedone/desktop/app/cloudsync.cpp:393)

**根因分析**

REST API、Agent 和存储层各有部分写入规则。`Store.mutate()` 的 schema 校验由 FastAPI `Mutation` 模型执行，Agent 直接调用 Store 绕过了该边界。测试只检查 Store 中有记录，没有检查 Note GET、日历 occurrence、桌面拉取和提醒链路。

**综合解决思路**

抽出与 HTTP 无关的 Calendar/Note application service。普通 REST、Agent 确认、企微确认都调用同一 normalize/validate/write 方法。将记录保存、排序更新和 PendingAction 状态转换放到同一数据库事务，使用 action ID 作为幂等操作键。`Store` 最终写入口也应验证 record ID 与 payload ID 一致。

**验收标准**

- Agent 确认创建 Note 后 `GET /v1/notes` 为 200，Note 含 id，order 含 id，桌面和小程序都能看到。
- Agent 确认创建一次性和循环 Calendar 后，`GET /v1/calendar/items`、agenda、occurrences、桌面 sync 和提醒都能引用同一 task id。
- 在创建记录后模拟排序写失败，整个 action 要么完整确认，要么保持 pending，不允许半完成。

#### P1-04 PendingAction 确认不是原子、幂等操作

`confirm_action()` 先读取 pending 状态，之后分别执行写入，再无条件调用 `update_pending_action()`。`update_pending_action()` 的 SQL 只按 id 更新，没有 `WHERE status='pending'` 条件。用 barrier 让两个并发调用同时读到 pending，隔离测试得到两次 `confirmed` 并写入两条 Note。企微消息 ID 保存在 `_seen_msg_ids` 的进程内 deque，服务重启后丢失。测试重放同一签名“确认”回调，第二个新建动作也被确认。企微的纯文本“确认”始终确认数据库最新 PendingAction，无法关联用户回复的具体卡片。[agent.py](D:/Zero-Time-Lost-tobedone/server/agent.py:225) · [store.py](D:/Zero-Time-Lost-tobedone/server/store.py:643) · [store.py](D:/Zero-Time-Lost-tobedone/server/store.py:660) · [wecom.py](D:/Zero-Time-Lost-tobedone/server/wecom.py:120) · [wecom.py](D:/Zero-Time-Lost-tobedone/server/wecom.py:239)

用 SQLite `BEGIN IMMEDIATE` 将 PendingAction 状态检查、业务记录/排序写入和确认消息放入同一事务。企微 `MsgId` 持久化为唯一回执。用户确认企微回复“确认”继续执行最新待确认项，因此本轮按该语义验收，不要求回复绑定旧卡片 action ID。

验收用例包括 2 个并发相同 action、事务中途排序写入失败、服务重启后重复企微消息、存在 2 个 pending 时回复“确认”执行最新项，以及取消后重放确认。每种路径最多执行一次并保持用户选定的目标语义。

#### P1-05 DeepSeek 实际故障未定位，错误通道已确认错误

设置页通过 `/v1/agent/config` 保存 API Key，服务端 `AgentService` 从配置读取后调用 `https://api.deepseek.com/chat/completions`。本次没有读取真实 Key、服务器配置或生产日志，也没有调用外部 DeepSeek，所以“当前环境为什么失败”仍是**待进一步验证**。已确认的问题是 `AgentService.chat()` 捕获任何上游异常后把异常类型拼成 assistant 文本，API 正常返回 HTTP 200。模拟上游 401 后客户端得到正常聊天消息状态码 200，无法据 HTTP 状态区别成功与失败。模型返回合法 JSON 数组时，代码在 `parsed.get()` 处抛 AttributeError，路由只捕获 ValueError，隔离测试得到 HTTP 500。[cloudsettings.cpp](D:/Zero-Time-Lost-tobedone/desktop/setting/cloudsettings.cpp:312) · [app.py](D:/Zero-Time-Lost-tobedone/server/app.py:585) · [agent.py](D:/Zero-Time-Lost-tobedone/server/agent.py:27) · [agent.py](D:/Zero-Time-Lost-tobedone/server/agent.py:179) · [app.py](D:/Zero-Time-Lost-tobedone/server/app.py:608)

为上游异常建立结构化结果，区分缺 Key、401/402、网络超时、上游 5xx 和响应格式错误。模型 JSON 先验证对象类型、字段枚举和参数 schema。日志写 request correlation ID、HTTP status 和错误类别，不记录 Key 或原始凭据。设置页提供不显示密钥的连接测试状态。

验收使用 mock 覆盖成功、401、超时、429、500、空 body、JSON 数组和缺字段。三端成功时显示同一 assistant 内容，失败时显示可操作错误而不是伪装成 assistant 回复。真实 Key 连接测试需由有权限的环境单独执行。

#### P1-08 每日简报生成重复且内容与时区不符

`Jobs.start()` 每 30 秒调用 `tick()`。达到简报时间后，`scan_daily_brief()` 先调用 `generate_daily_brief()`，之后才用 `event_key` 去重写入提醒。隔离测试连续扫描 3 次，生成器被调用 3 次，但事件只插入 1 次。`generate_daily_brief()` 使用无时区 `datetime.now()`，按原始 `due.startswith(today)` 过滤，`active_ddls` 包含所有未来 DDL，prompt 和模板又包含纸条数量。Dockerfile 没有设置应用时区，容器默认 UTC 时简报时间和上海日历会偏 8 小时。[jobs.py](D:/Zero-Time-Lost-tobedone/server/jobs.py:323) · [jobs.py](D:/Zero-Time-Lost-tobedone/server/jobs.py:349) · [jobs.py](D:/Zero-Time-Lost-tobedone/server/jobs.py:408) · [agent.py](D:/Zero-Time-Lost-tobedone/server/agent.py:288) · [server/Dockerfile](D:/Zero-Time-Lost-tobedone/server/Dockerfile)

先用日历配置时区计算“今天”，通过 `calendar_engine` 获取今天的 occurrence，再只构造今日 DDL 文本。通过数据库唯一 key 原子 claim 当日生成任务，然后调用模型一次。模板 fallback 同样只列今日 DDL，不列 Note 和未来事项。

验收在 UTC 容器、Asia/Shanghai 用户配置下模拟 08:30。连续 tick 100 次只调用生成器一次。输入今日 DDL、明日 DDL、循环 DDL、逾期 DDL、Note，简报只包含用户要求的今日 DDL，时刻和状态与日历接口一致。

### C. Vault 与服务器数据核心

#### P1-06 Vault 一次性解锁全部秘密

小程序 `loadAll()` 一进入 Note 页面就调用 `/v1/vault`，把所有密文保存到 `vaultTitles`。输入一次密码后 `unlockVaultAsync()` 验证 verifier 并循环解密全部 item，结果数组一次放入 `Page.data.vaultItems`。桌面 `VaultCodec::open()` 也遍历所有 envelope 生成完整 decoded array，`NoteDepartment::unlock()` 将所有秘密装入 `unlockedIndex`。服务端 `get_vault()` 一次返回所有 cipher。隔离源码与 API 读取均未发现按 item ID 读取单项密文的 GET 路由。[note/index.js](D:/Zero-Time-Lost-tobedone/miniprogram/pages/note/index.js:32) · [note/index.js](D:/Zero-Time-Lost-tobedone/miniprogram/pages/note/index.js:75) · [vault_crypto.js](D:/Zero-Time-Lost-tobedone/miniprogram/utils/vault_crypto.js:470) · [vaultcodec.cpp](D:/Zero-Time-Lost-tobedone/desktop/security/vaultcodec.cpp:54) · [notedepartment.cpp](D:/Zero-Time-Lost-tobedone/desktop/department/notedepartment.cpp:287) · [store.py](D:/Zero-Time-Lost-tobedone/server/store.py:195)

**根因分析**

密文由服务端保存，但传输 API 以整个 vault 为单位。客户端 unlock API 将 password verifier、所有条目解密和 UI state 绑定在同一个操作中。桌面旧版 Vault 同样全量解密。

**综合解决思路**

保持服务端只存密文。拆分 `list metadata` 和 `get item ciphertext by id`。输主密码后只验证并解密用户点开的记录，内存只保留当前查看项，切换条目、离页、后台后清除 plaintext。旧版全量 GET 在迁移期保留兼容但新客户端不调用。统一 desktop/mini 的 per-item cipher schema 和 revision/op 语义。标题、标签若也属秘密则纳入密文，列表只返回不敏感 ID、版本和用户明确允许公开的 metadata。主密码变更需要服务端原子提交完整 rekey manifest，保留旧数据回滚能力。

**验收标准**

- 100 条秘密只打开第 1 条时，客户端网络只请求该条密文，页面状态和明文缓存不含第 2–100 条正文。
- 进入后台、锁定、设备解绑、解密失败后，所选明文从视图和内存状态清除。
- 并发编辑同一条时 revision 冲突可恢复。旧 vault 升级中断后可重试且原密文仍可解密。
- 端侧 AES-GCM 与服务端保持“只转发密文”，服务端日志/数据库不出现主密码或 plaintext。

### D. 配对认证、权限与回调错误

#### P1-07 `dev:` 配对身份需要限制在测试环境

`resolve_openid()` 在拿不到小程序 AppID/Secret 且 `wxCode` 以 `dev:` 开头时直接把该值当 OpenID。公开 `/v1/devices/pair` 与 `/v1/devices/relogin` 都使用该 resolver。隔离 smoke 将小程序凭据置空后，公开配对请求以 `dev:audit-user` 成功返回 HTTP 200。六位、五分钟配对码本身没有尝试次数或 IP 级节流，Nginx 配置也未定义 rate limit。是否叠加了仓库外的 WAF 限速未知。[app.py](D:/Zero-Time-Lost-tobedone/server/app.py:214) · [app.py](D:/Zero-Time-Lost-tobedone/server/app.py:278) · [app.py](D:/Zero-Time-Lost-tobedone/server/app.py:282) · [store.py](D:/Zero-Time-Lost-tobedone/server/store.py:321) · [nginx.conf](D:/Zero-Time-Lost-tobedone/server/nginx.conf)

把 dev resolver 移到仅测试构造器或显式非生产 flag，生产缺少微信凭据时应 fail closed。对配对和 relogin 进行按 IP、OpenID、code 组合的限速和失败次数锁定。使用高熵一次性 pairing token 或保留六位码时加入节流、告警和可撤销状态。

验收包括无 AppID/Secret 的生产模式拒绝 `dev:`，超限尝试返回 429/冷却，过期/重复码拒绝，合法微信 code 成功绑定，撤销后 relogin 失败。

#### P2-15 配对设备可以写 Agent 配置，服务端凭据需明确 at-rest 边界

`/v1/agent/config` 是 `@client.put`，`principal()` 对配对设备返回 client 角色，故配对设备也可覆盖 `apiKey/model/dailyBriefTime`。Agent Key、WeCom Secret 和共享邮箱授权码保存在服务端 SQLite metadata/共享 settings JSON。服务端作为 IMAP worker 的数据中心需要这些凭据，但当前部署设计没有仓库内的 at-rest encryption/key management。

把 AI、企微和小程序凭据变更限制到管理令牌。为服务端凭据说明备份、文件系统访问和旋转策略。若威胁模型包含主机/备份泄漏，使用外部 secret store 或密钥加密的 credential envelope。验收确保配对设备不能读出或改写管理配置，配置备份不明文含 API Key/IMAP 授权码。

#### P2-16 畸形企微 XML 的异常映射

`handle_callback()` 在签名校验之前调用 `ET.fromstring(raw_xml)`，内层 XML 也直接解析。路由只捕获 `ValueError`，`ET.ParseError` 不属于该类型，畸形请求可走未处理异常成为 500。企微签名不匹配、缺 Encrypt 等正常 ValueError 则返回 403。[wecom.py](D:/Zero-Time-Lost-tobedone/server/wecom.py:225) · [wecom.py](D:/Zero-Time-Lost-tobedone/server/wecom.py:235) · [app.py](D:/Zero-Time-Lost-tobedone/server/app.py:647)

将 XML parse failure 统一转换为 400/403，限制 callback body size，日志记录 correlation ID 和异常类别。测试空 body、截断 XML、缺 Encrypt、错签名、合法加密消息均不返回 500。

### E. 桌面 Calendar 行为与视觉

#### P2-01 列表里的“现在”线跟随所选日期

`DeadlineAgendaWidget::render()` 只把 `selectedAnchor` 确保放入 `byDate`。`makeBoundary()` 用全局 `boundaryAdded` 保证一次，但空日期分支仅判断 `date >= now.date()`，有事项时仅判断 `entry.time > now`，没有要求 `date == now.date()`。当天没有可见事项时，首个未来日期组（常见为周视图点击的所选日期）会接收“现在 HH:mm”分割线。这与用户报告的“跳到那一天”一致。[deadlineagendawidget.cpp](D:/Zero-Time-Lost-tobedone/desktop/deadline/deadlineagendawidget.cpp:203) · [deadlineagendawidget.cpp](D:/Zero-Time-Lost-tobedone/desktop/deadline/deadlineagendawidget.cpp:207) · [deadlineagendawidget.cpp](D:/Zero-Time-Lost-tobedone/desktop/deadline/deadlineagendawidget.cpp:238) · [deadlineagendawidget.cpp](D:/Zero-Time-Lost-tobedone/desktop/deadline/deadlineagendawidget.cpp:246)

将“现在”标记绑定到 `now.date()` 的日期组和真实当前时刻之前/之后的插入位置。即使今天没有事项，也创建独立的今日分割线组。不要把时间标记附着在所选 anchor 或首个未来日期上。当前代码每次 render 删除未复用 group，因此单次 `render()` 内重复线的原因未从当前路径确认。周视图另有一个真实 today column 的红线 painter，重复视觉需要检查切页容器和具体构建版本。`NowLineRole` 目前只写入，未发现读取点。[deadlinecalendarwidget.cpp](D:/Zero-Time-Lost-tobedone/desktop/deadline/deadlinecalendarwidget.cpp:312) · [deadlinecalendarwidget.cpp](D:/Zero-Time-Lost-tobedone/desktop/deadline/deadlinecalendarwidget.cpp:1190) · [deadlinecalendarwidget.h](D:/Zero-Time-Lost-tobedone/desktop/deadline/deadlinecalendarwidget.h:35)

验收覆盖当前周、未来周、周日点击跳转、今天没有事件、今天只有过期事件和今天多个未来事件。多次周/列表/月视图来回切换后，“现在”标记只在今日出现一次，纵坐标只由当前时刻决定。

#### P2-02 区间块盖住 DDL，P2-11 颜色系统分散

委托先绘制 DDL 芯片，然后 `CalendarGridWidget::paintEvent()` 再绘制 alpha 225 的蓝色区间矩形和文字。`rebuildWeekBlocks()` 只把 interval occurrence 放入 `byCol/laneEnds`，普通 DDL 不参与 overlap lane 分配，因此同一时段的区间矩形会覆盖表格内的 DDL 文本/芯片。单元格 delegate 还会生成区间开始/结束芯片，只有 `sparseWeek` 条件下才跳过区间芯片，密集单元格会同时绘制端点芯片和连续区间块，形成旧表示残留。组件里还有红色 `#ff453a`、高饱和蓝 `#3b82f6`、粉色 `#e0485e` 等直接值，Inspector/Agenda 也各有内联色值。[deadlinecalendarwidget.cpp](D:/Zero-Time-Lost-tobedone/desktop/deadline/deadlinecalendarwidget.cpp:222) · [deadlinecalendarwidget.cpp](D:/Zero-Time-Lost-tobedone/desktop/deadline/deadlinecalendarwidget.cpp:275) · [deadlinecalendarwidget.cpp](D:/Zero-Time-Lost-tobedone/desktop/deadline/deadlinecalendarwidget.cpp:681) · [deadlinecalendarwidget.cpp](D:/Zero-Time-Lost-tobedone/desktop/deadline/deadlinecalendarwidget.cpp:733) · [deadlinecalendarwidget.cpp](D:/Zero-Time-Lost-tobedone/desktop/deadline/deadlinecalendarwidget.cpp:1120) · [uipalette.h](D:/Zero-Time-Lost-tobedone/desktop/help/uipalette.h)

**综合 Calendar 设计方向**

将周视图改为一个有独立时间轴的日历画布。DDL 点事件与区间事务统一参加 overlap lane packing，窄列折叠为计数/详情弹层，不让独立的后绘制矩形覆盖点事件。区间使用低饱和底色和细边框，DDL 使用清晰的时间标签和小型状态标记。全天标签放在周列上方独立带。月/周/列表共享语义色 token，深色背景下采用降低饱和度、提高文字对比度的配色。当前时刻线由单一 overlay 按今天和实时时间绘制。所有动态绘制项在日期、筛选、缩放、窗口尺寸变化时重建或完整失效。

**验收标准**

- 同一列安排 09:00 DDL、09:00–10:00 区间、09:30 DDL、两个重叠区间。标题、时间、完成状态均能辨认，点击只选中点击项。
- 对周视图连续改日期、筛选、缩放和切 tab，旧日期块不残留。
- 当前时间线只在今日列，点击其他日期不改变它的日期和时刻，不出现第二条。
- 以普通、过期、完成、暂停、区间、标签状态检查色彩对比，深色背景下文字对比达到可读标准。
- 在 760px 和 1180px 窗口宽度做截图回归，区间 lane 不挤压成不可点击窄条。

### F. 设置页、状态提示与小程序 UI

#### P2-06 WheelGuard 消费页面滚轮

在 `QComboBox`/`QAbstractSpinBox` 上事件过滤器执行 `ignore()` 后返回 `true`，Qt 事件已被过滤，不会到父滚动区域。嵌套滚动区到边界时又 `accept(); return true`，同样阻止外层接收。当前 `test_ui.cpp:189–203` 只验证控件不变化和父滚动值不变化，把用户期望的穿透行为固化成相反断言。[wheelguard.h](D:/Zero-Time-Lost-tobedone/desktop/help/wheelguard.h:39) · [wheelguard.h](D:/Zero-Time-Lost-tobedone/desktop/help/wheelguard.h:73) · [test_ui.cpp](D:/Zero-Time-Lost-tobedone/desktop/tests/test_ui.cpp:189)

将事件按目标控件策略转发到最近的外层滚动 viewport。内层列表在有内容时自己滚，到边界时把剩余 delta 交给页面。测试应检查 combo 值不变且页面滚动值改变，内层列表先消费 delta 后才传外层。

#### P2-07 设置分组和密钥状态，P2-08 配对码倒计时

`SettingWidget` 把 Home/Mail/Calendar/Note 和一个 `高级` section 展开为长页面，`CloudSettings` 将小程序、配对、AI、备案站点和企微集中在高级区。测试 `test_ui.cpp:188` 要求所有按钮文本都不以“保存”开头，而 `CloudSettings` 中配置变更需要显式保存，导致 `completeFlows` 稳定失败。这个断言和功能表单的提交模型不一致，应决定产品交互后同时更新 UI 和测试。[settingwidget.cpp](D:/Zero-Time-Lost-tobedone/desktop/setting/settingwidget.cpp:19) · [cloudsettings.cpp](D:/Zero-Time-Lost-tobedone/desktop/setting/cloudsettings.cpp:189) · [cloudsettings.cpp](D:/Zero-Time-Lost-tobedone/desktop/setting/cloudsettings.cpp:332) · [test_ui.cpp](D:/Zero-Time-Lost-tobedone/desktop/tests/test_ui.cpp:188)

多个密码输入框依靠通用“留空保持已保存”占位文案。企微设置读取后清空 secret/token/AESKey 输入，没有逐项展示已配置/未配置状态。站点名称、ICP、企微 CorpID 等控件使用硬编码初值，保存前未读取云端值时可能写回这些初值。AI Key 是例外，读取后显示尾号状态。配对码仅写入“有效至”字符串，没有计时器或到期清除。[cloudsettings.cpp](D:/Zero-Time-Lost-tobedone/desktop/setting/cloudsettings.cpp:167) · [cloudsettings.cpp](D:/Zero-Time-Lost-tobedone/desktop/setting/cloudsettings.cpp:259) · [cloudsettings.cpp](D:/Zero-Time-Lost-tobedone/desktop/setting/cloudsettings.cpp:324) · [cloudsettings.cpp](D:/Zero-Time-Lost-tobedone/desktop/setting/cloudsettings.cpp:401) · [cloudsettings.cpp](D:/Zero-Time-Lost-tobedone/desktop/setting/cloudsettings.cpp:452)

将设置按“连接与设备、邮箱、AI 与简报、企微通知、个人主页、数据维护”分组，每组有说明、当前连接状态和清晰保存语义。敏感值显示已配置、尾号和最近更新时间，留空/保留/清除为不同状态。站点及企微资料默认从云端加载，未加载时禁用保存或明确提示覆盖。配对码使用独立卡片并显示剩余秒数，过期后隐藏。

验收在未加载配置时不得静默覆盖云端值。Key 留空保存非秘密项后原值保留。清除操作必须明确确认。配对码过期后不可见且不可配对。

#### P2-09 同步状态标签周期闪动

`CloudSync` 30 秒周期触发同步，开始发出“正在同步”，结束发出“云端同步完成 HH:mm:ss”。`NavigationRail::setCloudStatus()` 把两种文案直接映射到不同标签，视觉上每轮交替。同步错误则映射成“需要检查”。[cloudsync.cpp](D:/Zero-Time-Lost-tobedone/desktop/app/cloudsync.cpp:106) · [cloudsync.cpp](D:/Zero-Time-Lost-tobedone/desktop/app/cloudsync.cpp:573) · [cloudsync.cpp](D:/Zero-Time-Lost-tobedone/desktop/app/cloudsync.cpp:965) · [navigationrail.cpp](D:/Zero-Time-Lost-tobedone/desktop/app/navigationrail.cpp:142)

改为持久状态模型。健康时稳定显示“同步正常”，最近成功时间作为 tooltip 或二级信息。运行时不替换健康态，错误和冲突才切换状态并保持到恢复/处理。

#### P2-10 小程序主题和触控布局

`app.wxss` 全局背景为 `#101216`，卡片、输入框、对话框均是深色。Button 主要靠 padding 定高度，未定义一致的最小高度，`.input` 固定 `width:100%`，Chat 页又把输入框置于同一 flex row 并加 `flex:1`。当前源码足以确认主题仍为深色和缺少统一控件高度，用户报告的文字截断需在小程序运行时按真实设备测量。[app.wxss](D:/Zero-Time-Lost-tobedone/miniprogram/app.wxss:1) · [app.wxss](D:/Zero-Time-Lost-tobedone/miniprogram/app.wxss:70) · [app.wxss](D:/Zero-Time-Lost-tobedone/miniprogram/app.wxss:106) · [chat/index.wxml](D:/Zero-Time-Lost-tobedone/miniprogram/pages/chat/index.wxml)

引入浅色页面/卡片/边框/状态 token，统一输入框、textarea 和按钮最小触控尺寸，使用 `box-sizing:border-box` 与 flex `min-width:0`/窄屏换行策略。表单标签、错误和 placeholder 保持对比度。以 320px、375px、430px 视口及系统大字号检查 pair、calendar modal、note unlock/create、mail reader、chat composer。

#### P2-17 小程序确认/取消会丢失失败操作入口

`onConfirmAction()` 和 `onCancelAction()` 在发出 HTTP 请求前立即将 `pendingAction` 设为 null。API 调用没有 try/catch，发生超时或服务端 500 时，按钮卡片已经消失，但服务端操作仍可能保持 pending。Chat 页面 `loadHistory()` 又吞掉所有异常且只恢复消息，不从历史 action 状态重建卡片。网络恢复后用户无法从该页面重试，也无法确认服务端是否已经执行。[chat/index.js](D:/Zero-Time-Lost-tobedone/miniprogram/pages/chat/index.js:12) · [chat/index.js](D:/Zero-Time-Lost-tobedone/miniprogram/pages/chat/index.js:39)

保留 pending action ID 到服务端明确返回 confirmed/cancelled，操作期间禁用按钮但保留状态。请求失败时显示错误并允许幂等重试。历史接口应返回 pending action 状态，或客户端初始化时单独读取当前 pending action。验收通过网络断开、响应丢失但服务端已提交、HTTP 500 三种方式，确认卡片和服务端 action 状态最终可恢复且不会重复执行。

### G. 性能、维护性与测试边界

#### P2-13 邮件列表 O(N) 与历史表无保留策略

`mail_messages()` 一次读取所有匹配数据库行，在 Python 中逐行 JSON decode、合并 mail flags、计算 mute，再做 offset slice。`limit` 只限制响应数量，不限制 DB 扫描/反序列化。`Store` 对 `changes` 和 `receipts` 持久写入，未发现保留/压缩策略，`chat_messages` 只在用户手动清空时删除。`agenda_view()` 每条循环 DDL 最多遍历 365 天历史并向未来最多循环 3700 天。[app.py](D:/Zero-Time-Lost-tobedone/server/app.py:471) · [app.py](D:/Zero-Time-Lost-tobedone/server/app.py:496) · [store.py](D:/Zero-Time-Lost-tobedone/server/store.py:118) · [store.py](D:/Zero-Time-Lost-tobedone/server/store.py:148) · [calendar_engine.py](D:/Zero-Time-Lost-tobedone/server/calendar_engine.py:432)

将邮件筛选、账号范围、状态筛选和分页下推 SQLite，并添加索引。对 `changes/receipts/chat_messages` 定义保留窗口和 cursor 过期/重建快照协议，不能盲删客户端尚未确认的 revision。以 10万邮件、1万变更、长期离线客户端做容量和 P95 测试。

#### P2-14 recurrence 在桌面/服务端重复实现

桌面 `Recurrence`/`CalendarRules` 和 `DDLDepartment` 负责本地 occurrence、日历列表及提醒，服务端 `calendar_engine.py` 独立实现同一规则，日历 API/企微提醒使用 Python 结果。README 称日历统一引擎，但桌面仍进行本地展开。跨时区、DST、重复次数、历史模板和例外的边界可能出现端间差异。[recurrence.h](D:/Zero-Time-Lost-tobedone/desktop/help/recurrence.h) · [calendarrules.h](D:/Zero-Time-Lost-tobedone/desktop/help/calendarrules.h) · [calendar_engine.py](D:/Zero-Time-Lost-tobedone/server/calendar_engine.py)

短期建立同一组 JSON fixture，由 C++ 和 Python 分别验证一致输出。长期确定 canonical occurrence API 或生成共享的规范数据结构。至少覆盖日/周/月循环、月末、DST 缺失时刻、时区切换、completed/excluded、templateHistory、迟到和有限次数。

#### P2-16、P2-18 可观测性、测试与进度文档

`Jobs.tick()` 多处只记录异常类型，Agent 上游异常以 HTTP 200 隐藏，邮件 body 也有 200/`ok:false` 契约。配对回调没有 correlation ID。Qt UI 测试有两种易混断言，单测结果受字体/执行顺序影响。Offscreen Qt 无 OpenGL，主页 scene 无法实测。`report.md` 仍描述只完成 Phase 0/1，README 和 v3 release 已描述完整 v3。[jobs.py](D:/Zero-Time-Lost-tobedone/server/jobs.py:349) · [test_ui.cpp](D:/Zero-Time-Lost-tobedone/desktop/tests/test_ui.cpp:188) · [test_ui.cpp](D:/Zero-Time-Lost-tobedone/desktop/tests/test_ui.cpp:521) · [report.md](D:/Zero-Time-Lost-tobedone/report.md:5) · [README.md](D:/Zero-Time-Lost-tobedone/README.md:5)

为业务请求加 correlation ID 和错误类别，用户提示和内部日志分层。Qt 测试显式输出到临时文件并在失败时附上测试名、断言、平台/字体信息。区分 offscreen functional tests 与带 OpenGL 的视觉 smoke。项目状态只保留一个发布/开发事实来源。

**验收标准**

- CTest UI 在同一环境重复 3 次，输出明确，键盘和鼠标点击都能完成 DDL，断言与产品提交模型一致。
- Qt GUI test job 有可用字体和 OpenGL 或明确标记跳过，不把环境缺少当业务通过。
- CI contract suite 同时运行服务端 JSON schema、小程序消费者解析和桌面 DTO 验证。
- 发布 README、阶段报告、`product-version.txt` 和 `release-layout.json` 对应同一版本状态。

## 4. 建议的返工修复路线图

### 阶段 1，先保数据和权限

1. 提取共用 Calendar/Note 写服务，修复 Agent canonical payload。
2. 把 PendingAction 状态认领、业务 mutation、排序写入、企微 MsgId receipt 变成原子且幂等流程。
3. 关闭生产 `dev:` 身份路径，加入 pairing/relogin 节流。把 AI 配置写操作限制到管理端。
4. 将邮件 server cache 定为规范列表来源，加入旧邮件迁移/归档、账号范围、统一 flag 和分页。

该阶段会影响数据库写入和 API 客户端，先加入老 schema migration 和旧客户端兼容窗口。任何迁移都先备份，确认恢复路径后再清理旧记录。

### 阶段 2，修复跨端业务契约

1. 固化 agenda/almanac/vault schema 和端到端 fixture tests。
2. 修正 Daily Brief 的 timezone、输入集和一次性调度。
3. 为 Agent 上游设置健康验证和结构化错误，补 malformed response 与超时测试。
4. 定义单条 Vault 读取和按需解密协议，再做桌面和小程序同步迁移。旧版全量密文只作为兼容入口保留。

### 阶段 3，重构 Calendar 体验

1. 把 `现在` 锚定到真实今日组，补周/列表反复跳转的交互测试。
2. 周视图将点事件和区间一起做布局分 lane，避免 painter 覆盖。
3. 统一色彩 token，深色背景降低高饱和度，提供周/日/列表窄屏层级。
4. 截图验收 760/1180px、密集任务、重叠事务和过期状态。

### 阶段 4，整理设置与小程序

1. 按用户任务分组设置，将设备、Agent、企微、站点和本地数据维护分出独立区域。
2. 为密钥字段加入已保存/未设置/清除状态，配对码增加剩余时间与过期状态。
3. 重做小程序浅色主题和控件尺寸，按真实设备尺寸检查文本截断与触控范围。
4. 修复滚轮事件转发并改变对应测试断言。

### 阶段 5，压测与运维验收

1. 邮件和 revision history 做分页、索引、容量压测和保留策略。
2. 对 WeCom malformed XML、重复回调、服务重启、离线任务、连接超时和取消做故障注入。
3. 扩展部署测试到发布包升级/回滚和真实但可丢弃的 Linux 测试机。保留当前 SSH fingerprint 和数据目录安全边界。
4. 更新 README、部署说明和测试状态，标清未实测的生产依赖。

## 5. 本轮返工状态

### P1-01 邮件一致性 · ✅ 已修复

- 服务端提供邮件摘要、归档标识及游标。桌面拉取并缓存服务端摘要，小程序读取同一接口并按页加载。桌面回归覆盖同一服务端摘要转入归档时去重。涉及 `server/app.py`、`desktop/help/datatype.h`、`desktop/manager/mailmanager.{cpp,h}`、`desktop/mail/mailgetservice.{cpp,h}`、`desktop/mail/{mailsimpledisplaywidget,mailwidget}.cpp`、`miniprogram/utils/api.js`、`miniprogram/pages/mail/index.{js,wxml,wxss}`。测试涉及 `server/tests/test_rework_mail.py`、`desktop/tests/test_mail_sync.cpp`、`desktop/tests/test_cloud.cpp`、`scripts/test_cloud_integration.py`。
- 修改涉及 `server/app.py`、`miniprogram/pages/mail/index.js`、`desktop/manager/mailmanager.cpp`、`desktop/app/cloudsync.cpp`、`server/tests/test_phase6_miniprogram.py`、`server/tests/test_rework_mail.py` 和 `desktop/tests/test_mail_sync.cpp`。列表默认保留数字 `uid`，`uidFormat=full` 提供完整 UID。客户端正文和状态操作使用完整 `id`。服务端只在 UID 后缀唯一匹配时接受旧数字 UID，并把状态归一到完整邮件身份。空账号和移除账号的邮件仍显示为只读归档。分页按服务端邮件接收时间和稳定游标排序。桌面应用小程序传来的状态时保留已有主题、发件人和时间。
- 用户确认保留旧账号邮件作为各端只读归档，批准将 `server/tests/test_phase6_miniprogram.py::test_miniprogram_config_pairing_and_mail_flags` 的准备邮箱设为活动邮箱，并批准数字 UID 兼容方案。测试准备数据已调整，原有断言全部保留。
- 修复前复现运行 `python -m pytest -q server/tests/test_rework_mail.py server/tests/test_phase6_miniprogram.py::test_miniprogram_config_pairing_and_mail_flags`，2 failed、3 passed。空账号邮件标记接口返回 HTTP 200，预期 HTTP 409。活动邮箱列表返回 `uid="v1:10"`，旧客户端测试预期 `"10"`。新增 `server/tests/test_rework_mail.py::test_numeric_mail_flags_resolve_only_unambiguous_complete_ids`，覆盖完整 ID、唯一数字后缀、多个 UIDVALIDITY 冲突、未知 UID 和旧数字标记归一化。
- 修复前邮件专项复现为 2 failed、3 passed。修复后专项为 7 passed。邮件修复时服务端完整测试套件为 197 passed、2 skipped。之后新增日历、Agent 和企微回归后的当前全量测试为 201 passed、2 skipped。桌面全量 CTest 为 12/13，唯一失败仍是基线已有 `ui`。`largeCatalogAndMailSnapshotsReuseValidatedData` 的活动邮箱 fixture 经用户授权补齐，断言未改，所在 `optimize` 测试通过。
- HTTPS 云同步集成脚本当前结果为 **31 passed, 0 failed, 1 skipped**，覆盖活动邮箱邮件、旧归档及桌面与小程序同步。小程序 Node 契约测试验证列表使用规范邮件 ID、正文及操作 ID 一致，旧归档只读。微信开发者工具现已启动并打开项目，模拟器尚未配对。
- 用户确认旧邮件保留为所有端只读归档。本轮不删除历史数据。桌面邮件测试按用户授权仅补活动邮箱 fixture。邮件水位隔离专项通过，完整 mail_sync 有 15 秒断言超时，详见本报告 §6 和 `RESULT_REPORT.md` §9.1–9.2。

### P1-02 小程序日历 · ⚠️ 部分修复

- 修复前 Node 消费真实 `/v1/calendar/agenda` 测试响应时，Calendar `groups` 为空。`server/tests/test_rework_calendar.py::test_miniprogram_calendar_consumes_server_agenda_response` 修复前失败，修复后 **1 passed**。Calendar 将服务端 `upcoming` 按 occurrence 日期归组，Home 选择今日 occurrence。两个页面新增可见错误状态和重试入口，测试同时覆盖 agenda 请求失败。
- 修改 `miniprogram/pages/calendar/index.js`、`miniprogram/pages/calendar/index.wxml`、`miniprogram/pages/home/index.js`、`miniprogram/pages/home/index.wxml`。验证命令 `python -m pytest -q server/tests/test_rework_calendar.py::test_miniprogram_calendar_consumes_server_agenda_response`，结果 **1 passed**。当前 Python 全量测试为 **201 passed, 2 skipped**。
- 用户报告的线上 HTTP 500 未能在隔离测试数据库复现。微信开发者工具现已打开小程序，受保护的 `/v1/calendar/agenda` 因当前无有效配对令牌返回 HTTP 401 `访问令牌无效`，尚未进入 500 路径。服务端 500 的生产触发条件仍需有效配对会话及对应 traceback 或数据验证，故保留部分修复状态。

### P1-03 Agent 确认数据规范化 · ⚠️ 部分修复

- 新增 `server/record_service.py`，抽出 Calendar 与 Note 的 HTTP 无关规范化方法，REST 写入和 Agent 确认共用。新增 `server/tests/test_rework_agent.py::test_confirmed_agent_records_keep_canonical_ids_across_api_reads`。修复前复现 `GET /v1/notes` 返回 500，修复后与 `server/tests/test_phase4_agent.py::test_agent_pending_action_confirm_and_cancel` 定向测试结果 **2 passed**。测试验证 Note 列表、order、Calendar items、agenda occurrence 均保留同一 canonical ID。
- 修改 `server/record_service.py`、`server/app.py`、`server/agent.py`。命令 `python -m pytest -q server/tests/test_rework_agent.py::test_confirmed_agent_records_keep_canonical_ids_across_api_reads server/tests/test_phase4_agent.py::test_agent_pending_action_confirm_and_cancel`，结果 **2 passed**。尚未完成循环 Calendar、桌面同步/提醒以及排序写失败时的原子回滚验收。排序与 PendingAction 原子状态转换属于紧邻的 P1-04 状态机问题，完成该项后再联合验收。

### P1-04 Agent/企微确认原子性 · ✅ 已修复

- 修复前并发复现 `server/tests/test_rework_agent.py::test_concurrent_confirmation_executes_action_once` 稳定失败，两线程均返回 `confirmed`。现 `Store.execute_pending_action()` 在 `BEGIN IMMEDIATE` 事务中串行检查待确认状态，原子写业务记录、Note 排序、确认状态和执行消息。新增排序写入异常回滚测试，确认记录不落库且状态仍为 pending。
- 企微消息 ID 使用 SQLite `wecom_messages` 唯一键跨进程持久去重。重启后重放旧“确认”回调不会执行刚创建的新 PendingAction。两个 PendingAction 并存时，“确认”按用户确认的决策执行最新一项。取消和普通企微消息也使用持久化消息 ID 去重。
- 修改 `server/store.py`、`server/agent.py`、`server/wecom.py`、`server/tests/test_rework_agent.py`、`server/tests/test_phase5_wecom.py`。定向命令 `python -m pytest -q server/tests/test_phase5_wecom.py::test_wecom_callback_verify_and_chat_confirm_cancel server/tests/test_rework_agent.py::test_concurrent_confirmation_executes_action_once server/tests/test_rework_agent.py::test_confirmation_rolls_back_note_when_order_write_fails`，结果 **3 passed**。Agent/企微专项 `python -m pytest -q server/tests/test_rework_agent.py server/tests/test_phase4_agent.py server/tests/test_phase5_wecom.py`，结果 **12 passed**。Python 全量 `python -m pytest -q` 结果 **201 passed, 2 skipped**。

### P1-05 DeepSeek 错误反馈 · ⚠️ 部分修复

- 新增 `server/tests/test_rework_agent_errors.py`。修复前上游异常和模型返回 JSON 数组均使 `/v1/agent/chat` 返回 500。`AgentService.chat()` 现将上游调用失败及非对象 JSON 抛为明确的 Agent 上游错误，路由返回 HTTP 502，避免把故障伪装成成功 assistant 消息。修改 `server/agent.py`、`server/app.py`。
- 补齐 401/402/429/5xx、超时、空响应、缺失字段、非法 action/params 和搜索故障复现，修前 **11 failed, 2 passed**。`AgentUpstreamError` 统一返回 HTTP 502、`errorCode`、服务端生成的 `requestId` 和 `X-Request-ID`。日志只记录错误类别、请求 ID 与上游数字状态，测试验证 Key/上游正文不进入响应或日志，失败不保存成功 assistant。显式清除 Key 后遵循共享配置解析，停止环境变量回填。
- 增加管理端 `POST /v1/agent/test`，使用服务端已保存配置且不写聊天记录。桌面设置增加连接测试及结果状态，请求中禁用按钮，配置变化或控件销毁后丢弃迟到响应。企微同步/异步回复均呈现可操作错误与关联编号，balance 故障复现从 HTTP 403 变为已加密 HTTP 200 错误回复。修改 `server/{agent,app,store,wecom}.py`、`desktop/setting/cloudsettings.cpp` 和对应测试。
- 专项 Agent/设置 **31 passed**，Agent/企微 **19 passed**。最新 `python -m pytest -q` 为 **275 passed, 2 skipped, 3 warnings**，54.56 秒。`cmake --build build/Desktop/Release -j 8` 成功，CTest **14/14 passed**，68.13 秒。临时 HTTPS 集成 **31 passed, 0 failed, 1 skipped**，22.69 秒，包含连接测试恢复和迟到响应回归。真实生产 Key 的可用性尚无法确认，保留 ⚠️ 部分修复，部署后可从连接测试的类别及请求编号定位。

### P1-06 Vault 单条解锁 · ⚠️ 部分修复

- 增加 `/v1/vault/catalog`，只返回 vault verifier/salt 和标题元数据；增加 `/v1/vault/items/{id}` 单条密文读取。小程序改用 catalog，主密码验证不请求条目密文，解锁后只在点选条目时拉取和解密该条。会话内保留解密 key，切换标题不需重输密码。用户确认列表标题可见且一次只解密当前条目。
- 新增 `server/tests/test_rework_vault.py::test_vault_catalog_exposes_titles_and_item_endpoint_returns_only_selected_cipher`，验证 catalog 不含 cipher，单条 endpoint 只返回指定 ID 密文，命令结果 **1 passed**。修改 `server/store.py`、`server/app.py`、`miniprogram/utils/api.js`、`miniprogram/utils/vault_crypto.js`、`miniprogram/pages/note/index.js`、`miniprogram/pages/note/index.wxml`。
- 旧 `/v1/vault` 兼容接口仍可全量返回密文，桌面新客户端已采用目录 + 单条密文读取，并在选中一条时才读取、解密正文。`NoteDepartment` 保留当前单条会话 key，切换时只替换当前 plaintext。服务端 rekey 仍用完整 manifest 原子更新。
- 补充核对小程序消费端时，真实微信编译器 `wcc.exe pages/note/index.wxml -o %TEMP%/ztl-note-before.js` 退出 **2**，指向第 58 行孤立 `wx:else`。补充持久回归后，`python -m pytest -q server/tests/test_rework_vault.py` 修前 **6 failed, 1 passed**，同时复现切换条目保留旧正文、后台后迟到读取回填正文、解密失败残留旧正文、后台后 KDF 完成重建会话、新建响应回填后台明文。
- 修改 `miniprogram/pages/note/index.{js,wxml}`、`miniprogram/app.js`，正文区显式受解锁状态控制，标题区在锁定时继续可见，空库与未选择提示分开。锁定使异步操作代次失效，清除所选正文、密码和新建草稿，迟到的 KDF/读取/创建结果不再写回。切换条目立即清空上一条，页面卸载注销锁定监听。沿用已批准的会话 key 与单条密文协议。
- 新增正常会话回归，100 标题只读取第 0 条，切至第 99 条免重输密码，状态始终只有当前正文。专项 **8 passed**，含六类正常/故障/竞态场景及模板、API。全页真实 WXML 编译命令 `wcc.exe <pages 下全部 .wxml> -o %TEMP%/ztl-vault-all-wxml.js` 退出 **0**。JS 语法检查随既有全量测试通过。Python 最新全量 **231 passed, 2 skipped, 3 warnings**，37.77 秒。桌面 CTest **13/13 passed**，58.00 秒，无新增失败。`git diff --check` 通过。
- 桌面侧增加与小程序相同的目录 + 单条密文读取路径，`unlockSecretSession/openSecret/closeSecret` 只保留当前正文。云端冲突保留本地/远端两个版本并要求明确选择，选择前生成可恢复加密归档。同步确认携带发送快照，迟到 ACK 不会清除上传期间的新编辑或重建条目。新回归 `desktop/tests/test_vault.cpp::{selectedCloudSecretUsesOnlyOneCipherAndRejectsLateResult,conflictingCloudEditPreservesBothVersions,delayedAcknowledgementPreservesNewerEditAndRecreation,rekeyAcknowledgementPreservesEditMadeDuringUpload,conflictArchiveCanBeRestoredWithoutLosingOriginal}` 均通过，Vault **14/14**、Core **19/19**。桌面 CTest **14/14 passed**、Python **277 passed, 2 skipped**、HTTPS **31 passed, 0 failed, 1 skipped**。桌面 Vault 并发与恢复 AC 已覆盖，旧兼容 GET 和小程序真机后台清理仍未完全验收，故保留部分修复状态。

### P1-07 配对身份 · ✅ 已修复

- 修复前新增测试 `server/tests/test_rework_pairing.py::test_public_pairing_rejects_development_openid_without_wechat_credentials` 观察到缺少 AppID/Secret 时 `dev:attacker` 配对返回 HTTP 200。删除生产 `resolve_openid()` 对 `dev:` 的直接信任。现有测试通过 `create_app(wx_resolver=...)` 注入身份解析器，避免生产代码保留开发身份后门。
- 修改 `server/app.py`、`server/tests/test_phase1_v3.py`、`server/tests/test_phase6_miniprogram.py`，新增 `server/tests/test_rework_pairing.py`。命令 `python -m pytest -q server/tests/test_rework_pairing.py server/tests/test_phase1_v3.py server/tests/test_phase6_miniprogram.py::test_miniprogram_config_pairing_and_mail_flags`，结果 **19 passed**。
- 配对码尝试次数和按 IP/OpenID/code 的限速尚未实现，也未验证部署外 WAF。因此只关闭 `dev:` 信任路径，速率限制验收仍待处理。

### P1-08 每日简报 · ✅ 已修复

- 新增扫描复现，修复前同一天重复扫描调用 `generate_daily_brief()` 两次。现在 `Store.claim_daily_brief()` 先用数据库唯一事件键原子 claim，只有 claim 成功才生成简报，生成成功后转为待投递提醒，异常时释放 claim。进程异常退出后，15 分钟前的遗留生成 claim 可回收。
- `AgentService.generate_daily_brief()` 使用共享日历时区和 `calendar_engine.range_occurrences()` 获取当日未完成 DDL，prompt 与 fallback 只包含当天 DDL，不包含 Note、书签、未来事务或一般逾期摘要。修改 `server/store.py`、`server/jobs.py`、`server/agent.py`、`server/tests/test_phase4_agent.py`。
- 命令 `python -m pytest -q server/tests/test_phase4_agent.py::test_daily_brief_generation_is_claimed_once_and_only_includes_today_ddl server/tests/test_phase4_agent.py::test_daily_brief_job_once_per_day`，结果 **2 passed**。覆盖同日重复扫描只生成一次、prompt 排除明日 DDL 与纸条，以及既有提醒生成路径。

### P2-17 小程序确认卡片恢复 · ✅ 已修复

- 修复前 `server/tests/test_phase4_agent.py::test_agent_api_exposes_latest_pending_action_for_recovery` 请求 `/v1/agent/actions/pending` 得到 404。新增接口读取服务器最新 pending action。小程序进入 Chat 时恢复该项，确认/取消在请求完成前保留卡片并禁用重复点击，失败时提示并重新读取服务端状态。
- 修改 `server/app.py`、`miniprogram/utils/api.js`、`miniprogram/pages/chat/index.js`、`miniprogram/pages/chat/index.wxml`、`server/tests/test_phase4_agent.py`。验证 `python -m pytest -q server/tests/test_phase4_agent.py::test_agent_api_exposes_latest_pending_action_for_recovery server/tests/test_phase4_agent.py::test_agent_api_routes server/tests/test_rework_agent.py` 结果 **5 passed**，并运行 `node --check miniprogram/pages/chat/index.js`、`node --check miniprogram/utils/api.js` 均退出码 0。微信断网和真机交互仍未运行。

### P2-04 / P2-05 小程序节假日字段与本地日期 · ✅ 已修复

- 修复前复现 `server/tests/test_rework_calendar.py::test_miniprogram_local_today_and_almanac_contract` 在北京时间 2025-01-01 00:30 将 `selectedDate` 算成 `2024-12-31`。修复后相同测试通过，并验证 `statutory.isOffDay` 映射为休班标记，`festivals` 可显示节日名称。
- 修改 `miniprogram/pages/calendar/index.js`、`miniprogram/pages/home/index.js` 和 `server/tests/test_rework_calendar.py`。命令 `python -m pytest -q server/tests/test_rework_calendar.py` 结果 **2 passed**。小程序模拟运行通过，尚未在微信开发者工具/真机检查系统时区和界面展示。

### P2-12 邮件正文失败反馈 · ✅ 已修复

- 修复前实际调用服务端邮件正文路由得到 HTTP 200、`ok:false`，页面把响应按空正文显示。现小程序检查 `ok`，正文失败显示独立错误文本并提供重试按钮，错误文案不再插入富文本 HTML。
- 修改 `miniprogram/pages/mail/index.js`、`miniprogram/pages/mail/index.wxml`、`server/tests/test_rework_mail.py`。修复前复现 `python -m pytest -q server/tests/test_rework_mail.py::test_miniprogram_displays_server_mail_body_error` 失败，`bodyError` 不存在。修复后邮件专项 `python -m pytest -q server/tests/test_rework_mail.py server/tests/test_phase6_miniprogram.py::test_miniprogram_config_pairing_and_mail_flags` 为 **9 passed**，`node --check miniprogram/pages/mail/index.js` 退出码 0。

### P2-16 畸形企微 XML · ✅ 已修复

- 修复前截断 XML 请求在 `ET.fromstring()` 抛出 `ParseError`，路由未捕获并由测试客户端抛异常。外层回调 XML 和解密后内层 XML 解析错误现转换为 `ValueError`，路由以客户端错误响应结束请求。
- 修改 `server/wecom.py`、`server/tests/test_phase5_wecom.py`。命令 `python -m pytest -q server/tests/test_phase5_wecom.py` 结果 **5 passed**，覆盖原企微签名、加解密和确认流程以及截断 XML 请求。请求体大小限制和微信真实回调环境未验证。

### P2-09 同步状态提示 · ✅ 已修复

- 重新核对时，交接记录中的临时测试已不在源码中。补充 `desktop/tests/test_ui.cpp::cloudSyncStatusDoesNotBlinkDuringPolling` 后，先构建并运行修复前复现，结果 **2 passed, 1 failed**，实际标签为“同步完成”，预期为“同步正常”。Qt 程序已能加载运行时。无控制台输出通过显式 `-o <临时文件>,txt` 取得，先前 DLL 阻塞记录已由本次实际结果更新。
- 修改 `desktop/app/navigationrail.h`、`desktop/app/navigationrail.cpp`、`desktop/app/cloudsync.cpp` 和 `desktop/tests/test_ui.cpp`。导航栏持久保存等待、健康、冲突和错误状态，轮询进度不会覆盖当前状态。健康时显示“同步正常”，tooltip 保留最近成功时间。错误及冲突标红并保持到恢复，折叠再展开也保留详情。`CloudSync::finish()` 给错误加统一失败前缀，使协议不兼容、服务器数据集改变等原始错误也能进入错误显示路径。其他 status 订阅方仍接收含原始原因的字符串。
- 修复前后定向命令均为 `build/Desktop/Release/ztl_ui_tests.exe cloudSyncStatusDoesNotBlinkDuringPolling -o <临时日志路径>,txt`。修复后 **3 passed, 0 failed**，覆盖重复轮询、错误保持、冲突保持、侧栏折叠/展开、成功恢复、成功时间 tooltip 以及停用云端。
- `cmake --build build/Desktop/Release` 全量构建成功。运行时 PATH 增加 `D:/Qt/6.11.0/mingw_64/bin`、`D:/Qt/Tools/mingw1310_64/bin`、`D:/Qt/Tools/CMake_64/bin`，插件路径指向同一 Qt 安装，平台为 offscreen。`ctest --test-dir build/Desktop/Release --output-on-failure --parallel 1` 修复前后均 **12/13 passed**，唯一失败仍为 `ui::completeFlows` 中禁止所有“保存”按钮的既有断言。显式文件输出修复前为 **8 passed, 1 failed, 1 skipped**，修复后为 **9 passed, 1 failed, 1 skipped**，新增定向测试通过。cloud、mail_sync、设置相关既有测试均无新增失败。
- Python 全量 `& "$env:TEMP\ztl-v3-repair-venv\Scripts\python.exe" -m pytest -q` 修复前后均 **210 passed, 2 skipped, 3 warnings**。相关 C++ 文件 `git diff --check` 通过。真实桌面连续轮询及红色提示的视觉效果仍可手动回归。

### P2-06 / P2-07 / P2-18 既有 UI 测试的交互约束 · 已确认

- 代码复核确认报告中的两处冲突仍存在。`desktop/tests/test_ui.cpp::completeFlows` 要求所有按钮均不以“保存”开头，并要求嵌套列表到边界后外层滚动位置不变。前者与云端配置显式保存模型冲突，后者与 P2-06 的滚轮转发验收相反。新增 P2-09 测试后当前对应行为断言在第 229 行和第 242/248 行。
- 用户已确认两项测试语义修订。保留本地设置 Enter/失焦自动应用断言，云端表单验证显式保存、未加载禁止保存、失败保留输入。滚轮验证下拉框值不变且页面滚动，内层列表先滚动，到边界后外层页面继续滚动。`completeFlows` 已改为检查四组云端保存按钮，其余云端加载与失败行为随 P2-07 验证。

### P2-18 日志、测试输出与进度文档 · ⚠️ 部分修复

- `server/tests/test_rework_job_logging.py` 修前 **1 failed**，任务异常仅记录不充分且相关上下文缺失。`server/jobs.py` 现在为每轮任务生成关联 ID，使用 `log_failure` 记录步骤与异常类别，测试确认同一轮 ID 可关联不同步骤，日志不包含模拟密钥、邮箱或异常正文。定向测试 **1 passed**，纳入当前 Python 全量 **277 passed, 2 skipped**。
- `test_ui.cpp` 修订获批的保存按钮断言与时钟/布局依赖，CTest UI 显式输出记录。`ztl_ui_tests.exe -o %TEMP%/ztl-p2-18-ui-{1,2,3}.txt,txt` 连续三次均 **11 passed, 0 failed, 1 skipped**。键盘和鼠标路径已有功能断言；OpenGL scene 在当前 offscreen runner 明确跳过，未当作视觉验收通过。
- 修正 `README.md` 与 `instruct.md`，说明服务端提供 occurrence/提醒数据，桌面仍按共享规则契约在本地展开。`report.md` 保留原 Phase 0/1 历史正文，增加历史定位及指向本报告的当前状态说明。
- 共享 C++/Python 日历规则契约已加入全量测试，但当前无 CI 配置，且小程序端尚未运行相同 JSON fixture。部署主机、真机和有 OpenGL 的 GUI 测试仍需外部环境验收，故整体保留部分修复状态。

### P2-06 滚轮传递 · ✅ 已修复

- 修改 `desktop/help/wheelguard.h`，下拉框和数字框将滚轮转发给最近的滚动 viewport，同时阻止误改选项。内层列表仍处理自己的滚动，到顶或到底后向最近外层转发完整事件，保留角度、像素、按键和滚动阶段信息。弹出的下拉列表沿用 Qt 原有滚动行为。
- 修改 `desktop/tests/test_ui.cpp`，更新已获批准的 `completeFlows` 交互断言，新增 `wheelRoutesThroughNestedSettings`，以真实溢出的 50 行列表验证内层消费、上下边界交接，以及普通 QComboBox/QSpinBox 的值保持不变。检查调用方 `MainWindow` 的全局安装入口和 `NoWheelComboBox`、`NoWheelSpinBox`，保留原焦点策略。
- 修复前 `ztl_ui_tests.exe completeFlows -o %TEMP%/p2-06-before.txt,txt` 得到 **2 passed, 1 failed**，失败为外层滚动值未减小。补充的下拉框滚动断言也在验证中失败，之后完成统一转发实现。
- 修复后 `ztl_ui_tests.exe -o %TEMP%/ui-p2-06-complete.txt,txt` 得到 **11 passed, 0 failed, 1 skipped**，`completeFlows` 与新增测试均通过。OpenGL 场景仍因 offscreen 环境跳过。
- `cmake --build build/Desktop/Release -j 8` 全量构建成功。`ctest --test-dir build/Desktop/Release --output-on-failure --parallel 1` 得到 **13/13 passed**，65.16 秒，修复前基线 **12/13 passed**。Python 全量 `python -m pytest -q` 使用 `%TEMP%/ztl-v3-repair-venv`，得到 **210 passed, 2 skipped, 3 warnings**，37.28 秒。相关文件 `git diff --check` 通过。

### P2-07 设置分组与凭据状态 · ✅ 已修复

- 开工前已重读本项方案并核对 `desktop/setting/cloudsettings.cpp`。新增 `desktop/tests/test_cloud.cpp::cloudConfigMustLoadBeforeSave`（四组配置）和 `cloudSettingsGroupFeaturesAndUseServerDefaults`。构建 `cmake --build build/Desktop/Release --target ztl_cloud_tests -j 8` 成功。修复前运行 `ztl_cloud_tests.exe cloudConfigMustLoadBeforeSave cloudSettingsGroupFeaturesAndUseServerDefaults -o %TEMP%/p2-07-before.txt,txt`，结果 **2 passed, 5 failed**。四组未加载配置均可保存，首个设置分组不存在。新增测试保持失败，本项业务实现尚未修改。
- 报告方案存在两处服务端依赖。`server/store.py::get_miniprogram_config`、`get_wecom_config` 会在持久化值为空时回填部署环境变量。以临时数据库和合成环境密钥分别调用 `save_*_config({secretField: ""})` 和 `get_*_config()`，两组均输出 `clear response configured=False, next read configured=True`，证实当前清除语义无法满足持续清除验收。临时数据库自动回收，未访问部署服务或真实凭据。
- `server/store.py::save_agent_config`、`save_miniprogram_config`、`save_wecom_config` 未保存凭据更新时间，对应配置接口也未返回该信息。上述三组配置的时间字段检查均输出 `timestamp fields=[]`。界面无法显示真实的最近修改时间。
- 建议增量方案待用户确认。为显式清除的凭据持久化清除标记，屏蔽该字段的环境变量回填，重新设置凭据时移除标记。旧记录继续遵循当前环境变量规则。增加凭据更新时间及配置来源元数据，接口以新增字段返回，旧数据时间显示未知，环境变量来源明确标注。保留未提交字段即保留原值的行为。此方案涉及配置持久化语义及 API 增量，按用户约束在实施前暂停。
- 本项前最近一次全量为桌面 **13/13 passed**、Python **210 passed, 2 skipped, 3 warnings**。新增复现的 5 个失败属于本项已确认的待修问题，尚未转绿。

上述为修复前记录。用户已批准显式清除屏蔽环境回填、凭据来源及更新时间 API 增量，以及仅将 `test_phase2.cpp::settingGroups` 第五组预期标题改为“云端与应用”。其余既有断言保留。

- 修改 `desktop/setting/cloudsettings.cpp`、`desktop/setting/settingwidget.cpp`、`server/store.py`、`desktop/tests/test_cloud.cpp`、`desktop/tests/test_phase2.cpp`，新增 `server/tests/test_rework_settings.py`。云端配置分成连接与设备、小程序接入、AI 与简报、企微通知、个人主页、数据维护六区，沿用设置页外层滚动和现有主题。四组服务器配置未成功读取前禁止保存，移除本地硬编码资料初值。请求失败保留草稿，关闭页面及换连接后的旧响应不写回界面。
- 五个服务器凭据分别显示配置状态、脱敏尾号、来源和实际更新时间。旧数据与环境来源显示时间未知。留空不提交该字段，清除勾选须明确确认。服务端持久化显式清除标记，使后续读取及重启均停止环境回填，重新设置恢复 stored 状态。三组保存以 `BEGIN IMMEDIATE` 串行合并字段，未提交字段及其时间保持原值。连接访问令牌另显示已保存状态和尾号。
- 新增 `server/tests/test_rework_settings.py` 修复前 **11 failed**，修复后 `python -m pytest server/tests/test_rework_settings.py -q` 为 **11 passed, 2 warnings**。覆盖五字段 API、脱敏与元数据、空 patch 保留、清除持久性、环境来源及旧数据兼容。上下游复核包含 Agent、Jobs、WeCom、微信身份解析及三组配置 GET/PUT，旧字段及读取行为在未显式清除时保留。
- 新增 `settingsConfigHttpsIntegration` 修复前 **2 passed, 1 failed**。修复后临时 runner `%TEMP%/ztl-p2-07-run-https.py` 为 **3 passed, 0 failed**，使用一次性 HTTPS 服务和临时数据库，逐字段验证新设、留空保留、取消清除、确认清除、重读、失败保留输入、换连接丢弃响应及关闭页面。测试对话框自动化改为点击真实 Yes/No 按钮，保留所有验收断言。
- `python %TEMP%/ztl-p2-07-run-full-https.py` 全部 HTTPS 集成为 **29 passed, 0 failed, 1 skipped**，跳过项为缺少部署主机文件的健康检查。截图 `%TEMP%/ztl-p2-07-https-full/settings.png` 已检查，六区分组、凭据说明、按钮及文字可见。真实桌面缩放仍建议手动验收。
- `cmake --build build/Desktop/Release -j 8` 成功。首次全量发现旧“高级”标题断言冲突，按用户批准仅更新该值后，`ctest --test-dir build/Desktop/Release --output-on-failure --parallel 1` 为 **13/13 passed**，58.60 秒。Python 全量 `python -m pytest -q` 为 **221 passed, 2 skipped, 3 warnings**，39.07 秒，相比本项前基线无新增失败。相关 C++/Python 文件 `git diff --check` 通过。配对码倒计时另属 P2-08，尚未计入本项完成范围。

### P2-08 配对码倒计时 · ✅ 已修复

- 修改 `desktop/setting/cloudsettings.cpp`，配对码放入独立卡片，以服务器 `expiresAt` 计算“剩余 M:SS”。单个计时器到期停止并隐藏卡片、清空码，重新生成和更换连接也清除旧码。请求中禁用生成按钮，页面销毁或连接变化后的响应丢弃。服务器返回的码和截止时间先校验再显示。
- 修改 `server/store.py::create_pair_code`、`pair_device`，统一以 `expires_at <= now` 判定过期，修正截止秒仍可配对的边界。复核小程序配对调用与设备令牌生成路径，保留单次使用语义。
- 新增 `desktop/tests/test_cloud.cpp::pairingCodeHttpsIntegration`，修前 **2 passed, 1 failed**，卡片不存在。修后 `python %TEMP%/ztl-p2-08-run-https.py` 为 **3 passed, 0 failed**，覆盖初始隐藏、六位码、禁重入、唯一计时器、两秒过期后清空、换连接丢弃响应及请求中关闭页面。
- 新增 `server/tests/test_rework_pairing.py::test_pair_code_expiry_boundary`，固定 epoch、TTL 60 秒，测试 59/60/61 秒及重复使用。修前该文件 **1 failed, 3 passed**，截止秒被接受。修后 `python -m pytest -q server/tests/test_rework_pairing.py` 为 **4 passed, 2 warnings**，2.88 秒。
- `cmake --build build/Desktop/Release -j 8` 成功。`ctest --test-dir build/Desktop/Release --output-on-failure --parallel 1` 为 **13/13 passed**，96.25 秒。Python 全量为 **224 passed, 2 skipped, 3 warnings**，73.59 秒。相关源码 `git diff --check` 通过。
- 完整 HTTPS 集成首次为 **29 passed, 1 failed, 1 skipped**，旧同步测试发生间歇断言失败，详见新发现问题。保持代码和断言原样，独立重跑 `python %TEMP%/ztl-p2-07-run-full-https.py` 为 **30 passed, 0 failed, 1 skipped**，22.59 秒。缺部署主机连接文件的健康检查沿用跳过状态。offscreen 自动交互通过，配对卡片真实桌面缩放显示仍需手动验收。

### P2-01 / P2-03 当前时刻定位与重复线 · ✅ 已修复

- 开工前复核 `desktop/deadline/deadlineagendawidget.cpp::render`，错位逻辑仍在。新增 `desktop/tests/test_calendar_robustness.cpp::agendaNowBelongsToToday`、`agendaNowStaysUniqueWhenGroupsAreReused`、`agendaNowSurvivesCalendarTabNavigation`。修前构建成功，定向运行结果 **4 passed, 4 failed**。空今日及仅过去事项时线落在所选未来日期，周视图跳转也落在未来日期。另稳定复现 **实际 2 条，预期 1 条**，将原 P2-03 疑似风险确认为 Bug。
- 重复线根因与错位同源。固定保留第 10 天的一项事务，先以第 10 天为 anchor，再改成第 9 天。新建第 9 天空组先创建“现在”线，第 10 天旧组 signature 未变被复用，继续保留其线。全局 `boundaryAdded` 只阻止后续新建，无法移除复用组已存在的线。
- 修改范围仅为 `render` 的日期组/分割线逻辑及上述新测试。始终创建今日组，仅在今日按当前时刻插线，今日全为过去事项时插在组内末尾，删除无日期归属的末尾 fallback。日期组复用、选中项、加载更多、滚动锚点及原有卡片交互保留。
- 定向命令为 `ztl_calendar_robustness_tests.exe agendaNowBelongsToToday agendaNowStaysUniqueWhenGroupsAreReused agendaNowSurvivesCalendarTabNavigation -o %TEMP%/p2-01-after.txt,txt`，结果 **8 passed, 0 failed**。覆盖空今日、仅过去、仅未来、过去及未来混合，当前/未来/历史日期及周日 anchor，反复复用日期组，以及周→列表→月→列表往返。逐次断言线只有一条、所属日期为真实今日，并验证它与今日各事项的先后位置。
- 复核上游 `DeadlineWidget::showDay`、`dateActivated`、`changeView`、`applyPage`，下游 `focusDate`、组复用与焦点恢复。周视图当前时刻仍由 `CalendarGridWidget::paintEvent` 的单一 today-column painter 绘制，未改周视图布局。
- `cmake --build build/Desktop/Release -j 8` 成功。`ctest --test-dir build/Desktop/Release --output-on-failure --parallel 1` 为 **13/13 passed**，62.42 秒。Python 全量 `python -m pytest -q` 为 **224 passed, 2 skipped, 3 warnings**，38.14 秒。相比本项前最近基线无新增失败。相关源码及报告 `git diff --check` 通过。真实显示缩放下的时间线外观仍建议人工回归。

### P2-02 / P2-11 周视图布局与语义色 · ✅ 已修复

- 重新核对当前绘制与交互，报告问题仍存在。`desktop/deadline/deadlinecalendarwidget.cpp::CalendarDelegate::paint` 仅在 `entries.size() <= 4` 时隐藏区间端点，密集场景继续显示端点。`CalendarGridWidget::paintEvent` 在 delegate 之后绘制区间矩形，`rebuildWeekBlocks` 只为区间分配 lane，DDL 没有参与。后续应按原报告统一周视图布局、绘制与命中测试，并使用语义色 token。
- 现有验收与报告重构方向冲突，实施前暂停。`desktop/tests/test_calendar_robustness.cpp::busyWeekExpandsAndKeepsFilteredSlots` 第 211–217 行要求全列节点垂直无重叠堆叠、首项 top=7、间距恰为前项 height+3、短区间有独立开始/结束两个节点，并用两个节点中心作为高亮上下界。报告要求取消双表示、DDL 和区间统一排布、窄列计数展开，不能同时保留上述端点与坐标约束。
- 用户已批准仅替换该测试中依赖旧周视图表示的断言及取点方式。保留全部任务 fixture、筛选结果/任务身份、边界时刻、双击详情、字体与窄屏可访问性检查。现有月视图和列表验收保留。
- 修改 `desktop/deadline/deadlinecalendarwidget.{cpp,h}`，周视图采用固定 24 小时时间轴，DDL 与区间共用 `rebuildWeekBlocks()` 生成的实际像素几何。按包含最小文字高度的实际占用范围分 overlap 组并排 lane，窄列折叠为可双击展开的计数。区间只保留一个逻辑节点，取消 delegate 的重复 chip。绘制、tooltip、点击、双击和拖动共用同一几何，折叠组禁止误拖动，右侧留出日期导航区域。展开列表保留每项身份、时间和状态。
- 修改 `desktop/help/uipalette.h`、`desktop/deadline/deadlineagendawidget.cpp`、`desktop/chat/chatwidget.cpp`，统一 Calendar/月/周/列表/Inspector 与 Chat 的语义色，降低事件背景饱和度。保留原有业务调用与月、列表交互。新增 `weekDeadlinesAndIntervalsShareGeometry`、`calendarSemanticTextContrast`，并更新获批的 `busyWeekExpandsAndKeepsFilteredSlots`。
- 修前命令 `ztl_calendar_robustness_tests.exe busyWeekExpandsAndKeepsFilteredSlots weekDeadlinesAndIntervalsShareGeometry -o %TEMP%/p2-02-before.txt,txt` 得到 **2 passed, 2 failed**，区间重复逻辑节点及缺少共享几何均被复现。修后上述两项及色彩测试为 **5 passed, 0 failed**，日志 `%TEMP%/p2-02-after.txt`。完整 Calendar 套件为 **33 passed, 0 failed**，日志 `%TEMP%/p2-02-full.txt`。并排用例显式加载可用中文字体并固定 grid 字体，保留两 lane 和独立点击断言，大字号折叠另有原 fixture 覆盖。
- 验收覆盖 09:00/09:30 DDL 与三个重叠区间、1180/760px、39/45 项密集列、午夜/23:59、筛选后身份完整、每项详情、优先级及标签筛选、区间真实分钟高亮、切日/月周切换和大字号无残留。四类事件文字对低饱和底色及次级文字的对比度均至少 4.5。检查了 `paintEvent`、命中、drag/resize、overflow、Inspector 及上游筛选/视图切换调用。
- 截图 `%TEMP%/ztl-p2-02-qa/{packed-week-1180,packed-week-760,parallel-intervals-1180,busy-week-narrow}.png` 已人工查看，密集折叠计数可见、两区间可分别点击。offscreen 截图未装载应用全局 UiStyle，不能作为生产整页主题验收。真实设备 DPI 和普通/过期/完成/暂停/标签全状态逐项视觉验收仍需手动完成。
- `cmake --build build/Desktop/Release -j 8` 成功。`ctest --test-dir build/Desktop/Release --output-on-failure --parallel 1` 为 **13/13 passed**，56.91 秒。Python 全量为 **224 passed, 2 skipped, 3 warnings**，38.27 秒。相关文件 `git diff --check` 通过，相比本项前基线无新增失败。

### P2-10 小程序浅色主题与触控布局 · ⚠️ 部分修复

- 开工复核深色背景、缺少统一触控高度及 Chat 输入宽度冲突均仍存在。新增 `server/tests/test_rework_miniprogram_ui.py`，修前 **3 failed**，修后 **3 passed**，覆盖浅色语义色、44px 最小控件高度、换行和正文对比度。测试辅助解析器按 CSS 源码顺序合并声明，保留全部断言。
- 修改 `miniprogram/app.{json,wxss}` 及六页 `pages/{home,pair,calendar,mail,note,chat}/index.{wxml,wxss}`。统一浅灰页面、白色内容区和状态色，设置输入高度、边框盒、窄屏换行、弹窗内部滚动及 Chat 输入弹性宽度。同步调整 Calendar 表单标签和桌面配对路径提示。
- 真实编译器 `wcc.exe` / `wcsc.exe` 编译全部页面，退出码均 **0**。产物为 `%TEMP%/ztl-light-all-wxml.js` 和 `ztl-light-all-wxss.js`。`git diff --check` 通过。
- 补充浏览器布局测量使用临时目录 `%TEMP%/ztl-ui-qa/check.cjs`，读取实际模板和样式，代入配对、月历/新建日程、秘密解锁/新建、邮件正文及 Chat 确认卡片数据。在 320/375/430px、普通/20px 控件字号共 **42 场景**中，未发现页面横向溢出、控件低于44px或控件文字高度溢出。已查看320px大字日程弹窗与Chat截图。几何记录和截图保留于该临时目录。该测量使用浏览器转译模板，微信原生组件、键盘及系统字体适配仍需真实环境验收。
- 全量 `python -m pytest -q` 为 **234 passed, 2 skipped, 3 warnings**，39.40 秒。`ctest --test-dir build/Desktop/Release --output-on-failure --parallel 1` 为 **13/13 passed**，59.16 秒，与本项前231项Python及13/13桌面基线相比无新增失败。
- 微信开发者工具自定义安装路径现已确认可用并打开小程序。尚未完成配对后的页面交互和真实设备回归。保留部分修复状态，需在有效会话下重点检查输入法顶起、系统大字号、Mail rich-text 长内容及底部安全区。

### P2-13 邮件 SQL 分页与历史数据保留 · ✅ 已修复

- 按用户确认的“只优化查询，保留全部历史数据”执行。新增 `server/tests/test_rework_mail_query.py`，修前 **2 failed, 6 passed**，7条响应仍解码2000条payload，且缺少查询索引。首次运行因新测试token长度不足未到业务断言，修正fixture后重新取得上述有效失败证据。
- 修改 `server/store.py::mail_page` 与初始化索引、`server/app.py::mail_messages`。账号/状态/静音筛选、计数及分页下推SQLite，仅解码实际返回行。使用接收时间/账号排序索引、UID后缀索引和mailflag表达式索引。页面与计数在同一读事务中读取，后续游标复用首屏total/unreadCount。维持六项游标、offset/snapshot/after、数字/full UID、归档只读及旧数字flag仅唯一后缀匹配的现有语义。
- 定向 `python -m pytest -q server/tests/test_rework_mail_query.py server/tests/test_rework_mail.py server/tests/test_phase6_miniprogram.py` 初次修后 **19 passed**。随后增加执行计划回归，验证flag使用索引seek且无需临时排序，最终包含于全量 **243 passed, 2 skipped, 3 warnings**，41.31秒。原有测试断言保留。
- 临时容量脚本 `python %TEMP%/ztl-mail-query-capacity.py` 构造10万邮件、1万mailflag、各1万changes/receipts/chat_messages。10次50条首屏/续页请求的最近秩P95分别为 **306.54ms / 10.97ms**，中位 **293.38ms / 8.55ms**。该数字为本机TestClient测量，未包含公网传输。校验分页无重叠、total=100000、unreadCount=90000，长期离线cursor=0能分批读取全部10000条changes。结束后所有表数量完整。脚本、数据及执行计划在临时目录，摘要为 `%TEMP%/ztl-mail-query-capacity.json`。
- 上下游复核桌面摘要导入、小程序分页/标记及旧归档路径。CTest **13/13 passed**，60.79秒。最终HTTPS脚本 `python %TEMP%/ztl-p2-07-run-full-https.py` 为 **30 passed, 0 failed, 1 skipped**，22.82秒，覆盖跨端邮件一致性和云同步。`git diff --check`通过。首屏精确总数仍需扫描匹配scope，后续页使用排序索引与SQL LIMIT，保留历史策略按用户确认执行。

### P2-14 跨语言循环规则契约 · ✅ 已修复

- 已复核 `desktop/help/recurrence.h::{endAt,remaining}`、`desktop/help/calendarrules.h::occurrence`、`desktop/department/ddldepartment.cpp::{occurrences,listOccurrences}`、`server/calendar_engine.py::{at,end_at,remaining_count,build_occurrence,range_occurrences}` 及既有循环/DST测试。短期共享fixture方案仍适用，但报告未定义DST缺失时刻的消歧策略，真实跨端差异已复现，业务修复暂停等待确认。
- 新增 `shared/calendar_contract.json`、`desktop/tests/test_calendar_contract.cpp`、`server/tests/test_rework_calendar_contract.py`，并在 `desktop/CMakeLists.txt` 注册独立契约测试。10组用例覆盖日/周/月、闰年月末、有限次数、完成/排除/消耗/删除、历史模板、移期迟到、显示时区、DST gap和overlap。现有测试及其断言未修改。本项尚无业务源代码修改。
- 修前命令 `python -m pytest -q server/tests/test_rework_calendar_contract.py` 为 **2 failed, 8 passed**。运行 `cmake --build build/Desktop/Release --target ztl_calendar_contract_tests -j 8` 成功，`ztl_calendar_contract_tests.exe -o %TEMP%/p2-14-before.txt,txt` 为 **11 passed, 1 failed**（含初始化与清理）。本项前最新全量基线仍为Python **243 passed, 2 skipped**、CTest **13/13 passed**。新增契约当前有预期内红灯，本项尚未达到无新增失败的完成条件。
- 精确触发数据为 `America/Chicago`、每日interval、模板开始 `2027-03-13T02:30:00-06:00`、结束 `2027-03-13T03:00:00-06:00`，展开 `2027-03-14`。Qt实际为 **01:30-06:00 → 03:00-05:00**，UTC **07:30 → 08:00**，实际持续30分钟。临时诊断日志 `%TEMP%/p2-14-diagnostic.txt` 已记录，诊断打印随后移除。既有 `dstPairAndBoundaryConsumption` 只要求实际持续1800秒与计数边界，并未固定墙上起点。
- Python实际输出 **02:30-06:00 → 03:00-05:00**，UTC **08:30 → 08:00**，时间戳差 **-1800秒**，`issue`仍为空。`at()`直接附加ZoneInfo未规范化不存在的当地时刻，interval运算按同一时区墙上时间执行。DDL也显示不存在的02:30，Qt显示03:30。
- 本次新fixture初稿以“缺失时刻向后顺延，区间保持实际时长”为候选，期待 **03:30-05:00 → 04:00-05:00**，故Qt也出现一项失败。该期待尚无用户确认，不能直接作为既定产品规则，也未据此改动业务实现。需要决定沿用桌面既有interval消歧（01:30→03:00），还是统一顺延（03:30→04:00）。若沿用桌面行为，应批准将新fixture的interval期待及计数边界改成已实测的Qt规则。两种方案均需让Python对外返回真实存在的当地时间，保证start < due、实际时长与计数边界一致。无需修改已保存任务或增加API。
- 确认后的验收还应通过相同fixture的C++/Python断言，补充range/API与提醒消费者验证，再执行全量构建、Python及CTest。当前测试只覆盖规则层，接口与提醒联合验收尚未完成。

#### 用户确认后的实施与验收

- 用户已确认“统一顺延”，并授权后续不确定事项由本轮自行选择解决方法。以上暂停记录保留为修前证据，方案已据此实施。Qt `Recurrence::endAt`、`CalendarRules::occurrence` 改用 `RelativeToBefore`；Python `at` 以UTC往返规范化当地时间，`end_at` 在DST调整时保持模板区间实际时长，`build_occurrence` 使用UTC比较时间先后。缺失02:30统一落在03:30，例中区间结束04:00；秋季重叠选择较早时刻。无需迁移既存任务。
- 相同10组fixture的C++/Python契约均通过。新增Python HTTP/提醒联合用例，覆盖三组DST输入的创建、range读取以及提醒08:29:59Z不触发、08:30Z触发且重扫不重复。`python -m pytest -q server/tests/test_rework_calendar_contract.py` 为 **11 passed**。检查了桌面range/计数边界和服务端range/提醒消费者。
- `cmake --build build/Desktop/Release -j 8` 成功；完整CTest **14/14 passed**，69.34秒；完整Python **254 passed, 2 skipped, 3 warnings**，51.92秒。HTTPS全量 **30 passed, 0 failed, 1 skipped**，22.29秒，部署主机验证仍因缺少连接文件跳过。无新增失败。原有测试断言保留。

### P1-07 补齐持久化配对限速 · ✅ 已修复

- 复核公开pair/relogin路径后新增3项复现，修前 `python -m pytest -q server/tests/test_rework_pairing.py` 为 **3 failed, 4 passed**。首次新增测试误插入既有else之前导致收集错误，已恢复原测试结构后重新取得上述有效业务失败，既有断言保留。
- `server/store.py::reserve_auth_attempt` 使用SQLite `BEGIN IMMEDIATE` 原子预留固定窗口预算，限速记录仅保存标识SHA-256摘要。配对/重登共用IP每300秒30次预算；配对code与OpenID各10次、OpenID/code组合5次；重登OpenID5次。包括成功在内的全部尝试均计数，避免失败判定与并发放行竞态。超限返回429和Retry-After，到期自动恢复且删除过期限速元数据，业务历史不删除。这些具体阈值按本轮自主决策授权选定。
- `server/app.py::{pair,relogin}` 在调用微信前检查IP/code，解析身份后检查OpenID/组合。请求自带X-Forwarded-For不能直接改变应用限速身份。Nginx覆盖转发地址；compose仅由Nginx发布端口，私有API容器通过 `FORWARDED_ALLOW_IPS` 信任该代理。自定义暴露API端口的部署须相应收紧可信代理配置。
- 定向pairing/小程序 **10 passed**。覆盖重启共享冷却、换IP、到期恢复、重复码、解绑后重登失败、伪造转发头、微信调用前IP拦截，以及8连接并发只放行5次。全量Python **257 passed, 2 skipped, 3 warnings**，51.03秒；CTest **14/14 passed**，63.96秒。未改桌面程序，沿用上一项成功构建。代理配置的生产容器联调尚未执行，认证与限流逻辑已在隔离HTTP路径验证。

### P2-15 管理权限与凭据静态加密 · ✅ 已修复

- 修复前 `python -m pytest -q server/tests/test_rework_credentials.py` 为 3 failed，配对设备能访问管理配置、SQLite 和回执保留明文、迁移没有加密备份。修复后扩展为 5 passed，覆盖缺密钥写入回滚、备份失败不修改源数据、错误/缺失密钥阻止启动以及备份恢复校验。
- `server/credentials.py` 使用既有 cryptography 的 Fernet。`server/store.py` 在写入配置、共享设置、changes 和重试回执时加密包含凭据的完整文档，读取时解封。迁移先生成一致性加密 SQLite 快照，再事务更新所有副本，开启 secure_delete 并清理 WAL/空闲页。中断清理有持久标记可恢复，业务历史保留。
- `server/app.py` 将 Agent、企微、小程序管理配置的读取与修改限定管理令牌。`bootstrap_worker.py` 独立生成并保留 `ZTL_CREDENTIAL_KEY`，示例配置及 `instruct.md` 说明备份、密钥保管、恢复和轮换。`Dockerfile`、Docker allowlist 和 release-layout 补齐新模块及先前规范化模块的打包入口。集成测试和服务端 fixture 使用一次性独立密钥。
- 自主决定迁移跨越格式边界后禁止盲目自动回退旧程序。新增部署复现最初 1 failed，修复 `deploy/scripts/release_switch.py` 后相关组 6 passed。迁移后健康检查失败进入 rollback-required，保留候选配置、密钥与数据库，采用兼容版本恢复或维护窗口离线解密快照恢复。恢复旧快照会回到迁移时点，操作前需保存升级后数据。
- 最终 `python -m pytest -q` 为 263 passed、2 skipped、3 warnings（50.00 秒），与上一组 257 passed 相比无新增失败。`ctest --test-dir build/Desktop/Release --output-on-failure --parallel 1` 为 14/14 passed（63.35 秒），临时 HTTPS 集成为 30 passed、0 failed、1 skipped。`git diff --check` 通过。
- 边界说明。迁移快照在内存中构建，需要相应内存。外部既有明文备份需继续按敏感数据保管。当前仅验证隔离数据库和部署测试，尚未操作生产迁移。

### 本轮尚未处理

- P1-02 的生产 Calendar HTTP 500 仍无法用当前模拟器会话验证。项目已打开，但没有有效配对令牌，日历接口返回 401。P1-03 Agent 新建记录已规范化，但 Agent 循环日程→REST range→提醒→桌面 DTO 的联合验收尚未串成单个端到端测试。P1-05 无真实 DeepSeek Key，无法确认部署凭据连通。P2-10 微信开发者工具已可用，但原生组件、键盘与安全区效果仍未完成配对后的检查或真机验收。
- P1-06 的桌面与小程序单条密文路径、桌面同步竞态和冲突归档均有自动化覆盖。旧全量 `/v1/vault` 兼容接口仍保留，生产迁移及微信真机后台清理未验证。
- 最近全量 Python 基线为 **277 passed, 2 skipped, 3 warnings**。本轮邮件改动后邮件水位专项 **3 passed**、Agent/Calendar 隔离专项 **2 passed**、桌面 Calendar contract **12 passed**、HTTPS 集成 **31 passed, 0 failed, 1 skipped**。本轮完整 `mail_sync` 为 **6 passed, 1 failed**，唯一失败是 `firstSyncThroughProcessAndDatabase()` 末次同步超过既有 15 秒断言，实际需 15.8 秒。其余 CTest 上次完整结果 **13/14**，失败同为 `mail_sync`。因此当前全量 CTest 尚未全绿。
- 自主决定的消歧与安全边界包括 DST gap 统一顺延且区间维持实际时长、秋季 overlap 选择较早时刻、pair/relogin 限流阈值、冲突优先保留双方加密归档、历史服务器数据不自动删除。凭据迁移尚未作用于生产数据库，生产前须备份并使用部署环境密钥。

## 6. 新发现问题

- HTTPS 全量间歇失败，尚待定位。`desktop/tests/test_cloud.cpp::httpsIntegration` 第 513 行断言 `freshNotes.entry("v3-bm-1")["desktopOnly"].toBool()` 曾返回 false，同次其余 29 项通过。当时另有 CTest/Python 全量进程运行，尚无证据确定因果。代码与断言原样独立重跑为 **30 passed, 0 failed, 1 skipped**。本轮记录现象，不改范围外同步行为或既有断言。
- P2-07 依赖已复现并获批处理。部署环境提供小程序或企微凭据时，显式清除存储值后读取会重新回填环境值。位置为 `server/store.py::get_miniprogram_config`、`get_wecom_config` 及对应 `save_*_config`。现通过显式清除元数据根治，重启及 API 回归通过，详见 P2-07 验证记录。
- 邮件导入水位隔离已处理。水位现保存于桌面邮件 SQLite，按规范化服务器 URL 和账号集合校验，数据库重建后重新从初始快照读取。专项 `cloudMailWatermarkIsScopedToServerAccountsAndLocalStore` 为 **3 passed, 0 failed**，HTTPS 集成 **31 passed, 0 failed, 1 skipped**。完整 `mail_sync` 当前因 `firstSyncThroughProcessAndDatabase()` 末次同步用时 15.8 秒超过既有 15 秒断言而失败，见 `RESULT_REPORT.md` §9.2，故全量验收尚未闭环。
- 微信开发者工具自定义安装路径已确认可用并打开小程序。模拟器当前未配对，受保护的 `/v1/calendar/agenda` 请求返回 401 `访问令牌无效`，未能进入用户现场的 HTTP 500 路径。真实登录后日历、原生控件和真机验收仍待完成。
- 已按用户授权，为 `desktop/tests/test_optimize.cpp::largeCatalogAndMailSnapshotsReuseValidatedData` 准备数据配置活动邮箱 `performance@test`。测试原有断言保留，优化专项及本轮全量 CTest 的 optimize 项通过。
