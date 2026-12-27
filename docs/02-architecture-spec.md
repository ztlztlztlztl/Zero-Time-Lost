# 02　架构、通信与 Electron 接口契约

**阶段二 · 设计基线 1.0**　适用 Windows 日常桌面、Windows 独立维护工具、微信小程序和 Linux 个人服务器。本文定义后续实现的约束，不表示这些程序已经存在。产品行为见 [01-concept.md](01-concept.md)，开发纪律见 [AGENTS.md](../AGENTS.md)。

| 要解决的问题 | 查阅位置 |
| --- | --- |
| 程序怎样划分，哪里可以访问网络、磁盘和系统 | §1–2 |
| 连接、鉴权、请求、错误、推送、断线、冲突与恢复 | §3–5 |
| 跨端数据类型和 HTTPS 方法表 | §6–7 |
| 两种窗口的完整类型、IPC 通道与事件订阅 | §8–10 |
| 三端原型迁移、联调、验收和变更管理 | §11–12 |

## 1　已确认的边界与工程选择

| 已确认 | 对实现的直接约束 |
| --- | --- |
| 日常桌面和维护端均为 Electron + Vue 3 + TypeScript + Vite | 两个独立 Windows 安装包、两个入口、两套 preload 和权限。可共享组件，不共用有特权的运行时 |
| 微信原生小程序 + TypeScript | WXML、WXSS 和原生页面生命周期。共享协议与纯逻辑，不内嵌 Electron 页面 |
| Node.js + TypeScript + Fastify，Linux | 单用户个人服务器，统一承接客户端、定时任务、第三方接入和企业微信。无 Python 运行时依赖 |
| HTTPS 读写及增量补拉，WSS 变更提示 | 业务结果只认 HTTPS 回执和服务端权威快照。推送可以丢失、重复或乱序。断线时自动轮询 |
| 服务器 SQLite，桌面 SQLite 缓存与离线队列，手机轻缓存与在线写入 | 一套权威数据，桌面保留已确认副本和待提交变更。维护工具不复制个人业务库 |
| 全新起点 | 不兼容 Qt 接口，不导入旧数据库，不沿用旧令牌或旧设备绑定。重新安装新服务、导出新连接文件、登录和配对。不得自动删除已有 Qt 数据 |

**本版设计取值**　以下目录、npm workspaces、JSON Schema Draft 7、接口命名、托盘策略、超时和容量均为本稿的工程决策，可经契约变更调整。采用一个仓库、一份锁文件，服务端先做单实例模块化应用。运行环境锁定到经验证的 Node.js LTS 与 Electron 稳定版本，分别验证两者的 SQLite 驱动及打包结果。阶段二不创建脚手架、依赖、构建产物或任何业务实现。

### 1.1　目标目录

```text
/
├─ AGENTS.md
├─ docs/                          01 产品、02 架构与契约
├─ reference/                     冻结原件，只读，不参与打包
├─ v3-Qt-backup/                  历史资料，不属于工作区依赖图
├─ apps/                          以下均为后续建设目标
│  ├─ desktop/src/
│  │  ├─ main/                    生命周期、窗口、托盘、系统能力、IPC 入口
│  │  ├─ services/                会话、网络、同步、通知、缓存、备份、密库
│  │  ├─ preload/                 仅暴露 DesktopApi
│  │  └─ renderer/                Vue 页面、组件、视图状态与画布
│  ├─ manager/src/
│  │  ├─ main/                    维护窗口、文件选择、权限与 IPC
│  │  ├─ services/                SSH、主机信任、任务、证书、配置与恢复
│  │  ├─ preload/                 仅暴露 ManagerApi
│  │  └─ renderer/                七页维护界面
│  ├─ miniprogram/                app、pages、components、services、原生项目配置
│  └─ server/src/
│     ├─ http/  realtime/         Fastify 路由、鉴权、错误映射、WSS
│     ├─ domains/                 共享业务规则与事务用例
│     ├─ persistence/             SQLite、迁移、日志序号、回执
│     ├─ jobs/  providers/        收信、天气、提醒、简报、模型、企业微信
│     └─ ops/                     仅限主机本地的维护命令和任务记录
├─ packages/
│  ├─ contracts/                  wire、ipc、schema、版本及契约样本
│  ├─ domain/                     可移植的时间、计数、排布与校验规则
│  ├─ client-protocol/            增量协议、错误映射、退避算法，注入传输适配器
│  └─ ui/                         设计变量、Vue 展示组件、Canvas 场景计算
├─ infra/                         Linux 发布清单、反向代理、服务及维护安装材料
└─ tests/                         contract、integration、e2e、visual
```

### 1.2　依赖方向与数据流

```text
桌面 Vue → DesktopApi → 隔离 preload → 桌面主进程 → 同步服务 ⇄ 本机 SQLite
                                                     ↕ HTTPS / WSS
小程序原生页面 → 微信网络适配器 ───────────────────→ Linux 反向代理 → Fastify → 权威 SQLite
                                                                      ↕ 事务后任务
                                                       IMAP / 高德 / DeepSeek / 企业微信
维护 Vue → ManagerApi → 隔离 preload → 维护主进程 → SSH/SFTP → 主机本地维护程序
                                                           ↘ HTTPS 健康检查
```

- 渲染进程负责展示、输入、未提交草稿、筛选、路由、动画与可访问性。不持有服务令牌、数据库连接、SSH 客户端、通用网络或系统执行入口。Vue 组件只调用本端应用服务，应用服务只依赖类型化桥。
- Preload 是最薄的能力清单。仅做参数形状检查、通道映射、受限调用、事件剥离和退订。无业务状态、连接管理、持久化或任意通道转发。两个产物独立打包，不在运行中根据页面请求切换身份。
- 主进程持有窗口注册表、IPC 授权、原生对话框、托盘、系统通知、剪贴板与用户目录。网络模块由主进程管理，统一负责 HTTPS、WSS、令牌轮换、重试与补拉。阻塞 SQLite、压缩和维护任务移到专用工作线程或受管子进程，主线程不等待同步磁盘或长 CPU 工作。
- 小程序通过微信原生请求和 SocketTask 适配同一套协议。共享包不得依赖 Electron、Node 内建模块、DOM 或 Vue。前台连接、后台停表，恢复时重新校验并补拉。服务域名、证书和应用身份由发布环境配置。
- 维护端只走独立的控制路径。首次安装经已核对的 SSH 连接投放受控安装材料，此后调用版本化、固定名称的主机本地维护命令。健康探测仅访问已选目标。禁止给业务设备令牌开放运维路由。
- 服务器是记录、调度、冲突裁决和权限的权威。桌面与小程序不直接轮询邮箱或调用模型。企业微信回调进入相同的权限、意图校验与确认用例，服务端后台任务不依赖任何窗口常驻。

### 1.3　生命周期和隔离

日常桌面单实例。自启到托盘时先启动会话、同步和提醒，可延迟创建窗口。关闭到托盘、最小化或失焦时锁定密库，隐藏时停止 Canvas 帧循环和可见区计时器。托盘「打开 / 立即同步 / 退出」由主进程执行。还原时先取快照再恢复画面，唤醒时重校时钟、连接和提醒。只有真正退出才终止后台服务，退出前提交本地事务、收好未确认队列、清除授权并关闭连接。维护端关闭不应中止服务器已接管的任务。

两个窗口均显式设置 `contextIsolation: true`、`nodeIntegration: false`、`sandbox: true`、`webSecurity: true`。生产只加载各自打包的可信本地入口，建议分别使用 `app://desktop/`、`app://manager/`。开发只放行当前构建指定的本机 Vite 来源。协议处理器仅能读取清单中的静态资源。阻止意外导航、新窗口、webview 和自动权限申请。生产 CSP 以本地脚本为限，禁内联脚本和 eval，渲染层默认 `connect-src 'none'`。邮件正文不执行脚本、不加载跟踪资源，使用经过清洗且无桥权限的隔离展示区。

