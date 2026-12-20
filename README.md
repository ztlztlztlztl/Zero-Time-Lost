# Z.T.L v3.1

Z.T.L（Zero Time Lost）是以**个人云端单主（Cloud-First）**为核心的多端生产力工具，覆盖 **Windows 桌面端（Qt 6）**、**微信小程序端**、**企业微信双向通道** 与 **独立 Linux 云端服务（FastAPI + Docker + Nginx）**。

## 已实现的核心功能

| 模块 / 终端 | 功能 |
| --- | --- |
| **Home** | 时间与日期、高德天气、今日全天标签、进行中的区间事务、DDL 与非静音未读邮件提示；随天气与昼夜变化的动态海景 |
| **Mail** | 多账号云端 IMAP 轮询、正文按需缓存、高级筛选、收藏、本地删除与恢复、**发件人/域名静默屏蔽**（不推送、不计入未读、不误删） |
| **Calendar** | 服务端提供 occurrence 与提醒数据，桌面端按共享规则契约展开本地日历；**顶部独立高亮已逾期堆叠区**（单次与重复 DDL 未完成历史实例逐条保留）；24h 时间轴周视图拖拽新建/改期；含法定「休/班」与农历节气的月视图 |
| **Note（含密库）** | 普通纸条、网站/本地书签（`仅桌面` 路径隔离）、**端侧 `PBKDF2-SHA256-600000` + `AES-256-GCM` 云端密库**，多端内存解密与切后台自动销毁 |
| **Chat（DeepSeek Agent）** | 基于 `server/agent_guide.md` 提取自然语言参数、DeepSeek 原生联网搜索、**修改前 `PendingAction` 确认卡片**、定时与手动每日简报 |
| **企业微信双向通道** | 微信插件主动推送（日报 / DDL / 非静默邮件）与加密回调指令受理（回复 `确认`/`取消`/`简报`） |
| **微信小程序** | 6 位配对码绑定与 `wx.login()` 自动重登；涵盖今日、日历、邮件、Note（含端侧密库解锁）、Chat 五大页面 |
| **服务器维护工具** | `Z.T.L.ServerManager` 支持域名直连、Let's Encrypt 自动签发与续期、自定义 `.pem`/`.key` 热更新、SSH 指纹核验、备份恢复与 `.ztlconn` 导出 |

## 发布包清单（`release-v3.1/`）

| 发布文件 | 用途 |
| --- | --- |
| `ZTL-Desktop-3.1.0.zip` | Windows 桌面客户端，解压后运行 `ZTL/Z.T.L.exe` |
| `ZTL-ServerManager-3.1.0.zip` | Windows 服务器维护工具，解压后运行 `ZTL-ServerManager/Z.T.L.ServerManager.exe` |
| `ztl-server-3.1.0.zip` | Linux 服务端程序，交给维护工具部署（保持 ZIP 原样选择） |
| `ZTL-MiniProgram-3.1.0.zip` | 微信小程序源码，解压后用微信开发者工具导入并上传体验版 |

详细部署步骤与使用说明见 [instruct.md](instruct.md)，校验值见 `release-v3.1/SHA256SUMS.txt`。

## 源码结构

```text
.
├── desktop/       Windows Qt 6 桌面客户端与 CTest 测试
├── deploy/        Windows 服务器维护工具与部署引擎
├── server/        FastAPI 云端服务、Agent、企微回调、SQLite 存储与测试
├── miniprogram/   原生微信小程序（今日 / 日历 / 邮件 / Note 密库 / Chat）
├── shared/        共用邮件适配器、版本号与发布清单
├── scripts/       构建、运行时准备、打包、卸载与联调脚本
└── tests/         通用回归测试
```

## 构建与打包

```powershell
.\scripts\build.ps1 -Component Desktop -Configuration Release
.\scripts\build.ps1 -Component Manager -Configuration Release
.\scripts\package.ps1 -Component Desktop -Destination .\dist\ZTL
.\scripts\package.ps1 -Component Manager -Destination .\dist\ZTL-ServerManager
python server/package.py --version 3.1.0 --output .\release-v3.1\ztl-server-3.1.0.zip
```
