# 缺陷待办

依据 [客户端接口差异](API_MISMATCHES.md) 和 [服务端 API 规范](API_SPEC.md) 静态整理。每项写明可观察到的影响和触发条件，修复后可按同一条件验收。Web 客户端沿用项目定义，包含公开备案首页与云端业务服务，企业微信通道归在云端业务服务下。 [项目地图](PROJECT_MAP.md#L11)

## Qt 桌面端

### P0 — 无法运行、崩溃或启动报错

现有文档未提供足以认定桌面程序无法启动或崩溃的证据。

### P1 — 行为错误、API 不匹配或状态同步

- [ ] **取消邮件静音后，规则会被云端同步回来。** 桌面使用未注册的 `DELETE /v1/mail/mutes/{addr}`，仍在本地移除地址。域名规则命中时，移除发件地址也不会删除实际命中的规则。验收时同一发件人或域名取消静音后，刷新云端规则应保持取消状态。 [差异记录](API_MISMATCHES.md#L58)
  - **根因**：删除请求把发件地址拼进路径。现有匹配函数只返回布尔值，界面拿不到实际命中的地址或域名规则。
  - **最小修复**：复用现有匹配逻辑返回命中的规则，把要删除的规则编码为 `DELETE /v1/mail/mutes?pattern=…` 的查询参数。收到 `ok:true` 后更新本地列表。收到 `ok:false` 时重新拉取规则以确认是否已在别处移除。多条规则同时命中时，按剩余规则重算静音状态。
  - **需修改的文件**：[desktop/mail/mailwidget.cpp](../desktop/mail/mailwidget.cpp#L30)、[desktop/manager/mailmanager.h](../desktop/manager/mailmanager.h#L43)、[desktop/manager/mailmanager.cpp](../desktop/manager/mailmanager.cpp#L137)。
- [ ] **静音添加或拉取失败时，界面无法反映规则状态。** 添加回调丢弃服务端结果和错误，拉取失败也会静默结束，可能留下本地与云端不同的屏蔽集合。验收时失败应可见，本地规则应与已确认的云端状态一致。 [差异记录](API_MISMATCHES.md#L59)
  - **根因**：添加规则时先改本地，再丢弃 POST 的结果和错误。同步结束后的 GET 失败会直接返回。
  - **最小修复**：云模式下，用 POST 成功响应中的规范化 `pattern` 更新本地规则。GET 只在请求成功且 `mutes` 是有效数组时替换集合。两处失败都保留最近确认的规则，通过现有状态提示显示错误。
  - **需修改的文件**：[desktop/mail/mailwidget.cpp](../desktop/mail/mailwidget.cpp#L46)、[desktop/app/cloudsync.cpp](../desktop/app/cloudsync.cpp#L1015)。
- [ ] **静音邮件仍可能触发桌面收信通知。** 通知判断读取 `sender`，而邮件摘要返回 `from`，也没有使用云端的 `muted`。验收时用已静音发件人与域名分别收信，均不应发出新邮件通知。 [差异记录](API_MISMATCHES.md#L60)
  - **根因**：新邮件通知分支从摘要读取 `sender`，本地静音匹配因此拿不到发件地址。云端摘要的 `muted` 也未参与判断。
  - **最小修复**：设定 `found` 前检查云端的 `muted`，并用摘要的 `from` 执行已有的本地地址和域名匹配。本地收信同样用 `from`。
  - **需修改的文件**：[desktop/mail/mailgetservice.cpp](../desktop/mail/mailgetservice.cpp#L57)。
- [ ] **云同步成功会清空已有的本地邮件重试列表。** 云端 `sync` 的成功体不含 `retryUids`，桌面通用保存逻辑会写入空数组。验收时响应省略该字段应保留本地重试状态，服务器的独立重试队列仍由服务端管理。 [差异记录](API_MISMATCHES.md#L61)
  - **根因**：`saveBatch()` 无条件对 `retryUids` 调用 `toArray()` 并覆盖重试记录，缺失字段会被转成空数组。
  - **最小修复**：仅在响应含有数组类型的 `retryUids` 时写入。显式 `[]` 清空队列，省略字段时保留原记录。读取继续按账号和当前 `validity` 查找，避免复用旧邮箱状态下的 UID。
  - **需修改的文件**：[desktop/manager/mailmanager.cpp](../desktop/manager/mailmanager.cpp#L340)。
- [ ] **桌面设置的静默时段对云端 DDL 提醒不生效。** 桌面保存静默时段，但同步负载未传 `quietStart` 和 `quietEnd`。验收时设置静默窗口后，在该窗口内的云端与本地提醒应遵循相同规则。 [差异记录](API_MISMATCHES.md#L63)
  - **根因**：静默小时保存在 `QSettings`。共享日历快照只序列化 `DeadlineBasicalConfig`，静默小时未进入负载，单独修改它们也不会使快照重新生成。
  - **最小修复**：把 `quietStart`、`quietEnd` 纳入快照变化比较并上传到 `settings.calendar`，同时上传与当前桌面提醒一致的 IANA `zone`。拉取时，将合法的 0–23 小时值纳入已有设置事务，在提交成功后更新本地提醒。旧记录省略字段时沿用本机值。
  - **需修改的文件**：[desktop/app/cloudsync.cpp](../desktop/app/cloudsync.cpp#L166)。
- [ ] **合法的 `conflict:null` 被判为无效响应并中断同步。** 当版本冲突且远端没有现存记录时，服务端返回 200 `{ok:false, conflict:null}`。桌面在待发项移出队列前结束本轮，后续项受阻。验收时该结果应进入可处理的冲突状态。 [差异记录](API_MISMATCHES.md#L64)
  - **根因**：发送回调只接受对象形状的 `conflict`。冲突解决和重新协商也假定远端存在带身份和版本的记录。
  - **最小修复**：将显式 `null` 持久化为「远端无记录」的冲突，在同一次状态保存中移出待发项，然后继续同步。选「保留本机」时清除旧基线，以 `base=0` 和新的 `op` 重排最新本地值。选「使用云端」时，只对已有安全删除语义的记录复用删除分支。重新协商识别空远端版本，避免生成缺少 `kind` 或 `id` 的请求。
  - **需修改的文件**：[desktop/app/cloudsync.cpp](../desktop/app/cloudsync.cpp#L748)。
- [ ] **设备令牌能通过桌面连接检查，却不能完成同步。** 向导只检查允许设备令牌的 `GET /health`，随后增量同步和共享设置写入需要管理令牌。验收时用设备令牌配置桌面，连接检查应说明同步所需权限。 [差异记录](API_MISMATCHES.md#L65)
  - **根因**：向导和高级设置共用的 `testProfile()` 只检查 `/health` 和协议号。设备令牌可通过该路由，增量同步则要求管理令牌。
  - **最小修复**：通过健康检查后，用同一个候选配置发出只读的 `GET /v1/changes?cursor=0&limit=1`。收到 403 时提示桌面同步需要管理令牌。两步成功后才允许保存候选配置。
  - **需修改的文件**：[desktop/app/cloudconnection.cpp](../desktop/app/cloudconnection.cpp#L70)。
- [ ] **解绑接口未撤销设备时，界面仍报告成功。** `DELETE /v1/devices/{device_id}` 返回 HTTP 200、`ok:false` 时，桌面仍提示「设备已解绑」。验收时区分「本次已撤销」与「本次无变更」。 [差异记录](API_MISMATCHES.md#L66)
  - **根因**：解绑回调只检查请求错误，忽略 HTTP 200 正文中的 `ok`。
  - **最小修复**：`ok:true` 显示「设备已解绑」，`ok:false` 显示「本次无变更」。两种结果均刷新设备列表。
  - **需修改的文件**：[desktop/setting/cloudsettings.cpp](../desktop/setting/cloudsettings.cpp#L457)。
- [ ] **待确认助手动作会从桌面消失，取消结果也可能显示错误。** 确认或取消发出前卡片就被清除，失败后没有恢复。重启或跨端发起的待确认动作也无法通过桌面历史刷新恢复。若取消响应仍为 `confirmed`，桌面会误报「已取消」。验收时按服务端状态恢复或清除卡片，并显示实际结果。 [操作回调差异](API_MISMATCHES.md#L67)、[待确认接口调用缺口](API_MISMATCHES.md#L86)
  - **根因**：提交动作前清除了卡片。历史刷新只读取聊天消息，取消回调按按钮意图生成提示，未读取动作的实际 `status`。
  - **最小修复**：提交期间保留卡片并禁用操作按钮。历史刷新和提交失败后查询 `GET /v1/agent/actions/pending`，根据成功响应恢复或清除卡片。按返回的 `confirmed`、`cancelled` 显示实际结果，并忽略会覆盖较新卡片的迟到响应。
  - **需修改的文件**：[desktop/chat/chatwidget.cpp](../desktop/chat/chatwidget.cpp#L125)、[desktop/chat/chatwidget.h](../desktop/chat/chatwidget.h#L24)。
- [ ] **含 URL 保留字符的跨端密库 ID 可读取，却可能无法更新或删除。** 单项读取编码了 `item_id`，更新和删除直接拼接路径。验收时对含查询或片段分隔符的有效 ID，三个操作应定位同一条记录。 [差异记录](API_MISMATCHES.md#L70)
  - **根因**：GET 对 ID 做百分号编码，PUT 和 DELETE 直接拼接，导致 ID 中的 `?` 或 `#` 可被当作查询或片段分隔符。
  - **最小修复**：三种操作共用现有 GET 的路径段编码规则，DELETE 的 `base` 作为独立查询参数附加。PUT 的 JSON `item.id` 保留原值。
  - **需修改的文件**：[desktop/app/cloudsync.cpp](../desktop/app/cloudsync.cpp#L874)。
- [ ] **桌面拒绝直接发布在非 443 端口的云服务。** 服务端 Compose 支持配置 HTTPS 发布端口，桌面向导、设置和连接文件校验限制为 HTTPS 443。该问题出现在外部没有 443 转发的部署。验收时使用有可信证书的实际 HTTPS 地址与端口验证导入、测试连接及同步。 [桌面地址限制](API_MISMATCHES.md#L70)、[部署端口](API_MISMATCHES.md#L251)
  - **根因**：连接文件校验拒绝非 443，向导覆盖地址端口，高级设置禁用端口输入，最后保存时再次写死 443。
  - **最小修复**：完整传递合法的 1–65535 端口，省略时默认 443。向导复用地址输入框接受显式端口，设置页启用现有控件，导入、测试、保存和错误提示均使用候选端口。Qt 导入验收使用一份包含实际端口的 `.ztlconn`，当前维护工具的导出值固定为 443。
  - **需修改的文件**：[desktop/app/cloudprofile.h](../desktop/app/cloudprofile.h#L27)、[desktop/app/connectionprofile.h](../desktop/app/connectionprofile.h#L23)、[desktop/app/setupwizard.cpp](../desktop/app/setupwizard.cpp#L207)、[desktop/setting/cloudsettings.cpp](../desktop/setting/cloudsettings.cpp#L155)、[desktop/app/cloudconnection.cpp](../desktop/app/cloudconnection.cpp#L76)。
- [ ] **云天气接收数字温度或 `null` 时可能继续显示旧值。** 桌面只接收两个天气字段均为字符串的响应。真实高德样本为字符串，数字和 `null` 是服务端可透传的边界。验收时数字温度正确显示，缺值明确显示为不可用。 [差异记录](API_MISMATCHES.md#L69)、[天气契约](API_SPEC.md#L32)
  - **根因**：云天气回调要求温度和描述同时为字符串，否则直接取旧温度。
  - **最小修复**：逐字段解析。温度接受字符串或数字，包括 `0`。成功响应中显式为 `null` 或缺失的字段显示不可用，并使该城市的旧缓存不再被后续刷新当作正常值。网络或上游错误时若展示旧值，应标明缓存。
  - **需修改的文件**：[desktop/home/homeweatherservice.cpp](../desktop/home/homeweatherservice.cpp#L32)。

### P2 — UI、布局或交互体验

- [ ] **请求失败缺少可用于排查的参考编号。** 云端封装只向界面传文本，丢失 HTTP 状态和 `X-Request-ID`，助手 502 的 `errorCode` 与 `requestId` 也无法供界面显示。验收时助手报错可显示或复制服务端提供的编号。 [差异记录](API_MISMATCHES.md#L68)
- [ ] **聊天历史刷新、清空历史和黄历加载有静默失败分支。** 网络或服务出错时，用户难以分辨旧数据、空列表和操作未完成。验收时保留已有内容并提示该次操作失败。 [差异记录](API_MISMATCHES.md#L68)

## 微信小程序

### P0 — 无法运行、崩溃或启动报错

现有文档未记录小程序本身无法启动或崩溃。配对和会话恢复缺陷列在 P1。

### P1 — 行为错误、API 不匹配或状态同步

- [ ] **「切换服务器 / 重新配对」可能自动返回旧服务器。** 配对页保留旧地址并优先触发重新登录，成功后可直接跳回首页。验收时显式切换应留在目标地址确认流程，原会话恢复不应抢先导航。 [差异记录](API_MISMATCHES.md#L146)
  - **根因** 首页的 `unpair()` 清除令牌后进入普通配对入口。配对页保留旧服务器地址，看到令牌为空就对该地址启动 `tryRelogin()`，旧绑定仍存在时直接回首页。 [miniprogram/pages/home/index.js:86](../miniprogram/pages/home/index.js#L86)、[miniprogram/pages/pair/index.js:10](../miniprogram/pages/pair/index.js#L10)
  - **最小修复** 显式切换入口给配对页传一个手动配对标志。配对页保留旧地址作为输入初值，在该入口跳过自动续登与自动跳转，等用户确认目标地址并提交配对。普通启动继续恢复已绑定会话。
  - **需修改的文件** [miniprogram/pages/home/index.js](../miniprogram/pages/home/index.js#L86)、[miniprogram/pages/pair/index.js](../miniprogram/pages/pair/index.js#L10)。
- [ ] **多个并发 401 会让新设备令牌互相失效。** 每个请求各自重新登录，服务端每次成功都会轮换令牌。验收时多个请求同时遇到会话失效，应共用一次续登并使用同一个有效令牌重发。 [差异记录](API_MISMATCHES.md#L147)
  - **根因** `request()` 每收到一次初始 401 就调用 `tryRelogin()`。服务端给同一设备重新登录时会替换令牌，导致先拿到的令牌在后一个续登成功后失效。 [miniprogram/utils/api.js:22](../miniprogram/utils/api.js#L22)、[server/store.py:562](../server/store.py#L562)
  - **最小修复** 在网络封装按标准化服务器地址复用进行中的续登 Promise，再用同一新令牌将等待中的原请求各重发一次。若迟到的 401 对应旧令牌、同一服务器已持有更新令牌，直接用新令牌重发。完成后清理在途记录，切换服务器时丢弃旧地址的续登结果。
  - **需修改的文件** [miniprogram/utils/api.js](../miniprogram/utils/api.js#L22)。
- [ ] **暂时性登录失败会清除本地会话。** 重新登录把 429、502 等折叠为同一种失败，调用方因此可能清掉会话，且未按 `Retry-After` 等待。验收时限流或上游暂时故障应保留已有会话信息，并区分确实需要重新配对的情况。 [差异记录](API_MISMATCHES.md#L148)
  - **根因** 请求错误只保留文本，`tryRelogin()` 把微信 SDK、网络、限流和所有 HTTP 失败都折叠为 `false`。收到这个值后业务请求立即清令牌、锁密库并跳配对页。重新登录的 401 也有两种含义，需区分微信临时凭证失效与设备未绑定或已解绑。 [miniprogram/utils/api.js:22](../miniprogram/utils/api.js#L22)、[miniprogram/utils/api.js:36](../miniprogram/utils/api.js#L36)、[miniprogram/utils/api.js:46](../miniprogram/utils/api.js#L46)、[server/app.py:338](../server/app.py#L338)、[server/store.py:562](../server/store.py#L562)
  - **最小修复** 在封装保留状态、`detail` 和 `Retry-After`，让续登返回可区分的结果。仅当续登返回 401 且 `detail` 为现有的「设备未绑定或已被解绑」时清理会话。网络、微信 SDK 失败、临时凭证错误和上游 5xx 保留本地会话并显示对应提示。429 按服务器建立冷却时间，期限内拒绝重复续登并提示等待。配对页也处理这个结果，只有成功才自动跳首页。
  - **需修改的文件** [miniprogram/utils/api.js](../miniprogram/utils/api.js#L22)、[miniprogram/pages/pair/index.js](../miniprogram/pages/pair/index.js#L17)。
- [ ] **配对响应缺少令牌时仍会进入首页。** 当响应同时缺少 `token` 和兼容字段 `deviceToken`，页面仍切换到首页，后续业务请求没有有效会话。验收时须取得非空令牌才保存会话并进入首页。 [差异记录](API_MISMATCHES.md#L148)
  - **根因** 配对成功分支直接把 `res.token || res.deviceToken` 写入内存与存储，然后导航，过程中没有验证返回值。 [miniprogram/pages/pair/index.js:42](../miniprogram/pages/pair/index.js#L42)
  - **最小修复** 保存服务器地址和令牌前，优先从 `token` 读取非空字符串，兼容字段按同样规则校验。两者无可用值时抛出配对响应错误并复用原错误提示，用户留在配对页。
  - **需修改的文件** [miniprogram/pages/pair/index.js](../miniprogram/pages/pair/index.js#L42)。
- [ ] **月历分组与今日筛选可能在非上海时区跨日。** 请求采用服务端默认时区，新事项固定拼接 `+08:00`，今日按手机本地时区筛选。月历另外从时间字段推导分组，引用公开实例没有的 `labelDate`，没有采用 `Occurrence.date`。验收时在上海以外时区核对午夜附近的事项和全天标签。 [差异记录](API_MISMATCHES.md#L151)
  - **根因** 议程和实例按默认 `Asia/Shanghai` 计算 `date`，但今日、月历初始年月和新增表单日期取手机本地日历。月历分组另外解析 `due`、`labelDate` 或 `start`。 [miniprogram/utils/api.js:77](../miniprogram/utils/api.js#L77)、[miniprogram/pages/home/index.js:44](../miniprogram/pages/home/index.js#L44)、[miniprogram/pages/calendar/index.js:13](../miniprogram/pages/calendar/index.js#L13)、[miniprogram/pages/calendar/index.js:74](../miniprogram/pages/calendar/index.js#L74)
  - **最小修复** 以现有服务端默认 `Asia/Shanghai` 作为两页的日期基准。用同一规则计算今日日期、月历初始年月、选中日期和新增表单默认日期，月历按无时区的日期序列计算网格。两页按返回的 `Occurrence.date` 分组或筛选，空日期不进入日期桶。新增 DDL 保留上海时间的 `+08:00`。
  - **需修改的文件** [miniprogram/pages/home/index.js](../miniprogram/pages/home/index.js#L2)、[miniprogram/pages/calendar/index.js](../miniprogram/pages/calendar/index.js#L2)。
- [ ] **密库初始化冲突仍把界面置为已解锁。** `PUT /v1/vault/meta` 返回 200、`ok:false` 时，页面仍采用刚生成的密钥和元数据，可能无法读取服务器已有密文。验收时模拟另一端先初始化，冲突后应使用服务器元数据并保持正确的锁定状态。 [差异记录](API_MISMATCHES.md#L152)
  - **根因** `submitUnlock()` 等待 PUT 完成后直接写入新密钥、元数据及解锁状态，未读取正文 `ok`。服务端用 200 和 `conflict` 表示版本冲突，请求封装正常兑现该响应。 [miniprogram/pages/note/index.js:84](../miniprogram/pages/note/index.js#L84)、[server/store.py:383](../server/store.py#L383)
  - **最小修复** 只有 `ok === true` 且有返回 `meta` 才保存密钥并用服务端元数据解锁。冲突时采用有效的 `conflict` 元数据，缺失时重拉目录，保持锁定并提示用云端主密码重新解锁。保留现有异步代数检查和 `finally` 对未采用临时密钥的清理。
  - **需修改的文件** [miniprogram/pages/note/index.js](../miniprogram/pages/note/index.js#L71)。
- [ ] **密库新建可能显示未保存条目，并给删除传错版本。** 创建逻辑无视 `ok`，从响应顶层寻找 `rev` 并回退到 1，实际版本位于 `item.rev`。验收时冲突不增加列表项，成功时立即删除应使用服务器返回版本。 [差异记录](API_MISMATCHES.md#L153)
  - **根因** `submitCreate()` 在收到任意 2xx 后都构造本地秘密，版本取 `saved.rev || 1`。删除按钮把该版本传给 DELETE 的 `base`。 [miniprogram/pages/note/index.js:165](../miniprogram/pages/note/index.js#L165)、[miniprogram/pages/note/index.wxml:64](../miniprogram/pages/note/index.wxml#L64)、[server/store.py:413](../server/store.py#L413)
  - **最小修复** 先检查 `saved.ok === true` 及 `saved.item.rev` 为正整数，再用返回的条目 ID 和版本更新当前视图。冲突或响应异常复用现有错误提示，保留表单输入，不添加本地条目或伪造版本。保留异步代数与当前密钥检查。
  - **需修改的文件** [miniprogram/pages/note/index.js](../miniprogram/pages/note/index.js#L149)。
- [ ] **跨端 ID 含 URL 保留字符时，删除可能失败。** 密库单项读取已编码 ID，但密库、纸条和事务的 DELETE 路径写法不同。验收时用包含查询或片段分隔符的有效 ID 验证删除与读取指向同一记录。 [差异记录](API_MISMATCHES.md#L154)
  - **根因** 三个 DELETE 封装直接插入原始 ID，`?` 或 `#` 会被解释为 URL 结构。密库 GET 已按路径段做编码。 [miniprogram/utils/api.js:81](../miniprogram/utils/api.js#L81)、[miniprogram/utils/api.js:96](../miniprogram/utils/api.js#L96)、[miniprogram/utils/api.js:99](../miniprogram/utils/api.js#L99)、[miniprogram/utils/api.js:103](../miniprogram/utils/api.js#L103)
  - **最小修复** 三个 DELETE 都沿用 `encodeURIComponent(id)` 编码单个路径段。密库 DELETE 的版本 `base` 仍作为独立查询参数，页内 ID 保持原值。
  - **需修改的文件** [miniprogram/utils/api.js](../miniprogram/utils/api.js#L81)。
- [ ] **今日天气把失败或数字零显示成普通旧值或占位。** 页面忽略 HTTP 200 中的 `error`，用真假值读取温度。验收时上游失败应标明缓存或无数据，数字 `0` 应显示为有效温度。 [差异记录](API_MISMATCHES.md#L150)
  - **根因** 今日天气按未定义的 `ok` 判成功，用 `||` 读取顶层温度和旧 `data` 形状。服务端的错误实践是在 200 正文填入 `error`，并可能保留上一次观测值。数字零会被真假判断舍弃。 [miniprogram/pages/home/index.js:55](../miniprogram/pages/home/index.js#L55)、[server/jobs.py:193](../server/jobs.py#L193)
  - **最小修复** 只读取规格中的顶层字段，显式检查温度值的类型和缺失状态，接受数字 `0`。有 `error` 时，若本次响应带旧观测就标明「缓存」，否则显示「天气不可用」。网络失败或没有选中城市时清理此前城市显示。模板按上述状态显示，缺值时省略度数符号。
  - **需修改的文件** [miniprogram/pages/home/index.js](../miniprogram/pages/home/index.js#L55)、[miniprogram/pages/home/index.wxml](../miniprogram/pages/home/index.wxml#L8)。
- [ ] **今日邮件读取失败显示为零未读。** 请求失败与真实未读数为 0 使用同一呈现，用户可能误以为邮件已读完。验收时断网应显示加载失败或注明旧计数。 [差异记录](API_MISMATCHES.md#L155)
  - **根因** 今日把邮件请求失败直接转换为 `{unreadCount: 0}`，随后又以 `|| 0` 取计数。模板始终渲染计数，没有失败状态。 [miniprogram/pages/home/index.js:39](../miniprogram/pages/home/index.js#L39)、[miniprogram/pages/home/index.wxml:45](../miniprogram/pages/home/index.wxml#L45)
  - **最小修复** 单独记录邮件计数的加载结果，只在收到有效整数时显示计数，包括实际的 0。失败时显示「未读数加载失败」，日程和天气继续分别更新。
  - **需修改的文件** [miniprogram/pages/home/index.js](../miniprogram/pages/home/index.js#L37)、[miniprogram/pages/home/index.wxml](../miniprogram/pages/home/index.wxml#L45)。
- [ ] **Chat 本地消息与服务端历史不一致。** 发送成功后保留 `tmp-*`，没有用响应的 `userMessage` 替换。发送失败时临时消息也留在列表。验收时成功消息使用服务器记录，失败消息明确标为失败或等待重试。 [差异记录](API_MISMATCHES.md#L156)
  - **根因** 发送成功分支在捕获的临时消息数组后只追加 `assistantMessage`。失败分支只提示错误，临时条目保持普通消息样式。服务端在调用助手上游前已保存用户消息，部分失败请求也可能出现在历史里。 [miniprogram/pages/chat/index.js:28](../miniprogram/pages/chat/index.js#L28)、[miniprogram/pages/chat/index.wxml:12](../miniprogram/pages/chat/index.wxml#L12)、[server/agent.py:216](../server/agent.py#L216)
  - **最小修复** 成功时按临时 ID 在当前列表中替换为服务端 `userMessage`，追加 `assistantMessage`，若历史刷新已含对应 ID 就按服务端 ID 去重。失败时仅把本次临时消息标为「未确认」或「回复失败」并在模板显示。下一次历史加载以服务端记录为准，避免自动重发已可能入库的聊天。
  - **需修改的文件** [miniprogram/pages/chat/index.js](../miniprogram/pages/chat/index.js#L28)、[miniprogram/pages/chat/index.wxml](../miniprogram/pages/chat/index.wxml#L12)。

### P2 — UI、布局或交互体验

- [ ] **设备名输入允许超出接口的 64 字符上限。** 用户直到提交才遇到 422。验收时输入阶段可见长度限制和超限反馈。 [差异记录](API_MISMATCHES.md#L148)
- [ ] **常用写操作失败后没有面向用户的反馈。** 事务完成与删除、纸条删除、邮件收藏／静音／隐藏以及聊天清空等页面缺少错误分支。验收时请求失败应有对应提示，并让用户知道当前状态是否已改变。 [差异记录](API_MISMATCHES.md#L155)
- [ ] **错误提示丢失结构化校验和诊断信息。** 422 的校验数组被整体字符串化，界面还拿不到请求编号或助手错误码。验收时显示可读的字段错误，并能复制服务端返回的参考编号。 [差异记录](API_MISMATCHES.md#L149)
- [ ] **今日下拉刷新仍可能显示常规缓存天气。** 下拉重新发天气请求时省略 `refresh=true`，服务端可返回 1200 秒内缓存。验收时明确反馈缓存时间，或让显式刷新走刷新语义。 [今日调用](API_MISMATCHES.md#L111)、[天气契约](API_SPEC.md#L32)
- [ ] **今日只显示未读数，却下载最多 80 条邮件摘要。** 邮件较多时，首屏请求携带界面不用的列表数据。现有接口可用较小 `limit` 取得同一计数。验收时减少首屏响应的数据量，保持未读数一致。 [请求重叠记录](API_MISMATCHES.md#L178)、[邮件分页契约](API_SPEC.md#L157)

## Web 客户端

### P0 — 无法运行、崩溃或启动报错

现有文档未记录默认 443 部署中首页或云服务无法启动。非默认端口的 HTTP 导航故障有特定触发条件，列在 P1。

### P1 — 行为错误、API 不匹配或状态同步

- [ ] **首页经 HTTP 进入时跳错 HTTPS 端口。** HTTPS 直接发布在非 443 端口且外部没有 443 转发时，301 的 `Location` 仍省略端口，浏览器无法沿跳转打开首页。验收时分别检查默认部署和非默认公开端口，跳转应保留路径、查询与可用的公开 HTTPS 地址。 [Web 跳转差异](API_MISMATCHES.md#L251)
  - **根因**：Compose 用 `ZTL_PORT` 决定对外发布端口，但 Nginx 只监听容器内的 443，且用 `https://$host$request_uri` 生成跳转。这个表达式没有拿到宿主机端口，在浏览器中会落到默认 443。 [server/compose.yaml:24](../server/compose.yaml#L24)、[server/nginx.conf:8](../server/nginx.conf#L8)
  - **最小修复**：将发布端口与 Nginx 渲染跳转规则的输入统一为 `ZTL_PORT`，缺省 443。Compose 将其传入 Nginx 模板，只替换该环境变量，保留 `$host` 和 `$request_uri`。默认端口省略后缀，非默认端口附加 `:端口`，ACME 精确前缀继续直接提供文件。使用现有 `server/nginx.conf` 源文件路径，变更容器模板挂载目标时，让维护工具同时识别历史配置挂载与新模板挂载。
  - **需修改的文件**：[server/nginx.conf](../server/nginx.conf#L4)、[server/compose.yaml](../server/compose.yaml#L21)、[deploy/scripts/bootstrap_remote.py](../deploy/scripts/bootstrap_remote.py#L91)。
- [ ] **公安备案号无数字时仍渲染失效的查询链接。** 配置接口允许非空无数字字符串，模板输出空 `code=` 的目标片段。验收时无可用查询号码不生成该查询链接，合法号码继续生成完整目标。 [首页字段边界](API_MISMATCHES.md#L253)
  - **根因**：`PUT /v1/site/config` 保存去首尾空白的字符串。模板用原始 `mpsNumber` 是否非空决定渲染链接，提取数字得到空串时仍拼入 `code=`。 [server/app.py:788](../server/app.py#L788)、[server/landing.py:21](../server/landing.py#L21)
  - **最小修复**：提取号码后，仅在 `code` 非空时渲染链接。已有配置无数字时，以转义后的纯文本显示备案值。配置为空时继续省略公安备案项。
  - **需修改的文件**：[server/landing.py](../server/landing.py#L21)。
- [ ] **微信登录上游故障可能被报告成凭证无效。** `jscode2session` 返回非 2xx 且正文是无 `openid` 的 JSON 时，云端走 401 分支。小程序可能据此清除会话。验收时区分真实无效凭证与上游故障，使小程序能够采取相应的恢复策略。 [Web 上游状态映射](API_MISMATCHES.md#L254)、[小程序重登错误处理](API_MISMATCHES.md#L148)
  - **根因**：配对和重新登录共用 `resolve_openid()`。它不检查上游 HTTP 状态或业务错误类别，直接以 `openid` 是否为空决定 401。能解析的上游故障 JSON 因此与无效登录码走同一分支。 [server/app.py:249](../server/app.py#L249)、[server/app.py:325](../server/app.py#L325)、[server/app.py:338](../server/app.py#L338)
  - **最小修复** 在 `resolve_openid()` 先检查 HTTP 状态并解析 JSON，再在网络和解析异常捕获之外分类业务结果。仅当成功响应含非空字符串 `openid` 时继续配对或续登。仅在上游明确判定登录码无效或已使用时返回 401。网络异常、非 2xx、异常响应及其他业务故障返回现有 502，缺配置仍返回 400。小程序收到 502 时保留会话的端到端验收依赖上方「暂时性登录失败会清除本地会话」P1。 [server/app.py:249](../server/app.py#L249)、[miniprogram/utils/api.js:46](../miniprogram/utils/api.js#L46)
  - **需修改的文件**：[server/app.py](../server/app.py#L249)。
- [ ] **助手可生成最终无法确认的网站书签。** 待确认参数缺少专用保存接口要求的 `targetType`，确认可返回 400，影响桌面、小程序和企业微信的对应操作。验收时从聊天请求创建网站书签并确认，最终应持久化并能被纸条列表读取。 [助手动作参数](API_SPEC.md#L221)、[企业微信共享动作](API_MISMATCHES.md#L214)
  - **根因**：助手为 `kind=1` 只生成标题、目标网址和标签，前置校验只要求网址有效。真正写入时改走 `prepare_note()`，该函数要求网站书签带 `targetType="website"`，所以先生成了待确认卡片，随后才拒绝写入。 [server/agent.py:183](../server/agent.py#L183)、[server/agent.py:291](../server/agent.py#L291)、[server/validation.py:230](../server/validation.py#L230)、[server/record_service.py:11](../server/record_service.py#L11)
  - **最小修复** 在助手生成 `kind=1` 待确认负载时写入 `targetType="website"`。确认旧的 `create_note` 网站书签动作时，复制动作参数并仅在该字段缺失时补齐，然后沿用 `prepare_note()` 校验和现有事务写入路径。这样共同覆盖小程序与企业微信入口和已排队的旧动作。
  - **需修改的文件**：[server/agent.py](../server/agent.py#L183)。
- [ ] **企业微信确认或取消在跨端竞态时可能返回通用 500。** 查询到的待确认记录可能在执行前被另一端清理，`LookupError` 在回调中没有相应处理。验收时操作已被清理应给出稳定的回调结果。 [企业微信回调异常](API_MISMATCHES.md#L207)
  - **根因**：回调读取最新待确认项后才按 ID 执行。另一端清空历史会删除待确认项，确认和取消的读取分支会抛出 `LookupError`，回调路由只捕获 `ValueError`。取消还有一个窗口：记录在读取后、更新前被删除时，存储返回 `None`，回调随后读取 `summary` 也会失败。 [server/store.py:864](../server/store.py#L864)、[server/store.py:902](../server/store.py#L902)、[server/agent.py:310](../server/agent.py#L310)、[server/agent.py:318](../server/agent.py#L318)、[server/app.py:741](../server/app.py#L741)
  - **最小修复**：让 `cancel_action()` 在更新返回 `None` 时统一抛 `LookupError`，避免写入取消成功消息。在企业微信确认和取消分支局部捕获该异常，使用现有「当前没有待确认／待取消的操作」加密回复和 HTTP 200。继续沿用确认事务和取消分支已完成的消息去重，避免把首次竞态回复当成重复消息吞掉。
  - **需修改的文件**：[server/agent.py](../server/agent.py#L318)、[server/wecom.py](../server/wecom.py#L254)。
- [ ] **企业微信推送可能把缺失业务状态的上游响应当成成功。** 出站先解析 JSON，非 2xx 未单独判断，发送响应缺 `errcode` 时按成功处理。验收时异常 HTTP 状态、缺少业务状态和解析异常应可与实际发送成功区分。 [企业微信出站异常](API_MISMATCHES.md#L208)
  - **根因**：取令牌与发消息默认调用 `httpx` 后直接解析 JSON，跳过 HTTP 状态检查。发送逻辑用 `data.get("errcode", 0)` 判断成功，缺字段会落入成功分支。后台提醒随后可能把通知标记为已投递，管理推送测试也会返回 `ok:true`。 [server/wecom.py:118](../server/wecom.py#L118)、[server/wecom.py:157](../server/wecom.py#L157)、[server/jobs.py:298](../server/jobs.py#L298)、[server/app.py:776](../server/app.py#L776)
  - **最小修复** 在企业微信出站层先检查 HTTP 2xx，再校验响应是含整数 `errcode` 的 JSON 对象。只有显式 `errcode=0` 才算成功，取令牌还须有非空字符串 `access_token`。对 `40014` 和 `42001` 保留一次刷新令牌后的重试，重试响应执行相同检查。将传输、HTTP 和格式故障统一为专用上游异常，由管理测试路由返回可读的 502，错误体省略含凭证的上游 URL。已识别业务错误沿用原提示，后台发送失败沿用现有待发逻辑。
  - **需修改的文件**：[server/wecom.py](../server/wecom.py#L114)、[server/app.py](../server/app.py#L776)。
- [ ] **部分格式错误的请求返回无字段信息的 500。** 已有实测涵盖异常 `sharedSettings`、非字符串助手或推送消息，以及无法转换的 `agentId`。验收时这些输入应得到可读的 4xx 校验响应，调用方可定位具体字段。 [运行时验证](API_SPEC.md#L288)
  - **根因**：迁移把原始 `sharedSettings` 交给假定子对象存在的校验器，缺键或错类型会在字段校验前抛异常。助手和推送测试接受自由字典，真值的非字符串 `message` 会进入 `.strip()`。企业微信配置在存储层直接将 `agentId` 转为整数，转换异常未映射为 4xx。 [server/store.py:723](../server/store.py#L723)、[server/validation.py:155](../server/validation.py#L155)、[server/agent.py:216](../server/agent.py#L216)、[server/app.py:777](../server/app.py#L777)、[server/store.py:1029](../server/store.py#L1029)
  - **最小修复** 在 `validation.settings()` 读取子字段前验证必需键和将被访问的容器或账号字段形状，给校验错误附字段路径。迁移在无共享设置记录时先区分缺省、`null` 和空对象，再把其余输入交给校验器，保留旧包的现有字段范围及跳过语义。小程序助手聊天和企业微信推送测试在读取或修剪 `message` 前检查类型，非字符串且非 `null` 返回带字段名的 422，保留聊天空消息 400 和推送缺省文本。企业微信配置入口只验证并转换传入的 `agentId`，将转换错误映射为带字段名的 422，保留缺省或 `null` 不修改、空白归零的行为。
  - **需修改的文件**：[server/app.py](../server/app.py#L53)、[server/validation.py](../server/validation.py#L155)、[server/store.py](../server/store.py#L723)。

### P2 — UI、布局或交互体验

- [ ] **企业微信慢回复的回执无法说明后续是否会收到消息。** 聊天超过 4 秒便先返回 `success`。推送关闭或异步发送失败时，用户可能等不到可见结果，现有失败信息只写日志。验收时管理员或使用者能确认异步答复的投递状态，尤其是推送未启用时。 [异步应答差异](API_MISMATCHES.md#L209)
