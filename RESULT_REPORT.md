# Z.T.L v3 未完成问题与后续方案

本文件只列出当前仍未完全修复，或已经修复代码但尚未完成真实环境验收的问题。已在 `REVIEW_REPORT.md` 中标记为已修复且验收闭环的条目不重复列出。

## 1. P1-02 小程序 Calendar 生产环境 HTTP 500

**要修复的点**

- 小程序 Calendar 在用户现场仍可能持续显示 HTTP 500。
- 当前已修复客户端读取 `upcoming`/`groups` 契约错误，并增加错误状态与重试入口，但不能证明生产端 500 已消失。

**未能完全修复的原因**

- 微信开发者工具已在 `D:\some tools\微信web开发者工具` 找到并打开小程序项目。当前模拟器停留在配对登录页，直接调用日历接口得到 HTTP 401，响应为 `{"detail":"访问令牌无效"}`，尚未进入用户报告的 HTTP 500 路径。
- 当前没有有效配对令牌、生产 traceback、请求参数和对应数据库记录，无法判断用户现场的 500 是否来自异常数据、权限、迁移或服务端逻辑。

**可能的解决方案**

1. 在生产服务端按请求 ID 采集 `/v1/calendar/agenda` 的状态码、异常类别、用户时区、请求日期范围和数据库 revision，禁止记录敏感正文。
2. 用现场账号的只读数据副本重放请求，定位具体 occurrence、时区或历史记录触发条件。
3. 对服务端 agenda 响应增加 schema 校验和异常兜底，异常响应返回结构化 `errorCode/requestId`，客户端保留重试入口。
4. 使用有效配对会话在微信开发者工具和真机分别回归今日页、日历页、空数据、循环事项、异常响应和重试流程。

## 2. P1-03 Agent 循环日程的跨模块联合验收

**要修复的点**

- Agent 确认写入已经使用 canonical ID，普通 Note/Calendar API 的单项测试已通过。
- 尚未证明“Agent 确认循环日程 -> REST occurrence range -> reminder scan -> 桌面 DTO/本地仓库”的完整链路在同一条数据上保持一致。

**未能完全修复的原因**

- 当前测试分别覆盖规范化、Calendar contract、提醒和桌面 DTO，没有一个确定性测试把这些模块串成同一条端到端路径。
- 真实 Agent 生成的 ID、循环规则、服务端时区和桌面同步快照需要统一 fixture，现有 HTTPS 测试数据没有覆盖该组合。

**本次追加验证**

- 命令 `& "$env:TEMP\ztl-review-venv\Scripts\python.exe" -m pytest -q server/tests/test_rework_agent.py::test_confirmed_agent_records_keep_canonical_ids_across_api_reads server/tests/test_rework_calendar_contract.py::test_dst_contract_through_http_and_reminder_consumer` 为 **2 passed**。该环境报告 FastAPI telemetry 和 Starlette/httpx 弃用警告。
- 命令 `build/Desktop/Release/ztl_calendar_contract_tests.exe -v1 -o "C:\Users\zh\AppData\Local\Temp\ztl-calendar-contract.txt,txt"` 为 **12 passed, 0 failed**。这些结果验证了 Agent canonical ID、Calendar/提醒契约及桌面 recurrence 规则各自通过，仍不能替代同一循环事项贯穿 Agent、HTTP occurrence、reminder 和桌面导入的验收。

**可能的解决方案**

1. 使用隔离服务端和固定时钟，通过 Agent pending action 创建有限次数的循环事项。
2. 记录 canonical ID、occurrence ID、UTC 时间和本地显示时间，调用 range API 与 reminder scan。
3. 让桌面 CloudSync 导入同一记录，验证 DTO、任务仓库、DDL 列表和提醒状态完全一致。
4. 覆盖重复确认、重启重扫、DST、完成/排除和离线同步，要求每个 occurrence 只出现一次。

## 3. P1-05 DeepSeek 真实凭据连通性

**要修复的点**

- 上游错误映射、HTTP 502、`requestId`、日志脱敏和桌面连接测试已经完成。
- 尚未确认部署环境中的真实 DeepSeek key、模型配置、网络出口和余额状态能够正常工作。

**未能完全修复的原因**

- 当前没有真实 DeepSeek key，也没有向真实上游发送请求。
- 自动化测试使用模拟上游，只能证明错误契约和超时路径，不能证明生产网络、模型名称或账户权限。

**可能的解决方案**

