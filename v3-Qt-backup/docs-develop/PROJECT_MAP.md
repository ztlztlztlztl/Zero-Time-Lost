# Z.T.L 项目地图

**固定开发目标（项目所有者指定）**：这是一个依托于多端的跨平台纯个人自用的辅助工具软件。

除项目所有者确认的信息外，本文依据当前工作区文件静态整理，未连接线上服务器。除特别说明外，命令从仓库根目录运行。

## 部署与日常访问

**当前统一版本为 v3.2（3.2.0）。** 项目所有者确认，Z.T.L 专用服务器托管在阿里云，生产地址为 `https://ztl08.cn`，使用 Let's Encrypt 证书。每次发布通过 Windows 上的 Z.T.L.ServerManager 更新服务器。

### 云端业务与多端同步

本项目所说的「Web 客户端」指云端业务服务。服务器保存个人数据，负责定时收取邮件、推进截止事项（DDL）与提醒，并通过企业微信收发消息。桌面端和小程序从同一服务获取数据，将修改提交给服务器，另一端在后续同步时获取变化。

- **服务端**可从 [API 入口](../server/app.py)、[数据存储](../server/store.py)、[后台任务](../server/jobs.py) 和 [企业微信通道](../server/wecom.py) 查起。
- **桌面端**的 [CloudSync](../desktop/app/cloudsync.cpp) 响应定时器和主动同步请求。**小程序**通过 [API 封装](../miniprogram/utils/api.js) 发起请求。
- 业务 API 与公开备案首页共用域名。各端同步直接调用 API，无需单独构建或挂载浏览器业务界面。

### 发布时：ServerManager → SSH/SFTP → 租用服务器

1. 按 [部署说明](../releaseDoc/INSTRUCT.md)，已有数据时选择「日常部署／更新（保留数据，不清理其他业务）」。[维护工具界面](../deploy/app/managerwindow.cpp) 提供服务端 ZIP 选择、SSH 连接和服务器指纹确认。
2. [bootstrap_worker.py](../deploy/scripts/bootstrap_worker.py) 在本机解包，通过 SFTP 将发布文件传到远端 `/opt/ztl-cloud/releases/<digest>/`，逐文件核对 SHA-256，再构建候选镜像。下文的 Compose 命令说明工具内部流程，日常通过 ServerManager 更新时无需重复手动执行。
3. [release_switch.py](../deploy/scripts/release_switch.py) 切换配置并重建容器。随后维护工具从本机通过 HTTPS 请求 `/health`，验证访问令牌和服务状态。若这一步失败，脚本会尝试恢复上一次程序配置。已完成凭据迁移时可能进入 `rollback-required`，**业务数据库不会随程序回退**。数据目录为 `/opt/ztl-cloud/server/data/`。

### 日常使用：域名 → HTTPS → Nginx → FastAPI

| 访问方 | 连接方式 |
| --- | --- |
| Qt 桌面端 | ServerManager 可导出 `.ztlconn`，桌面端通过初始化向导或高级设置导入，也可手动配置域名。 |
| 微信小程序 | [api.js](../miniprogram/utils/api.js) 优先使用请求指定的地址，否则使用全局 `serverUrl`，通过 `wx.request` 请求 API。微信公众平台需配置对应的 request 合法域名。 |
| 企业微信 | [部署说明](../releaseDoc/INSTRUCT.md) 指定回调地址为 `https://ztl08.cn/v1/wecom/callback`，同一路径处理 GET 验证与 POST 消息。 |
| 浏览器 | 访问 `https://ztl08.cn/`，首页随服务端发布，标题和备案号可在桌面端「设置 → 高级」中保存。 |

### 服务器网络配置

项目所有者提供的 SSH 目标为 `101.200.207.149:22`，登录用户为 `root`。认证信息在 ServerManager 中提供，本文不保存密码或私钥。

按项目所有者提供的阿里云控制台截图，下列四条规则均已启用，来源均为 `0.0.0.0/0`。未探测线上端口。

| 协议与端口 | 用途 |
| --- | --- |
| TCP 22 | ServerManager 的 SSH/SFTP 运维连接 |
| TCP 80 | HTTP 跳转与 ACME 域名验证 |
| TCP 443 | HTTPS API、企业微信回调与备案首页 |
| ICMP 全部（-1） | ICMP 流量 |

## 目录与入口

