# 开发指南

本文对应 0.1.5 Preview。产品方向见[项目规划](PLAN.md)，使用方法见[安装说明](INSTALL.md)。

## 构建环境

当前使用 Windows 11 x64、Go 1.25.0、Python 3.11、Visual Studio 2022 C++ x86/x64 与 ATL、Windows SDK 10.0.26100.0、Git 和 7-Zip 构建。Python 依赖列于根目录 `requirements-build.txt`。

```powershell
python -m pip install -r requirements-build.txt
./scripts/build-preview.ps1
```

完整构建准备锁定依赖，编译 Go 辅助程序、Rime 宿主、Windows 前端、设置、注册和启动工具，最后生成 `release/Gray-IME-0.1.5/`。仅构建和运行测试不会注册系统输入法。

| 文件 | 用途 |
| --- | --- |
| `VERSION` | 包版本与前端资源版本的来源 |
| `native/upstream.json` | librime、JSON 头文件的来源与校验值 |
| `native/frontend-lock.json` | 小狼毫、Boost、雾凇固定版本 |
| `native/weasel.patch` | 对小狼毫源码的改动 |
| `rime/lexicons.lock.json` | 补充词库下载地址与 SHA-256 |
| `scripts/fetch-frontend.py` | 准备源码并检测补丁是否已经应用 |
| `scripts/package.ps1` | 生成安装目录和逐文件校验清单 |

下载、构建和运行数据分别位于 `work/`、`build/`、`runtime/`，均不提交。脚本使用项目内 Go 缓存，不修改全局 Go 配置。

只开发引擎和辅助进程时，可以使用较小的入口：

```powershell
./scripts/build.ps1
./scripts/test.ps1
```

`build.ps1` 不生成完整安装包。

## 模块职责

| 目录或文件 | 职责 |
| --- | --- |
| `cmd/gray-assist`、`internal/service` | 辅助进程、请求调度和配置控制 |
| `internal/model` | Chat/Responses、模型列表、流式解析和路径兼容 |
| `internal/config` | 用户设置与 Windows DPAPI 密钥保存 |
| `internal/appearance`、`internal/settingsarchive` | Rime 外观配置、设置导入导出 |
| `internal/localmodel` | 万象模型的下载、校验和本地状态 |
| `internal/microsoftimport`、`cmd/gray-dict` | 微软导出解析、来源记录、导入和批次撤销 |
| `internal/scene` | 显式图像消息的短期场景缓存 |
| `native/rime_host.*` | Rime 快照、候选身份和建议应用 |
| `native/windows/prediction_controller.*` | 原生请求合并、结果调度与冻结状态 |
| `native/windows/tsf_*` | TSF 文本语境、异步刷新和验证 |
| `native/windows/learning_*` | 提交跟踪、撤销关联和学习消息 |
| `native/settings` | Win32 设置窗口与异步个人词管理 |
| `rime/gray_predict.lua`、`gray_spelling.lua` | 候选混排与读音校验 |
| `rime/gray_learning.lua` | 持久个人学习、排序权重与个人词查询 |

## 输入和异步约束

Rime 操作由服务端所属线程执行。网络线程只返回结果，不直接触碰引擎会话。应用结果前检查输入身份、焦点、配置、冻结状态和截止时间。

模型只输出每行一个候选文本。未完成行作为不可选择的预览；完整行通过校验后逐步应用。本地保留候选原生身份和真实覆盖范围，不能用汉字长度或显示文本推测索引。推荐已有词时保留其原生候选，临时新词在最后的过滤阶段加入。

默认保持本地首选，开启「云端优先第一候选」后，模型的有效建议按返回顺序移到本地候选之前。未推荐的本地候选保留相对顺序，失败和超时回到本地列表。用户导航、翻页或提交后冻结当前可见列表。TSF 在活动输入会话中获取异步结果，使展示顺序与数字选词一致。

全局最多一个预测请求在途。输入继续变化时合并为最新状态，默认按当前拼音校验返回结果；云端优先模式只接受发起请求时的输入和光标对应的结果。提交、焦点和配置变化会取消或作废旧任务。默认停顿 600 ms、最小发送间隔 1000 ms，可在设置中调整。

TSF 以只读编辑接口获取当前输入框正文，默认最多 1000 字，较长正文按光标前 75%、后 25% 分配，一侧不足时补给另一侧。无法读取或受保护时暂停该次 AI 请求，本地输入继续工作。

