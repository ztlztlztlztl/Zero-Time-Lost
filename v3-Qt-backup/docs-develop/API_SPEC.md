# Z.T.L v3.2 服务端 API

依据当前工作区的 [项目地图](PROJECT_MAP.md) 和 [FastAPI 入口](../server/app.py) 静态核对。应用注册了 **59 个 HTTP 方法与路径组合**，WebSocket 和 RPC 路由均未注册。FastAPI 的 OpenAPI、Swagger UI 和 ReDoc 路由已关闭。

## 公共约定

| 鉴权 | 请求要求 |
| --- | --- |
| 公开 | 无需 `Authorization`。设备配对、重新登录和企业微信回调的凭证见各接口。 |
| 客户端 | `Authorization: Bearer <token>`，使用服务端管理令牌或有效且未撤销的设备令牌。 |
| 管理 | `Authorization: Bearer <token>`，使用服务端 `ZTL_TOKEN`。服务启动时要求该令牌至少 32 字符。 |

- JSON 请求体使用 `Content-Type: application/json`。企业微信 POST 回调直接读取原始请求体。应用没有定义其他通用必填请求头。
- 应用为经过 HTTP 中间件并取得响应的请求生成 `X-Request-ID`，值为 32 位十六进制字符串。测试机直连 Uvicorn 和经过 Nginx 的未捕获应用异常均返回 500，`Content-Type: text/plain; charset=utf-8`，正文为 `Internal Server Error`，无 `X-Request-ID`。Nginx 自行生成的超限 413 和 ACME 文件缺失 404 为 `text/html`，使用 Nginx 默认错误页，无 `X-Request-ID`。代理转发的应用 401 保留 JSON 正文和请求 ID。
- 接口表中的成功响应默认是 HTTP 200 JSON。参数列的「—」表示该处理器没有声明路径参数、查询参数或请求体。查询参数和模型字段的默认值用 `=` 表示，`?` 表示字段可省略。
- 客户端和管理接口通用鉴权错误是 401 `{"detail":"访问令牌无效"}`。有效设备令牌访问管理接口时返回 403 `{"detail":"该操作仅限管理令牌"}`。
- 应用抛出的常规 HTTP 错误返回 `{"detail": string}`。FastAPI 的请求校验错误返回 422 `{"detail": [校验项, ...]}`，校验项包含 `loc`、`msg`、`type` 等字段。各表的错误列列出路由额外处理的分支。自由字典的字段类型按处理器实际读取的值记录，部分字段未经模型校验。
- 助手上游异常统一返回 502 `{detail: string, errorCode: string, requestId: string}`。错误码见助手章节。
- [部署代理](../server/nginx.conf) 的 HTTP 入口对 `/.well-known/acme-challenge/` 前缀提供静态文件。测试机上文件存在时返回 200 `text/plain`，正文与文件字节一致，文件缺失时返回 404。其余 HTTP 请求返回 301，保留路径与查询并转向 HTTPS。HTTPS 将请求代理到应用，代理请求体上限为 8 MiB，超限由 Nginx 返回 413。静态核对表明 Certbot 写入的宿主机 webroot 与 Nginx 挂载目录一致，ACME 路由优先于 HTTPS 跳转。部署脚本的仅 IP 模式默认使用自签名证书，实际域名签发和续期未执行。

## 健康、同步与天气