| 路径 | 职责与入口 |
| --- | --- |
| `desktop/` | Windows Qt 6 主程序。入口 `main.cpp`，主窗口 `mainwindow.cpp`。功能目录包括 `home/`、`deadline/`、`mail/`、`note/`、`chat/`、`setting/`。 |
| `deploy/` | 独立 Qt 服务器维护工具。入口 `app/main.cpp`，窗口 `app/managerwindow.cpp`，远程部署逻辑在 `scripts/bootstrap_worker.py`。 |
| `miniprogram/` | 原生微信小程序。`app.js` 注册应用，`app.json` 首项为 `pages/pair/index`，底部标签为今日、日历、邮件、Note 和 Chat。 |
| `server/` | Python 后端。`app.py` 的 `app = create_app()` 创建 FastAPI 应用。`store.py`、`jobs.py`、`agent.py`、`wecom.py` 分别涉及存储、后台任务、助手和企业微信。 |
| `server/landing.py` | Web 首页渲染入口。当前未见独立 Web 客户端顶层目录。 |
| `shared/` | 版本号、发布文件清单、日历契约、邮件工作进程和本地备份脚本。 |
| `scripts/` | Windows 构建、运行时准备、打包、安装与卸载、云端联调。 |
| `tests/` | 根级测试。桌面端、维护工具和服务端还各有 `tests/`。 |
| `build/`、`.pytest_cache/` | 本地构建输出与 pytest 缓存。可按需重新生成。 |
| `doc/` | 项目地图和 [API 规范](API_SPEC.md)。 |
| `releaseDoc/` | [功能说明](../releaseDoc/README.md) 和 [部署指南](../releaseDoc/INSTRUCT.md)。 |
| `v3.2 release/` | 本地交付目录，四个 ZIP 和两份发布说明，不随源码提交。 |

## 构建与运行

### Windows 桌面端与维护工具

根 [CMakeLists.txt](../CMakeLists.txt) 要求 CMake 3.19 或以上，只加入 `desktop`。[统一构建脚本](../scripts/build.ps1) 分别以 `desktop` 或 `deploy` 为 CMake 源目录，使用 Ninja 和 MinGW。Qt 路径可传 `-QtRoot`，默认读取 `QT_ROOT`，未设置时使用 `D:\Qt\6.11.0\mingw_64`。

**打包前准备**：两个 Qt 工程的 CMake 安装规则仍读取根目录下的 README.md 和 instruct.md。在仓库根目录临时复制新版说明，完成两个安装包后移除这两份临时副本。正式文档只维护在 `releaseDoc/`。

```powershell
Copy-Item releaseDoc/README.md ./README.md
Copy-Item releaseDoc/INSTRUCT.md ./instruct.md
```

桌面端（PowerShell）：

```powershell
.\scripts\build.ps1 -Component Desktop -Configuration Release
.\start.ps1
```

[start.ps1](../start.ps1) 补充 Qt、MinGW 的 PATH，启动 `build\Desktop\Release\Z.T.L.exe`。它不会自动编译。桌面端打包与启动打包版：

```powershell
.\scripts\package.ps1 -Component Desktop -Destination .\dist\ZTL
.\dist\ZTL\Z.T.L.exe
```

维护工具（PowerShell，运行打包版）：

```powershell
.\scripts\build.ps1 -Component Manager -Configuration Release
.\scripts\package.ps1 -Component Manager -Destination .\dist\ZTL-ServerManager
.\dist\ZTL-ServerManager\Z.T.L.ServerManager.exe
```

维护工具编译目录为 `build\ServerManager\Release`。打包产物位于 `dist/`。

### 微信小程序

1. 在微信开发者工具中导入 `miniprogram/`。项目所有者确认已在微信公众平台注册，AppID 为 `wx8f5e90ead3820ee9`，与 [project.config.json](../miniprogram/project.config.json) 一致。项目根为 `./`，基础库为 `3.3.5`，启用域名检查。
2. 点击「编译」，在模拟器中调试。按 [使用说明](../releaseDoc/INSTRUCT.md)，微信公众平台的 request 合法域名应包含 [app.js](../miniprogram/app.js) 使用的 `https://ztl08.cn`。
3. 需要体验版时，通过微信开发者工具上传小程序。ServerManager 负责服务器更新，小程序代码单独发布。