## 两类进程通信

Go 辅助进程使用当前用户专用命名管道。消息为 4 字节小端长度和 UTF-8 JSON，协议版本为 1。连接拒绝远程客户端，预测和场景任务分别管理取消状态。

| 消息 | 行为 |
| --- | --- |
| `predict` | 返回递增 `sequence` 的累计完整建议与独立预览，最终返回终态 |
| `scene` | 分析显式提供的图片并缓存，安装版目前没有捕获入口 |
| `cancel`、`clear_scene` | 取消请求或清除当前连接场景 |
| 配置与模型控制 | 读取和保存设置、模型列表、本地模型状态及下载操作 |

个人词管理通过原有 Weasel IPC 进入引擎所属线程，再调用 Lua 管理接口。它不创建或激活输入会话；操作前检查请求目录与运行目录是否一致。列表分页返回，设置页异步查询并丢弃过期搜索结果。

## 学习与迁移

`gray_learning.lua` 保存本机提交事件、撤销状态和手动权重。事件带有代次，清除学习会开启新代次，旧撤销不能误减清除后重新积累的次数。重复事件和重复确认保持幂等。

排序词频由真实使用次数和手动调整共同决定。恢复自动移除调整；清除学习删除本机统计与调整，保留导入来源。只学到的新词可以从个人列表中消失，导入词继续存在。旧版 Rime 学习库不会被冒充为新统计的完整历史。

微软导入器根据内容区分自学习词、短语和纯文本参考，保留原件、哈希、编码及未知频次。源数据不提交。按批次撤销重建有效来源集合，检测到生成词表被手动编辑时停止覆盖。

## 安装与用户目录

程序安装到 `%ProgramFiles%\Gray-IME\<版本>`，个人数据位于 `%APPDATA%\Gray-IME`。注册阶段单独提权，用户设置与运行阶段保持普通用户身份。旧入口转发到当前注册版本，已加载的旧 TSF DLL 在应用重启后更新。

MSIX 应用启动的子进程可能继承文件虚拟化，即使子进程本身没有包身份。`desktop_context.h` 检查实际文件路径；需要时由 `gray-desktop.exe` 通过 Explorer 启动普通桌面进程。安装的用户阶段同样通过该入口执行。

启动器使用当前用户可访问的临时命名管道确认启动，并在等待模式下返回目标程序的真实退出码。服务退出和部署参数用 `CommandLineToArgvW` 解析，允许正常的引号和尾随空白。

`GRAY_IME_INSTANCE`、`GRAY_IME_DATA_DIR` 和设置的显式测试目录保留隔离语义，不能转交到真实桌面用户实例。

## 选择合适的验证

| 改动 | 验证入口 |
| --- | --- |
| Go 逻辑 | 对应包的 `go test`；涉及多个模块时运行 `scripts/test.ps1` |
| 原生候选与学习 | `scripts/build.ps1`、`scripts/probe.ps1` |
| 设置、候选窗和前端 IPC | `scripts/test-frontend.ps1`，按需选择参数 |
| 已安装 TSF | `scripts/test-frontend.ps1 -TSF -PackageDirectory <安装目录>` |
| 安装与启动环境 | 检查真实进程、实际数据目录、退出码与升级前后个人文件，不能仅检查构建输出 |

前端脚本支持 `-SettingsOnly`、`-PersonalOnly`、`-EnhancementOnly`、`-Responses`、`-TSFOnly` 等针对性入口。默认在私有桌面和专用用户目录中使用本机模拟 HTTP 服务，不切换用户桌面或发送全局按键。TSF 检查需要已经注册对应输入法。

```powershell
./scripts/test-frontend.ps1 -PackageDirectory release/Gray-IME-0.1.5 -PersonalOnly
```

探针、截图和报告输出到 `runtime/`。模拟接口检查证明流式解析、候选映射和原生上屏等行为，不代表真实服务的延迟、模型质量或日常使用收益。只运行与当前改动相关的检查；没有新问题时不重复完整验证。

## 提交与问题报告

对上游前端的修改需同步导出到 `native/weasel.patch`，并确认补丁可反向检查，不能只修改被忽略的 `work/weasel`。新增代码注释说明真实约束与原因，避免重复描述语句本身。

提交前检查变更范围，移除测试输出、真实词条、凭据和机器专属路径。问题报告附版本、应用、操作步骤和经过脱敏的诊断；发布截图使用合成数据。
