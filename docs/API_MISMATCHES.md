# API 调用与契约差异

## Qt 桌面端

依据 [项目地图](PROJECT_MAP.md)、[服务端 API 契约](API_SPEC.md) 和 `desktop/` 的运行代码静态核对。当前桌面程序调用 **35 个有文档的 HTTP 方法与路径组合**，另有 **1 个未注册的请求路径**。服务端其余 **23 个组合**没有桌面正式运行调用点。计数按方法与路径模板去重，测试调用、直接第三方访问和浏览器打开链接单独说明。

### 实际调用的接口

云端接口经 `CloudConnection` 发送。主机来自桌面设置或导入的连接配置。以下「客户端」和「管理」列表示服务端需要的权限。两类请求都用同一份已配置令牌生成 `Authorization: Bearer <token>`，令牌缺失时在本地拒发。JSON 请求带 `Content-Type: application/json`。 [desktop/app/cloudprofile.h:14](../desktop/app/cloudprofile.h#L14)、[desktop/app/cloudprofile.h:46](../desktop/app/cloudprofile.h#L46)、[desktop/app/cloudconnection.cpp:29](../desktop/app/cloudconnection.cpp#L29)

| 方法与路径 | 鉴权 | 桌面用法和调用点 |
| --- | --- | --- |
| `GET /health` | 客户端 | 初始化向导和设置页测试连接时校验 `protocol`。每轮同步也检查 `protocol`、`dataset`、`head`，用于识别数据集变更或修订号回退。 [desktop/app/setupwizard.cpp:363](../desktop/app/setupwizard.cpp#L363)、[desktop/setting/cloudsettings.cpp:261](../desktop/setting/cloudsettings.cpp#L261)、[desktop/app/cloudconnection.cpp:70](../desktop/app/cloudconnection.cpp#L70)、[desktop/app/cloudsync.cpp:626](../desktop/app/cloudsync.cpp#L626) |
| `POST /v1/mutate` | 客户端，`settings` 需管理 | 发送带 `op`、`base` 的同步记录，覆盖 `calendar`、`note`、`order`、`settings`、`mailflag`，读取 `ok`、`record` 或 `conflict`。 [desktop/app/cloudoutbox.h:28](../desktop/app/cloudoutbox.h#L28)、[desktop/app/cloudsync.cpp:207](../desktop/app/cloudsync.cpp#L207)、[desktop/app/cloudsync.cpp:295](../desktop/app/cloudsync.cpp#L295)、[desktop/app/cloudsync.cpp:729](../desktop/app/cloudsync.cpp#L729) |
| `GET /v1/changes` | 管理 | 传 `cursor`，使用默认页大小，校验 `dataset`、`records` 和返回游标，按 `more` 继续。 [desktop/app/cloudsync.cpp:777](../desktop/app/cloudsync.cpp#L777) |
| `GET /v1/weather/{city}` | 客户端 | 云模式下按城市编码取天气，主动刷新加 `refresh=true`，读取 `temperature`、`weather`、`updated`、`error`。 [desktop/home/homeweatherservice.cpp:28](../desktop/home/homeweatherservice.cpp#L28) |
| `GET /v1/calendar/almanac` | 客户端 | 按年份请求 1 月 1 日至 12 月 31 日，合并 `days[].date` 和 `statutory`，农历、节气等显示由本地算法计算。 [desktop/deadline/calendaralmanac.cpp:505](../desktop/deadline/calendaralmanac.cpp#L505)、[desktop/deadline/calendaralmanac.cpp:551](../desktop/deadline/calendaralmanac.cpp#L551)、[desktop/deadline/calendaralmanac.cpp:586](../desktop/deadline/calendaralmanac.cpp#L586) |
| `POST /v1/devices/pair-code` | 管理 | 请求配对码，读取六位字符串 `code` 及 Unix 秒 `expiresAt`。 [desktop/setting/cloudsettings.cpp:428](../desktop/setting/cloudsettings.cpp#L428) |
| `GET /v1/devices` | 管理 | 刷新设备列表，读取 `id`、`name`、`kind`，过滤 `revoked=true` 的设备。 [desktop/setting/cloudsettings.cpp:403](../desktop/setting/cloudsettings.cpp#L403) |
| `DELETE /v1/devices/{device_id}` | 管理 | 解绑选中设备，HTTP 成功后重新拉取设备列表。 [desktop/setting/cloudsettings.cpp:450](../desktop/setting/cloudsettings.cpp#L450) |
| `GET /v1/vault/catalog` | 客户端 | 同步密库元数据和条目目录，再上传本地修改。 [desktop/app/cloudsync.cpp:839](../desktop/app/cloudsync.cpp#L839) |
| `GET /v1/vault/items/{item_id}` | 客户端 | 按需取得 `item` 密文，读取路径先对 ID 做百分号编码。 [desktop/app/cloudsync.cpp:96](../desktop/app/cloudsync.cpp#L96)、[desktop/app/cloudsync.cpp:111](../desktop/app/cloudsync.cpp#L111) |
| `PUT /v1/vault/meta` | 客户端 | 发送 `meta`、`base`、`op`，换主密码时附 `items`。检查 `ok` 并读取返回版本。 [desktop/app/cloudsync.cpp:892](../desktop/app/cloudsync.cpp#L892) |
| `POST /v1/vault/items` | 客户端 | 新条目用 `{item, base: 0, op}`，检查 `ok` 和 `item.rev`。 [desktop/app/cloudsync.cpp:926](../desktop/app/cloudsync.cpp#L926) |
| `PUT /v1/vault/items/{item_id}` | 客户端 | 已同步条目用 `{item, base, op}`，检查 `ok` 和 `item.rev`。 [desktop/app/cloudsync.cpp:930](../desktop/app/cloudsync.cpp#L930) |
| `DELETE /v1/vault/items/{item_id}` | 客户端 | 已同步条目附查询 `base` 删除，按 `ok` 捕获版本冲突。本地从未上传的条目直接清除。 [desktop/app/cloudsync.cpp:863](../desktop/app/cloudsync.cpp#L863) |
| `POST /v1/mail` | 客户端 | 调用 `sync`、`history`、`body`、`restore`。云模式把本地账号结构替换为 `address` 并移除 `limit`。区分 HTTP 错误和 200 下的 `ok=false`，读取对应的 `data`。 [desktop/mail/mailgetservice.cpp:14](../desktop/mail/mailgetservice.cpp#L14)、[desktop/mail/mailgetservice.cpp:46](../desktop/mail/mailgetservice.cpp#L46)、[desktop/mail/mailgetservice.cpp:98](../desktop/mail/mailgetservice.cpp#L98) |
| `GET /v1/mail/messages` | 客户端 | 使用 `limit=500&includeDeleted=true&after=…` 导入目录，后续页带 `snapshot` 与 `before=nextCursor`，按 `more` 分页。导入器用完整 `id` 和 `legacy/readOnly` 决定本地标识。 [desktop/mail/mailgetservice.cpp:69](../desktop/mail/mailgetservice.cpp#L69)、[desktop/manager/mailmanager.cpp:358](../desktop/manager/mailmanager.cpp#L358) |
| `GET /v1/mail/mutes` | 客户端 | 同步结束时读取 `mutes[].pattern`，更新本地屏蔽集合。 [desktop/app/cloudsync.cpp:1015](../desktop/app/cloudsync.cpp#L1015) |
| `POST /v1/mail/mutes` | 客户端 | 点击静音时以发件地址为 `pattern` 添加规则，另发送未在契约中定义的 `kind`。 [desktop/mail/mailwidget.cpp:46](../desktop/mail/mailwidget.cpp#L46) |
| `DELETE /v1/mail/mutes/{addr}` | 仍发送客户端令牌 | 点击取消静音时使用该未注册路径。注册的删除接口使用查询参数 `pattern`。 [desktop/mail/mailwidget.cpp:40](../desktop/mail/mailwidget.cpp#L40)、[邮件静音契约](API_SPEC.md#邮件与屏蔽规则) |
| `POST /v1/migration/import` | 管理 | 一键迁移提交日历、纸条、排序、邮件标记、共享设置及可选密库数据，读取 `imported` 的计数。 [desktop/app/cloudsync.cpp:957](../desktop/app/cloudsync.cpp#L957)、[desktop/app/cloudsync.cpp:989](../desktop/app/cloudsync.cpp#L989) |
| `GET /v1/miniprogram/config` | 管理 | 读取 `appId` 及遮蔽的 `appSecret` 和凭证状态。 [desktop/setting/cloudsettings.cpp:326](../desktop/setting/cloudsettings.cpp#L326) |
| `PUT /v1/miniprogram/config` | 管理 | 保存 `appId`，以及用户显式更新或清除的 `appSecret`。 [desktop/setting/cloudsettings.cpp:33](../desktop/setting/cloudsettings.cpp#L33)、[desktop/setting/cloudsettings.cpp:326](../desktop/setting/cloudsettings.cpp#L326) |
| `GET /v1/site/config` | 客户端 | 设置界面读取 `siteTitle`、`icpNumber`、`mpsNumber`。 [desktop/setting/cloudsettings.cpp:557](../desktop/setting/cloudsettings.cpp#L557) |
| `PUT /v1/site/config` | 管理 | 部分更新这三个字段，另两个可选字段 `siteSubtitle`、`ownerName` 没有对应的桌面输入项。 [desktop/setting/cloudsettings.cpp:563](../desktop/setting/cloudsettings.cpp#L563) |
| `GET /v1/agent/config` | 管理 | 读取凭证状态和简报、联网搜索设置。 [desktop/setting/cloudsettings.cpp:469](../desktop/setting/cloudsettings.cpp#L469)、[desktop/setting/cloudsettings.cpp:499](../desktop/setting/cloudsettings.cpp#L499) |
| `PUT /v1/agent/config` | 管理 | 保存 `dailyBriefEnabled`、`dailyBriefTime`、`webSearchEnabled` 及可选 `apiKey`，省略可选 `model`。 [desktop/setting/cloudsettings.cpp:499](../desktop/setting/cloudsettings.cpp#L499) |
| `POST /v1/agent/test` | 管理 | 测试已保存的助手设置，显示成功响应的 `message` 或错误文案。 [desktop/setting/cloudsettings.cpp:516](../desktop/setting/cloudsettings.cpp#L516) |
| `GET /v1/agent/history` | 客户端 | 传 `limit=50`，按 `messages[].role/content` 重建列表。 [desktop/chat/chatwidget.cpp:125](../desktop/chat/chatwidget.cpp#L125) |
| `DELETE /v1/agent/history` | 客户端 | 清除服务器历史，成功后清除本地卡片并重新读取历史。 [desktop/chat/chatwidget.cpp:221](../desktop/chat/chatwidget.cpp#L221) |
| `POST /v1/agent/chat` | 客户端 | 发送修剪后的 `message`，显示 `assistantMessage.content` 和可选 `pendingAction`。 [desktop/chat/chatwidget.cpp:150](../desktop/chat/chatwidget.cpp#L150) |
| `POST /v1/agent/actions/{action_id}/confirm` | 客户端 | 用待确认卡片的 ID 执行操作，显示 `summary` 并触发数据同步。 [desktop/chat/chatwidget.cpp:181](../desktop/chat/chatwidget.cpp#L181) |
| `POST /v1/agent/actions/{action_id}/cancel` | 客户端 | 用同一卡片的 ID 取消操作，显示 `summary`。 [desktop/chat/chatwidget.cpp:181](../desktop/chat/chatwidget.cpp#L181) |
| `POST /v1/agent/daily-brief` | 客户端 | 手动生成简报，显示 `brief`。 [desktop/chat/chatwidget.cpp:201](../desktop/chat/chatwidget.cpp#L201) |
| `GET /v1/wecom/config` | 管理 | 读取 `enabled`、`corpId`、`agentId`、`toUser` 和三项凭证状态。 [desktop/setting/cloudsettings.cpp:584](../desktop/setting/cloudsettings.cpp#L584)、[desktop/setting/cloudsettings.cpp:601](../desktop/setting/cloudsettings.cpp#L601) |
| `PUT /v1/wecom/config` | 管理 | 保存这些字段及显式更新或清除的凭证。Qt 先把 AgentId 文本转为整数。 [desktop/setting/cloudsettings.cpp:608](../desktop/setting/cloudsettings.cpp#L608) |
| `POST /v1/wecom/test` | 管理 | 发送空对象，使用服务端默认消息。依据请求错误文案显示结果，未读取 `result`。 [desktop/setting/cloudsettings.cpp:612](../desktop/setting/cloudsettings.cpp#L612) |

同一个配置绑定函数按「读取」或「保存」选择 GET 或 PUT。无请求体参数的 POST 调用也经网络封装发送 `{}`，这些路由可接受该调用。向导、连接文件校验和配置保存中其余 `/health` 字面量只构造 URL 或请求对象，实际测试请求在 `testProfile` 中发出。 [desktop/setting/cloudsettings.cpp:64](../desktop/setting/cloudsettings.cpp#L64)、[desktop/app/cloudconnection.cpp:37](../desktop/app/cloudconnection.cpp#L37)、[desktop/app/setupwizard.cpp:340](../desktop/app/setupwizard.cpp#L340)、[desktop/app/connectionprofile.h:31](../desktop/app/connectionprofile.h#L31)、[desktop/app/cloudprofile.h:80](../desktop/app/cloudprofile.h#L80)

桌面端还有两条外部网络链路。关闭云模式时，天气默认直连硬编码的 `GET https://restapi.amap.com/v3/weather/weatherInfo`，以查询参数发送 `city`、`key`、`extensions=base`，构造函数允许替换该 URL。邮件本地模式由 Qt 启动打包的 `mail_worker.py`，通过 stdin/stdout JSON 调用邮件操作，使用账号配置的 IMAP 主机、端口和授权码，另有 qq、163 的服务器预设。这两条链路超出服务端 HTTP 契约。书签与邮件中的 HTTP(S) 链接由系统浏览器打开。 [desktop/home/homeweatherservice.h:10](../desktop/home/homeweatherservice.h#L10)、[desktop/home/homeweatherservice.cpp:47](../desktop/home/homeweatherservice.cpp#L47)、[desktop/mail/mailgetservice.cpp:11](../desktop/mail/mailgetservice.cpp#L11)、[desktop/app/processworker.cpp:43](../desktop/app/processworker.cpp#L43)、[desktop/app/processworker.cpp:70](../desktop/app/processworker.cpp#L70)、[desktop/help/constants.h:36](../desktop/help/constants.h#L36)、[desktop/note/bookmarktarget.cpp:68](../desktop/note/bookmarktarget.cpp#L68)、[desktop/mail/mailbodyreader.cpp:59](../desktop/mail/mailbodyreader.cpp#L59)

### 与 API 契约的差异

| 范围 | 差异与影响 |
| --- | --- |
| 取消邮件静音 | 桌面发出 `DELETE /v1/mail/mutes/{addr}`，契约为 `DELETE /v1/mail/mutes?pattern=…`。回调丢弃错误，本地立即移除，服务器规则继续保留，后续 GET 同步可将其重新带回。若是域名规则命中，本地还只尝试移除发件地址。 [desktop/mail/mailwidget.cpp:39](../desktop/mail/mailwidget.cpp#L39)、[desktop/app/cloudsync.cpp:1022](../desktop/app/cloudsync.cpp#L1022)、[删除契约](API_SPEC.md#邮件与屏蔽规则) |
| 添加和读取静音规则 | POST 发送额外的 `kind: "email"`，服务端契约只接收 `pattern`、可选 `reason`，规范化类别由服务器生成（地址类别为 `address`）。添加回调丢弃响应和错误，包括 422、401、403 等 HTTP 失败。读取失败也静默结束，云同步可先显示完成。 [desktop/mail/mailwidget.cpp:46](../desktop/mail/mailwidget.cpp#L46)、[desktop/app/cloudsync.cpp:1021](../desktop/app/cloudsync.cpp#L1021)、[静音契约](API_SPEC.md#邮件与屏蔽规则) |
| 收信通知 | `POST /v1/mail` 的邮件摘要字段为 `from`，同步还返回 `muted`。桌面判断是否有新邮件可通知时读 `sender`，也未读取该处的 `muted`，静音邮件因此可能触发通知。摘要存储通过 `MailBrief` 正确解析 `from`。 [desktop/mail/mailgetservice.cpp:57](../desktop/mail/mailgetservice.cpp#L57)、[desktop/help/datatype.h:31](../desktop/help/datatype.h#L31)、[desktop/manager/mailmanager.cpp:137](../desktop/manager/mailmanager.cpp#L137)、[邮件摘要契约](API_SPEC.md#邮件与屏蔽规则) |
| 邮件重试字段 | 桌面向 `POST /v1/mail` 发送本地 `retryUids`。请求接受该字段，服务端使用自己的重试状态。桌面还通用地把响应 `data.retryUids` 写进本地库。云端 `sync` 成功体省略此字段，对应本地会写入空数组。 [desktop/mail/mailgetservice.cpp:47](../desktop/mail/mailgetservice.cpp#L47)、[desktop/manager/mailmanager.cpp:340](../desktop/manager/mailmanager.cpp#L340)、[邮件命令契约](API_SPEC.md#邮件与屏蔽规则) |
| 邮件标记的扩展字段 | 桌面使用 `POST /v1/mutate` 同步 `mailflag` 时，在契约列出的五个标记字段外增加 `subject`、`sender`、`timestamp`。桌面应用远端标记时也会读取这些字段来恢复本地摘要，字段缺失时沿用本地值。这是标记负载的扩展，与邮件 API 摘要的 `from/date` 字段形状不同。 [desktop/manager/mailmanager.cpp:481](../desktop/manager/mailmanager.cpp#L481)、[desktop/manager/mailmanager.cpp:524](../desktop/manager/mailmanager.cpp#L524)、[desktop/manager/mailmanager.cpp:631](../desktop/manager/mailmanager.cpp#L631)、[同步写入契约](API_SPEC.md#健康同步与天气) |
| 共享日历设置覆盖范围 | 桌面上传的 `settings.calendar` 包含 `initialPastNumber`、`saveDuration`、`remindTime`、`commonTags`，没有契约所列的可选 `zone`、`timezone`、`quietStart`、`quietEnd`。本地静默时段从独立的 Qt 设置读取。请求允许这些可选字段省略，桌面配置的静默时段不会通过这份负载传给云端提醒任务。 [desktop/app/cloudsync.cpp:295](../desktop/app/cloudsync.cpp#L295)、[desktop/manager/configmanager.h:119](../desktop/manager/configmanager.h#L119)、[desktop/app/appcontext.cpp:54](../desktop/app/appcontext.cpp#L54)、[共享设置契约](API_SPEC.md#健康同步与天气) |
| 增量写入冲突 | `POST /v1/mutate` 允许返回 200 `{ok:false, conflict:null}`，表示版本冲突且没有现存记录。桌面只接受对象形状的 `conflict`，此时会报告「服务端冲突响应无效」并在移除待发队列项前结束本轮同步。 [desktop/app/cloudsync.cpp:738](../desktop/app/cloudsync.cpp#L738)、[变更写入契约](API_SPEC.md#健康同步与天气) |
| 鉴权验证 | 已发送的云端请求都有 Bearer 头。设置页和向导的连接测试只用允许设备令牌的 `GET /health` 并校验协议，所以设备令牌也可通过连接测试。之后管理接口的 403 只作为普通错误显示，例子包括 `GET /v1/changes` 和 `POST /v1/mutate` 的共享设置写入。 [desktop/app/cloudprofile.h:65](../desktop/app/cloudprofile.h#L65)、[desktop/app/cloudconnection.cpp:70](../desktop/app/cloudconnection.cpp#L70)、[鉴权契约](API_SPEC.md#公共约定) |
| 解绑设备 | `DELETE /v1/devices/{device_id}` 合法返回 200 `{ok:false}`，表示无设备被撤销。桌面忽略该字段，HTTP 成功便提示「设备已解绑」，随后刷新列表。 [desktop/setting/cloudsettings.cpp:456](../desktop/setting/cloudsettings.cpp#L456)、[设备契约](API_SPEC.md#设备与小程序配对) |
| 确认或取消助手动作 | 发请求前清除卡片，若返回 400、404 或网络错误，只追加失败文案，卡片没有恢复或重新拉取。取消接口可成功返回一个已处理动作及其原状态，例如 `confirmed`，桌面只读取 `summary`，仍显示「已取消」。 [desktop/chat/chatwidget.cpp:181](../desktop/chat/chatwidget.cpp#L181)、[助手契约](API_SPEC.md#助手) |
| 错误码、正文与诊断信息 | 公共封装对 401、409、422 有专门分支，422 保留首个校验项或字符串详情。400、403、404、502 等有字符串 `detail` 时可显示该信息，JSON 之外的 413、500 只保留 HTTP 状态文案。回调不传递 HTTP 状态、`X-Request-ID`、助手 502 的 `errorCode/requestId`，调用方无法据此做分支或展示参考编号。刷新聊天历史、清空历史和黄历请求有静默失败分支。 [desktop/app/cloudconnection.cpp:46](../desktop/app/cloudconnection.cpp#L46)、[desktop/chat/chatwidget.cpp:125](../desktop/chat/chatwidget.cpp#L125)、[desktop/chat/chatwidget.cpp:221](../desktop/chat/chatwidget.cpp#L221)、[desktop/deadline/calendaralmanac.cpp:603](../desktop/deadline/calendaralmanac.cpp#L603)、[错误契约](API_SPEC.md#公共约定) |
| 云天气字段类型 | 服务端按上游原样输出天气值，桌面只在 `temperature` 与 `weather` 均为字符串时渲染新值。当前真实样本是字符串，若上游给出 JSON 数字或 `null`，桌面会显示旧温度或暂无数据。 [desktop/home/homeweatherservice.cpp:36](../desktop/home/homeweatherservice.cpp#L36)、[天气契约](API_SPEC.md#健康同步与天气) |
| 动态路径与地址限制 | 密库更新和删除直接拼接 `item_id`，读取则编码 ID。契约中的 ID 为字符串，含 URL 保留字符的 ID 可能在更新或删除时被误作查询或片段。设备和助手路径也直接拼接其服务端生成的 ID。云 API 无写死主机名，但连接文件、设置保存和向导把可配置的部署限制为 HTTPS 443、根路径，且不跟随重定向。高德默认 URL 属桌面自身的硬编码外部地址。 [desktop/app/cloudsync.cpp:112](../desktop/app/cloudsync.cpp#L112)、[desktop/app/cloudsync.cpp:874](../desktop/app/cloudsync.cpp#L874)、[desktop/app/cloudsync.cpp:935](../desktop/app/cloudsync.cpp#L935)、[desktop/app/cloudprofile.h:27](../desktop/app/cloudprofile.h#L27)、[desktop/app/cloudprofile.h:59](../desktop/app/cloudprofile.h#L59)、[desktop/app/cloudprofile.h:117](../desktop/app/cloudprofile.h#L117)、[desktop/app/connectionprofile.h:23](../desktop/app/connectionprofile.h#L23)、[desktop/app/setupwizard.cpp:340](../desktop/app/setupwizard.cpp#L340)、[desktop/home/homeweatherservice.h:10](../desktop/home/homeweatherservice.h#L10) |

### 未使用、替代或重复的服务端接口

以下 23 个方法与路径组合在桌面正式运行代码中没有命中。

| 服务端方法与路径 | 桌面行为 |
| --- | --- |
| `POST /v1/devices/pair`、`POST /v1/devices/relogin` | 桌面生成配对码、查询及解绑设备，微信凭证换取设备会话由其他客户端完成。 [desktop/setting/cloudsettings.cpp:403](../desktop/setting/cloudsettings.cpp#L403)、[desktop/setting/cloudsettings.cpp:428](../desktop/setting/cloudsettings.cpp#L428) |
| `GET /v1/calendar/agenda`、`GET /v1/calendar/occurrences`、`GET /v1/calendar/items`、`POST /v1/calendar/items`、`PUT /v1/calendar/items/{item_id}`、`DELETE /v1/calendar/items/{item_id}`、`POST /v1/calendar/occurrences/action` | 桌面本地计算议程和实例，修改本地事务，再经 `mutate/changes` 同步 `calendar` 记录。只有黄历另行请求。 [desktop/department/ddldepartment.cpp:102](../desktop/department/ddldepartment.cpp#L102)、[desktop/department/ddldepartment.cpp:182](../desktop/department/ddldepartment.cpp#L182)、[desktop/app/cloudsync.cpp:207](../desktop/app/cloudsync.cpp#L207) |
| `GET /v1/notes`、`POST /v1/notes`、`PUT /v1/notes/{note_id}`、`DELETE /v1/notes/{note_id}`、`PUT /v1/notes/order/{category}` | 本地维护纸条和书签，经 `mutate/changes` 同步 `note` 与 `order`。 [desktop/app/cloudsync.cpp:220](../desktop/app/cloudsync.cpp#L220)、[desktop/app/cloudsync.cpp:235](../desktop/app/cloudsync.cpp#L235) |
| `GET /v1/vault` | 使用 `GET /v1/vault/catalog` 和按需单项读取，避免批量下载密文。全量接口出现在桌面测试中。 [desktop/app/cloudsync.cpp:111](../desktop/app/cloudsync.cpp#L111)、[desktop/app/cloudsync.cpp:839](../desktop/app/cloudsync.cpp#L839)、[desktop/tests/test_cloud.cpp:537](../desktop/tests/test_cloud.cpp#L537) |
| `POST /v1/mail/flags` | 正式运行经 `POST /v1/mutate` 同步 `mailflag`，专用接口出现在桌面测试中。 [desktop/app/cloudsync.cpp:241](../desktop/app/cloudsync.cpp#L241)、[desktop/tests/test_cloud.cpp:601](../desktop/tests/test_cloud.cpp#L601) |
| `DELETE /v1/mail/mutes` | 存在取消静音功能，但当前请求使用上表中的错误路径。 [desktop/mail/mailwidget.cpp:44](../desktop/mail/mailwidget.cpp#L44) |
| `GET /v1/settings/public` | 共享设置经 `mutate/changes` 同步，助手、小程序、企业微信、站点设置各走自己的配置接口。 [desktop/app/cloudsync.cpp:295](../desktop/app/cloudsync.cpp#L295)、[desktop/app/cloudsync.cpp:474](../desktop/app/cloudsync.cpp#L474)、[desktop/setting/cloudsettings.cpp:64](../desktop/setting/cloudsettings.cpp#L64) |
| `GET /v1/reminders/pending` | 桌面由本地时钟触发 DDL 提醒扫描。 [desktop/app/appcontext.cpp:46](../desktop/app/appcontext.cpp#L46) |
| `GET /v1/agent/actions/pending` | 桌面只从聊天提交的响应显示待确认卡，历史刷新只读消息。因此切换客户端或重启后，已有待确认动作不会靠历史请求恢复。 [desktop/chat/chatwidget.cpp:125](../desktop/chat/chatwidget.cpp#L125)、[desktop/chat/chatwidget.cpp:171](../desktop/chat/chatwidget.cpp#L171) |
| `GET /`、`GET /v1/wecom/callback`、`POST /v1/wecom/callback` | 首页由浏览器访问，企业微信的回调由企业微信发起，桌面只编辑站点配置以及企微配置并触发推送测试。 [项目地图](PROJECT_MAP.md)、[desktop/setting/cloudsettings.cpp:557](../desktop/setting/cloudsettings.cpp#L557)、[desktop/setting/cloudsettings.cpp:601](../desktop/setting/cloudsettings.cpp#L601) |

可确认的重复或重叠请求如下。

- `GET /health` 在连接测试和每轮同步各有调用点。每轮同步检查数据集和修订号，之后拉 `changes`。同步定时器每 30 秒尝试一次，末页会拉密库目录，完成后再拉静音规则。这些请求在无新记录时也可重复发送，`changes` 的多页请求则由 `more` 驱动。 [desktop/app/cloudconnection.cpp:70](../desktop/app/cloudconnection.cpp#L70)、[desktop/app/cloudsync.cpp:145](../desktop/app/cloudsync.cpp#L145)、[desktop/app/cloudsync.cpp:626](../desktop/app/cloudsync.cpp#L626)、[desktop/app/cloudsync.cpp:828](../desktop/app/cloudsync.cpp#L828)、[desktop/app/cloudsync.cpp:1021](../desktop/app/cloudsync.cpp#L1021)
- 同一收信轮次会先逐账号调用 `POST /v1/mail` 的 `sync/history` 并保存摘要，再由 `GET /v1/mail/messages` 导入全局目录的新增行。同一批新入库邮件可经两条路径回传。目录还用于收取归档和隐藏项，使用 `after/snapshot/nextCursor` 限定增量。本地表按邮件标识忽略重复插入。 [desktop/mail/mailgetservice.cpp:29](../desktop/mail/mailgetservice.cpp#L29)、[desktop/mail/mailgetservice.cpp:47](../desktop/mail/mailgetservice.cpp#L47)、[desktop/mail/mailgetservice.cpp:69](../desktop/mail/mailgetservice.cpp#L69)、[desktop/manager/mailmanager.cpp:319](../desktop/manager/mailmanager.cpp#L319)、[desktop/manager/mailmanager.cpp:394](../desktop/manager/mailmanager.cpp#L394)
- 同城天气在缓存过期或多个强制刷新信号相继到达时，可能在前一次云端请求结束前再次发送。云路径通过请求代数过滤迟到回调，原请求仍会发到服务器。 [desktop/app/appcontext.cpp:20](../desktop/app/appcontext.cpp#L20)、[desktop/home/homeweatherservice.cpp:9](../desktop/home/homeweatherservice.cpp#L9)、[desktop/home/homeweatherservice.cpp:23](../desktop/home/homeweatherservice.cpp#L23)
- 进入 Chat 页面，以及删除历史成功后，都会调用同一个 `GET /v1/agent/history` 列表请求。设备页面的手动刷新和成功解绑后也共用同一个 `GET /v1/devices`。这两类重复取数分别用于页面刷新和写入后的状态确认。 [desktop/mainwindow.cpp:180](../desktop/mainwindow.cpp#L180)、[desktop/chat/chatwidget.cpp:225](../desktop/chat/chatwidget.cpp#L225)、[desktop/setting/cloudsettings.cpp:449](../desktop/setting/cloudsettings.cpp#L449)

## 微信小程序与企业微信

依据 [docs/PROJECT_MAP.md](PROJECT_MAP.md) 和 [docs/API_SPEC.md](API_SPEC.md) 静态核对当前工作区。小程序有 **29 个实际调用的 Z.T.L HTTP 方法与路径组合**，另有 **3 个只定义封装的组合**。企业微信平台调用 **2 个 Z.T.L 回调组合**。第三方和 SDK 调用单列，计数按方法与路径模板去重。运行时配置与线上响应未实测。

### 微信小程序

#### 实际调用的服务端接口

业务请求统一由 `wx.request` 发送，默认 20 秒，聊天和简报为 45 秒。有设备令牌时加 `Authorization: Bearer <token>`，公开配对和重新登录显式传空令牌。请求头统一用 `Content-Type: application/json`。本表两项公开接口外，其余均需客户端令牌。 [miniprogram/utils/api.js:1](../miniprogram/utils/api.js#L1)、[miniprogram/utils/api.js:52](../miniprogram/utils/api.js#L52)、[miniprogram/utils/api.js:73](../miniprogram/utils/api.js#L73)、[miniprogram/utils/api.js:107](../miniprogram/utils/api.js#L107)

| 方法与路径 | 实际用法和调用点 |
| --- | --- |
| `POST /v1/devices/pair` | 公开。配对页用 `wx.login` 取得 `wxCode`，连同六位 `code` 和 `name` 发送。保存地址与返回的 `token`。 [miniprogram/pages/pair/index.js:24](../miniprogram/pages/pair/index.js#L24)、[miniprogram/utils/api.js:73](../miniprogram/utils/api.js#L73) |
| `POST /v1/devices/relogin` | 公开。配对页无本地令牌时尝试恢复会话，业务请求遇到首次 401 也会触发。经 `wx.login` 取新 `wxCode`，成功后保存新令牌。 [miniprogram/pages/pair/index.js:10](../miniprogram/pages/pair/index.js#L10)、[miniprogram/utils/api.js:22](../miniprogram/utils/api.js#L22)、[miniprogram/utils/api.js:46](../miniprogram/utils/api.js#L46) |
| `GET /v1/settings/public` | 今日读取天气城市列表与选中索引。虽然路径名含 `public`，封装使用设备令牌。 [miniprogram/utils/api.js:75](../miniprogram/utils/api.js#L75)、[miniprogram/pages/home/index.js:39](../miniprogram/pages/home/index.js#L39)、[miniprogram/pages/home/index.js:55](../miniprogram/pages/home/index.js#L55) |
| `GET /v1/weather/{city}` | 今日按选中的城市编码读取 `temperature`、`weather`。调用未传 `refresh`，下拉刷新也使用服务端常规缓存。 [miniprogram/utils/api.js:76](../miniprogram/utils/api.js#L76)、[miniprogram/pages/home/index.js:25](../miniprogram/pages/home/index.js#L25)、[miniprogram/pages/home/index.js:55](../miniprogram/pages/home/index.js#L55) |
| `GET /v1/calendar/agenda` | 今日和日历都传 `showCompleted=false`，使用 `overdue` 和 `upcoming`。 [miniprogram/pages/home/index.js:41](../miniprogram/pages/home/index.js#L41)、[miniprogram/pages/calendar/index.js:38](../miniprogram/pages/calendar/index.js#L38) |
| `GET /v1/calendar/occurrences` | 月历用 `from`、`to` 查询 42 天，读取 `occurrences`。 [miniprogram/pages/calendar/index.js:59](../miniprogram/pages/calendar/index.js#L59) |
| `GET /v1/calendar/almanac` | 与月历实例请求并发，日期范围相同，读取 `days`。 [miniprogram/pages/calendar/index.js:65](../miniprogram/pages/calendar/index.js#L65)、[miniprogram/pages/calendar/index.js:79](../miniprogram/pages/calendar/index.js#L79) |
| `POST /v1/calendar/items` | 新建单次 DDL，发 `title`、`type`、`repeat`、`hasDue`、`due` 和 `remind`。 [miniprogram/pages/calendar/index.js:135](../miniprogram/pages/calendar/index.js#L135) |
| `DELETE /v1/calendar/items/{item_id}` | 日历按 `taskId` 删除整个事务，成功后重新取议程。 [miniprogram/pages/calendar/index.wxml:22](../miniprogram/pages/calendar/index.wxml#L22)、[miniprogram/pages/calendar/index.js:125](../miniprogram/pages/calendar/index.js#L125) |
| `POST /v1/calendar/occurrences/action` | 今日和日历都只调用 `complete`，请求含 `itemId`、`key`、`action` 及默认空 `values`。 [miniprogram/utils/api.js:82](../miniprogram/utils/api.js#L82)、[miniprogram/pages/home/index.js:75](../miniprogram/pages/home/index.js#L75)、[miniprogram/pages/calendar/index.js:120](../miniprogram/pages/calendar/index.js#L120) |
| `GET /v1/mail/messages` | 今日以 `category=unread&includeMuted=false` 取未读数。邮件页按分类和静音筛选，每页 80，翻页取 `snapshot` 与 `nextCursor`，后者作为 `before` 发送。 [miniprogram/utils/api.js:84](../miniprogram/utils/api.js#L84)、[miniprogram/pages/home/index.js:42](../miniprogram/pages/home/index.js#L42)、[miniprogram/pages/mail/index.js:28](../miniprogram/pages/mail/index.js#L28) |
| `POST /v1/mail` | 仅用 `command=body`，传 `address=mail.account` 和 `id=mail.id`，读取 `data.body` 并处理 HTTP 200 下的 `ok=false`。归档只读邮件跳过正文请求。 [miniprogram/utils/api.js:90](../miniprogram/utils/api.js#L90)、[miniprogram/pages/mail/index.js:46](../miniprogram/pages/mail/index.js#L46)、[miniprogram/pages/mail/index.js:59](../miniprogram/pages/mail/index.js#L59) |
| `POST /v1/mail/flags` | 传 `address` 与 `uid=mail.id`（完整邮件 ID），更新 `read`、`starred` 或 `hidden`。归档只读项不提供写操作。 [miniprogram/pages/mail/index.js:50](../miniprogram/pages/mail/index.js#L50)、[miniprogram/pages/mail/index.js:77](../miniprogram/pages/mail/index.js#L77)、[miniprogram/pages/mail/index.js:93](../miniprogram/pages/mail/index.js#L93)、[miniprogram/pages/mail/index.wxml:40](../miniprogram/pages/mail/index.wxml#L40) |
| `POST /v1/mail/mutes` | 取发件人地址作为 `pattern`，附 `reason`。 [miniprogram/pages/mail/index.js:83](../miniprogram/pages/mail/index.js#L83) |
| `GET /v1/notes` | 按 `notes[].kind` 区分纸条与书签。设备令牌使用默认过滤，不传 `includeDesktopOnly`。 [miniprogram/utils/api.js:93](../miniprogram/utils/api.js#L93)、[miniprogram/pages/note/index.js:43](../miniprogram/pages/note/index.js#L43) |
| `POST /v1/notes` | 创建 `kind=2` 的普通纸条或 `kind=1,targetType=website` 的网站书签。 [miniprogram/pages/note/index.js:149](../miniprogram/pages/note/index.js#L149) |
| `DELETE /v1/notes/{note_id}` | 纸条与书签的删除按钮共用，成功后重取列表和密库目录。 [miniprogram/pages/note/index.wxml:15](../miniprogram/pages/note/index.wxml#L15)、[miniprogram/pages/note/index.wxml:29](../miniprogram/pages/note/index.wxml#L29)、[miniprogram/pages/note/index.js:63](../miniprogram/pages/note/index.js#L63) |
| `GET /v1/vault/catalog` | 与纸条列表并发读取密库 `meta` 和目录 `items`。 [miniprogram/pages/note/index.js:43](../miniprogram/pages/note/index.js#L43) |
| `GET /v1/vault/items/{item_id}` | 已解锁时按需获取单条 `item`，在本地解密。 [miniprogram/utils/api.js:99](../miniprogram/utils/api.js#L99)、[miniprogram/pages/note/index.js:113](../miniprogram/pages/note/index.js#L113) |
| `PUT /v1/vault/meta` | 未初始化密库时上传 `{meta, base: 0}`。 [miniprogram/utils/api.js:100](../miniprogram/utils/api.js#L100)、[miniprogram/pages/note/index.js:84](../miniprogram/pages/note/index.js#L84) |
| `POST /v1/vault/items` | 创建秘密时上传已加密的 `{item, base: 0}`。 [miniprogram/utils/api.js:101](../miniprogram/utils/api.js#L101)、[miniprogram/pages/note/index.js:159](../miniprogram/pages/note/index.js#L159) |
| `DELETE /v1/vault/items/{item_id}` | 以视图中的 `rev` 作为查询参数 `base`，检查业务 `ok`，成功再重新加载。 [miniprogram/utils/api.js:103](../miniprogram/utils/api.js#L103)、[miniprogram/pages/note/index.js:132](../miniprogram/pages/note/index.js#L132) |
| `GET /v1/agent/history` | Chat 读取最近 50 条消息，进入页面和动作成功后刷新。 [miniprogram/pages/chat/index.js:11](../miniprogram/pages/chat/index.js#L11)、[miniprogram/pages/chat/index.js:51](../miniprogram/pages/chat/index.js#L51) |
| `GET /v1/agent/actions/pending` | 读取最新 `pendingAction`，进入页面、确认或取消完成后查询。 [miniprogram/pages/chat/index.js:19](../miniprogram/pages/chat/index.js#L19)、[miniprogram/pages/chat/index.js:55](../miniprogram/pages/chat/index.js#L55)、[miniprogram/pages/chat/index.js:71](../miniprogram/pages/chat/index.js#L71) |
| `DELETE /v1/agent/history` | 清空聊天历史，成功后同时清除本地待确认卡片。 [miniprogram/pages/chat/index.js:89](../miniprogram/pages/chat/index.js#L89) |
| `POST /v1/agent/chat` | 发送 `{message}`，读取 `assistantMessage` 和 `pendingAction`。 [miniprogram/pages/chat/index.js:28](../miniprogram/pages/chat/index.js#L28) |
| `POST /v1/agent/actions/{action_id}/confirm` | 按待确认操作的 `id` 确认，发送空对象，随后刷新。 [miniprogram/utils/api.js:108](../miniprogram/utils/api.js#L108)、[miniprogram/pages/chat/index.js:47](../miniprogram/pages/chat/index.js#L47) |
| `POST /v1/agent/actions/{action_id}/cancel` | 按待确认操作的 `id` 取消，发送空对象，随后刷新。 [miniprogram/utils/api.js:109](../miniprogram/utils/api.js#L109)、[miniprogram/pages/chat/index.js:63](../miniprogram/pages/chat/index.js#L63) |
| `POST /v1/agent/daily-brief` | 发送空对象生成简报，读取 `brief` 后追加到当前页面消息。 [miniprogram/utils/api.js:110](../miniprogram/utils/api.js#L110)、[miniprogram/pages/chat/index.js:79](../miniprogram/pages/chat/index.js#L79) |

登录还调用微信 SDK 的 `wx.login`。服务端替换登录凭证时出站请求固定的 `GET https://api.weixin.qq.com/sns/jscode2session`，查询参数为 `appid`、`secret`、`js_code`、`grant_type=authorization_code`，成功响应读取 `openid`。小程序本身只把临时 `code` 作为 `wxCode` 交给 Z.T.L。这条第三方请求不计入 29 个组合。 [miniprogram/pages/pair/index.js:35](../miniprogram/pages/pair/index.js#L35)、[miniprogram/utils/api.js:46](../miniprogram/utils/api.js#L46)、[server/app.py:249](../server/app.py#L249)

#### 与 API 契约的差异

29 个组合的 HTTP 方法和路径模板均命中规格。正常会话的 Bearer 头与规格一致，下面列出凭证缺失时的行为、字段差异与错误处理缺口。

| 位置 | 差异及影响 |
| --- | --- |
| 请求地址、切换服务器 | 默认地址 `https://ztl08.cn` 写在全局配置和配对页，输入框也使用同一固定提示。请求允许显式地址或已保存地址覆盖。项目启用了 `urlCheck`，切换到其他主机仍需在微信平台配置 request 合法域名。首页「切换服务器 / 重新配对」保留旧地址，配对页加载后可能先在旧地址自动重新登录并跳回首页。 [miniprogram/app.js:3](../miniprogram/app.js#L3)、[miniprogram/pages/pair/index.js:5](../miniprogram/pages/pair/index.js#L5)、[miniprogram/pages/pair/index.wxml:7](../miniprogram/pages/pair/index.wxml#L7)、[miniprogram/project.config.json:11](../miniprogram/project.config.json#L11)、[miniprogram/pages/home/index.js:86](../miniprogram/pages/home/index.js#L86)、[instruct.md:64](../instruct.md#L64) |
| 鉴权、自动重试 | 通用封装在没有令牌时仍会发业务请求，依赖 401 恢复会话。多路 401 各自发 `relogin`，客户端没有合并请求，服务端每次成功重新登录都会替换原设备令牌。在并发恢复时，正在重试的请求可能使用已被替换的令牌。重试再次收到 401 时走普通错误分支。 [miniprogram/utils/api.js:4](../miniprogram/utils/api.js#L4)、[miniprogram/utils/api.js:22](../miniprogram/utils/api.js#L22)、[miniprogram/pages/home/index.js:39](../miniprogram/pages/home/index.js#L39)、[server/store.py:562](../server/store.py#L562) |
| 配对响应与 429 | 规格返回 `token`。页面同时接受兼容字段 `deviceToken`，两者都缺失时仍会保存响应值并切到首页。对 `429` 仅读取错误文字，忽略 `Retry-After`。自动重新登录把失败折叠成 `false`，上游 502、限流等也会触发清本地会话的同一分支。配对页设备名输入未限制到服务端的 64 字符上限。 [miniprogram/pages/pair/index.js:42](../miniprogram/pages/pair/index.js#L42)、[miniprogram/pages/pair/index.wxml:14](../miniprogram/pages/pair/index.wxml#L14)、[miniprogram/utils/api.js:22](../miniprogram/utils/api.js#L22)、[miniprogram/utils/api.js:52](../miniprogram/utils/api.js#L52)、[docs/API_SPEC.md:60](API_SPEC.md#L60) |
| 通用错误 | 封装把非 2xx 变为普通 `Error`，仅保留 `detail` 或 `error` 文本，422 错误数组被整体字符串化。页面拿不到 HTTP 状态、`X-Request-ID`、`Retry-After` 或助手 502 的 `errorCode` 与 `requestId` 来作区分。 [miniprogram/utils/api.js:17](../miniprogram/utils/api.js#L17)、[miniprogram/pages/chat/index.js:41](../miniprogram/pages/chat/index.js#L41)、[docs/API_SPEC.md:16](API_SPEC.md#L16) |
| 天气响应 | 规格是顶层 `temperature`、`weather`、`error`。今日额外尝试旧的 `ok`、`data.*` 响应形状，且忽略实际的 HTTP 200 `error`。上游失败时会照常显示旧值或占位。天气温度用真假值回退，若上游透传数字 `0`，会显示占位。 [miniprogram/pages/home/index.js:60](../miniprogram/pages/home/index.js#L60)、[docs/API_SPEC.md:32](API_SPEC.md#L32) |
| 月历实例字段与时区 | 月历以 `due`、`labelDate`、`start` 推导分组，没有使用规格提供的 `Occurrence.date`，其中 `labelDate` 是事务字段，在公开实例对象中无此键。日历请求使用服务端默认 `Asia/Shanghai`，新增截止时间固定拼接 `+08:00`，今日筛选日期来自手机本地时区。手机使用其他时区时可能跨日。 [miniprogram/pages/calendar/index.js:74](../miniprogram/pages/calendar/index.js#L74)、[miniprogram/pages/calendar/index.js:138](../miniprogram/pages/calendar/index.js#L138)、[miniprogram/pages/home/index.js:44](../miniprogram/pages/home/index.js#L44)、[docs/API_SPEC.md:102](API_SPEC.md#L102) |
| 密库元数据版本冲突 | `PUT /v1/vault/meta` 的 200 响应可为 `{ok:false, conflict}`。页面没有检查 `ok`，即使用刚生成的本地密钥与元数据把界面置为已解锁。 [miniprogram/pages/note/index.js:84](../miniprogram/pages/note/index.js#L84)、[docs/API_SPEC.md:152](API_SPEC.md#L152) |
| 密库新建响应 | `POST /v1/vault/items` 返回 `{ok:true,item:{...,rev}}` 或 `{ok:false,conflict}`。页面不检查 `ok`，将 `saved.rev` 当顶层字段并回退为 1。这样可能在冲突时显示未保存条目，或把错误版本传给紧接着的删除。密库删除自身会检查 `ok`。 [miniprogram/pages/note/index.js:132](../miniprogram/pages/note/index.js#L132)、[miniprogram/pages/note/index.js:165](../miniprogram/pages/note/index.js#L165)、[docs/API_SPEC.md:153](API_SPEC.md#L153) |
| 路径参数 | 密库单项 GET 对 ID 做百分号编码，实际使用的密库 DELETE、纸条 DELETE、事务 DELETE 直接拼接字符串，含 URL 保留字符的跨端 ID 可能无法按原 ID 路由。助手动作也直接拼接 ID，服务端生成的动作 ID 为十六进制字符串。 [miniprogram/utils/api.js:81](../miniprogram/utils/api.js#L81)、[miniprogram/utils/api.js:96](../miniprogram/utils/api.js#L96)、[miniprogram/utils/api.js:99](../miniprogram/utils/api.js#L99)、[miniprogram/utils/api.js:103](../miniprogram/utils/api.js#L103)、[server/store.py:869](../server/store.py#L869) |
| 写操作与邮件/聊天读错误 | 日历页完成和删除、纸条删除、邮件收藏/静音/隐藏、Chat 清空及简报没有页面错误分支，404/409/422 等只会使命令 Promise 拒绝。点开邮件时的标为已读吞掉错误，聊天历史读取失败静默保留状态。今日读取邮件失败回退未读数为 0，无法区分无未读和加载失败。 [miniprogram/pages/calendar/index.js:120](../miniprogram/pages/calendar/index.js#L120)、[miniprogram/pages/note/index.js:63](../miniprogram/pages/note/index.js#L63)、[miniprogram/pages/mail/index.js:50](../miniprogram/pages/mail/index.js#L50)、[miniprogram/pages/mail/index.js:77](../miniprogram/pages/mail/index.js#L77)、[miniprogram/pages/chat/index.js:12](../miniprogram/pages/chat/index.js#L12)、[miniprogram/pages/chat/index.js:79](../miniprogram/pages/chat/index.js#L79)、[miniprogram/pages/home/index.js:39](../miniprogram/pages/home/index.js#L39) |
| 聊天响应的用户消息 | 聊天成功返回服务端 `userMessage`，页面仍保留临时的 `tmp-*` 用户消息，仅追加 `assistantMessage`。失败时临时条目也留在当前列表，后续刷新历史才与服务器结果对齐。 [miniprogram/pages/chat/index.js:28](../miniprogram/pages/chat/index.js#L28)、[docs/API_SPEC.md:231](API_SPEC.md#L231) |

#### 跳过或未使用的服务端接口

以下 29 个组合没有小程序页面调用。其中 `PUT /v1/notes/{note_id}`、`GET /v1/vault`、`PUT /v1/vault/items/{item_id}` 有导出封装。 [miniprogram/utils/api.js:95](../miniprogram/utils/api.js#L95)、[miniprogram/utils/api.js:97](../miniprogram/utils/api.js#L97)、[miniprogram/utils/api.js:102](../miniprogram/utils/api.js#L102)

| 未使用的方法与路径 | 现有行为 |
| --- | --- |
| `GET /health`、`POST /v1/mutate`、`GET /v1/changes` | 页面直接使用业务接口，连接与会话由配对及首次 401 恢复。 |
| `POST /v1/devices/pair-code`、`GET /v1/devices`、`DELETE /v1/devices/{device_id}` | 用户在小程序输入配对码。本机重新配对只清本机令牌，未向服务端解绑。 [miniprogram/pages/pair/index.js:30](../miniprogram/pages/pair/index.js#L30)、[miniprogram/pages/home/index.js:86](../miniprogram/pages/home/index.js#L86) |
| `GET /v1/calendar/items`、`PUT /v1/calendar/items/{item_id}` | 通过议程和实例读取。页面有创建、整项删除和完成，没有编辑事务。 |
| `PUT /v1/notes/{note_id}`、`PUT /v1/notes/order/{category}` | 页面只读、创建、删除纸条与书签，使用服务端已排序的 `notes`。 |
| `GET /v1/vault`、`PUT /v1/vault/items/{item_id}` | 使用目录和按需单项读取密文，页面提供新增与删除。 |
| `GET /v1/mail/mutes`、`DELETE /v1/mail/mutes` | 只创建静音规则，列表通过 `includeMuted` 切换显示。已调用的 `POST /v1/mail` 也只走 `body`，未调用该路径的 `sync`、`history`、`restore` 命令。 [miniprogram/pages/mail/index.js:24](../miniprogram/pages/mail/index.js#L24)、[miniprogram/utils/api.js:90](../miniprogram/utils/api.js#L90) |
| `POST /v1/migration/import`、`GET /v1/reminders/pending`、`GET /v1/miniprogram/config`、`PUT /v1/miniprogram/config` | 小程序页面无迁移、提醒队列或小程序凭证管理调用。 |
| `GET /v1/site/config`、`PUT /v1/site/config`、`GET /` | 不加载服务端备案首页和站点配置。 |
| `GET /v1/agent/config`、`PUT /v1/agent/config`、`POST /v1/agent/test` | 使用助手业务接口，无配置和连通性测试调用。 |
| `GET /v1/wecom/callback`、`POST /v1/wecom/callback`、`GET /v1/wecom/config`、`PUT /v1/wecom/config`、`POST /v1/wecom/test` | 小程序无企业微信回调、管理配置或推送测试调用。 |

可重复发送或职责重叠的请求如下。

- 今日和日历每次显示都重新拉 `GET /v1/calendar/agenda?showCompleted=false`，页面间没有共享在途请求。日历处于月历视图时重新显示会同时加载议程、区间实例和黄历，其中议程与区间实例的覆盖日期可能重叠，黄历是独立数据。 [miniprogram/pages/home/index.js:17](../miniprogram/pages/home/index.js#L17)、[miniprogram/pages/calendar/index.js:24](../miniprogram/pages/calendar/index.js#L24)、[miniprogram/pages/calendar/index.js:70](../miniprogram/pages/calendar/index.js#L70)
- 今日仅消费 `unreadCount`，仍拉一页最多 80 封的邮件列表。邮件页再次请求列表。邮件页的进入、下拉、切分类、切静音显示和关闭详情均可重新取首屏，后续页按游标取数。 [miniprogram/utils/api.js:84](../miniprogram/utils/api.js#L84)、[miniprogram/pages/home/index.js:42](../miniprogram/pages/home/index.js#L42)、[miniprogram/pages/mail/index.js:17](../miniprogram/pages/mail/index.js#L17)、[miniprogram/pages/mail/index.js:73](../miniprogram/pages/mail/index.js#L73)
- Note 首次显示、下拉或任一列表写入后用 `loadAll` 同时请求纸条和密库目录，所以纸条变更也会重读密库目录，密库变更也会重读纸条。Chat 页面打开时并发读取历史和待确认操作，确认或取消成功后再次取两份数据，动作失败时只重读待确认项。 [miniprogram/pages/note/index.js:31](../miniprogram/pages/note/index.js#L31)、[miniprogram/pages/note/index.js:43](../miniprogram/pages/note/index.js#L43)、[miniprogram/pages/note/index.js:132](../miniprogram/pages/note/index.js#L132)、[miniprogram/pages/chat/index.js:11](../miniprogram/pages/chat/index.js#L11)、[miniprogram/pages/chat/index.js:47](../miniprogram/pages/chat/index.js#L47)
- 自动重新登录成功后原业务请求最多重发一次。首次进入配对页和并行请求的 401 可以各自触发重新登录。 [miniprogram/pages/pair/index.js:17](../miniprogram/pages/pair/index.js#L17)、[miniprogram/utils/api.js:22](../miniprogram/utils/api.js#L22)

### 企业微信

仓库的企业微信通道由平台向 Z.T.L 发回调，及 Z.T.L 向平台发消息组成。以下把平台入口、通道出站和助手上游分别列出。 [docs/PROJECT_MAP.md](PROJECT_MAP.md)、[server/wecom.py:114](../server/wecom.py#L114)

#### 实际调用的服务端接口

| 方法与路径 | 认证与数据 | 调用用途 |
| --- | --- | --- |
| `GET /v1/wecom/callback` | 公开，须通过企业微信回调签名校验。必填查询为 `msg_signature`、`timestamp`、`nonce`、`echostr`。 | 企业微信配置校验，读取解密后的纯文本回显。回调配置或签名无效等 `ValueError` 映射为 403。 [instruct.md:56](../instruct.md#L56)、[server/app.py:734](../server/app.py#L734)、[server/wecom.py:189](../server/wecom.py#L189) |
| `POST /v1/wecom/callback` | 公开，须通过同一签名校验。必填查询为 `msg_signature`、`timestamp`、`nonce`，请求体是带 `Encrypt` 的 XML。 | 文本触发助手聊天、确认、取消或简报。返回加密 XML 或纯文本 `success`。消息不符合类型或发件人条件、已处理消息及转异步的聊天可收到 `success`。 [server/app.py:741](../server/app.py#L741)、[server/wecom.py:212](../server/wecom.py#L212)、[server/wecom.py:244](../server/wecom.py#L244)、[server/wecom.py:254](../server/wecom.py#L254)、[server/wecom.py:292](../server/wecom.py#L292) |

#### 通道与关联出站接口

| 方法与地址 | 认证、字段和触发条件 |
| --- | --- |
| `GET https://qyapi.weixin.qq.com/cgi-bin/gettoken` | 用查询参数 `corpid` 和 `corpsecret` 取 `access_token`，按 `expires_in` 缓存，缺省 7200 秒。正常发送提前 60 秒停止复用旧令牌。 [server/wecom.py:22](../server/wecom.py#L22)、[server/wecom.py:128](../server/wecom.py#L128) |
| `POST https://qyapi.weixin.qq.com/cgi-bin/message/send` | 查询参数为 `access_token`，JSON 含 `touser`、`msgtype=text`、`agentid`、`text.content`、`safe=0`。用于提醒、聊天异步回复以及管理接口触发的测试推送。 [server/wecom.py:23](../server/wecom.py#L23)、[server/wecom.py:144](../server/wecom.py#L144)、[server/wecom.py:183](../server/wecom.py#L183)、[server/wecom.py:296](../server/wecom.py#L296)、[server/app.py:776](../server/app.py#L776) |
| `POST https://api.deepseek.com/chat/completions` | 通过共享助手服务间接调用，用 `Authorization: Bearer <apiKey>` 与 JSON `model`、`messages`、`temperature`，JSON 模式附 `response_format`。普通聊天走此接口，简报配置了 Key 时也会调用。 [server/wecom.py:281](../server/wecom.py#L281)、[server/wecom.py:285](../server/wecom.py#L285)、[server/agent.py:18](../server/agent.py#L18)、[server/agent.py:76](../server/agent.py#L76)、[server/agent.py:98](../server/agent.py#L98)、[server/agent.py:352](../server/agent.py#L352) |
| `POST https://api.deepseek.com/v1/tools/search` | 普通聊天选择搜索且开关开启时，通过共享助手发送 `query`、`count`、`need_content`，使用同一 Bearer 认证。读取 `results` 后可再请求聊天接口汇总。 [server/agent.py:19](../server/agent.py#L19)、[server/agent.py:110](../server/agent.py#L110)、[server/agent.py:248](../server/agent.py#L248) |

#### 与 API 契约的差异

| 位置 | 差异或核对结论 |
| --- | --- |
| 回调方法、路径、鉴权及字段 | 两个公开回调的路径、查询字段、签名认证和 XML/纯文本成功响应都符合规格。无须带 Z.T.L 的 Bearer 头。部署说明的 `https://ztl08.cn/v1/wecom/callback` 是运营配置示例，仓库处理器只注册路径。企业微信平台实际保存的 URL 及重试策略未在仓库定义。 [instruct.md:56](../instruct.md#L56)、[server/app.py:734](../server/app.py#L734)、[docs/API_SPEC.md:247](API_SPEC.md#L247) |
| 回调异常状态 | 路由只捕获 `ValueError` 并映射为 403。普通聊天的助手上游错误会转成带参考编号的回复文字，符合规格。确认或取消调用在待确认记录已不存在时还可抛出 `LookupError`，回调路由没有映射该异常，可能落入通用 500。相同动作的独立助手 HTTP 路由有对应的 404 分支。 [server/wecom.py:254](../server/wecom.py#L254)、[server/wecom.py:272](../server/wecom.py#L272)、[server/wecom.py:285](../server/wecom.py#L285)、[server/agent.py:313](../server/agent.py#L313)、[server/agent.py:318](../server/agent.py#L318)、[server/app.py:710](../server/app.py#L710)、[server/app.py:741](../server/app.py#L741) |
| 出站域名和状态处理 | 平台令牌与消息地址固定在 `server/wecom.py`，间接助手地址固定在 `server/agent.py`。这些是第三方接口，规格仅描述本系统路由与转发结果。企业微信出站默认直接解析 JSON，未按 HTTP 状态调用 `raise_for_status`。业务码 `40014`、`42001` 仅在发送时触发刷新令牌并重试一次，`60020` 转成配置提示，其他非零码抛通用错误，发送结果缺失 `errcode` 时按 0 处理。网络和响应解析异常没有独立的企业微信错误响应映射。 [server/wecom.py:22](../server/wecom.py#L22)、[server/wecom.py:118](../server/wecom.py#L118)、[server/wecom.py:157](../server/wecom.py#L157)、[server/agent.py:18](../server/agent.py#L18)、[docs/API_SPEC.md:251](API_SPEC.md#L251) |
| 异步应答与推送开关 | 聊天超过 4 秒时 HTTP 先确认接收。后续仅在推送启用且关键配置齐全时发消息，失败写日志。同步回调和管理推送测试没有这项 `enabled` 前置判断。规格已描述异步分支，观察回调 200 只能确认当次 HTTP 回执。 [server/wecom.py:124](../server/wecom.py#L124)、[server/wecom.py:218](../server/wecom.py#L218)、[server/wecom.py:292](../server/wecom.py#L292)、[server/app.py:776](../server/app.py#L776) |

#### 跳过、未使用或重复的接口

- 企业微信平台调用的 Z.T.L 接口只有上表两个回调。其余 **56 个组合**为小程序「实际调用的服务端接口」表中全部 29 项，加上小程序「跳过或未使用的服务端接口」表中除这两个回调外的 27 项。企业微信的配置读写和推送测试是管理入口，平台自身不调用。 [docs/API_SPEC.md](API_SPEC.md)、[server/app.py:751](../server/app.py#L751)
- 聊天、读取待确认动作、确认或取消、生成简报都在回调处理器内直接调用共享服务或存储，对应的 `/v1/agent/*` HTTP 路由被跳过。提醒由后台任务读取待发记录并主动推送，平台也不轮询 `GET /v1/reminders/pending`。 [server/wecom.py:254](../server/wecom.py#L254)、[server/wecom.py:272](../server/wecom.py#L272)、[server/wecom.py:281](../server/wecom.py#L281)、[server/jobs.py:298](../server/jobs.py#L298)
- 同一条正常文本回调在 4 秒内完成时直接返回加密回复，超时分支才可能主动发送。非空 `MsgId` 走本地去重，重复消息返回 `success`。发送遇到失效令牌业务码时，同一消息请求会在刷新令牌后重试一次。通知出站失败时待发记录保留，后续任务可再次发送。 [server/wecom.py:256](../server/wecom.py#L256)、[server/wecom.py:269](../server/wecom.py#L269)、[server/wecom.py:292](../server/wecom.py#L292)、[server/wecom.py:158](../server/wecom.py#L158)、[server/store.py:959](../server/store.py#L959)、[server/jobs.py:298](../server/jobs.py#L298)

## Web 端

按项目地图，Web 端是云端业务服务，浏览器访问入口为公开备案首页。首页由 FastAPI 直接渲染，模板使用内联样式，未声明脚本、表单或外部资源加载。仓库根目录的 `report.html` 为研发报告与界面预览，发布清单未包含它。本节依据源码静态核对。 [docs/PROJECT_MAP.md:11](PROJECT_MAP.md#L11)、[docs/PROJECT_MAP.md:138](PROJECT_MAP.md#L138)、[server/landing.py:31](../server/landing.py#L31)、[report.html:6](../report.html#L6)、[shared/release-layout.json:5](../shared/release-layout.json#L5)

### 实际调用的接口

| 发起方 | 方法与路径或地址 | 请求与用途 |
| --- | --- | --- |
| 浏览器 | `GET /` | 访问 Z.T.L 站点根地址时发起页面导航。公开访问，无鉴权、查询参数或请求体。成功返回 200 `text/html; charset=utf-8`。经 HTTP 访问时，Nginx 先返回 301，浏览器再请求 HTTPS。 [server/app.py:730](../server/app.py#L730)、[server/nginx.conf:8](../server/nginx.conf#L8)、[docs/API_SPEC.md:202](API_SPEC.md#L202) |
| 浏览器，用户点击 | `GET https://beian.miit.gov.cn/` | 配置了 `icpNumber` 才显示链接。备案号用于显示，未拼入 URL。 [server/landing.py:13](../server/landing.py#L13) |
| 浏览器，用户点击 | `GET https://beian.mps.gov.cn/` | 配置了 `mpsNumber` 才显示链接，附浏览器片段 `#/query/webSearch?code=<号码中的数字>`。片段由目标站点页面读取，HTTP 请求的路径为 `/`。 [server/landing.py:21](../server/landing.py#L21) |

反向代理将 HTTPS 请求转给 `http://api:8000`，保留请求方法、路径及查询参数。HTTP 下的 `/.well-known/acme-challenge/` 静态路径供证书验证方访问。备案首页未发起该请求。 [server/nginx.conf:2](../server/nginx.conf#L2)、[server/nginx.conf:20](../server/nginx.conf#L20)

云服务运行时发起以下上游调用。`API_SPEC.md` 描述 Z.T.L 的入站接口，下表记录它们实际依赖的网络调用。

| 触发入口 | 出站方法与地址 | 鉴权、数据与用途 |
| --- | --- | --- |
| 设备配对或重新登录 | `GET https://api.weixin.qq.com/sns/jscode2session` | 查询 `appid`、`secret`、`js_code`、`grant_type=authorization_code`，读取 `openid`。优先用专用小程序配置，逐项回退到共享设置。 [server/app.py:249](../server/app.py#L249)、[server/app.py:325](../server/app.py#L325)、[server/app.py:338](../server/app.py#L338) |
| 天气接口或后台刷新 | `GET https://restapi.amap.com/v3/weather/weatherInfo` | 查询 `key`、`city`、`extensions=base`，读取首条实时天气的 `temperature` 与 `weather`。普通读取可复用 1200 秒内的缓存。 [server/jobs.py:193](../server/jobs.py#L193)、[server/jobs.py:214](../server/jobs.py#L214)、[server/jobs.py:411](../server/jobs.py#L411) |
| 后台节假日同步，首选 | `GET https://fastly.jsdelivr.net/gh/NateScarlet/holiday-cn@master/{year}.json` | 无鉴权。取当年与次年的 `days[]`，消费 `date`、`name`、`isOffDay`。 [server/almanac.py:11](../server/almanac.py#L11)、[server/almanac.py:17](../server/almanac.py#L17)、[server/jobs.py:311](../server/jobs.py#L311) |
| 后台节假日同步，回退 | `GET https://raw.githubusercontent.com/NateScarlet/holiday-cn/master/{year}.json` | 首选请求异常、非 200 或没有可用数据时尝试，使用相同字段。请求两个来源都失败时没有新数据写入，黄历读已有缓存或内置表。 [server/almanac.py:27](../server/almanac.py#L27)、[server/almanac.py:49](../server/almanac.py#L49)、[server/jobs.py:311](../server/jobs.py#L311) |
| 助手聊天、连通性测试、简报，以及搜索结果总结 | `POST https://api.deepseek.com/chat/completions` | `Authorization: Bearer <apiKey>` 和 JSON `model`、`messages`、`temperature`。JSON 模式附 `response_format`。读取 `choices[0].message.content`。 [server/agent.py:76](../server/agent.py#L76)、[server/agent.py:98](../server/agent.py#L98)、[server/agent.py:123](../server/agent.py#L123)、[server/agent.py:264](../server/agent.py#L264)、[server/agent.py:328](../server/agent.py#L328) |
| 助手选择联网搜索且配置启用 | `POST https://api.deepseek.com/v1/tools/search` | 使用同一 Bearer 鉴权，JSON 包含 `query`、`count=5`、`need_content=false`，读取 `results`。 [server/agent.py:110](../server/agent.py#L110)、[server/agent.py:248](../server/agent.py#L248) |
| 企业微信出站取令牌 | `GET https://qyapi.weixin.qq.com/cgi-bin/gettoken` | 查询 `corpid`、`corpsecret`，读取并缓存 `access_token`。 [server/wecom.py:22](../server/wecom.py#L22)、[server/wecom.py:128](../server/wecom.py#L128) |
| 企业微信提醒、异步回复、管理推送测试 | `POST https://qyapi.weixin.qq.com/cgi-bin/message/send` | 查询 `access_token`，JSON 含 `touser`、`msgtype=text`、`agentid`、`text.content`、`safe=0`。业务错误码及令牌刷新行为见本文件企业微信章节。 [server/wecom.py:144](../server/wecom.py#L144)、[server/wecom.py:183](../server/wecom.py#L183)、[server/wecom.py:296](../server/wecom.py#L296)、[server/app.py:776](../server/app.py#L776) |
| 邮件命令或后台收取 | IMAP over TLS，账号配置的 `server:port` | 用 `address` 和 `code` 登录，读取能力并在支持时发送 `ID`，以只读或读写模式打开 `INBOX`。同步和历史发 `UID SEARCH` 与 `UID FETCH`，正文与恢复按 UID 获取，后台标已读走 `UID STORE`。 [server/jobs.py:54](../server/jobs.py#L54)、[server/jobs.py:89](../server/jobs.py#L89)、[server/jobs.py:121](../server/jobs.py#L121)、[server/jobs.py:149](../server/jobs.py#L149)、[shared/mail_worker.py:32](../shared/mail_worker.py#L32)、[shared/mail_worker.py:154](../shared/mail_worker.py#L154)、[shared/mail_worker.py:213](../shared/mail_worker.py#L213)、[shared/mail_worker.py:238](../shared/mail_worker.py#L238) |

### 与 API 契约的差异

| 项目 | 核对结果 |
| --- | --- |
| 首页的路径、鉴权与字段 | `GET /` 的方法、路径、公开访问和 HTML 响应均符合规范。模板使用 `siteTitle`、`siteSubtitle`、`ownerName`、`icpNumber`、`mpsNumber`，与 `SiteConfig` 键名一致。配置由处理器直接读取。 [server/landing.py:6](../server/landing.py#L6)、[server/app.py:730](../server/app.py#L730)、[docs/API_SPEC.md:191](API_SPEC.md#L191)、[docs/API_SPEC.md:202](API_SPEC.md#L202) |
| 首页错误处理 | 模板没有客户端请求层或按状态码分支，首页加载时的 HTTP 错误交由浏览器显示。规范中的 401/403 属于受保护业务接口，首页无需令牌。 [server/landing.py:31](../server/landing.py#L31)、[docs/API_SPEC.md:9](API_SPEC.md#L9)、[docs/API_SPEC.md:14](API_SPEC.md#L14) |
| 公网跳转端口 | `https://$host$request_uri` 的目标省略端口，默认发布到 443 时与规范一致。若用 Compose 的 `ZTL_PORT` 将 HTTPS 直接发布到非 443 端口，而外部没有 443 转发，从 HTTP 进入仍被重定向到默认 HTTPS 端口。直接输入实际 HTTPS 地址不经过此跳转。 [server/nginx.conf:8](../server/nginx.conf#L8)、[server/compose.yaml:24](../server/compose.yaml#L24)、[docs/API_SPEC.md:19](API_SPEC.md#L19) |
| 固定 URL | 首页硬编码两条备案站导航链接，云服务硬编码上表八个第三方 HTTP 目标，其中两条节假日 URL 指向随 `master` 变化的数据。IMAP 主机由邮箱账号配置提供。`http://api:8000` 固定在 Nginx 配置中，指向 Compose 服务名。首页 HTML 无 Z.T.L 公网基础 URL。 [server/landing.py:15](../server/landing.py#L15)、[server/landing.py:25](../server/landing.py#L25)、[server/almanac.py:11](../server/almanac.py#L11)、[shared/mail_worker.py:165](../shared/mail_worker.py#L165)、[server/nginx.conf:21](../server/nginx.conf#L21)、[server/compose.yaml:2](../server/compose.yaml#L2) |
| 公安备案链接的数据边界 | 站点配置接口只限制长度，`mpsNumber` 非空就渲染链接。模板抽取数字，若配置值没有数字，生成的片段会带空的 `code=`。`SiteConfig` 的字符串字段定义与此实现一致，规范没有承诺该值能被目标站点查询。 [server/app.py:788](../server/app.py#L788)、[server/landing.py:21](../server/landing.py#L21)、[docs/API_SPEC.md:201](API_SPEC.md#L201) |
| 微信登录的上游状态映射 | `jscode2session` 调用直接解析 JSON，无独立 HTTP 状态或 `errcode` 判断。上游若返回非 2xx 但可解析为无 `openid` 的 JSON，服务会返回 401。连接、JSON 解析等异常则映射为 502。规范列出了 401 和 502，尚未区分上游服务拒绝与无效登录凭证可能共用 401 的情况。 [server/app.py:258](../server/app.py#L258)、[docs/API_SPEC.md:63](API_SPEC.md#L63) |
| 其他上游错误和回退 | 天气把上游失败压入 200 的 `error` 并尽量保留缓存，邮件命令用 200 的 `{ok:false,error}` 表达失败，助手聊天或连通性测试按规范映射 502，简报生成失败回退到模板。节假日同步跳过失败来源，企业微信发送切换令牌与错误分支见本文件企业微信章节。此处没有浏览器端对这些业务状态的处理。 [server/jobs.py:214](../server/jobs.py#L214)、[server/app.py:302](../server/app.py#L302)、[server/app.py:178](../server/app.py#L178)、[server/agent.py:350](../server/agent.py#L350)、[server/almanac.py:27](../server/almanac.py#L27)、[server/wecom.py:157](../server/wecom.py#L157) |

### 跳过、未使用或重复的服务端接口

浏览器首页使用 58 个注册组合中的 `GET /`。其余 **57 个**组合均无该页面的调用点。云服务为这些路径提供处理器，其内部任务和出站调用没有经 HTTP 回调自身业务接口。读取站点设置时，首页直接调用 `store.get_site_config()`，跳过同样读取该存储的 `GET /v1/site/config`。 [server/app.py:730](../server/app.py#L730)、[server/app.py:784](../server/app.py#L784)、[server/jobs.py:368](../server/jobs.py#L368)、[docs/API_SPEC.md](API_SPEC.md)

| 功能 | Web 首页未调用的方法与路径 |
| --- | --- |
| 健康、同步、天气（4） | `GET /health`、`POST /v1/mutate`、`GET /v1/changes`、`GET /v1/weather/{city}`。 |
| 设备与配对（5） | `POST /v1/devices/pair-code`、`POST /v1/devices/pair`、`POST /v1/devices/relogin`、`GET /v1/devices`、`DELETE /v1/devices/{device_id}`。 |
| 日历与黄历（8） | `GET /v1/calendar/agenda`、`GET /v1/calendar/occurrences`、`GET /v1/calendar/items`、`POST /v1/calendar/items`、`PUT /v1/calendar/items/{item_id}`、`DELETE /v1/calendar/items/{item_id}`、`POST /v1/calendar/occurrences/action`、`GET /v1/calendar/almanac`。 |
| 纸条与书签（5） | `GET /v1/notes`、`POST /v1/notes`、`PUT /v1/notes/order/{category}`、`PUT /v1/notes/{note_id}`、`DELETE /v1/notes/{note_id}`。 |
| 密库（7） | `GET /v1/vault`、`GET /v1/vault/catalog`、`GET /v1/vault/items/{item_id}`、`PUT /v1/vault/meta`、`POST /v1/vault/items`、`PUT /v1/vault/items/{item_id}`、`DELETE /v1/vault/items/{item_id}`。 |
| 邮件与屏蔽（6） | `POST /v1/mail`、`GET /v1/mail/messages`、`POST /v1/mail/flags`、`GET /v1/mail/mutes`、`POST /v1/mail/mutes`、`DELETE /v1/mail/mutes`。 |
| 设置、迁移、提醒、站点（7） | `GET /v1/settings/public`、`POST /v1/migration/import`、`GET /v1/reminders/pending`、`GET /v1/miniprogram/config`、`PUT /v1/miniprogram/config`、`GET /v1/site/config`、`PUT /v1/site/config`。 |
| 助手（10） | `GET /v1/agent/config`、`PUT /v1/agent/config`、`GET /v1/agent/history`、`GET /v1/agent/actions/pending`、`DELETE /v1/agent/history`、`POST /v1/agent/chat`、`POST /v1/agent/test`、`POST /v1/agent/actions/{action_id}/confirm`、`POST /v1/agent/actions/{action_id}/cancel`、`POST /v1/agent/daily-brief`。 |
| 企业微信（5） | `GET /v1/wecom/callback`、`POST /v1/wecom/callback`、`GET /v1/wecom/config`、`PUT /v1/wecom/config`、`POST /v1/wecom/test`。 |

- 首页没有轮询、自动重试或重复的 API 调用点。通过 HTTP 进入时发生 HTTP 到 HTTPS 的导航，FastAPI 只处理 HTTPS 代理后的首页请求。用户再次导航或刷新可重新请求。 [server/landing.py:31](../server/landing.py#L31)、[server/nginx.conf:8](../server/nginx.conf#L8)、[server/nginx.conf:20](../server/nginx.conf#L20)
- 后台邮件和天气、节假日同步、提醒交付直接调用服务函数或存储，分别跳过相应的 `/v1/mail`、`/v1/weather/{city}`、`/v1/calendar/almanac`、`/v1/reminders/pending` HTTP 路径。出站有条件性多次调用，主要是节假日按年和来源回退、天气强制刷新、助手联网搜索后的第二次聊天请求、企业微信令牌失效后的重发和 IMAP 批次或重试。 [server/jobs.py:298](../server/jobs.py#L298)、[server/jobs.py:311](../server/jobs.py#L311)、[server/jobs.py:368](../server/jobs.py#L368)、[server/almanac.py:27](../server/almanac.py#L27)、[server/agent.py:248](../server/agent.py#L248)、[server/wecom.py:157](../server/wecom.py#L157)、[shared/mail_worker.py:246](../shared/mail_worker.py#L246)

