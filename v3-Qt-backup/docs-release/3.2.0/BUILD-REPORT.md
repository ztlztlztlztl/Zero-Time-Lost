# Z.T.L 3.2.0 本地构建记录

**状态为候选构建，回归尚未全部通过。** 版本来自 `shared/product-version.txt`，包含工作区中未提交的代码。旧发布目录未覆盖。本次没有上传小程序、构建远程镜像、操作生产数据或执行部署。

## 交付与校验

| 产物 | 内容 | 本轮校验 |
|---|---|---|
| ZTL-Desktop-3.2.0.zip | ZTL/Z.T.L.exe | Qt 6.11 Release 增量构建，106 个文件，邮件运行时自检通过 |
| ZTL-ServerManager-3.2.0.zip | ZTL-ServerManager/Z.T.L.ServerManager.exe | Release 编译，618 个文件，部署运行时自检及 Qt 1/1 通过 |
| ztl-server-3.2.0.zip | 服务端源码与 Docker 构建上下文 | 维护工具 inspect_bundle 核验版本、协议、23 个清单文件和哈希通过，备案页渲染检查通过 |
| ZTL-MiniProgram-3.2.0.zip | miniprogram/project.config.json 所在工程 | 41 个文件，JS 语法与 JSON 解析通过，微信开发者工具 wcc、wcsc 编译 6 个模板和 7 个样式文件通过。未做模拟器和真机验收 |

所有 ZIP 已检查 CRC。Windows 两包与安装清单和构建出的可执行文件一致，保留隐藏安装清单。小程序交付可导入的项目源码。使用 SHA256SUMS.txt 核对各文件，服务器 ZIP 保持压缩状态供维护工具选择。README.md 与 INSTRUCT.md 沿用 releaseDoc 原文。

## 回归结果

- 桌面 CTest 6/14 组通过。optimize、phase1、note 测试进程发生段错误，单独复跑也能重现。最后进入的用例分别为 unrelatedNoteFieldsMergeAndSameFieldConflicts、filteredOrderPersistenceAndExpandedEditor、autosaveFiltersAndFailure。三者仍在卡片下查找 NoteFields，当前表单挂在抽屉的滚动区中。需核实测试对象定位和空指针，这些结果不能直接判定正式程序会崩溃。
- 其余未通过的 5 组为 setup（连接地址格式及提示）、calendar_robustness（周块宽度）、phase3（月历溢出标记）、phase2（设置分组）、ui（邮件筛选与阅读模式、导航宽度、首页文案和日历）。例如断言仍期待 168px 侧栏，当前为 204px。需逐项区分旧预期与实际缺陷。
- Python 首轮 270 通过、11 失败、2 跳过。Git Bash 在沙箱受限造成的 9 项失败已复核，单独重跑 deploy/tests/test_bootstrap.py 得到 74 通过、2 跳过。合并复测结果为 279 通过、2 失败、2 跳过。
- 剩余两项位于 server/tests/test_rework_miniprogram_ui.py。按钮最小高度使用 88rpx，断言要求 44px，两者仅在 375px 宽时等值。主色与白底的对比度约为 3.52:1，低于测试要求的 4.5:1。
- docs/UI_EXECUTION_PLAN.md 中 Step 6.8、6.9、7.8 仍未勾选。当前源码已有相关展示与通知实现，本次未替代帮助、简报与双渠道提醒的人工验收。

本地日志位于仓库 build/ 下的 desktop-publish-tests.log、publish-qt-logs/、manager-publish-tests.log、publish-pytest.log 和 publish-bootstrap-retest.log。完成回归核对前建议仅用于隔离验收。
