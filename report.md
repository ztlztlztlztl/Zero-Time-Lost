# Z.T.L v3.0 阶段性开发报告

> 本文保留 v3 初期 Phase 0/1 的历史阶段记录，不代表当前开发完成度。当前返工项状态、测试证据和未完成验收以 [REVIEW_REPORT.md](REVIEW_REPORT.md) 为准。桌面端仍本地展开日历循环，服务端 occurrence 与提醒结果通过共享契约回归，不表示所有端由单一运行时引擎计算。

## 当前进度概览

- **已完成**：**Phase 0**（v3 架构与外部平台约束核验）与 **Phase 1**（Cloud-First 云端底座、节假日引擎、密文密库与 v2 数据迁移服务），并已通过全部自动化测试验收。
- **架构演进**：由 v2「桌面本地为主 + 双端冲突同步」正式升级为 v3 **「阿里云服务端单主（Cloud-First）+ 多端轻缓存 + 密库端侧加解密」**。

---

## 一、 已完成工作明细

### 1. Phase 0：v3 路线核验与外部平台约束敲定
- **多端部署与证书**：明确采用阿里云 ECS 个人备案域名 + 阿里云 Nginx `.pem`/`.key` SSL 证书方案。
- **微信小程序**：明确个人主体走**长期体验版**（无过期限制、免企业「深度合成」类目审核，配备案域名后界面无调试浮窗）。
- **企业微信**：明确个人未认证团队通过配置「API 接收消息 URL」解锁「企业可信 IP」，并开启「微信插件」实现个人微信直接收发消息。
- **大模型与联网**：确认 DeepSeek 官方 API 原生支持联网搜索与网页读取（单 Key 搞定）。

### 2. Phase 1：Cloud-First 统一日历与逾期堆叠引擎（[calendar_engine.py](server/calendar_engine.py)）
- 将循环展开、有限次数、模板历史（`templateHistory`）与单次例外逻辑统一收口到云端，保证桌面端、小程序、企业微信计算结果完全一致。
- **修复重复 DDL 过点消失问题**：`agenda_view` 对所有未完成的历史逾期实例（含单次与重复 DDL）全部逐条堆叠输出至 `overdue` 区。
- 新增接口：`GET /v1/calendar/agenda`、`GET /v1/calendar/occurrences`、`GET /v1/calendar/items`、`POST /v1/calendar/items`、`PUT /v1/calendar/items/{item_id}`、`DELETE /v1/calendar/items/{item_id}`、`POST /v1/calendar/occurrences/action`。

### 3. 节假日调休与农历节气服务（[almanac.py](server/almanac.py)、[holidays_builtin.json](server/holidays_builtin.json)）
- 内置 2025–2027 年国务院法定节假日与调休补班数据（`休` / `班` 角标）。
- 支持 `holiday-cn` 远程更新缓存，并集成 `lunar-python` 计算农历、二十四节气与传统节日，提供 `GET /v1/calendar/almanac`。

### 4. 数据库无损升级、密文密库与 v2 迁移（[store.py](server/store.py)、[validation.py](server/validation.py)）
- **原地无损升级**：检测到已有 v2 数据库时自动创建 `.v2-backup.sqlite` 备份，随后建表升级至 `schema_version = 3`。
- **端侧加密密库上云**：支持 `PBKDF2-SHA256-600000` + `AES-256-GCM` 密文密库 CRUD 与主密码原子重加密（`/v1/vault`、`/v1/vault/meta`、`/v1/vault/items`）。
- **v2 一键迁移**：支持桌面专属本地文件/文件夹书签（`desktopOnly`），并提供幂等导入接口 `POST /v1/migration/import`。

### 5. 6 位配对码与多端权限隔离（[app.py](server/app.py)、[store.py](server/store.py)）
- 支持桌面端生成 5 分钟有效的 6 位配对码绑定唯一微信 `openid`（`/v1/devices/pair-code`、`/v1/devices/pair`、`/v1/devices/relogin`、`/v1/devices`）。
- 为手机端签发独立设备令牌，提供脱敏配置投影 `GET /v1/settings/public`（隔离高德 Key、邮箱授权码等敏感凭据），同时 100% 兼容原有 v2 同步接口。

### 6. 邮件静默屏蔽与云端提醒扫描（[jobs.py](server/jobs.py)）
- 新增邮箱地址/域名静默黑名单（`/v1/mail/mutes`、`/v1/mail/messages`）：静默发件人不计入未读数、不触发通知、不直接移入回收站。
- 新增遵循静默时段的云端 DDL 提前/到期/延后提醒扫描与去重发件箱（`/v1/reminders/pending`），为 Phase 5 企业微信推送预留钩子。

### 7. 构建与发布清单同步
- 同步更新 [server/requirements.txt](server/requirements.txt)（新增 `lunar-python==1.4.9`）、[shared/release-layout.json](shared/release-layout.json)、[server/Dockerfile](server/Dockerfile) 与 [.dockerignore](.dockerignore)。

---

## 二、 测试验收情况

- 新增专项测试文件 [server/tests/test_phase1_v3.py](server/tests/test_phase1_v3.py)（17 项测试，覆盖 v2 原地升级与迁移导入、循环 DDL 逾期堆叠、节假日农历、密库 CRUD/换密、配对权限边界、邮件静默与提醒扫描）。
- 运行 `pytest` 全量服务端、部署打包与共享模块回归测试：**`169 passed, 3 skipped`**（0 失败，0 错误）。

---

## 三、 后续待推进阶段

| 阶段 | 核心目标 |
| :--- | :--- |
| **Phase 2** | 桌面端切换 Cloud-First 架构、本机密库与本地书签一键迁移、侧边栏折叠、移除锁定秘密按钮、修复滚轮痛点、书签铅笔图标与 UI 打磨 |
| **Phase 3** | 桌面端苹果风格「增强日历」重做（顶部逾期堆叠区、24h 时间轴周视图、带休/班/农历角标月视图） |
| **Phase 4** | DeepSeek 参数提取 Agent（`agent_guide.md` + 原生联网搜索）、定时日报调度、桌面端一级 `Chat` 页面与确认卡片 |
| **Phase 5** | 企业微信双向推送与指令回调、`Z.T.L.ServerManager` 支持域名与阿里云 `.pem`/`.key` 证书热更新 |
| **Phase 6** | 微信小程序端开发（今日 / 日历 / 邮件 / Note 含密库 / Chat）与 v3.0 全量联调打包 |