1. 在隔离部署环境注入短期、可撤销的真实 key，执行管理端连接测试，不写聊天记录。
2. 验证成功响应、401/402/429/5xx、超时、搜索失败和模型不支持时的用户提示与服务端日志。
3. 删除测试凭据并轮换部署密钥，确认日志、数据库、响应和备份不含 key 或上游正文。

## 4. P1-06 Vault 兼容接口与真实设备验收残余

**要修复的点**

- 新客户端已经使用 catalog + 单条密文读取，桌面和小程序均按当前条目解密。
- 旧 `/v1/vault` 兼容接口仍可一次返回全部密文。
- 生产凭据迁移尚未实际执行，小程序后台清理、系统回收和真机并发行为尚未确认。

**未能完全修复的原因**

- 旧客户端兼容窗口尚未结束，直接删除全量接口会破坏历史版本客户端。
- 生产迁移属于不可逆数据操作，需要部署密钥、备份和回滚窗口，当前没有生产授权和可丢弃环境。
- 微信开发者工具和真机不可用，无法验证原生生命周期和系统后台行为。

**可能的解决方案**

1. 统计旧客户端版本使用情况，增加 API 版本协商和弃用期限。兼容期结束后只允许 catalog 与单条 item endpoint，或将旧接口限制为管理端/迁移端。
2. 在临时部署先执行加密凭据迁移，验证备份、恢复、重启、错误密钥和中断回滚，再安排生产窗口。
3. 在真机回归锁定、切后台、系统杀进程、解密失败、切换条目和新建秘密，确认正文不会迟到回填。

## 5. P2-10 小程序真实 UI 与设备兼容性

**要修复的点**

- 源码已改为浅色主题，控件最小尺寸、窄屏换行和浏览器模型测量已通过。
- 原生微信组件、系统字体、键盘顶起、安全区、富文本长正文和真实触控区域仍未验收。

**未能完全修复的原因**

- 已能从自定义安装目录启动微信开发者工具并打开小程序，当前未完成原生控件交互、键盘和系统字体回归。
- 浏览器转译测量不能完全模拟微信原生 `input`、`textarea`、`button`、键盘和不同系统字体。

**可能的解决方案**

1. 在微信开发者工具编译并检查 320/375/430px 视口。
2. 在至少一台 iOS 和一台 Android 真机检查配对、Calendar modal、Mail reader、Note unlock/create、Chat composer。
3. 使用系统大字号、键盘弹出、底部安全区和横竖屏切换回归，记录文字截断、点击热区和滚动穿透问题。

## 6. P2-18 CI、OpenGL 与真实 GUI 测试环境

**要修复的点**

- 当前 Qt UI 连续三次自动化均通过，任务日志已有 job ID 和错误分类。
- 项目没有 CI contract job，当前 offscreen runner 无 OpenGL，视觉场景仍被跳过。

**未能完全修复的原因**

- 仓库没有现成 CI 配置和可用的带 OpenGL/字体的 GUI runner。
- 当前环境缺少 Qt 字体目录，无法把截图和 OpenGL 结果视为生产视觉验收。

**可能的解决方案**

1. 增加明确的本地 contract 命令组，统一运行 Python、CTest、共享 Calendar fixture 和小程序编译检查。
2. 在带 Qt 字体和硬件或软件 OpenGL 的 Windows runner 上运行视觉 smoke，并将环境信息、截图和跳过原因写入构建产物。
3. 将 offscreen 功能测试与 OpenGL 视觉测试分成不同 job，视觉测试缺失环境时保持 skipped，而不是伪装成通过。

## 7. P1-07 生产代理/容器限流联调

**要修复的点**

- `dev:` 生产身份后门已移除，配对和重登限流逻辑已在隔离 HTTP 测试通过。
- Nginx 转发地址、`FORWARDED_ALLOW_IPS` 和容器暴露边界尚未在真实部署拓扑联调。

**未能完全修复的原因**

- 当前没有可连接的生产或临时 Linux 主机，无法确认代理是否正确传递客户端地址，也无法验证自定义暴露 API 端口的行为。

**可能的解决方案**

1. 用临时域名和可丢弃主机部署完整 compose + Nginx，验证真实 IP、伪造 `X-Forwarded-For`、429、`Retry-After` 和重启后的冷却状态。
2. 确认 API 容器不直接暴露公网，或者显式收紧可信代理列表。
3. 将限流命中、身份解析失败和异常代理头记录为不含凭据的审计事件。

## 8. P2-16 企微真实回调边界

**要修复的点**