依据 [Electron 上下文隔离](https://www.electronjs.org/docs/latest/tutorial/context-isolation)、[contextBridge](https://www.electronjs.org/docs/latest/api/context-bridge)、[进程沙箱](https://www.electronjs.org/docs/latest/tutorial/sandbox) 和 [Electron 安全清单](https://www.electronjs.org/docs/latest/tutorial/security)，隔离之外还要验证每个 IPC 的发送窗口、顶层 frame、已注册来源与调用权限。不能把可信 URL 本身当作完整授权。

## 2　持久化、凭据和业务边界

| 存储位置 | 保存范围 | 不保存或限制 |
| --- | --- | --- |
| 服务端 SQLite | 设备会话与撤销状态、日历系列和实例、邮件目录与正文、Note、城市、设置、Chat、确认动作、同步变更、投递任务、幂等回执 | 数据库文件与主密钥分离。服务器单写者协调事务，服务间不通过共享数据库文件通信 |
| 桌面 SQLite | 按 serverId、datasetId、deviceId 隔离的确认副本、天气、邮件缓存、当前游标、待提交动作、冲突、本机偏好与通知去重 | 令牌、邮箱授权码、全局密码、解锁结果、密库正文均不入普通缓存、离线队列、日志或导出文件 |
| 小程序 | 当前设备受限会话、必要索引与最后展示状态。正文按需临时读取 | 不持久化秘密、配对码、授权码、业务写队列。解绑、失效、切换服务器时清理。不能确认身份时先挡住私人页面 |
| 维护端 | 目标地址、公钥指纹、非敏感最近任务引用。本机凭据按需临时使用 | 不复制业务库，不在 renderer 保留私钥内容、连接文件内容或已保存的服务 Key |

SQLite 开启外键，单机本地磁盘，串行写入，使用 WAL 与有限忙等待。网络等待不跨数据库事务。迁移按序号执行，破坏性变更先建立可恢复快照。备份采用 [SQLite 一致性备份机制](https://sqlite.org/backup.html)，不要只复制活跃数据库主文件。恢复先停止写入，核对版本、目标、完整性及密钥，保留恢复前副本。恢复成功生成新的 datasetId，作废旧会话及旧游标，隔离旧队列，待重新接入并比较后再决定重提。桌面本机恢复也必须重新对账，不能替换云端权威库。

### 2.1　凭据与敏感信息

- 全局密码仅通过专用输入界面临时提交，认证使用成熟库的 Argon2id 密码验证器，按 [OWASP 密码存储指南](https://cheatsheetseries.owasp.org/cheatsheets/Password_Storage_Cheat_Sheet.html) 在目标主机校准成本。服务端密钥由受限系统凭据独立托管，业务凭据与秘密正文使用成熟的认证加密库、独立用途和密钥标识。此方案信任用户自己的服务器，不承诺端到端加密。修改全局密码前验证旧密码和历史秘密可读性，撤销旧授权并要求各设备重新登录或配对。
- Windows 持久会话使用主进程 [safeStorage](https://www.electronjs.org/docs/latest/api/safe-storage) 保护。不可用时不得降级为明文持久化，同一 Windows 用户下的恶意进程不在其保护边界内。短期令牌仅在网络服务内存。微信端使用可撤销、限该设备的独立凭据，不使用桌面登录令牌。
- 秘密标题允许在受权列表中显示。新增走独立的只写操作，不开启查看权限。解锁需在线验证全局密码，服务端临时许可绑定设备、会话和范围，桌面主进程持有许可，手机仅限一条。许可最长 15 分钟，活动期间可续租，本机闲置 0 仅关闭本机闲置计时。手动、失焦、隐藏、锁屏、退出秘密页、超时即刻清正文与本地许可。若剪贴板仍是由本应用复制的该条秘密，清除其临时副本。无论是否复制过，都应尽力撤销远端许可。锁定前发起的迟到响应按会话代次丢弃。失联不得用旧授权继续取正文。
- 新输入的密码、Key 或授权码只允许经专用调用一次性传递，完成即清输入。旧值仅回传「已配置」与脱敏状态。请求头、请求体、邮件正文、模型输入、秘密、令牌、配对码和私钥均禁止进入错误详情、遥测或调试日志。
- 书签按已存记录 ID 打开。主进程验证目标种类及协议，仅允许 http、https 和合规本机文件或目录，阻止可执行脚本和任意命令。外部邮件链接需复核来源与用户操作。文件导入、导出、证书和发布包选择一律走主进程原生对话框，只交付限定用途的临时引用。

### 2.2　领域事务的归属

| 领域 | 必须同时成立的规则 |
| --- | --- |
| 时间与日程 | 业务日按服务器配置的 IANA 时区，初始 Asia/Shanghai。绝对时刻用 UTC，全天为本地日期。循环按当地日期和总次数展开。DDL 到点进入逾期，区间按开始提醒，暂停不消耗次数。改变系列时同步更新受影响实例、待发提醒与变更日志 |
| 邮件 | 服务器按账号、邮箱、UIDVALIDITY 和 UID 去重，先可靠保存正文和初始未读状态，再标记服务商已读，远端标记失败独立重试。Z.T.L 已读与收藏彼此独立。恢复固定未读且未收藏。静音在创建及投递前都检查，阻止桌面和企业微信提醒 |
| 备忘 | 纸条和书签按类排序，重排有独立版本。秘密无普通检索、重排和模型工具。用户明确保存才写入 |
| Chat | 只发送接口说明和本条指令给 DeepSeek。秘密相关请求在调用前拦截。模型输出只允许白名单意图和参数。Z.T.L 本地查询、格式化、核对目标版本。确认与变更、回执在同一事务。清空会话推进代次、作废未执行动作和迟到响应 |
| 消息 | 以实例、触发时刻、规则版本、渠道及设备去重。服务端定时、桌面主进程投递 Windows 通知、企业微信独立投递。点击只到模块。手机不承担后台推送。投递失败与业务事务分开重试，不声称外部网络恰好送达一次 |

## 3　网络协议 v1 与连接生命周期

### 3.1　接入和会话

公共业务入口为同一经确认域名的 `https://<host>/api/v1` 和 `wss://<host>/api/v1/events`。生产必须验证目标主机和证书，拒绝降级、跨来源转交凭据和未经确认的目标切换。自签名仅限隔离测试。公开根页、只读健康检查和企业微信回调各自隔离。禁止从渲染层拼接目标地址。

1. 新版 `.ztlconn` 为 UTF-8 JSON，精确字段为 `{format:"ztl-connection",version:1,serverId:Id,origin:string}`，无密码、管理员令牌或 SSH 凭据。桌面选择文件后由主进程检查大小、字段、HTTPS origin 和目标身份，展示域名供确认。登录成功才切换原会话。首次导入失败仍可重新选择。
2. 桌面登录绑定安装实例。小程序提交服务地址、设备名、微信临时身份码和一次性六位配对码，服务器验证微信身份，配对码五分钟有效，单次原子消费，限速。设备解绑立即撤销会话、票据和连接。重新发码使前码失效。
3. HTTPS 使用 `Authorization: Bearer <accessToken>`，访问令牌暂定 15 分钟，刷新凭据最长 30 天，刷新轮换、同设备只允许一个刷新请求。过期时合并等待者，成功只重放一次相同逻辑操作，刷新失败区分网络错误和无效凭据。失效、撤销或密码更改后停止重试，锁定密库并回到接入页。断网的已登录桌面仅开放受允许的缓存操作。
4. 已认证客户端取得有效 30 秒、绑定设备且只用一次的 WSS ticket。连接后五秒内首帧认证，未通过前不下发任何业务信息。禁止令牌放入 URL。拿到 ready 后和每次前台恢复都执行增量追赶。即便 WSS 无法建立，HTTPS 仍能完成登录和同步。

### 3.2　HTTPS Schema 与执行规则

下文所有 **ts 代码块**按顺序拼成一份外部模块声明，可单独严格类型检查。它们仅定义数据、权限和签名。后续在 contracts 中以同名 JSON Schema Draft 7 定义运行时检查，派生 TS、Fastify 校验器、客户端解码器与测试样本。类型变化先更新本文。参照 [Fastify 校验与序列化](https://fastify.dev/docs/latest/Reference/Validation-and-Serialization/)，同时限制请求和响应，禁止加载外部传入的 schema。

```ts
export {}
type Id = string
type Instant = string
type Day = string
type Clock = string
type Seq = string
type Revision = number
type Empty = Record<string, never>
type Unit = { done: true }
type Ident = { id: Id }
type Versioned = Ident & { rev: Revision }
type Windowed = { after: string | null; limit: number }
type Page<T> = { rows: T[]; next: string | null }
type DateRange = { from: Day; to: Day }
type Entity = 'agenda' | 'mail' | 'note' | 'vault' | 'chat' | 'settings'
  | 'account' | 'device' | 'weather' | 'notice' | 'home'
type Role = 'desktop' | 'mini'
type FaultCode =
  | 'INVALID_INPUT' | 'TOO_LARGE' | 'PROTOCOL_MISMATCH' | 'UNAUTHORIZED'
  | 'ACCESS_EXPIRED' | 'DEVICE_REVOKED' | 'PAIR_INVALID' | 'PAIR_EXPIRED'
  | 'FORBIDDEN' | 'VAULT_LOCKED' | 'NOT_FOUND' | 'CONFLICT' | 'KEY_REUSED'
  | 'STALE_ACTION' | 'CURSOR_GONE' | 'DATASET_CHANGED' | 'RATE_LIMITED'
  | 'MAIL_AUTH' | 'PROVIDER_FAILED' | 'UNAVAILABLE' | 'INTERNAL'
  | 'OFFLINE' | 'TIMEOUT' | 'CANCELLED' | 'IPC_DENIED' | 'STORAGE_FAILED'
  | 'HOST_UNTRUSTED' | 'PACKAGE_INVALID' | 'TASK_BUSY' | 'TOO_LATE'
  | 'HEALTH_FAILED' | 'ROLLBACK_FAILED' | 'RESTORE_FAILED'
type Fault = {
  code: FaultCode; message: string; retryable: boolean
  retryAfterMs?: number; fields?: { field: string; reason: string }[]
  currentRev?: Revision; conflictId?: Id; taskId?: Id
}
type Result<T> = { requestId: Id } & (
  | { ok: true; data: T }
  | { ok: false; error: Fault }
)
type RequestBody<T> = {
  v: 1; requestId: Id; datasetId: Id | null; operationId: Id | null; data: T
}
type ResponseBody<T> = Result<T> & {
  v: 1; serverTime: Instant; datasetId: Id | null
}
```

- Id 是非空不透明标识，最多 128 个 ASCII 字符，新增业务记录及请求标识用 UUID。Seq 是非负十进制整数字符串，按整数比较，禁止字典序和浮点截断。rev 为从 1 开始的正安全整数。Instant 为带 Z 的 RFC 3339 时间，Day 为 YYYY-MM-DD，Clock 为本地 HH:mm。日范围含首尾。分页 after 为服务端不透明游标，第一页 null，limit 1–100，next 为 null 表示末尾。稳定排序以 id 断开同值。
- §7 表内均为 POST + UTF-8 application/json，路径区分大小写。响应成功 HTTP 200，已接收的异步任务可用 202。所有接口统一信封，data 不套第二层结果。requestId 每次发送独立并回显，与 X-Request-ID 一致。无有效 ID 时接收侧生成。接入前 datasetId 为 null，绑定后必传且必须匹配。只读请求 operationId 为 null，产生副作用的请求必须有稳定 operationId，重试不换号。
- 未列为可选的字段必传，null 仅在显式允许时使用。拒绝未知写字段、未识别联合分支、非有限数值、越界长度和无效日期。禁止静默去字段、强制转换和自动覆盖默认值。读取遇到不兼容结构不得推进游标。单请求默认上限 1 MiB，单响应默认 8 MiB，邮件正文专用响应上限 32 MiB，超限明确报错。文件和发布包不作为 JSON 字段。
- 普通请求超时 15 秒，正文 60 秒。只读或可验证幂等的请求自动重试最多两次，尊重 Retry-After。登录失败不自动猜测，破坏性维护命令、外部发送和结果未知的确认只查任务或原操作结果。超时不代表服务端未执行。

### 3.3　WSS 帧和降级

每帧一个 UTF-8 JSON 对象，上限 16 KiB，不传业务正文、原始模型输出或数据库对象。下行只有连接状态与失效提示。响应消息不得作为写入回执。

```ts
type ClientFrame = { v: 1 } & (
  | { type: 'auth'; ticket: string }
  | { type: 'ping'; nonce: Id }
)
type ServerFrame = { v: 1 } & (
  | { type: 'ready'; connectionId: Id; datasetId: Id; high: Seq; serverTime: Instant }
  | { type: 'pong'; nonce: Id; serverTime: Instant }
  | { type: 'changed'; datasetId: Id; high: Seq; scopes: Entity[] }
  | { type: 'reauth'; expiresAt: Instant }
  | { type: 'error'; error: Fault }
)
```

| 状态 | 转移条件与动作 |
| --- | --- |
| 未接入 → 建连 | 认证后立即发起 HTTPS 追赶并取票。每次重连使用新票据和新连接代次，旧回调失效。ready 检查 datasetId，记录 high 为目标水位 |
| 在线 | 客户端每 25 秒发应用层 ping，10 秒内未收到对应 pong 视为断开。changed 合并最高水位与模块，至多一个补拉在途，完成后重新比较目标。即使无提示每五分钟做一次兜底补拉 |
| 降级 | WSS 失败但 HTTPS 可用，立即补拉，之后桌面每 30 秒、手机前台每 60 秒轮询，增加 ±20% 抖动。UI 说明实时连接降级，不能误报所有写入离线 |
| 离线 | HTTPS 也不可达，桌面保留队列和缓存，手机拒绝新写。重连按 1、2、4、8、16、30、60 秒封顶，加随机抖动，网络恢复或手动重试可立即尝试一次。稳定在线一分钟重置退避 |
| 过期或撤销 | 收到 reauth 或 4401 时刷新一次并重新取票。4403 设备被撤销则停连并清理权限。4400 协议不符停止盲重试，4429 按等待时间重试。1000 主动退出不重连，异常关闭进入降级 |
| 休眠和退出 | 手机 onHide 停轮询、心跳和 WSS，onShow 重新验证、取票、追赶。桌面隐藏保留服务，唤醒重建失效连接。退出解绑后取消全部定时器和在途监听 |

示例为收到水位提示后请求下一页，最后展示同一协议下的冲突响应。每一行是独立的消息。

```jsonl
{"v":1,"type":"changed","datasetId":"ds-A","high":"109","scopes":["agenda","home"]}
{"v":1,"requestId":"f1e48bd1-9774-40fd-b618-c44aba8b24a4","datasetId":"ds-A","operationId":null,"data":{"since":"105","until":"109","limit":50}}
{"v":1,"requestId":"6e63e082-096b-42eb-89d3-9144aeea9f35","datasetId":"ds-A","serverTime":"2026-12-24T08:12:00Z","ok":false,"error":{"code":"CONFLICT","message":"该安排已在另一台设备修改","retryable":false,"currentRev":9,"conflictId":"c-18"}}
```

## 4　同步、重放和冲突

### 4.1　复制协议

```ts
type Projection =
  | { kind: 'agenda'; value: Occurrence }
  | { kind: 'mail'; value: MailHead }
  | { kind: 'note'; value: Note }
  | { kind: 'vault'; value: SecretHead }
  | { kind: 'chat'; value: ChatState }
  | { kind: 'settings'; value: CloudPrefs }
  | { kind: 'account'; value: Account }
  | { kind: 'device'; value: Device }
  | { kind: 'weather'; value: Weather }
  | { kind: 'notice'; value: Notice }
  | { kind: 'home'; value: Overview }
type Change = { seq: Seq; id: Id; rev: Revision; operationId: Id | null } & (
  | { op: 'put'; record: Projection }
  | { op: 'delete'; kind: Entity }
)
type SnapshotPage = { snapshotId: Id; high: Seq; rows: Projection[]; next: string | null }
type DeltaPage = { high: Seq; through: Seq; more: boolean; changes: Change[] }
type Commit = { operationId: Id; high: Seq; affected: Versioned[]; undoUntil: Instant | null }
type Receipt =
  | { state: 'unknown' | 'pending' }
  | { state: 'committed'; result: Commit }
  | { state: 'rejected'; error: Fault }
type SyncState = {
  transport: 'unbound' | 'connecting' | 'live' | 'polling' | 'offline' | 'revoked'
  phase: 'idle' | 'pulling' | 'pushing' | 'conflict' | 'failed' | 'resetRequired'
  pending: number; conflicts: number; lastSuccess: Instant | null
  through: Seq; error: Fault | null
}
```

1. **初次快照**。服务端以固定 high 生成一致性快照并按 snapshotId 分页，过期重启。桌面先写临时区，完整校验并原子替换确认副本与游标，再补拉 high 之后的变更。首页、天气、设置、会话状态为单例。快照含可同步的日程、笔记、必要邮件目录和元数据，旧邮件、正文、消息历史另行分页。密库仅标题。服务端对手机裁剪投影，排除运维、邮箱配置与其他设备详情，手机只保留当前显示所需内容。
2. **追赶**。since 不含起点，until 含终点，首请求可传 null 由服务端冻结 high，后页沿用。每页按 seq 升序，through 是服务端已经覆盖的末序号，含未授权而跳过的记录。允许空页推进，more 为 false 时 through 等于 high。每页的临时游标和临时应用结果同事务提交。删除以墓碑传播，重复版本忽略。旧游标失效重建快照，不能清除未提交草稿。
3. **水位不等于游标**。ready、changed、单次 Commit 给出的 high 均只触发补拉。不能直接写为 through，否则会跳过其他设备的中间修改。同一连接只保留一个追赶循环。收到重复通知不重复产生业务效果。
4. **桌面读模型**。服务端确认副本叠加未确认操作形成展示结果。账目按 id 和 rev 更新，分页记录去重。首页数字来自全量统计与本地增减，不从当前页推算。不能把乐观副本写回权威基线。手机用变更提示重查可见列表，重新启动若无一致缓存则直接取新快照。
5. **恢复分支**。datasetId 不一致立即停止写入，隔离旧数据，展示重新接入与比较入口。旧令牌无效不能直接把旧库当成新用户缓存。新库不得接受旧队列的静默重放。

投影中的 id、rev 与外层同名字段必须一致。单例通过 kind 识别，缺少内层版本的单例按外层序号更新。手机不接收 settings、account、device 和 notice 投影，只通过 profile 和 home 取得所需偏好概览。手机分页只同步获准的消息与目录内容，服务端始终按角色约束结果。WSS scopes 也按同样权限裁剪。

每条变更有唯一 seq，同一次提交的多条记录连续写入。一个补拉周期固定 until，服务端只返回完整提交结尾的水位。跨页时本地以该周期为单位在临时区应用，事务末页到达后一起替换可见数据与 through。中断可从上次已经公布的 through 重拉，不能把临时区的进度当作已发布进度。

### 4.2　写入时序

- 正式协议使用「设为某状态」，没有「翻转」语义。桌面先生成 operationId，把规范化命令、目标 id、基准 rev、创建时间、依赖和本地展示变化放在同一个 SQLite 事务。持久化成功再返回 queued。写盘失败回滚并提示，不声称已暂存。无网络时支持日历、已缓存邮件状态、普通纸条和书签。密库、授权、账号与云设置、身份、Chat、配对及维护操作必须在线。手机永远不返回 queued。
- 每个目标按序提交，前序成功后以回执版本处理后续依赖。服务端先按 datasetId、认证设备和 operationId 查重，再比较目标 rev。在同一事务写记录、版本、变更序号、幂等回执和待投递任务，提交后才发 WSS。相同 ID 和同一内容返回原结果，内容不同返回 KEY_REUSED。操作回执至少保留 30 天，旧未决项超过窗口先人工比对，禁止自动重做。
- 传输超时进入「结果未知」。通过 sync/receipt 查询原操作，pending 等待，committed 补拉核对，rejected 按错误处理，unknown 在窗口内仅可用原 ID 和相同载荷重发允许重放的写入。非 Commit 型的敏感操作不以普通回执重放凭据，改查当前状态或重新认证。
- 例如本机离线把答辩改到 14:00，基准 rev=8，云端已改为 15:00、rev=9。补拉保留本机草稿并挂起同目标后续队列。对比展示两版，稍后处理不消冲突。保留云端撤掉该本地意图，保留本机用新 operationId 和 rev=9 提交，期间再次变更则再次对比。另存仅用于普通笔记。云端已删不得无提示复活。
- 撤销仅针对指定日程操作。未发送的队列项可以取消并复算依赖，已提交操作只能在 undoUntil 之前基于目标版本做补偿。期间其他端的修改不得被整表回滚。系列编辑、暂停和删除还需比较系列版本。

### 4.3　一次离线完成操作如何跨过四个边界

假定桌面缓存中的还书 DDL 版本为 8，本机已经同步到 105。下面的 A、B、C 代指不同标识，实际传输遵循 §3 的格式。

| 顺序 | 发生位置 | 依赖与可观察结果 |
| --- | --- | --- |
| 1 | Vue → preload | 用户点一次方框，calendar.apply 请求 complete、目标 id 和 rev=8、done=true。按钮在本次提交期间避免重复点击 |
| 2 | 桌面服务 → 本机 SQLite | 生成操作 A，记录基准版本和动作。事务提交后答复 queued，日程移出未完成区，首页减少一项，待同步加一。退出再开仍能看见该状态 |
| 3 | 桌面服务 → HTTPS | 恢复后先补拉。没有目标冲突时发 calendar/apply，operationId=A，requestId=B。服务端提交 rev=9、回执和取消提醒，水位到 109。此时网络丢失响应 |
| 4 | 桌面服务 → HTTPS | 用新请求 C 查 sync/receipt，data.operationId=A。已提交则不再执行，等待补拉涵盖 A 的变更后一次性撤掉本地覆盖层，不能让计数先反弹再减少 |
| 5 | 服务器 → 手机与桌面 | WSS 只提示高水位。各自从自己的 through 补拉。桌面主进程发 write.result、data.changed 和 sync.state。手机若在后台则下次进入前台才追赶 |
| 分支 | 同一时段手机也修改了目标 | 新版本内容不符时保留本机提案并进入冲突。若当前已满足同一完成意图且不产生额外副作用，可标记已满足并核对来源，不得把 done=true 再翻转一次 |

## 5　错误处理与外部边界

| HTTP / 来源 | FaultCode | 行为 |
| --- | --- | --- |
| 400、422、413、426 | INVALID_INPUT、TOO_LARGE、PROTOCOL_MISMATCH | 绑定 fields 并保留输入，过大分批或提示更新，不盲重试 |
| 401 | UNAUTHORIZED、ACCESS_EXPIRED、PAIR_INVALID、PAIR_EXPIRED | 只有访问令牌到期走单次刷新。配对码错误保留表单，过期重新发码 |
| 403 | DEVICE_REVOKED、FORBIDDEN、VAULT_LOCKED | 分别重新接入、阻止越权、重新验证。不得复用已撤销的许可 |
| 404、409、410 | NOT_FOUND、CONFLICT、KEY_REUSED、STALE_ACTION、DATASET_CHANGED、CURSOR_GONE | 分别处理目标消失、版本差异、错误复用、确认作废、数据集隔离、重取快照 |
| 429 | RATE_LIMITED | 使用 retryAfterMs 并尊重响应头的更长等待时间 |
| 502、503、500 | MAIL_AUTH、PROVIDER_FAILED、UNAVAILABLE、INTERNAL | 邮箱重新授权、外部服务降级、稍后重试或保留 requestId 查日志。不要把单账号故障升级为全局掉线 |
| 客户端与 IPC | OFFLINE、TIMEOUT、CANCELLED、IPC_DENIED、STORAGE_FAILED | 区分未提交、结果未知、主动取消、授权错误和本机写入失败。取消不弹红色故障提示 |
| 维护通道 | HOST_UNTRUSTED、PACKAGE_INVALID、TASK_BUSY、TOO_LATE、HEALTH_FAILED、ROLLBACK_FAILED、RESTORE_FAILED | 回到指纹、选包、跟踪已有任务、等待切换、核实回退或人工恢复。保留 taskId |

代理返回 HTML、无响应体、无效 JSON 或结构不符时，不向 UI 透传原文。传输层归一为可解释错误，保留本次 requestId 与状态。retryable 只表示故障可能恢复，不能跳过幂等及用户确认。用户提示说明结果、影响与可执行的下一步。日志只记录时间、模块、操作名、耗时、错误码、请求和任务标识。

**外部入口**　域名根路径 GET / 只展示备案页面。GET /healthz 仅给存活状态，不含秘密或运维数据。企业微信 GET/POST /integrations/wecom/callback 遵循平台验证、验签、解密和响应规则，校验企业、应用与允许的用户，按消息 ID 去重后交后台处理。此入口不使用客户端信封。出站收信、天气、模型和微信均由服务器适配，调用超时和限流分开记账。原生小程序使用平台身份凭据，服务端验证关联的设备身份。不得把 AppSecret 分发到小程序。

## 6　共享领域类型

本节类型同时供网络方法、IPC 和事件使用。标注「仅网络」的票据、服务端授权和设备令牌不允许成为 window.api 返回值。day 和 clock 按本地日历解释，时间排序以服务端换算的时刻为准。

```ts
type Device = Versioned & {
  name: string; role: Role; lastSeen: Instant | null; revoked: boolean
}
type Profile = {
  serverId: Id; datasetId: Id; origin: string; device: Device; timeZone: string
}
type Session = { // 仅网络
  profile: Profile; accessToken: string; accessExpiresAt: Instant
  refreshToken: string; refreshExpiresAt: Instant
}
type PairCode = { code: string; expiresAt: Instant }
type City = { adcode: string; name: string }
type Weather = {
  city: City; state: 'fresh' | 'stale' | 'unavailable'
  condition: string | null; celsius: number | null; wind: string | null
  humidity: number | null; publishedAt: Instant | null
}
type Overview = {
  asOf: Instant; day: Day; lunar: string; todayDue: number; overdue: number
  unread: number; weather: Weather
}
type Brief = Overview & { allDay: string[] }
type CloudPrefs = Versioned & {
  cities: City[]; preferredAdcode: string; pollMinutes: number
  mutedSenders: string[]; reminderMinutes: number[]; calendarTags: string[]
  noteTags: string[]; briefEnabled: boolean; briefAt: Clock; timeZone: string
}
type CloudPatch = Pick<CloudPrefs, 'rev'> & Partial<Omit<CloudPrefs, 'id' | 'rev'>>
type LocalPrefs = {
  motion: boolean; startInTray: boolean; closeToTray: boolean
  bodyCacheCount: number; vaultIdleMinutes: number; lightPaper: boolean
}
type Notice = Versioned & {
  key: string; fireAt: Instant; expiresAt: Instant; cancelled: boolean
} & (
  | { kind: 'due' | 'start'; occurrenceId: Id; title: string; at: Instant }
  | { kind: 'mail'; mailId: Id; sender: string; title: string; receivedAt: Instant }
)
type Repeat =
  | { unit: 'day'; count: number }
  | { unit: 'week'; count: number; weekdays: number[] }
  | { unit: 'month'; count: number; monthDays: number[] }
type Timed = {
  title: string; day: Day; body: string; tags: string[]; starred: boolean
  important: boolean; remind: boolean; sourceMailId?: Id
}
type Schedule =
  | (Timed & { kind: 'ddl'; due: Clock })
  | (Timed & { kind: 'interval'; start: Clock; end: Clock })
  | { kind: 'allDay'; title: string; day: Day }
type Occurrence = Versioned & {
  value: Schedule; auto: boolean; completedAt: Instant | null
  paused: boolean; skipped: boolean; snoozeUntil: Instant | null
  series: (Versioned & { rule: Repeat; remaining: number; ordinal: number }) | null
}
type CalendarQuery = Windowed & {
  view: 'agenda' | 'week' | 'month'; range: DateRange | null
  showCompleted: boolean; filter: {
    kind?: Schedule['kind']; tag?: string; starred?: boolean; important?: boolean
  }
}
type CalendarPage = Page<Occurrence> & {
  asOf: Instant; overdueCount: number
  days: { day: Day; lunar: string; work: 'work' | 'rest' | 'ordinary' }[]
}
type Target = Versioned & { seriesRev?: Revision }
type CalendarCommand =
  | { action: 'create'; id: Id; value: Schedule; repeat: Repeat | null }
  | { action: 'edit'; target: Target; scope: 'one' | 'future'; value: Schedule }
  | { action: 'remove'; target: Target; scope: 'one' | 'series' }
  | { action: 'complete'; target: Target; done: boolean }
  | { action: 'pause' | 'resume'; target: Target }
  | { action: 'snooze'; target: Target; minutes: number }
  | { action: 'undo'; originalOperationId: Id }
type Account = Versioned & {
  label: string; address: string; host: string; port: number
  status: 'ready' | 'authFailed' | 'unavailable' | 'archived'
}
type AccountInput = {
  target: Versioned | null; label: string; address: string; host: string
  port: number; authorizationCode?: string
}
type MailHead = Versioned & {
  accountId: Id; accountLabel: string; sender: string; senderAddress: string
  receivedAt: Instant; subject: string; read: boolean; starred: boolean
  deleted: boolean; muted: boolean; archived: boolean
}
type MailBody = Ident & {
  plain: string | null; sanitizedHtml: string | null; sourceAvailable: boolean
}
type MailQuery = Windowed & {
  folder: 'all' | 'unread' | 'starred' | 'deleted'
  accountId?: Id; senderAddress?: string; range?: DateRange
}
type MailCommand = { target: Versioned } & (
  | { action: 'read' | 'star'; enabled: boolean }
  | { action: 'delete' | 'restore' }
)
type NoteValue = { title: string; tags: string[]; sourceMailId?: Id } & (
  | { kind: 'paper'; body: string }
  | { kind: 'bookmark'; targetType: 'url' | 'file' | 'folder'; target: string
      browser: 'default' | 'edge' | 'chrome' }
)
type Note = Versioned & { value: NoteValue; updatedAt: Instant; position: number }
type NoteQuery = Windowed & { kind: NoteValue['kind']; tag?: string; range?: DateRange }
type NotesPage = Page<Note> & { orderRev: Revision }
type NoteCommand =
  | { action: 'create'; id: Id; value: NoteValue }
  | { action: 'edit'; target: Versioned; value: NoteValue }
  | { action: 'remove'; target: Versioned }
  | { action: 'move'; target: Versioned; beforeId: Id | null; orderRev: Revision }
type SecretHead = Versioned & { title: string }
type SecretValue = { title: string; body: string }
type VaultState = { locked: boolean; expiresAt: Instant | null }
type Permit = { grant: string; expiresAt: Instant } // 仅网络
type PendingAction = Versioned & {
  target: 'calendar' | 'mail' | 'note' | 'mute'
  summary: string; details: string[]; expiresAt: Instant; generation: Id
}
type ChatState = {
  generation: Id; phase: 'idle' | 'waiting' | 'processing' | 'confirm' | 'failed'
  pending: PendingAction | null; requestId: Id | null; failure: Fault | null
}
type CommandGroup = { label: string; examples: string[] }
type ChatMessage = Ident & { generation: Id; at: Instant } & (
  | { kind: 'text'; author: 'user' | 'assistant'; text: string }
  | { kind: 'brief'; value: Brief }
  | { kind: 'help'; groups: CommandGroup[] }
  | { kind: 'decision'; actionId: Id; outcome: 'executed' | 'cancelled' | 'expired'; summary: string }
)
type ChatHistory = Page<ChatMessage> & { state: ChatState }
type ChatSend = { generation: Id; text: string }
type Decision = { generation: Id; action: Versioned; choice: 'confirm' | 'cancel' }
```

**跨字段约束**　周一至周日用 1–7，月日 1–31，按总次数计，不存在的日号跳过。原型次数 1–365。区间同日 start 早于 end，全天 repeat 必须为 null，自动标签只读。系列改动必带 seriesRev。普通分类至多三个，日期筛选按 01 的含首尾规则。agenda 的 range 可为空，周月必须给可见日期范围，分页要取齐后再算重叠。正文两个字段为空可表示空邮件，sourceAvailable 为 false 表示源不可取，不自动标读。设置变更至少一项有效字段，首选城市必须仍在列表，授权码仅在修改既有账号时可省略。Note 的 beforeId 指移除自身后的插入锚点，null 表示末尾。手机及模型无任意字段更新能力。

## 7　HTTPS 路由契约

为统一读写校验和隐藏查询条件，除 §5 的外部入口和 WSS 握手，统一采用 POST。以下类型映射每项均为 **相对路径 → [data 请求体, data 成功体]**，完整路径拼接 `/api/v1/`。类型别名中的联合是有限枚举，不能解释为任意字符串。

```ts
type WireMap = {
  'session/login': [{ serverId: Id; installationId: Id; deviceName: string; password: string }, Session]
  'session/pair': [{ name: string; code: string; wxCode: string }, Session]
  'session/refresh': [{ deviceId: Id; refreshToken: string }, Session]
  'session/end': [Empty, Unit]
  'session/ticket': [Empty, { ticket: string; expiresAt: Instant }]
  'devices/list': [Empty, Device[]]
  'devices/code': [Empty, PairCode]
  'devices/revoke': [Versioned, Commit]
  'sync/snapshot': [Windowed & { snapshotId: Id | null }, SnapshotPage]
  'sync/pull': [{ since: Seq; until: Seq | null; limit: number }, DeltaPage]
  'sync/receipt': [{ operationId: Id }, Receipt]
  'home/get': [Empty, Overview]
  'weather/get': [Empty, Weather]
  'cities/find': [{ query: string }, City[]]
  'settings/get': [Empty, CloudPrefs]
  'settings/update': [CloudPatch, Commit]
  'calendar/list': [CalendarQuery, CalendarPage]
  'calendar/get': [Ident, Occurrence]
  'calendar/apply': [CalendarCommand, Commit]
  'accounts/list': [Empty, Account[]]
  'accounts/test': [AccountInput, Unit]
  'accounts/save': [AccountInput, Commit]
  'accounts/remove': [Versioned, Commit]
  'mail/list': [MailQuery, Page<MailHead>]
  'mail/body': [Ident, MailBody]
  'mail/apply': [MailCommand, Commit]
  'mail/mute': [{ rev: Revision; address: string; enabled: boolean }, Commit]
  'notes/list': [NoteQuery, NotesPage]
  'notes/get': [Ident, Note]
  'notes/apply': [NoteCommand, Commit]
  'vault/list': [Windowed, Page<SecretHead>]
  'vault/create': [SecretValue, Commit]
  'vault/unlock': [{ password: string; itemId: Id | null }, Permit]
  'vault/renew': [{ grant: string }, Permit]
  'vault/lock': [{ grant: string }, Unit]
  'vault/read': [Ident & { grant: string }, SecretValue & Versioned]
  'vault/edit': [{ grant: string; target: Versioned; value: SecretValue }, Commit]
  'vault/remove': [{ grant: string; target: Versioned }, Commit]
  'chat/history': [Windowed, ChatHistory]
  'chat/help': [Empty, CommandGroup[]]
  'chat/send': [ChatSend, ChatState]
  'chat/brief': [{ generation: Id }, ChatMessage & { kind: 'brief' }]
  'chat/decide': [Decision, Commit]
  'chat/clear': [{ generation: Id }, Commit]
  'notices/ack': [{ key: string; outcome: 'shown' | 'suppressed' | 'failed' }, Unit]
}
type WirePath = keyof WireMap
type WireRequest<P extends WirePath> = RequestBody<WireMap[P][0]>
type WireResponse<P extends WirePath> = ResponseBody<WireMap[P][1]>
```

### 7.1　权限和顺序

- 无设备令牌只能 login、pair、refresh，各自验证专用凭据。login 签发桌面角色，pair 仅签发 mini 角色。服务端从已认证会话取角色，拒绝客户端自报权限。其余路径都要认证，grant 还要检查所属设备、范围和有效期。
- 手机允许 session/end、ticket，sync 三项，home/get、weather/get，日历查询及仅 done=true 的 complete，mail/list、body 与仅成功阅读后的 read=true，notes/list、get，vault/list、unlock、read、lock 和 chat 全组。手机 unlock 必传 itemId，不能续租整个密库。其余桌面专属路径必须在服务器拒绝手机直调。手机写入 Chat 经独立的意图、授权和确认流程，不能借此管理秘密、凭据或设备。
- /list、/get、/body、/history、/help、/find、sync 三项及 vault/read 为只读，其他路径有副作用。sync/receipt 的查询参数在 data，外层 operationId 为 null。settings/update、mail/mute 以 CloudPrefs.rev 做比较。特殊的 session、grant、配对码、测试和 Chat 非 Commit 结果不入通用回执，按各自会话状态查询或重新请求，不缓存可重复取出的明文凭据。
- Chat 先本地处理「帮助」「简报」「确认」「取消」及敏感请求。自然语言 send 按 generation 和 operationId 去重，202 返回 waiting。服务端收到首个模型片段后转 processing，仅同步状态，不下发未验证模型文本。结果写入 ChatState 和消息历史、触发 changed。等待期间禁用发送，拒绝第二条覆盖请求。确认仅提交 action id、rev、generation 和选择，执行参数保存在服务端。清空递增会话代次，旧动作返回 STALE_ACTION。结果不明先拉 history 或查回执。
- HTTP 不提供任意同步写入口。每个 apply 按领域验证。冲突由客户端重新拉取最新版本并通过原领域方法提交。天气偏好从 settings 更新，历史简报保留快照。新邮件同步只使用 sync/pull，历史邮件扩展用 mail/list。静音影响未来提醒，推送中不得携带正文。
- 维护端无通用 HTTP 管理令牌。§9 的远程调用经 SSH 固定命令，以同一 RequestBody / ResponseBody 语义传结构化输入输出，未安装时 datasetId 可为空。文件和一次性凭据走独立受保护通道。renderer 的文件引用在主进程解析，远端只认已上传的固定资源标识，不接受 UI 拼接的路径、命令或脚本。

### 7.2　非直连调用的映射

| 发起方 | 业务输入 | 网络或本地终点 |
| --- | --- | --- |
| 桌面 session.login / logout | 连接文件临时句柄、凭据或退出意图 | 主进程解析 serverId，附 installationId 调 session/login。退出调 session/end，清本地凭据和活动许可 |
| 桌面 sync.run / mail.sync | 当前登录身份 | 执行 §4 追赶。记住失败原因。桌面绝不发起 IMAP 请求 |
| 桌面 calendar.apply / mail.apply / notes.apply | 相应领域命令 | 先入队再走同名路径。撤销、暂停、恢复均走 calendar/apply。拒绝用一个通用 patch 修改任意实体 |
| 桌面 vault | 标题、选择项或专用表单 | 主进程调用 vault/unlock 取得 grant，内部续租。读、编辑、删除、复制前核验许可，复制不向普通组件返回内容 |
| 桌面系统能力 | 托盘、通知、文件选择、打开已存目标、剪贴板 | 本机受控服务。notice 经同步下发，发送前复查取消、静音及过期状态，投递结果由主进程调用 notices/ack |
| 小程序配对与密库 | 微信身份码、配对码、单条授权 | 手机适配器直达 §7 白名单。单条正文关闭即释放，所有请求在线，不通过桌面进程中转 |
| 维护窗口 | 主机、包、快照或配置操作 | 使用 §9 控制路径。相应操作由维护主进程绑定当前目标、签发限时引用并校验结果。不得转为用户端 HTTP 接口 |

## 8　Electron IPC · 日常桌面

### 8.1　共同约定

每个 preload 在主世界只公开名为 api 的对象。两套能力通过字面量 app 区分，不能同时存在。下文 Call 的空入参形式为无参数调用，成功与失败均走 Result。IPC 由 preload 自动附 requestId，主进程根据操作创建、持久化或复用 operationId。UI 无权自造网络凭据、目标角色和远端版本回执。

```ts
type Call<I, O> = [I] extends [void]
  ? () => Promise<Result<O>>
  : (input: I) => Promise<Result<O>>
type Remote<P extends WirePath> = Call<
  WireMap[P][0] extends Empty ? void : WireMap[P][0], WireMap[P][1]
>
type WriteResult =
  | { state: 'queued'; operationId: Id; localId: Id | null }
  | { state: 'committed'; commit: Commit }
type Topic = 'home' | 'mail' | 'calendar' | 'note' | 'chat' | 'settings'
type LinkPreview = { fileName: string; handle: Id; serverId: Id; origin: string }
type Conflict = {
  id: Id; operationId: Id; kind: 'calendar' | 'mail' | 'note'
  targetId: Id; localSummary: string; remoteSummary: string
  remoteRev: Revision | null; deleted: boolean
}
type ConflictChoice = {
  id: Id; remoteRev: Revision | null; choice: 'local' | 'remote' | 'copy'
}
type DiskUsage = { mailBytes: number; calendarBytes: number; noteBytes: number }
type BackupPreview = { handle: Id; name: string; createdAt: Instant; profileMatches: boolean }
type DesktopStart = {
  profile: Profile | null; sync: SyncState; local: LocalPrefs
  vault: VaultState; route: Topic; eventSeq: Seq
}
type DesktopEvents = {
  'nav.open': { route: Topic }
  'sync.state': SyncState
  'sync.conflict': { ids: Id[] }
  'data.changed': { scopes: Entity[]; ids: Id[]; through: Seq }
  'write.result': { operationId: Id; outcome: Receipt }
  'session.changed': { profile: Profile | null; reason: 'login' | 'logout' | 'revoked' | 'reset' }
  'vault.state': VaultState
  'chat.state': ChatState
  'app.visible': { visible: boolean }
  'clock.resume': { now: Instant; timeZone: string }
}
type Signal<K extends string, T> = { name: K; seq: Seq; at: Instant; data: T }
type Subscribe<M> = <K extends keyof M & string>(
  name: K, callback: (event: Signal<K, M[K]>) => void
) => () => void
type DesktopApi = {
  readonly app: 'desktop'
  readonly version: 1
  readonly subscribe: Subscribe<DesktopEvents>
  lifecycle: {
    start: Call<void, DesktopStart>
    hideToTray: Call<void, Unit>
    quit: Call<void, Unit>
  }
  session: {
    chooseConnection: Call<void, LinkPreview>
    login: Call<{ handle: Id; password: string; deviceName: string }, DesktopStart>
    logout: Call<void, Unit>
    devices: Remote<'devices/list'>
    pairCode: Remote<'devices/code'>
    revoke: Remote<'devices/revoke'>
  }
  sync: {
    status: Call<void, SyncState>
    run: Call<void, SyncState>
    conflicts: Call<void, Conflict[]>
    resolve: Call<ConflictChoice, { state: SyncState }>
  }
  home: {
    get: Remote<'home/get'>
    weather: Remote<'weather/get'>
  }
  calendar: {
    list: Remote<'calendar/list'>
    get: Remote<'calendar/get'>
    apply: Call<CalendarCommand, WriteResult>
  }
  mail: {
    list: Call<MailQuery & { source: 'cache' | 'earlier' }, Page<MailHead>>
    body: Remote<'mail/body'>
    sync: Call<void, SyncState>
    apply: Call<MailCommand, WriteResult>
    mute: Remote<'mail/mute'>
    accounts: Remote<'accounts/list'>
    testAccount: Remote<'accounts/test'>
    saveAccount: Remote<'accounts/save'>
    removeAccount: Remote<'accounts/remove'>
    openLink: Call<{ mailId: Id; linkIndex: number }, Unit>
  }
  notes: {
    list: Remote<'notes/list'>
    get: Remote<'notes/get'>
    apply: Call<NoteCommand, WriteResult>
    openBookmark: Call<Ident, Unit>
    copyBookmark: Call<Ident, Unit>
  }
  vault: {
    list: Remote<'vault/list'>
    state: Call<void, VaultState>
    create: Remote<'vault/create'>
    unlock: Call<{ password: string }, VaultState>
    lock: Call<void, Unit>
    read: Call<Ident, SecretValue & Versioned>
    edit: Call<{ target: Versioned; value: SecretValue }, Commit>
    remove: Call<Versioned, Commit>
    copy: Call<Ident, Unit>
  }
  chat: {
    history: Remote<'chat/history'>
    help: Remote<'chat/help'>
    send: Remote<'chat/send'>
    brief: Remote<'chat/brief'>
    decide: Remote<'chat/decide'>
    clear: Remote<'chat/clear'>
  }
  settings: {
    getCloud: Remote<'settings/get'>
    updateCloud: Remote<'settings/update'>
    findCities: Remote<'cities/find'>
    getLocal: Call<void, LocalPrefs>
    updateLocal: Call<Partial<LocalPrefs>, LocalPrefs>
    testNotification: Call<void, Unit>
  }
  storage: {
    usage: Call<void, DiskUsage>
    openDataDirectory: Call<void, Unit>
    backup: Call<void, { name: string; createdAt: Instant }>
    chooseRestore: Call<void, BackupPreview>
    restore: Call<{ handle: Id; confirmed: true }, DesktopStart>
  }
}
```

Remote 只复用业务入参和返回形状，不代表渲染进程直接访问 HTTP，也不要求每次读取都联网。home、calendar、notes、mail、已缓存会话等查询由桌面服务先读可信副本，按需补拉。写入返回 queued 必须展示待同步标记，最终结果经 write.result 和 data.changed 更新。冲突选「稍后」只关面板。密库许可由主进程自动附加，锁定、失焦、退出页面必须同时清空 renderer 敏感状态。

邮件正文展示成功后显式提交 read=true。显示更多使用 cache，显示更早邮件使用 earlier。openLink 根据清洗后正文的链接索引重新解析并提示确认。转事务和存纸条在渲染层预填待保存表单，确认保存才调用相应 apply。设置与阅读页用同一 mute 方法。所有系统级文件操作及复制由限定能力调用，既不暴露任意文件读写，也不暴露任意 URL、SQL、命令或剪贴板读取。

## 9　Electron IPC · 服务器维护端

维护主进程持有目标连接和本地临时引用。受控文件引用不能跨窗口、跨目标、跨用途使用。切换目标使旧的指纹确认、发布包检查、危险确认和连接引用失效。SSH 探测先取得主机身份，核对完成前不向未信任主机发送密码、私钥口令或部署材料。

```ts
type ManagerPage = 'overview' | 'connection' | 'deploy' | 'access'
  | 'services' | 'backups' | 'logs'
type Host = { address: string; port: number }
type HostProbe = {
  probeId: Id; host: Host; fingerprint: string
  trust: 'new' | 'known' | 'changed'; previous: string | null
}
type FileKind = 'sshKey' | 'certificate' | 'certificateKey' | 'release'
type FileRef = { handle: Id; name: string; kind: FileKind; expiresAt: Instant }
type LoginMethod =
  | { type: 'password'; password: string }
  | { type: 'privateKey'; keyHandle: Id; passphrase?: string }
type TargetStatus = {
  targetId: Id; host: Host; domain: string | null; trusted: boolean
  system: string; arch: string; freeBytes: number; installed: boolean
}
type CertificateState = {
  domain: string; mode: 'automatic' | 'manual' | 'test'
  expiresAt: Instant | null; status: 'missing' | 'valid' | 'expiring' | 'invalid'
}
type CertificateInput = { domain: string } & (
  | { mode: 'automatic' | 'test' }
  | { mode: 'manual'; certificateHandle: Id; keyHandle: Id }
)
type Health = 'ok' | 'unknown' | 'warning' | 'failed'
type ServiceGroup = 'providers' | 'mini' | 'wecom' | 'landing'
type Landing = { title: string; subtitle: string; author: string; icp: string; police?: string }
type ProviderConfig = { city: City; hasWeatherKey: boolean; hasModelKey: boolean }
type MiniConfig = { appId: string; hasSecret: boolean; requestOrigin: string }
type WecomConfig = {
  corpId: string; agentId: string; recipient: string; callbackUrl: string
  hasSecret: boolean; hasToken: boolean; hasEncodingKey: boolean
}
type Services = {
  rev: Revision; providers: ProviderConfig; mini: MiniConfig
  wecom: WecomConfig; landing: Landing; status: Record<ServiceGroup, Health>
}
type ServiceEdit = { rev: Revision } & (
  | { group: 'providers'; city: City; weatherKey?: string; modelKey?: string }
  | { group: 'mini'; appId: string; secret?: string }
  | { group: 'wecom'; corpId: string; agentId: string; recipient: string
      secret?: string; token?: string; encodingKey?: string }
  | { group: 'landing'; value: Landing }
)
type ReleaseSource =
  | { type: 'local'; fileHandle: Id }
  | { type: 'download'; url: string; sha256: string }
type InspectedRelease = {
  releaseId: Id; version: string; sha256: string; targetId: Id; checkedAt: Instant
}
type DeployMode = 'update' | 'install' | 'rebuild'
type Danger =
  | { type: 'deploy'; releaseId: Id; mode: DeployMode }
  | { type: 'restore'; snapshotId: Id }
  | { type: 'restart' }
type Challenge = {
  challengeId: Id; targetId: Id; host: Host; action: Danger
  effects: string[]; expiresAt: Instant; requireAddress: boolean
}
type Approval = { challengeId: Id; confirmed: true; typedAddress?: string }
type TaskStep = 'preflight' | 'transfer' | 'build' | 'switch' | 'health'
  | 'stopWrites' | 'snapshot' | 'restore' | 'certificate' | 'restart' | 'finish'
type OperationTask = {
  id: Id; targetId: Id; type: 'deploy' | 'backup' | 'restore' | 'restart' | 'certificate'
  step: TaskStep; status: 'queued' | 'running' | 'stopping' | 'stopped' | 'succeeded'
    | 'failed' | 'rolledBack' | 'manualRecovery'
  percent: number | null; canStop: boolean; updatedAt: Instant
  version: string | null; error: Fault | null
}
type SnapshotInfo = Ident & {
  name: string; createdAt: Instant; automatic: boolean; sizeBytes: number
  version: string; datasetId: Id; keyId: Id
}
type LogKind = 'service' | 'deployment' | 'job'
type LogEntry = Ident & {
  at: Instant; kind: LogKind; message: string; taskId?: Id; requestId?: Id
}
type LogQuery = Windowed & { kind?: LogKind; taskId?: Id }
type OverviewOps = {
  target: TargetStatus; version: string | null; checkedAt: Instant
  latencyMs: number | null; diskUsed: number | null; diskTotal: number | null
  lastBackup: SnapshotInfo | null; certificate: CertificateState
  checks: Record<'business' | 'jobs' | 'https' | 'backup', Health>
  recent: LogEntry[]; issue: Fault | null
}
type ManagerStart = {
  target: TargetStatus | null; currentTask: OperationTask | null
  page: ManagerPage; eventSeq: Seq
}
type ManagerEvents = {
  'target.changed': { target: TargetStatus | null }
  'host.untrusted': HostProbe
  'task.changed': OperationTask
  'health.changed': { targetId: Id; at: Instant; issue: Fault | null }
  'logs.changed': { targetId: Id; taskId?: Id }
  'services.changed': { targetId: Id; groups: ServiceGroup[] }
  'backups.changed': { targetId: Id }
}
type ManagerApi = {
  readonly app: 'manager'
  readonly version: 1
  readonly subscribe: Subscribe<ManagerEvents>
  lifecycle: { start: Call<void, ManagerStart> }
  files: { choose: Call<{ kind: FileKind }, FileRef> }
  host: {
    probe: Call<Host, HostProbe>
    connect: Call<{ probeId: Id; fingerprint: string; verified: true
      auth: LoginMethod; mirror?: string }, TargetStatus>
    disconnect: Call<void, Unit>
    overview: Call<void, OverviewOps>
  }
  tls: {
    status: Call<void, CertificateState>
    apply: Call<CertificateInput, OperationTask>
  }
  access: {
    status: Call<void, { passwordSet: boolean; exportReady: boolean }>
    setPassword: Call<{ oldPassword?: string; newPassword: string; repeat: string }, Unit>
    exportConnection: Call<void, { name: string; origin: string }>
  }
  services: {
    get: Call<void, Services>
    save: Call<ServiceEdit, Services>
    test: Call<{ group: Exclude<ServiceGroup, 'landing'>; rev: Revision },
      { health: Health; checkedAt: Instant; detail: string }>
  }
  deploy: {
    inspect: Call<ReleaseSource, InspectedRelease>
    start: Call<Approval, OperationTask>
  }
  tasks: {
    prepare: Call<Danger, Challenge>
    get: Call<Ident, OperationTask>
    current: Call<void, OperationTask | null>
    stop: Call<Ident, OperationTask>
  }
  backups: {
    list: Call<Windowed, Page<SnapshotInfo>>
    create: Call<void, OperationTask>
    restore: Call<Approval & { writesPaused: true; keysChecked: true }, OperationTask>
  }
  system: { restart: Call<Approval, OperationTask> }
  logs: {
    list: Call<LogQuery, Page<LogEntry>>
    copy: Call<{ ids: Id[] }, Unit>
  }
}
declare global {
  interface Window { readonly api: DesktopApi | ManagerApi }
}
```

- 两种应用分别用 app 判别后才可访问该分支。服务配置和凭据只发给已信任目标。首装允许在已核实的主机上暂存安装前配置，部署前同时检查密码、天气密钥、首个城市、包及目标。空密钥字段按省略处理。备案页和微信样本预览由 Vue 本地绘制，不调用实际投递。
- 本地 IPC 入口为 lifecycle.start、files.choose、host.probe/connect/disconnect、deploy.inspect 和 tasks.prepare，其余按已绑定目标授权。主进程的主机适配器把远程操作映射到固定同名动作，文件输入先经受控上传替换为远端资源引用，配置、连接信息和主机密钥不可作为命令行拼接。日志复制和导出在本机完成，先核对服务状态和目标。升级下载必须核实 HTTPS 来源、包类型、摘要及发布清单，不能只信任文件名。
- tasks.prepare 由主进程核对目标后签发一次性、两分钟有效的操作确认引用，绑定目标、动作和包摘要或快照版本。首次部署和清除重建还要逐字匹配地址。不同确认不可交叉使用。服务端重新检查状态后执行。恢复时尚须验证快照、密钥、版本和写入暂停状态。用户取消或切换目标立即废弃待用确认。
- 远端任务以 taskId 查询。主进程通过 SSH 在运行时每两秒查询一次，完成、停连或退出后停止计时。重新连接先取 current 和最后已知 taskId，不能自动再发 start。预检、传输、构建可请求停止，switch 后返回 TOO_LATE。回退成功标 rolledBack 并显示当前程序版本，数据是否恢复另查。回退失败标 manualRecovery，禁止继续自动覆盖。重启、备份和证书更新同样要以实际结果刷新界面。

## 10　IPC 通道、事件与一致性

| 项目 | 契约 |
| --- | --- |
| 桥面 | 每种窗口只有一个 contextBridge.exposeInMainWorld('api', …)。只暴露 §8 或 §9 的能力。预加载产物按应用静态生成，禁止将类型名当作通配转发入口 |
| 调用 | 每个 Call/Remote 叶子唯一映射到 `ztl:v1:<app>:<group>.<method>`。例 `ztl:v1:desktop:calendar.apply` 和 `ztl:v1:manager:deploy.start`。preload 使用 invoke，主进程 handle。线上的 IPC 参数为 `{v:1,requestId:Id,input:I}`，无参时 input 为 null。返回 Result，不经业务 HTTP 信封二次包装 |
| 事件 | 每个事件映射到 `ztl:v1:<app>:event:<name>`，如 `ztl:v1:desktop:event:sync.state`。主进程只发给仍存活、角色匹配的已登记窗口。禁止广播明文秘密、令牌、账号授权码、原始异常和完整邮件 |
| 载荷 | 仅 JSON 可表示的普通值，时间传字符串。禁 Function、DOM、Electron 对象、Buffer、Date、循环引用和原始 Error。唯一跨桥回调为 subscribe 的监听函数和其返回的退订函数 |
| 授权 | 每个 handler 由白名单静态注册。先核对 webContents、当前顶层发送 frame、可信 origin、应用角色，再检查会话、作用域、schema 和状态。主进程复验，不依赖按钮是否禁用 |
| 错误 | 可预期失败转换为 Result 的 ok=false，取消返回 CANCELLED。异常记录脱敏上下文后返回 INTERNAL。IPC 传输拒绝或窗口销毁由调用侧捕获，不直接展示堆栈或无限重试 |

**订阅顺序**

1. preload 仅接受事件表中的名称，注册内部包装监听，将 Electron 事件参数丢弃，只交付校验后的 Signal，遵循 [Electron IPC 指南](https://www.electronjs.org/docs/latest/tutorial/ipc) 和 [发送者校验建议](https://www.electronjs.org/docs/latest/tutorial/security)。不暴露 ipcRenderer、on、send、invoke、removeAllListeners 或通道字符串参数。
2. 根视图先订阅再调 lifecycle.start。快照返回前缓存事件，丢弃 seq 不大于 eventSeq 的旧帧，再顺序处理新帧。seq 是每个窗口生命周期独立的连续编号，根订阅器接收本窗口全部事件后再分发给页面，不能用单个页面收到的稀疏事件推断丢帧。与服务器 through 互不替代。
3. 每次订阅返回仅移除本次包装函数的幂等 disposer。Vue 在卸载、作用域释放或热更新时退订。窗口销毁时主进程撤销该窗口所有引用、监听和密库许可。回调异常不得阻断其他监听。
4. data.changed 仅表示缓存失效，ids 为空表示整个 scopes 失效。根状态层按范围合并重读。检测到事件缺口、主进程重新连接或唤醒时重新取启动快照和当前页数据。慢请求返回时若窗口、路由、会话或目标代次已变则丢弃。
5. 原型的快捷键经页面语义或主进程菜单触发同一方法，不能绕过表单验证、秘密锁定或危险确认。通知点击由主进程恢复窗口并送 nav.open，未创建窗口时由 start.route 传递，绝不自动打开具体邮件或处理某次 DDL。

## 11　冻结 Demo 的迁移规范

**原件只读**　[桌面](../reference/demo-desktop.html)、[小程序](../reference/demo-miniprogram.html)、[维护端](../reference/demo-severmanage.html) 是视觉及交互验收依据。禁止直接加载为生产 renderer、向其注入脚本、建立运行时依赖、格式化、生成截图到原目录或以修改原件消除差异。先按 01 §13 核验散列。迁移以页面行为和视觉结果为准，不继承演示的假认证和全局可变状态。

### 11.1　从 HTML 到页面

1. **保留可比较的输入**。从副本外部只读检查标记、最终计算样式、断点、Canvas 层和事件。记录应用、视口、DPI、字体、语言、时区、主题、选中项、滚动位置及 F2 场景。固定同一份演示数据、随机种子与时钟。对比截图存于测试输出区，不能写入 reference。
2. **提取样式**。先锁定桌面暗色、手机浅色、维护端青色，以及六色 Z、图标、字号、字重、间距、圆角、阴影、折叠宽度、焦点和动效。按基础变量 → 应用主题 → 布局 → 组件 → 状态与断点顺序迁移，保留 CSS 覆盖关系。桌面侧栏约 200/68 px，手机壳及模拟信号栏只用于预览。维护端核对 1000/665 px 两级变化。
3. **按交互拆分**。Vue 按壳、页、业务区、可复用控件分层。保留原标签语义、焦点循环、Esc、遮罩关闭、不保存退出、悬停和键盘路径。字符串拼接、内联 onclick 与整页 innerHTML 替换改成模板、受控状态和显式事件，列表以稳定 ID 为 key。手机拆为原生页面与组件，不照搬浏览器滚动、鼠标事件和系统栏。
4. **保留图形算法**。Canvas 复用山林、水面、前景遮罩及天气的几何关系。先画水面高光，再按同一岸坡与树形遮挡，最后叠独立天气。窗口缩放、DPI 和手机方向改变时重建遮罩。隐藏、减少动效或组件卸载时停止帧循环，恢复只保留一条动画链。不要把截图做背景替代动态场景。
5. **替换数据源**。组件只消费已声明的 DTO 与本地 UI 状态。原型种子、固定密码、假服务地址、定时成功和 F2 入口转到独立测试夹具。测试适配器与正式桥使用同一签名及事件。生产不注册调试入口、模拟授权或故障注入。写操作必须覆盖等待、成功、待同步、取消、冲突、失败和重试对应分支。

### 11.2　页面到接口的追踪表

| 01 验收 | 原型模块与关键动作 | 新接口与恢复规则 |
| --- | --- | --- |
| B01 | 首装、桌面导入、手机配对过期、解绑 | manager.host、access、services、deploy 和 tasks 各组先完成接入。desktop.session 选文件、登录、发码、解绑，手机 session/pair。失败留在对应步骤 |
| B02、B03 | Home、今日、统计、零待办、天气 | home.get、home.weather、settings.getLocal，监听 data.changed、clock.resume 与 app.visible。时间、偏好城市、低动效独立更新，首页只显示计数 |
| B03–B05 | Calendar 连续日程、周月、重叠、标题栏筛选、撤销、循环灰卡 | calendar.list/get/apply。视图排布属于页面。DDL 每小时四行，溢出三条加 +x。区间并排，混排优先 DDL，分开统计溢出。只高亮空格，禁止点格新增和拖动改期。手机仅直接完成 |
| B06 | 状态栏、断线待提交、版本比较 | sync.status/run/conflicts/resolve 和 sync.state、sync.conflict、write.result。待同步数来自本机真实队列，稍后处理不能丢草稿 |
| B07、B08 | Mail 四分类、精准筛选、显示更多、更早邮件、阅读、归档、邮件转事务或纸条 | mail.list/body/apply/sync/mute。桌面缓存和历史分开，手机从 mail/list 继续分页。正文失败仍未读。两个草稿只在保存时分别进入 calendar.apply、notes.apply |
| B09 | Note 抽屉、排序、复制、秘密按条解锁 | notes.list/get/apply/openBookmark/copyBookmark 与 vault 组。纸条和书签保持单行等高。移动按插入，秘密无筛选。手机用原生剪贴板与单条许可 |
| B10、B11 | Chat 空指令表、帮助、等待、确认、清空、简报 | chat.history/help/send/brief/decide/clear 和 chat.state。首片段前头像等待，期间禁发。清空后旧请求与待确认卡失效，历史简报不改写 |
| B01、B07、B11 | 设置七组、托盘、本机备份 | settings、mail 账号、session、sync、storage、lifecycle。Home 城市偏好与天气初始化分开。无设置搜索与联网搜索。备份恢复与服务器恢复分离 |
| B12、B13 | 概览、连接证书、部署、密码、服务配置、备份与日志 | ManagerApi 全组。切页保留任务并监听 task.changed，重连查询任务。切换前后停止权限不同。程序回退与数据恢复分别验证 |

表内 desktop、manager 指窗口身份，下层组均从各自 window.api 访问。手机不注入 window.api，页面调用原生适配器，使用 §7 授权子集。企业微信通过服务端确认记录与 Chat 联动。

### 11.3　无损验收

| 层次 | 最少检查 |
| --- | --- |
| 视觉 | 桌面 1280×800、窄窗与高 DPI，手机 360×780 和 390×844，维护端宽屏及两级折叠。比较默认、空、密集、错态、抽屉及长文本。以相同字体环境下的关键几何和截图差异为依据，不能整体遮掉动态区域规避差异 |
| 动画 | 固定晴、晨昏、夜、雷雨、雪、雾和不可用，遍历天气映射。多帧检查不透明岸坡和树区无波光，水面仍运动。托盘静默时不持续画图，提醒仍可到达 |
| 交互 | 逐项走 01 §12 B01–B13。检查进入、选中、提交、取消、失败、返回、焦点、滚动恢复和移动端键盘。逐项标注夹具通过、真实联调通过或尚未验证 |
| 通信 | 重复、乱序、缺失推送，丢回执、重连、刷新并发、过期游标、离线重启、同目标冲突、设备撤销、恢复旧快照。校验不会多写、漏项或把旧库覆盖到新库 |
| 权限 | 两个桥互不可见，错误 frame、非法字段、手机越权请求、过期 grant、历史确认重放和过期部署引用全部拒绝。检查日志、缓存、备份和截图无凭据 |
| 真机与运维 | Windows 原生通知及系统回跳、托盘退出和唤醒，手机真实配对、前后台和企业微信送达。服务器只用隔离测试目标验证部署、停止、回退、恢复与密钥可用性，不能用真实个人主机演练重建 |

## 12　契约演进与交付顺序

1. 变更前先定位 01 的行为、本文的领域类型、网络路径、窗口能力与 B 编号。先改 02，标清兼容性、两端读写权限、失败和回退路径。若产品行为改变，同步更新 01 的可审阅条目，冻结原件不变。
2. 后续再落地 contracts、运行时 schema、样例和正反向契约测试。校验 HTTP、WSS 与 IPC 两端同一输入得到一致结果。检查 TypeScript 严格模式、方法和事件白名单、未知字段、边界值和不可达分支。不可只靠编译通过断言通信兼容。
3. v1 内不能直接删字段、更改语义、放宽权限、更换枚举含义或复用错误码。可选扩展也需先保证旧接收方能处理，严格校验不兼容时并行发布新版本路径、帧与桥，明确协商和退役顺序。数据库迁移、备份可恢复性和版本升级按同一变更记录追踪。
4. 实现阶段按「接口与夹具 → 纯规则 → 主进程和服务端适配 → 三端页面 → 离线和故障联调 → 原型对照」逐段交付。每步可独立复查，保留失败场景。没有实际接入的环节必须标为模拟，不能以假成功替代发布验收。