来源为 [路由](../server/app.py#L270)、[同步存储](../server/store.py#L188) 和 [后台任务](../server/jobs.py#L193)。

`Record` 为 `{kind: string, id: string, rev: int, payload: object, deleted: bool}`。另有业务数据中同名的 `payload.deleted` 字段，含义见日历章节。

| 方法与路径 | 鉴权 | 请求 | 200 响应 | 其他错误 |
| --- | --- | --- | --- | --- |
| `GET /health` | 客户端 | — | `{ok: true, protocol: 1, schemaVersion: 3, serverVersion: string, capabilities: string[], dataset: string, head: int, jobs: object, storage: object, databaseBytes: int}`。版本从 `release.json` 读取，缺省 `development`。`jobs` 按任务名索引 `{updated: int, error: string}`，`updated` 为 Unix 秒。`storage` 含 `objects`、`changes`、`receipts`、`mail` 四个整数计数。 | — |
| `POST /v1/mutate` | 客户端，`settings` 需管理 | JSON `{op: string, kind: string, id: string, base: int, deleted?: bool=false, payload: object}`。`op` 长 1–128，`id` 长 1–256，`base >= 0`，序列化后的 `payload` 上限 4 MiB。类型见下方。 | 写入或重放 `{ok: true, record: Record}`。版本冲突 `{ok: false, conflict: Record 或 null}`。 | 403 设备令牌写共享设置。409 操作 ID 与已提交内容不一致，或邮件状态对应只读归档。422 请求模型或业务字段验证失败。 |
| `GET /v1/changes` | 管理 | 查询 `cursor: int=0`（≥0）、`limit: int=100`（1–500）。 | `{records: Record[], cursor: int, more: bool, dataset: string}`。按修订号升序获取，空页保留输入游标。 | 409 游标超过服务端最大修订号。 |
| `GET /v1/weather/{city}` | 客户端 | 路径 `city: string`（六位 ASCII 数字）。查询 `refresh: bool=false`，为真时跳过 1200 秒的缓存时效判断。 | 对象可能含 `attempted: int`、`updated: int`（Unix 秒）、`temperature`、`weather`、`error: string`。三个城市的高德实测中，两项天气字段在刷新和缓存响应中均存在且均为 JSON 字符串，`error` 为空。服务端原样保存这两个上游值。本地模拟上游确认数字和 `null` 也会保留，刷新缺少字段时可返回旧值并填入 `error`。竞争或停机时对象可只含 `error`。 | 422 城市编码无效。 |

`/health` 的 `capabilities` 固定列出 `sync`、`mail`、`weather`、`cloud-v3`、`calendar-engine`、`almanac`、`vault`、`pairing`、`mute`、`reminders`、`desktop-reminders`、`agent`、`wecom`。

`/v1/mutate` 的 `kind` 限于以下五种。删除时跳过模型中按类别划分的 `payload` 校验，`settings` 的权限和 `mailflag` 的只读检查仍适用。

| `kind` | 非删除时的字段 |
| --- | --- |
| `calendar` | [日历事务](#日历事务与实例字段)，`payload.id` 必须等于外层 `id`。直接校验后保存。 |
| `note` | [纸条或书签](#纸条与书签字段)，`payload.id` 必须等于外层 `id`。直接校验后保存。 |
| `order` | `id` 为字符串 `"1"` 或 `"2"`，`payload.ids` 为非空字符串组成的数组，允许空数组。 |
| `settings` | `id` 为 `shared`，`payload` 为下方的共享设置对象。 |
| `mailflag` | `{address: string, uid: string, read: bool, starred: bool, hidden: bool}`，地址和 UID 均非空。外层 `id` 为 UTF-8 编码的 `address + NUL + uid` 的 SHA-256 十六进制值。 |

共享设置要求 `weather`、`mail`、`calendar` 三个对象、`noteTags: string[]`、`weatherKey: string`、`accounts: object[]`。子字段如下，依据 [设置校验](../server/validation.py#L155) 和 [任务读取逻辑](../server/jobs.py#L231)。

- `weather.savedCities?: {name: string, code: string}[]`，最多 100 个，名称非空且六位数字编码唯一。`weather.currentCityIndex?: int`，校验默认 -1，可取 -1 或有效索引。
- `mail.pollingInterval?: int`（校验默认 5，允许 -1 或 1–1440），`initialNumber?: int`（1–1000），`earlierNumber?: int`（1–100），`storageLimit?: int`（1–100000）。
- `calendar.commonTags?: string[]`，`calendar.advanceMinutesList?: int[]`。提前量为互不重复的 1–10080 分钟，空数组仅关闭提前提醒。缺少数组的旧共享配置可从 `remindTime` 秒数换算成一个提前点。提醒任务读取 `zone` 来确定扫描日期，按事务时区展示截止时间。每日简报读取 `timezone`。
- `accounts` 最多 100 项，每项含非空字符串 `address`、`server`、`port`、`code`，可含 `name: string`。地址唯一，端口为表示 1–65535 的数字字符串。
- 可含 `ai`、`wecom`、`miniProgram` 三个对象。校验接受任意子键，值限字符串、整数、布尔值或数组，数组元素没有逐项校验。已找到的业务读取是 `ai.enabled`（按真假值转换为 `aiEnabled`），以及 `miniProgram.appId`、`miniProgram.appSecret`（登录用的字符串配置，专用配置无值时逐项回退）。共享 `wecom` 对象及其余子键随共享设置存取，仓库里未找到专门读取这些键的业务处理器。现行桌面同步产出的共享对象只含上述六个必填键，助手、企业微信和小程序设置由独立配置接口保存。见[待核查项分类中的第 2 组](#待核查项分类)。

## 设备与小程序配对

来源为 [路由与微信登录解析](../server/app.py#L248) 和 [设备存储](../server/store.py#L503)。

`DeviceSession` 为 `{deviceId: string, token: string, openid: string, name: string}`。`Device` 为 `{id: string, kind: string, name: string, openid: string, createdAt: int, lastSeen: int, revoked: bool}`，时间为 Unix 秒。

| 方法与路径 | 鉴权 | 请求 | 200 响应 | 其他错误 |
| --- | --- | --- | --- | --- |
| `POST /v1/devices/pair-code` | 管理 | — | `{code: string, expiresAt: int}`。六位数字字符串可能有前导零。有效期 300 秒，`expiresAt` 为 Unix 秒，配对成功后失效。 | — |
| `POST /v1/devices/pair` | 公开 | JSON `{code?: string="", wxCode: string, name?: string="WeChat MiniProgram"}`。`code` 最长 16，成功配对需要有效配对码。`wxCode` 长 1–256，`name` 最长 64。 | `DeviceSession`。为绑定设备生成令牌，同一微信身份已有记录时替换令牌并恢复设备。 | 400 未配置小程序 AppID 或 AppSecret。401 微信凭证或配对码无效。409 已绑定其他微信账号或解析结果缺少有效微信身份。429 超出尝试预算，附 `Retry-After`（秒）。502 微信登录服务调用或响应解析异常。 |
| `POST /v1/devices/relogin` | 公开 | JSON `{wxCode: string}`，长 1–256。 | `DeviceSession`，替换原设备令牌。 | 400 未配置小程序凭证。401 微信凭证无效、设备未绑定或已解绑。429 超出尝试预算，附 `Retry-After`（秒）。502 微信登录服务调用或响应解析异常。 |
| `GET /v1/devices` | 管理 | — | `{devices: Device[]}`，含已撤销设备，按创建时间升序。 | — |
| `DELETE /v1/devices/{device_id}` | 管理 | 路径 `device_id: string`。 | `{ok: bool}`，仅实际撤销有效设备时为真。 | — |

## 日历与黄历

来源为 [路由](../server/app.py#L358)、[日历引擎](../server/calendar_engine.py)、[字段校验](../server/validation.py#L44) 和 [黄历](../server/almanac.py#L41)。

| 方法与路径 | 鉴权 | 请求 | 200 响应 | 其他错误 |
| --- | --- | --- | --- | --- |
| `GET /v1/calendar/agenda` | 客户端 | 查询 `tz: string="Asia/Shanghai"`、`showCompleted: bool=false`、`at: string=""`。 | `{now: string, tz: string, overdue: Occurrence[], upcoming: Occurrence[], summary: {today: int, todayRemaining: int, tomorrow: int, overdue: int}}`。`now` 为显示时区的 ISO 日期时间。 | 422 无效时区或 `at`。 |
| `GET /v1/calendar/occurrences` | 客户端 | 查询 `from: date`、`to: date`（含首尾，最多 401 天），`tz: string="Asia/Shanghai"`、`at: string=""`。 | `{occurrences: Occurrence[]}`。无日期的事务也可出现。 | 422 日期范围、时区或 `at` 无效。 |
| `GET /v1/calendar/items` | 客户端 | — | `{items: CalendarItem[]}`，成员是未打记录删除标志的 `payload`，可包含因单次实例删除而带 `payload.deleted=true` 的事务。 | — |
| `POST /v1/calendar/items` | 客户端 | JSON `CalendarItem`，`id` 省略或为空时生成。 | `Record`，`kind=calendar`。 | 409 ID 已存在或记录版本冲突。422 捕获到的字段或规则错误。 |
| `PUT /v1/calendar/items/{item_id}` | 客户端 | 路径 `item_id: string`。JSON 对象包含待更新的 `CalendarItem` 字段，浅合并，`null` 移除对应字段，ID 由路径决定。 | 更新后的 `Record`。 | 404 事务不存在或记录已删除。409 记录版本冲突。422 类别变更或捕获到的字段与规则错误。 |
| `DELETE /v1/calendar/items/{item_id}` | 客户端 | 路径 `item_id: string`。 | `Record`，`deleted=true`、`payload={}`。 | 404 事务不存在或记录已删除。409 记录版本冲突。 |
| `POST /v1/calendar/occurrences/action` | 客户端 | JSON `{itemId: string, key: string, action: string, values?: object={}}`。`itemId` 长 1–256，`key` 长 1–64。操作见下方。 | 更新后的 `Record`，`kind=calendar`。 | 404 事务不存在或记录已删除。409 记录版本冲突。422 操作、实例或变更值校验失败。 |
| `GET /v1/calendar/almanac` | 客户端 | 查询 `from: date`、`to: date`（含首尾，最多 401 天）。 | `{days: [{date: string, lunarMonth: string, lunarDay: string, solarTerm: string, festivals: string[], statutory: object 或 null, subtitle: string}, ...]}`。`statutory` 有值时为 `{name: string, isOffDay: bool, badge: "休" 或 "班"}`。 | 422 日期范围无效或黄历处理抛出 `ValueError`。 |

`from` 和 `to` 使用 `YYYY-MM-DD`。非空 `at` 须为带偏移或 `Z` 的 ISO 日期时间。`at` 为空时以 `tz` 严格解析时区，名称无效返回 422。`at` 有效时直接使用该时间，显示时区无效会退回 `Asia/Shanghai`，议程的 `tz` 字段仍回显入参。

### 日历事务与实例字段

`CalendarItem` 为业务对象。下列默认值表示处理时的取值，返回的 `payload` 只包含实际保存的键。

| 字段 | 类型与约束 |
| --- | --- |
| `id`、`title` | 字符串。`title` 必须非空，创建接口生成缺省 ID。 |
| `type`、`repeat` | 字符串。`type` 为 `ddl`（缺省）、`label`、`interval`，`repeat` 为 `none`（缺省）、`daily`、`weekly`、`monthly`。 |
| `hasDue`、`due`、`start`、`zone`、`labelDate` | `hasDue: bool=false`。有截止时间时须提供 ISO 日期时间字符串 `due`，循环必须有时间。区间还需要同一天且早于 `due` 的 `start: string`。`zone: string` 为 IANA 时区，新增默认 `Asia/Shanghai`。全天标签要求有日期且无循环，保存时从 `due` 派生 `labelDate`（`YYYY-MM-DD`）。 |
| `note`、`tags`、`priority` | `note` 和 `tags` 为字符串，`tags` 用英文逗号分隔，最多三个。桌面编辑器写入整数 `priority=1`（加星）或 `0`（未加星），桌面端以整数读取。服务端展开实例时依次取实例值、事务值或 0。专用接口保存全天标签时清空备注与标签并置 `priority=0`。其他透传场景未对该字段限制类型或范围。 |
| `paused`、`done`、`deleted`、`remind`、`advanceMinutes`、`pauseWindows` | 前四项为布尔值，标签和区间在保存时关闭提醒。单项 `advanceMinutes` 是历史数据，提前提醒取共享设置的 `advanceMinutesList`。桌面暂停时追加 `{from: int, to: 0}`，恢复时把最后一项的 `to` 填为当前 Unix 秒。提醒任务在 `from <= 触发时间 < to` 时抑制提醒，`to=0` 表示无上界。 |
| `weekdays`、`monthdays` | 互不重复的整数数组，分别允许 1–7（ISO 星期）和 1–31。每周循环须选择日期，每月循环缺省取首次日期的日号，显式提供时须非空。 |
| `countLimited`、`countLimit`、`remainingCount`、`until`、`repeatLast` | 布尔值、整数、整数、日期字符串、日期字符串。`countLimited=true` 时 `countLimit` 为 1–1000000，末次不能超出 9999 年。专用保存接口在限次循环上接受 `remainingCount`（1–1000000），将其换算为 `countLimit`，移除输入的 `remainingCount` 并重新计算 `repeatLast`。`until` 用于限定循环日期。 |
| `excluded`、`consumed`、`templateHistory` | 前两项为 `YYYY-MM-DD` 字符串数组。历史模板数组元素为 `{from: date, until: ISO 日期时间字符串, fields: object}`，`fields` 覆盖事务字段后接受校验。 |
| `createdAt`、`revision`、`identity`、`identityRoot` | 专用接口补齐 `createdAt`（新建时为 Unix 毫秒）并维护整数 `revision`，单次事务保存时设定字符串 `identity`。循环实例使用可选字符串 `identityRoot` 生成稳定标识。这些字段经同步或自由字典传入时的完整类型约束 [NEEDS CHECK]。 |
| `instances` | 以 `key` 索引对象。循环实例的键为 `YYYY-MM-DD`。实例中 `done`、`deleted` 校验为布尔值，`due`、`start` 校验为 ISO 日期时间字符串，区间实例也校验起止顺序与日期。引擎使用 `title`、`note`、`tags`、`identity`、`snoozeVersion`（字符串）和 `priority`、`snooze`、`revision`（整数），其中 `snooze` 为 Unix 秒或 0。扩展字段透传类型 [NEEDS CHECK]。 |

`Occurrence` 固定输出以下键。自由字典透传的值参考上表的类型限制。

- 字符串字段为 `taskId`、`key`、`identity`、`type`、`title`、`note`、`tags`、`repeat`、`due`、`start`、`date`、`state`、`issue`。`due` 和 `start` 为显示时区的 ISO 日期时间或空串，`date` 为日期字符串或空串。
- 布尔字段为 `done`、`deleted`、`paused`、`overdue`。数值字段为 `priority`、`createdAt`、`snooze` 和 `remaining`（限次循环剩余次数，否则为 `null`）。

实例操作支持以下值。通常使用返回的 `Occurrence.key`，即循环日期、单次事务原始 `due` 或 `undated`。处理器对循环校验是否仍在计划内及是否已移除，单次事务的 `key` 无对应的存在性校验。

| `action` | `values` 与写入行为 |
| --- | --- |
| `complete` | 无业务字段。仅 DDL，把实例 `done` 设为真。 |
| `uncomplete` | 无业务字段。清除实例的 `done`。 |
| `delete_occurrence` | 无业务字段。单次事务设定 `payload.deleted=true`，循环事务把该日期加入 `excluded`。 |
| `snooze` | `minutes?: int=10`（1–1440），仅接受未完成的 DDL。引擎写入 `snooze` 和 `snoozeVersion`，此分支未单独校验事务是否有截止时间。 |
| `override` | 可选 `title`、`note`、`tags`（桌面读取为字符串）、`priority`（桌面读取为整数）、`due` 和 `start`（ISO 日期时间字符串）。其他键报 422。服务端将允许的键直接合并到实例，再校验 `due`、`start` 和区间起止规则。对该实例的 `title`、`note`、`tags`、`priority` 未另作类型或取值校验。 |

## 纸条与书签

来源为 [路由](../server/app.py#L429)、[记录处理](../server/record_service.py#L11) 和 [字段校验](../server/validation.py#L222)。

| 方法与路径 | 鉴权 | 请求 | 200 响应 | 其他错误 |
| --- | --- | --- | --- | --- |
| `GET /v1/notes` | 客户端 | 查询 `includeDesktopOnly?: bool`，缺省时管理令牌为真、设备令牌为假，显式传值时采用该值。 | `{notes: Note[], orders: {"1": string[], "2": string[]}}`。条目按所属类别的排序位置再按标题排序。 | — |
| `POST /v1/notes` | 客户端 | JSON `Note`，缺省 ID 由服务端生成。 | `Record`，`kind=note`，并将条目加入排序。 | 409 ID 已存在或记录版本冲突。422 纸条或书签字段校验失败。 |
| `PUT /v1/notes/order/{category}` | 客户端 | 路径 `category: string` 为 `"1"` 或 `"2"`。JSON `{ids: string[]}`，最多 100000 项。 | `{ok: true, ids: string[]}`。 | 409 排序记录版本冲突。 |
| `PUT /v1/notes/{note_id}` | 客户端 | 路径 `note_id: string`。JSON 对象包含待更新的 `Note` 字段，浅合并非 `null` 值，ID 由路径决定。 | 更新后的 `Record`。 | 404 条目不存在或记录已删除。409 记录版本冲突。422 类别变更或字段校验失败。 |
| `DELETE /v1/notes/{note_id}` | 客户端 | 路径 `note_id: string`。 | `Record`，`deleted=true`、`payload={}`，并从排序移除。 | 404 条目不存在或记录已删除。409 纸条或排序记录版本冲突。 |

### 纸条与书签字段

`Note` 含 `id?: string`、非空 `title: string`、`kind: int`、`tags?: string`（英文逗号分隔，最多三个）。

- `kind=2` 时是纸条，可含 `body: string`，校验缺省为 `""`。
- `kind=1` 时是书签。专用保存接口和同步要求 `targetType="website"` 或 `desktopOnly=true`。`target: string` 通常为带主机名的 HTTP(S) URL。`desktopOnly=true` 且 `targetType` 为 `file` 或 `folder` 时，`target` 为非空路径字符串。
- 桌面端同步的可选扩展字段包括 `createdAt: string`（新建时生成带毫秒的 UTC ISO 日期时间，用于桌面列表排序）和网站书签的 `browser: string`（`default`、`edge`、`chrome`，缺省使用 `default`）。小程序创建纸条和书签时省略这两项。服务端专用保存接口保留其他非 `null` 字段并生成缺省 ID，现有纸条校验不解析 `createdAt` 或 `browser`。

## 密库

来源为 [路由](../server/app.py#L482)、[密库存储](../server/store.py#L345) 和 [字段校验](../server/validation.py#L183)。

- `CipherBlock` 为 `{nonce: string, tag: string, cipher: string}`，各字段为 Base64，解码后 `nonce` 为 12 字节、`tag` 为 16 字节、`cipher` 非空。`cipher` 最多 6291456 个 Base64 字符。
- `VaultMetaInput` 为 `{kdf: "PBKDF2-SHA256-600000", salt: string, verifier: CipherBlock}`，`salt` 为编码 16 字节的 Base64。响应中的 `VaultMeta` 增加 `updatedAt: int`（Unix 秒）和 `rev: int`。
- `VaultItemInput` 为 `{id: string, title: string, cipher: CipherBlock}`，ID 和标题均须非空。响应中的 `VaultItem` 增加 `createdAt: int`、`updatedAt: int`（Unix 秒）和 `rev: int`。`VaultCatalogItem` 包含同样的 ID、标题、时间和版本字段。

以下写入中的 `base` 为非负修订号，`op` 为可选字符串操作 ID，JSON 请求中的 `op` 最长 128。有效的同一 `op` 与相同内容重放时返回已记录的结果，内容不同返回 422。删除接口的查询 `op` 无长度限制。

| 方法与路径 | 鉴权 | 请求 | 200 响应 | 其他错误 |
| --- | --- | --- | --- | --- |
| `GET /v1/vault` | 客户端 | — | `{meta: VaultMeta 或 null, items: VaultItem[]}`，返回未删除条目的密文。 | — |
| `GET /v1/vault/catalog` | 客户端 | — | `{meta: VaultMeta 或 null, items: VaultCatalogItem[]}`，目录条目形状为 `{id, title, createdAt, updatedAt, rev}`。 | — |
| `GET /v1/vault/items/{item_id}` | 客户端 | 路径 `item_id: string`。 | `{item: VaultItem}`。 | 404 条目不存在或已删除。 |
| `PUT /v1/vault/meta` | 客户端 | JSON `{meta: VaultMetaInput, base?: int 或 null, items?: VaultItemInput[] 或 null, op?: string 或 null}`。若提供 `items` 数组，则其 ID 必须与全部现存条目一一对应。 | `{ok: true, meta: VaultMeta}`。版本冲突为 `{ok: false, conflict: VaultMeta 或 null}`。省略 `base` 时跳过版本检查。 | 422 密库字段无效、操作 ID 内容不同、重加密条目集合不吻合，或有条目时更换盐值却未同时提交条目。 |
| `POST /v1/vault/items` | 客户端 | JSON `{item: VaultItemInput, base?: int 或 null, op?: string 或 null}`，缺省 `base` 视为 0。 | `{ok: true, item: VaultItem}` 或版本冲突 `{ok: false, conflict: VaultItem 或 null}`。提供匹配的修订号时可更新条目。 | 422 密库未初始化、条目字段无效或操作 ID 内容不同。 |
| `PUT /v1/vault/items/{item_id}` | 客户端 | 路径 `item_id: string`。JSON 同上，`item.id` 必须等于路径值，未提供 `base` 时采用当前版本。 | `{ok: true, item: VaultItem}` 或版本冲突 `{ok: false, conflict: VaultItem 或 null}`。可以写入此前不存在的 ID。 | 422 ID 不匹配、密库未初始化、条目字段无效或操作 ID 内容不同。 |
| `DELETE /v1/vault/items/{item_id}` | 客户端 | 路径 `item_id: string`。查询 `base?: int`、`op?: string`。 | `{ok: true, deleted: bool}`，不存在或已删除时 `deleted=false`。现存条目版本冲突为 `{ok: false, conflict: VaultItem}`。 | 422 操作 ID 内容不同。 |

## 邮件与屏蔽规则

来源为 [邮件命令路由](../server/app.py#L302)、[邮件查询与状态路由](../server/app.py#L522)、[邮件任务](../server/jobs.py#L83)、[分页查询](../server/store.py#L242)、[邮件工作进程](../shared/mail_worker.py#L125) 和 [屏蔽规则存储](../server/store.py#L454)。

新获取的 `MailBrief` 为 `{id: string, from: string, subject: string, date: int, dateSource: string}`，ID 为 `<UIDVALIDITY>:<UID>`，`date` 为 Unix 秒，`dateSource` 由当前工作进程填入 `header`、`internal` 或 `received`。`MailMessage` 保留已存邮件负载并附加 `id: string`、`account: string`、`uid: string` 和布尔字段 `read`、`starred`、`hidden`、`muted`、`legacy`、`readOnly`。仓库的 v2 和 v3 发布包均生成上述五个摘要字段。测试机用旧版表结构升级后实测，完整摘要字段原样返回，缺失的摘要键仍缺失，已有的 `null` 和额外键保持原值。历史额外字段的键名和值类型取决于保存的 JSON，API 没有固定扩展字段清单。

`Mute` 为 `{pattern: string, kind: "address" 或 "domain", reason: string}`，列表项另含 `createdAt: int`（Unix 秒）。规则支持邮箱地址、域名或带 `@` 前缀的域名。存储前去除首尾空白、转小写并移除域名规则开头的 `@`，域名规则同时匹配子域名。

| 方法与路径 | 鉴权 | 请求 | 200 响应 | 其他错误 |
| --- | --- | --- | --- | --- |
| `POST /v1/mail` | 客户端 | JSON `{address: string, command: string, id?: string="", cursor?: int=0, validity?: string="", before?: int=0, force?: bool=false, retryUids?: int[]=[]}`。`address` 长 1–320，`cursor` 和 `before` ≥0，`retryUids` 最长 200。`command` 与实际读取的字段见下方。 | `{ok: true, data: object}`。命令失败时为 `{ok: false, error: string}`，包括未配置该邮箱及邮件访问失败。 | — |
| `GET /v1/mail/messages` | 客户端 | 查询 `account: string=""`、`category: string="all"`（`all`、`unread`、`starred` 或 `deleted`）、`includeMuted: bool=true`、`includeDeleted: bool=false`、`limit: int=100`（1–500）、`offset: int=0`（≥0）、`snapshot?: int`（≥0）、`before?: string`、`after: int=0`（≥0）、`uidFormat: string="numeric"`（`numeric` 或 `full`）。 | `{messages: MailMessage[], total: int, unreadCount: int, snapshot: int, more: bool, nextCursor: string}`。游标供下一页的 `before` 使用，有结果即返回游标，空页为 `""`。 | 400 分页游标格式无效。 |
| `POST /v1/mail/flags` | 客户端 | JSON `{address: string, uid: string, read?: bool, starred?: bool, hidden?: bool}`。地址和 UID 会转换成字符串并修剪，空值报错。只应用实际为布尔值的状态字段。 | `Record`，`kind=mailflag`、`payload={address, uid, read, starred, hidden}`。无原状态时各标志默认假。数字 UID 先解析为完整 ID，非数字 UID 直接作为标识。 | 404 数字 UID 无匹配。409 旧账号归档只读、数字 UID 匹配多条或记录版本冲突。422 地址或 UID 为空。 |
| `GET /v1/mail/mutes` | 客户端 | — | `{mutes: Mute[]}`，每项另含 `createdAt`。 | — |
| `POST /v1/mail/mutes` | 客户端 | JSON `{pattern: string, reason?: string=""}`。`pattern` 长 1–330 且规范化后最长 320，`reason` 最长 200。 | 添加或覆盖后的 `Mute`。 | 422 屏蔽规则无效。 |
| `DELETE /v1/mail/mutes` | 客户端 | 必填查询 `pattern: string`。 | `{ok: bool}`，存在并移除时为真。 | 422 屏蔽规则无效。 |

邮件命令的 `data` 结构如下。请求模型接受 `retryUids`，路由调用链使用服务端保存的重试状态。

| `command` | 使用的请求字段（另含 `address`） | `data` |
| --- | --- | --- |
| `sync` | `cursor`、`validity`、`force`。若 `validity` 与服务器不同则从游标 0 读取。仅 `force=true` 时本次命令尝试主动收取。 | `{messages: MailBrief[], validity: string, cursor: int, remaining: int, warning: string}`，摘要增加 `muted: bool`。最多返回 100 封，`remaining` 满页为 1，其余为 0。强制收取失败但仍有邮箱状态时可返回缓存，失败信息放在 `warning`。 |
| `history` | `before`、`validity`。有效且匹配的 `validity` 与正数 `before` 用来获取该 UID 之前的邮件。 | `{messages: MailBrief[], validity: string, cursor: int, retryUids: int[], missingUids: int[], remaining: int, warning: string}`。 |
| `body` | `id` 为有效的 `<UIDVALIDITY>:<UID>`。 | `{body: string}`，正文渲染为 HTML，可能为空。 |
| `restore` | `id` 为有效的 `<UIDVALIDITY>:<UID>`。 | `{message: MailBrief}`，从当前邮箱获取单封摘要。 |

邮件列表按收件时间降序、账号升序、完整 ID 降序和内部行号升序排列。`snapshot` 是行号上界（缺省用当前最大行号），`after` 是行号的排他下界。`before` 为上一页 `nextCursor`，其内容是 URL-safe Base64 编码的 JSON 数组 `[收件时间整数, 账号字符串, 完整ID字符串, 行号整数, 总数整数, 未读数整数]`，使用游标时沿用其中两个计数。`category=deleted` 只选隐藏项，其他类别通常排除隐藏项，可用 `includeDeleted=true` 纳入。`unreadCount` 统计账号和行号范围内未隐藏、未屏蔽的未读邮件。对于未配置账号的归档，`legacy` 和 `readOnly` 为真，`uid` 是 `legacy:` 加完整 ID。已配置账号的 `uid` 取数字后缀或完整 ID，取决于 `uidFormat`。

## 设置、迁移、待发提醒与首页

来源为 [设置及迁移路由](../server/app.py#L600)、[迁移和提醒存储](../server/store.py#L638)、[小程序配置存储](../server/store.py#L1038) 和 [站点配置及首页路由](../server/app.py#L730)。

配置接口对响应中的凭证字段使用同一遮蔽规则。无值返回空串，有值返回 `***`，原值长度超过 4 时追加末四字符。响应中的 `credentialStatus` 按凭证字段名索引 `{source: string, updatedAt: int 或 null}`，`source` 为 `stored`、`unset`、`cleared` 或 `environment`，整数时间为 Unix 秒。更新时空字符串显式清除，以 `***` 开头的字符串和非字符串凭证值忽略。详见 [凭证配置处理](../server/store.py#L740)。

`MiniProgramConfig` 为 `{appId: string, appSecret: string, hasAppSecret: bool, credentialStatus: object}`，`appSecret` 为遮蔽后的值。`SiteConfig` 为 `{siteTitle: string, siteSubtitle: string, ownerName: string, icpNumber: string, mpsNumber: string}`。

| 方法与路径 | 鉴权 | 请求 | 200 响应 | 其他错误 |
| --- | --- | --- | --- | --- |
| `GET /v1/settings/public` | 客户端 | — | `{weather: {savedCities: [{name: string, code: string}, ...], currentCityIndex: int}, mail: object, calendar: object, noteTags: string[], accounts: [{name: string, address: string}, ...], aiEnabled: bool}`。字段来自共享设置，`mail` 和 `calendar` 整对象透传。 | — |
| `POST /v1/migration/import` | 管理 | JSON 迁移对象，字段见下方。 | `{ok: true, imported: {vaultItems: int, desktopBookmarks: int, calendarItems: int, notes: int, orders: int, mailFlags: int, sharedSettings: int}}`，`orders` 计入显式顺序中追加的 ID 数。 | 422 捕获到的格式错误、条目缺少密库元数据，或已存在密库的盐值与导入包不同。 |
| `GET /v1/reminders/pending` | 管理 | 查询 `channel: "wecom" 或 "desktop"="wecom"`。 | `{events: [{eventKey: string, kind: string, targetId: string, title: string, body: string, createdAt: int, status: "pending"}, ...]}`。最多 50 条，按创建时间和事件键升序。企微队列含 `mail`、`ddl`、`daily_brief`。桌面队列仅含未回执的结构化 DDL，企微送达后仍可读取。 | — |
| `POST /v1/reminders/ack` | 管理 | JSON `{eventKey: string}`。 | `{ok: true}`。幂等保存桌面回执。 | 404 桌面事件不存在。 |
| `GET /v1/miniprogram/config` | 管理 | — | `MiniProgramConfig`，包含存储和环境变量解析后的配置。 | — |
| `PUT /v1/miniprogram/config` | 管理 | JSON `{appId?: string, appSecret?: string}`，`appId` 的非 `null` 值转换为字符串，两项都修剪首尾空白。 | `MiniProgramConfig`。此写入路径对 `appId` 返回存储值，读取路径在未存有效值时可使用环境变量。 | — |
| `GET /v1/site/config` | 客户端 | — | `SiteConfig`，指定站点字段为空或等于默认值时可受环境变量覆盖。 | — |
| `PUT /v1/site/config` | 管理 | JSON `SiteConfig` 的可选字段，非 `null` 值转换成字符串再修剪，每项最多 120 字符。 | 保存后的 `SiteConfig`。 | 422 字段过长。 |
| `GET /` | 公开 | — | `text/html; charset=utf-8`，从站点设置渲染的个人备案首页。 | — |

服务端通过 `/health` 的 `desktop-reminders` 能力标识支持桌面提醒。结构化 DDL 事件另含 `dueAt: int`（Unix 秒）、`timezone: string` 和 `triggerKind: "advance" 或 "due" 或 "snooze"`。提前事件另带 `advanceMinutes: int`，事件键按实例、事务版本、实例版本和提前点区分。企微和桌面分别记录送达。

迁移对象支持以下字段，已存在的同 ID 条目被跳过。

| 字段 | 类型与行为 |
| --- | --- |
| `vaultMeta`、`vaultItems` | 可选 `VaultMetaInput`、`VaultItemInput[]`。有条目时必须提供元数据。条目可带 `createdAt: int`（Unix 秒，默认导入时间）。 |
| `desktopBookmarks` | 可选 `Note[]`。条目必须有 ID，`kind=1`，`targetType` 为 `file` 或 `folder`。导入设置 `desktopOnly=true`，并补入书签排序。 |
| `calendarItems`、`notes` | 可选 `CalendarItem[]`、`Note[]`，每项必须有 ID。桌面迁移为纸条发送整数 `kind=2`，为网站书签发送整数 `kind=1`。迁移直接调用 `validation.note`，随后用 `str(payload["kind"])` 查找 `"1"` 或 `"2"` 的排序桶。缺少 `kind` 或字段校验通过但找不到排序桶时会抛出未被迁移路由捕获的 `KeyError`。字符串 `"1"`、`"2"` 可匹配排序桶，但都走网站 URL 校验分支。专用保存先检查类别及书签条件，类别校验失败返回 422。 |
| `orders` | 可选对象，键为 `"1"` 或 `"2"`，值为 ID 字符串数组。将尚未在排序中的 ID 追加进去。 |
| `mailFlags` | 可选 `{address: string, uid: string, read: bool, starred: bool, hidden: bool}[]`，地址和 UID 非空。 |
| `sharedSettings` | 可选共享设置对象，已有 `settings/shared` 记录时跳过。调用 `validation.settings`，迁移路径缺少 `/v1/mutate` 的外层结构和邮箱账号完整性检查。本地空库实测，空对象跳过（200，`imported.sharedSettings=0`），非空对象缺少 `weather` 或 `weather` 为数组时返回纯文本 500，日志分别为 `KeyError`、`AttributeError`。`weather.savedCities` 为字符串时，字段校验返回 422 JSON `{"detail":"settings.weather.savedCities: 城市列表无效"}`。 |

## 助手

来源为 [助手路由](../server/app.py#L661)、[助手服务](../server/agent.py) 和 [对话及操作存储](../server/store.py#L842)。

- `AgentConfig` 通常为 `{apiKey: string, hasApiKey: bool, model: string, dailyBriefEnabled: bool, dailyBriefTime: string, webSearchEnabled: bool, credentialStatus: object}`。`apiKey` 为遮蔽后的值。桌面端发送两个布尔开关和修剪后的时间字符串，输入提示为 `HH:MM`，界面未提供模型选择。存储缺省为 `deepseek-chat`、简报和搜索开启、简报时间 `08:30`。更新接口原样保存这四个字段的非 `null` 值。运行时按真假值读取开关，模型值为空时调用使用 `deepseek-chat`，简报时间以冒号分成两个整数，缺省或解析失败时用 `08:30`，解析成功后直接与当前时分比较。
- `ChatMessage` 为 `{id: string, role: string, content: string, actionId: string, createdAt: int}`，`role` 为 `user` 或 `assistant`，无关联操作时 `actionId` 为空串，时间为 Unix 秒。
- `PendingAction` 为 `{id: string, actionType: string, params: object, summary: string, status: string, createdAt: int, updatedAt: int}`。状态为 `pending`、`confirmed` 或 `cancelled`，时间为 Unix 秒。`actionType=create_calendar` 的 `params` 为尚未分配 ID 的日历对象，`create_note` 为纸条或书签对象，`mute_sender` 为 `{pattern: string, kind: "email" 或 "domain", reason: string}`。书签待确认数据没有设置专用保存接口要求的 `targetType`，确认时可返回 400。
- 助手上游错误体中的 `errorCode` 取 `missing_key`、`upstream_auth`、`upstream_balance`、`upstream_rate_limit`、`upstream_timeout`、`upstream_format` 或 `upstream_unavailable`。`requestId` 与响应的 `X-Request-ID` 一致。

| 方法与路径 | 鉴权 | 请求 | 200 响应 | 其他错误 |
| --- | --- | --- | --- | --- |
| `GET /v1/agent/config` | 管理 | — | `AgentConfig`。 | — |
| `PUT /v1/agent/config` | 管理 | JSON `{apiKey?: string, model?: string, dailyBriefEnabled?: bool, dailyBriefTime?: string, webSearchEnabled?: bool}`，凭证字段按通用遮蔽规则更新。 | `AgentConfig`。 | — |
| `GET /v1/agent/history` | 客户端 | 查询 `limit: int=50`，存储最少取 1 条的上限。 | `{messages: ChatMessage[]}`，取最近记录并按时间由早到晚返回。 | — |
| `GET /v1/agent/actions/pending` | 客户端 | — | `{pendingAction: PendingAction 或 null}`，有值时为最新待确认操作。 | — |
| `DELETE /v1/agent/history` | 客户端 | — | `{ok: true}`，清除聊天记录和仍处于 `pending` 的操作。 | — |
| `POST /v1/agent/chat` | 客户端 | JSON `{message: string}`，修剪后必须非空。 | `{userMessage: ChatMessage, assistantMessage: ChatMessage, pendingAction: PendingAction 或 null}`。无法准备操作时可返回追问，`pendingAction` 为 `null`。 | 400 消息为空或服务抛出其他 `ValueError`。本地实测 `message` 为 `null`、`0`、`{}`、`[]` 时返回 400 JSON `{"detail":"消息内容不能为空"}`，非零整数和非空对象触发 `AttributeError` 并返回纯文本 500。502 助手上游错误。 |
| `POST /v1/agent/test` | 管理 | — | `{ok: true, message: "DeepSeek 连接成功"}`。 | 502 助手上游错误，包括未配置 Key 或上游返回格式无效。 |
| `POST /v1/agent/actions/{action_id}/confirm` | 客户端 | 路径 `action_id: string`。 | `PendingAction`，成功执行后状态为 `confirmed`。 | 404 操作不存在。400 操作已处理或执行时参数无效。 |
| `POST /v1/agent/actions/{action_id}/cancel` | 客户端 | 路径 `action_id: string`。 | `PendingAction`，待确认操作变为 `cancelled`，已处理的操作返回原状态。 | 404 操作不存在。 |
| `POST /v1/agent/daily-brief` | 客户端 | — | `{brief: string}`。内容基于当天未完成的 DDL。缺少 Key 或生成失败时返回模板简报。 | — |

## 企业微信

来源为 [企业微信路由](../server/app.py#L734)、[消息通道处理](../server/wecom.py#L128) 和 [企业微信配置存储](../server/store.py#L994)。

`WeComConfig` 为 `{enabled: bool, corpId: string, agentId: int, toUser: string, secret: string, callbackToken: string, encodingAesKey: string, hasSecret: bool, hasCallbackToken: bool, hasEncodingAesKey: bool, credentialStatus: object}`，三个凭证字段为遮蔽后的值。

两种回调均通过 `msg_signature`、`timestamp`、`nonce` 及加密载荷进行企业微信签名校验，并要求服务端已配置回调 Token、EncodingAESKey 和 CorpID。回调处理器从查询字符串读入这些参数，`timestamp` 在此作为字符串使用。

| 方法与路径 | 鉴权 | 请求 | 200 响应 | 其他错误 |
| --- | --- | --- | --- | --- |
| `GET /v1/wecom/callback` | 公开，回调签名 | 必填查询 `msg_signature: string`、`timestamp: string`、`nonce: string`、`echostr: string`。 | `text/plain; charset=utf-8`，正文为解密后的 `echostr`。 | 403 回调配置缺失、签名错误或解密过程抛出 `ValueError`。 |
| `POST /v1/wecom/callback` | 公开，回调签名 | 必填查询 `msg_signature: string`、`timestamp: string`、`nonce: string`。请求体按 UTF-8 解码为 XML，须含 `Encrypt` 子元素。解密后读取 `MsgId`、`MsgType`、`FromUserName`、`ToUserName`、`Content`，这些 XML 元素按文本读取。 | 处理结果是 `text/plain; charset=utf-8` 的 `success`，或 `application/xml; charset=utf-8` 的企业微信加密回复，字段 `Encrypt`、`MsgSignature`、`TimeStamp`、`Nonce`。分支见下方。 | 403 配置缺失、XML 格式或节点无效、签名错误、解密或操作执行抛出 `ValueError`。 |
| `GET /v1/wecom/config` | 管理 | — | `WeComConfig`。 | — |
| `PUT /v1/wecom/config` | 管理 | JSON `{enabled?: bool, corpId?: string, agentId?: int, toUser?: string, secret?: string, callbackToken?: string, encodingAesKey?: string}`。非 `null` 的 `enabled` 用布尔转换，`agentId` 用整数转换（空白值变 0），其他非凭证值转换为修剪后的字符串。 | `WeComConfig`。 | 本地实测 `agentId` 为不可转换的非空字符串时，日志为整数转换 `ValueError`，应用直接返回纯文本 500。 |
| `POST /v1/wecom/test` | 管理 | 可选 JSON `{message?: string}`。空值或全空白使用内置测试消息，发送文本最多取前 2000 个字符。 | `{ok: true, result: object}`。`result` 直接转发企业微信发送结果，成功条件是 `errcode` 为 0 或缺省，其余上游字段 [NEEDS CHECK]。 | 400 缺少发送配置，或取令牌、发送时遇到被捕获的 `ValueError`。本地实测非零整数或非空对象消息记录 `AttributeError`，令牌请求连接被拒绝记录 `httpx.ConnectError`，均返回纯文本 500。 |

POST 回调只处理文本。`toUser` 非空时要求发件人匹配。非文本、未放行的发件人、已处理的消息 ID 返回纯文本 `success`。文本 `确认`、`1`、`yes`、`ok` 确认最新待确认操作，`取消`、`0`、`no`、`cancel` 取消最新待确认操作。英文命令忽略大小写。`简报`、`日报`、`每日简报` 获取简报，其他文本调用助手生成聊天回复。回复的加密载荷包含 `ToUserName`、`FromUserName`、`CreateTime`、`MsgType=text` 和 `Content`。聊天处理超过 4 秒时先返回纯文本 `success`，随后只有推送开关及配置满足时才尝试主动推送。聊天路径的助手上游异常作为带参考编号的回复文本处理。

## 待核查项分类

首次分类共列出 18 项。第 2 组的 7 项已通过仓库搜索核实，第 3 组的 8 项已通过本地和测试机验证核实。正文保留第 1 组和第 4 组共 3 处待核查标记。下表位置为正文行号。核心项按其对理解主要用户流程的影响归类。

### 1. 核心流程阻塞项（2 项）

| 正文行 | 待核查项 | 对主流程的影响 |
| --- | --- | --- |
| 99 | 日历事务的 `createdAt`、`revision`、`identity`、`identityRoot` 经同步或自由字典传入时的类型约束。 | 明确同步、创建和更新各自如何处理时间戳、修订号与稳定标识，才能跟踪同一事务的跨端更新和提醒。可先对照 [同步写入](../server/app.py#L281)、[任务保存](../server/calendar_engine.py#L566) 和 [跨端日历样例](../shared/calendar_contract.json)。 |
| 100 | 日历 `instances` 扩展字段的透传类型，涉及实例标识、修订、稍后提醒和显示值。 | 这些字段参与单次与循环事务的实例处理，需确认客户端持久化后，议程显示和提醒任务使用哪些字段及类型。可先对照 [实例生成](../server/calendar_engine.py#L275)、[提醒任务](../server/jobs.py#L231) 和 [桌面日历](../desktop/department/ddldepartment.cpp)。 |

### 2. 可以通过搜索仓库中的其他文件夹来回答的（7 项已解决）

| 正文行 | 已解决项 | 源码依据 |
| --- | --- | --- |
| 52 | 共享设置扩展对象的值类型及实际读取的子键。 | 校验和消费点。 [server/validation.py:214](../server/validation.py#L214)、[server/app.py:253](../server/app.py#L253)、[server/app.py:648](../server/app.py#L648)。桌面同步和独立配置调用。 [desktop/app/cloudsync.cpp:295](../desktop/app/cloudsync.cpp#L295)、[desktop/setting/cloudsettings.cpp:326](../desktop/setting/cloudsettings.cpp#L326)、[desktop/setting/cloudsettings.cpp:499](../desktop/setting/cloudsettings.cpp#L499)、[desktop/setting/cloudsettings.cpp:601](../desktop/setting/cloudsettings.cpp#L601) |
| 94 | 日历事务 `priority` 的客户端值和服务端回退。 | 桌面写入整数、读取优先级，服务端展开实例与保存全天标签。 [desktop/deadline/deadlineeditor.cpp:192](../desktop/deadline/deadlineeditor.cpp#L192)、[desktop/help/calendarrules.h:46](../desktop/help/calendarrules.h#L46)、[server/calendar_engine.py:341](../server/calendar_engine.py#L341)、[server/calendar_engine.py:582](../server/calendar_engine.py#L582)、[server/validation.py:44](../server/validation.py#L44) |
| 95 | 全局提前点与 `pauseWindows` 的区间语义。 | 共享设置校验提前分钟，暂停逻辑生成时间窗，提醒任务按事件触发时间检查窗口。 [共享设置校验](../server/validation.py#L155)、[提醒任务](../server/jobs.py#L231)、[桌面日历](../desktop/department/ddldepartment.cpp#L308) |
| 115 | 实例 `override` 的允许键及逐字段约束。 | 桌面实例读取文本和整数，改期写 ISO 时间。小程序封装转发 `values`，实际页面调用传 `complete`。服务端限制键名，合并后检查实例时间。 [desktop/help/calendarrules.h:43](../desktop/help/calendarrules.h#L43)、[desktop/department/ddldepartment.cpp:297](../desktop/department/ddldepartment.cpp#L297)、[miniprogram/utils/api.js:82](../miniprogram/utils/api.js#L82)、[miniprogram/pages/calendar/index.js:122](../miniprogram/pages/calendar/index.js#L122)、[miniprogram/pages/home/index.js:78](../miniprogram/pages/home/index.js#L78)、[server/calendar_engine.py:642](../server/calendar_engine.py#L642)、[server/calendar_engine.py:679](../server/calendar_engine.py#L679)、[server/validation.py:125](../server/validation.py#L125) |
| 135 | 纸条和书签中客户端实际使用的 `createdAt` 与 `browser`。 | 桌面存储、排序、书签编辑与校验、同步对象，以及小程序创建负载和服务端透传逻辑。 [desktop/department/notedepartment.cpp:837](../desktop/department/notedepartment.cpp#L837)、[desktop/note/notewidget.cpp:136](../desktop/note/notewidget.cpp#L136)、[desktop/note/notecard.cpp:119](../desktop/note/notecard.cpp#L119)、[desktop/note/bookmarktarget.cpp:19](../desktop/note/bookmarktarget.cpp#L19)、[desktop/app/cloudsync.cpp:220](../desktop/app/cloudsync.cpp#L220)、[miniprogram/pages/note/index.js:155](../miniprogram/pages/note/index.js#L155)、[server/record_service.py:11](../server/record_service.py#L11)、[server/validation.py:222](../server/validation.py#L222) |
| 210 | 迁移包 `notes[].kind` 的客户端来源、排序桶键和异常分支。 | 桌面筛选纸条与书签、迁移打包、已有测试样例、服务端校验及错误捕获。 [desktop/department/notedepartment.cpp:1145](../desktop/department/notedepartment.cpp#L1145)、[desktop/app/cloudsync.cpp:979](../desktop/app/cloudsync.cpp#L979)、[server/tests/test_phase1_v3.py:102](../server/tests/test_phase1_v3.py#L102)、[server/store.py:697](../server/store.py#L697)、[server/store.py:707](../server/store.py#L707)、[server/validation.py:230](../server/validation.py#L230)、[server/app.py:650](../server/app.py#L650)、[server/record_service.py:14](../server/record_service.py#L14) |
| 219 | `AgentConfig` 的桌面字段形状、存储默认值和消费逻辑。 | 桌面时间提示与请求载荷、路由透传、存储默认值、模型回退与时间解析。 [desktop/setting/cloudsettings.cpp:476](../desktop/setting/cloudsettings.cpp#L476)、[desktop/setting/cloudsettings.cpp:499](../desktop/setting/cloudsettings.cpp#L499)、[server/app.py:669](../server/app.py#L669)、[server/store.py:731](../server/store.py#L731)、[server/store.py:791](../server/store.py#L791)、[server/agent.py:98](../server/agent.py#L98)、[server/agent.py:250](../server/agent.py#L250)、[server/jobs.py:332](../server/jobs.py#L332)、[server/jobs.py:341](../server/jobs.py#L341) |

### 3. 需要运行应用 / 检查运行时日志才能确认的（8 项已解决）

第一轮在本机以备用 FastAPI 0.136.3 和 Uvicorn 0.49.0 完成 25 次直连检查，另以内存编译检查 34 个 Python 文件并校验发布 ZIP。第二轮在隔离测试机验证校验值一致的 3.1.0 发布包，使用 Python 3.12.3、仓库锁定的 FastAPI 0.162.0、Uvicorn 0.54.0 和 Nginx 1.28.0，共通过 15 次 HTTP 检查。测试代理沿用发布包的路由与正文限制，监听地址、端口、证书和挂载目录改为测试机的回环及临时路径。天气连接真实高德，归档使用按 v2 表结构构造并升级的 SQLite 库。测试范围为临时实例、合成归档数据和 ACME 文件投放，实际业务归档与证书签发或续期不在测试范围内。 [server/requirements.txt:1](../server/requirements.txt#L1)、[server/compose.yaml:22](../server/compose.yaml#L22)

| 正文行 | 项目 | 实测结果与范围 |
| --- | --- | --- |
| 14 | 应用与代理的错误响应头、正文。 | 测试机直连与经代理的应用 500 均无 `X-Request-ID`，正文为纯文本 `Internal Server Error`。同代理保留应用 401 的 `X-Request-ID`。向 HTTPS 测试入口发送 8 MiB 加 1 字节的请求，Nginx 返回 413 `text/html`，页面标题为 `413 Request Entity Too Large`，无请求 ID。 [server/app.py:168](../server/app.py#L168)、[server/nginx.conf:18](../server/nginx.conf#L18) |
| 19 | ACME 静态路由与签发条件。 | 合成挑战文件经 HTTP 返回 200 `text/plain` 且正文匹配，缺失文件返回 404，普通 HTTP 请求返回 301 并保留路径与查询。静态判断是该 webroot 路径和路由没有发现配置问题。按仓库部署逻辑，仅有 IP 时默认用自签名证书，选择该脚本的 Let’s Encrypt 模式须提供域名。若要进一步核实实际签发，可用指向该机器的测试域名和外部可访问的 80 端口，然后回传 Certbot 结果和挑战 URL 的状态码即可。 [server/nginx.conf:4](../server/nginx.conf#L4)、[server/compose.yaml:29](../server/compose.yaml#L29)、[deploy/scripts/bootstrap_worker.py:72](../deploy/scripts/bootstrap_worker.py#L72)、[deploy/scripts/bootstrap_worker.py:385](../deploy/scripts/bootstrap_worker.py#L385)、[deploy/scripts/bootstrap_worker.py:563](../deploy/scripts/bootstrap_worker.py#L563) |
| 32 | 真实高德的天气字段与缓存。 | 城市编码 `110101`、`310101`、`440106` 的真实刷新与缓存均为 200。每个城市的缓存对象与刷新对象相同，均含字符串 `temperature`、`weather`、空字符串 `error`，以及整数 `attempted`、`updated`。 [server/jobs.py:193](../server/jobs.py#L193) |
| 161 | 历史归档升级后的接口字段。 | 抽查 v2 发布 ZIP 和 v3 发布 ZIP 内的 `scripts/mail_worker.py:144`，两版摘要均写入五个标准字段。测试机升级含三种合成负载的 v2 表后，HTTP 返回完整标准摘要，并保留变体中的 `subject: null` 和自定义数组键。空负载不补摘要键，三条均为 `legacy=true`、`readOnly=true` 且 `uid` 以 `legacy:` 开头。如需另外盘点实际业务库中有哪些扩展字段，可提供少量脱敏记录的键名和 JSON 类型，保留 `null` 与缺失的区别。 [server/store.py:319](../server/store.py#L319)、[server/app.py:546](../server/app.py#L546) |
| 213 | 异常 `sharedSettings` 迁移。 | 已解决。空对象被跳过，缺 `weather` 与数组形状的 `weather` 分别记录 `KeyError` 与 `AttributeError` 并返回 500。可识别的城市列表校验错误返回 422 JSON。 [server/store.py:723](../server/store.py#L723)、[server/validation.py:155](../server/validation.py#L155)、[server/app.py:650](../server/app.py#L650) |
| 231 | 助手聊天的非字符串消息。 | 已解决。实测 `null`、`0`、空对象和空数组返回 400 JSON，非零整数或非空对象返回 500 且记录 `.strip()` 的 `AttributeError`。 [server/app.py:696](../server/app.py#L696)、[server/agent.py:216](../server/agent.py#L216) |
| 250 | 企业微信配置的非法整数转换。 | 已解决。无法转换的非空 `agentId` 字符串返回 500，日志为 `ValueError`。 [server/app.py:760](../server/app.py#L760)、[server/store.py:1029](../server/store.py#L1029) |
| 251（错误响应） | 企业微信推送测试的异常分支。 | 已解决。非零整数或非空对象消息在 `.strip()` 时记录 `AttributeError` 并返回 500。将令牌请求临时指向本机不监听的端口，实测连接被拒绝记录 `httpx.ConnectError` 并返回相同的 500。 [server/app.py:776](../server/app.py#L776)、[server/wecom.py:128](../server/wecom.py#L128) |

### 4. 低优先级 / 可能是废弃代码的（1 项）

| 正文行 | 待核查项 | 归类依据 |
| --- | --- | --- |
| 251（成功响应） | 企业微信推送测试成功时，透传的 `result` 除 `errcode` 外还包含哪些上游字段。 | 归为低优先级。当前桌面推送测试只依据请求是否报错显示结果，回调没有读取响应对象。 [桌面推送测试](../desktop/setting/cloudsettings.cpp#L614) |