本机开发技能入口为 `wechatide-skill`。`compiler` 的 `simulator_refresh` 对应工具栏编译，`simulator` 用于模拟器操作，`debugger` 用于调试，`previewer` 用于预览与上传。

### 服务端

从源码生成独立发布包（输出文件名沿用 INSTRUCT 的 3.2.0 命名）：

```powershell
python server/package.py --output dist/ztl-server-3.2.0.zip
```

[package.py](../server/package.py) 默认读取 `shared/product-version.txt`，按 [发布清单](../shared/release-layout.json) 组包，生成 `server/release.json`、根清单和 Docker 构建白名单，并将共享邮件脚本和版本文件映射到包内 `scripts/`。这些 Docker COPY 输入在源码树中没有全部按目标路径就位。

维护工具先在候选目录构建镜像，再由 [release_switch.py](../deploy/scripts/release_switch.py) 切换配置并重建容器。以下为按脚本参数展开的 Compose 插件命令，使用默认项目名 `ztl-cloud`。第一条在解压后的候选包根目录执行，第二条在切换后的部署根目录执行。两条命令不包含维护工具的配置生成、切换和回退流程。

```sh
docker compose -p ztl-cloud --env-file server/.env -f server/compose.yaml build
docker compose -p ztl-cloud --env-file server/.env -f server/compose.yaml up -d --force-recreate
```

部署需准备 `server/.env`，HTTPS 使用 `server/certs/server.crt` 和 `server/certs/server.key`。[Compose](../server/compose.yaml) 将 `server/data/` 映射到 API 容器的 `/data`。应用启动时要求随机的 `ZTL_TOKEN` 至少 32 个字符。

[Dockerfile](../server/Dockerfile) 默认使用 Python 3.12 slim，安装 `server/requirements.txt`，在容器 `/app` 下运行以下命令：

```sh
uvicorn server.app:app --host 0.0.0.0 --port 8000 --no-access-log --timeout-graceful-shutdown 20
```

## 服务器上的文件与运维

按 [bootstrap_worker.py](../deploy/scripts/bootstrap_worker.py)，部署根目录为 `/opt/ztl-cloud/`。下列路径均相对于该目录。

| 路径 | 用途 |
| --- | --- |
| `releases/<digest>/` | 按发布包摘要区分候选版本，构建镜像时使用该版本的配置。 |
| `server/.env`、`server/compose.yaml` | 切换版本后用于启动服务的配置。保留模式可沿用已有 Compose 项目名。 |
| `server/data/ztl.sqlite` | API 容器内对应 `/data/ztl.sqlite`。 |
| `server/backups/` | 数据库备份目录。部署脚本写入每日 03:23 执行的 cron 任务。 |
| `server/certs/`、`server/acme/` | Nginx 读取证书和 ACME 域名验证文件。 |

[使用说明](../releaseDoc/INSTRUCT.md) 要求根域名和 www 的 A 记录指向服务器公网 IPv4，并说明了 Let's Encrypt 自动签发与续期流程。

## Web 首页如何随服务上线

1. 发布清单包含 `server/landing.py`，Dockerfile 将它与 `app.py` 一同复制到 API 镜像。首页没有单独的构建或启动步骤。
2. [app.py](../server/app.py) 在 `create_app()` 内定义公开的 `GET /`，通过 `app.include_router(public_router)` 注册。收到请求后，处理函数读取 `store.get_site_config()`，调用 [render_landing_html](../server/landing.py)，返回 HTTP 200 的 HTML。模块将页面描述为非交互式个人备案首页。
3. 只有 Nginx 对外发布端口，默认 80 和 443。[nginx.conf](../server/nginx.conf) 将 ACME 验证以外的 HTTP 请求重定向到 HTTPS，HTTPS 的 `location /` 代理到 `http://api:8000`。访问站点根路径即可看到首页。

## 交付约定

统一版本由 `shared/product-version.txt` 提供（3.2.0）。将 `dist/ZTL/`、`dist/ZTL-ServerManager/` 和 `miniprogram/` 分别连同目录压缩，服务端 ZIP 直接使用 `server/package.py` 产物。四个包的名称与启动入口见 [部署指南](../releaseDoc/INSTRUCT.md)。将两个发布说明复制到交付目录。旧发布目录已清理。

`server/agent_guide.md` 是助手运行时资源，由 `server/agent.py` 加载，并列入服务端打包清单。