- 畸形 XML 已从未处理异常改为客户端错误响应。
- 请求体大小限制、真实企业微信回调、加密消息和代理超时尚未在真实部署中验证。

**未能完全修复的原因**

- 当前没有真实企业微信回调凭据、公网回调地址和可丢弃部署环境。
- 自动化测试只能覆盖本地 FastAPI 请求和模拟加解密，不能证明真实平台的请求大小、重试和超时行为。

**可能的解决方案**

1. 在隔离公网环境配置企业微信测试回调，验证合法消息、错误签名、截断 XML、缺失 Encrypt、重复 MsgId 和超大 body。
2. 在反向代理和应用层都设置明确 body 上限，超限返回稳定的 4xx，不进入 XML 解析。
3. 检查企微重试时的 correlation ID、持久化 MsgId 去重和失败响应，确保重复回调不会重复执行 PendingAction。

## 9. 新发现的待查风险

### 9.1 邮件导入水位可能跨服务器复用

- 状态：⚠️ 部分修复。`MailGetService::nextAccount()` 和 `importCloudMail()` 现通过 `MailManager` 读取和保存按规范化服务器 URL、账号集合隔离的水位。水位保存在本地邮件 SQLite 中，重建数据库后自然清空。
- 修改文件：`desktop/mail/mailgetservice.cpp`、`desktop/mail/mailgetservice.h`、`desktop/manager/mailmanager.cpp`、`desktop/manager/mailmanager.h`、`desktop/tests/test_mail_sync.cpp`。
- 验证：`build/Desktop/Release/ztl_mail_sync_tests.exe cloudMailWatermarkIsScopedToServerAccountsAndLocalStore` 结果为 **3 passed, 0 failed**。HTTPS 集成命令 `$python=Join-Path $env:TEMP 'ztl-review-venv\Scripts\python.exe'; & $python $env:TEMP\ztl-p2-07-run-full-https.py` 结果为 **31 passed, 0 failed, 1 skipped**，覆盖跨端邮件同步链路。测试解释器在临时目录中按 `server/requirements.txt` 安装锁定依赖。
- 尚未闭环：同一 `mail_sync` 全量测试中的 `firstSyncThroughProcessAndDatabase` 在既有末次同步断言处超过 15 秒阈值，实际需要 15.8 秒。本次没有修改测试阈值或其预期，因此全量 CTest 尚未满足无新增失败要求。

### 9.2 桌面邮件同步全量测试出现超时

- `build/Desktop/Release/ztl_mail_sync_tests.exe -o -,txt` 的结果为 **6 passed, 1 failed**。`desktop/tests/test_mail_sync.cpp::firstSyncThroughProcessAndDatabase()` 末次 `mailPolling()` 在行 198 等待 15 秒，Qt 测试实际报告需要 15.8 秒。失败只在该既有时间断言。水位隔离专项通过。
- 该用例使用本地 IMAP fixture，水位改动路径只在云连接启用且账号同步结束后执行，现有证据指向测试运行耗时边界，不足以证明邮件功能回归或证明与本次改动无关。
- 后续应在低负载环境连续运行该用例并记录末次同步阶段耗时；若稳定超过阈值，再沿 `MailGetService::markPendingSeen()`、`MailWorker` 进程启动和 `MailManager::saveBatch()` 分段测量。不得用放宽断言替代原因分析。

### 9.3 HTTPS 集成曾出现间歇性 desktopOnly 断言失败

- `desktop/tests/test_cloud.cpp::httpsIntegration` 的 `freshNotes.entry("v3-bm-1")["desktopOnly"]` 曾在并行运行全量测试时失败，同次其他用例通过。
- 独立顺序重跑已通过 **31 passed, 0 failed, 1 skipped**，目前没有足够证据把它定性为稳定业务 Bug。
- 解决方案是为 HTTPS 测试使用独立数据库、端口、临时目录和明确的进程清理，并在失败时保存服务端响应、同步 journal、revision 和测试顺序，连续重复运行确认是否仍存在竞态。

## 建议处理顺序

1. 先获取生产 Calendar 500 日志并完成 Agent 跨模块联合验收。
2. 使用隔离部署验证真实 DeepSeek key、配对限流代理和 Vault 凭据迁移/恢复。
3. 完成微信开发者工具与真机回归，重点覆盖 Calendar 500、Vault 生命周期和小程序输入布局。
4. 建立带字体/OpenGL 的 GUI runner 与 CI contract job。
5. 验证企微真实回调边界。
6. 最后验证邮件水位隔离和 HTTPS 间歇失败风险。

