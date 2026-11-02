# 验证记录与首次验收清单

日期：2026-11-02（Asia/Singapore）。本页必须随实际验证更新。

最新结论：云端未签名构建、Windows 下载校验、USB 签名安装、iPhone 18 Pro / iOS 27.2 启动、计数/便签持久化、Daemon 登记及 USB 手动刷新均已通过对应验收。无线自动发现仍未解决，自然后台续签尚未验证。下方按时间记录的“当时待验证”不代表最新状态。

## 已执行并通过

| 项目 | 命令/证据 | 范围 |
|---|---|---|
| 工具检查 | `pwsh -File scripts/check-environment.ps1` | Git 2.48.1、Python 3.14、PowerShell 7 可用；本地 gh 可启动 |
| CLI 下载完整性 | gh 2.103.3 官方 checksums.txt 对比 Get-FileHash | ZIP SHA256 `98d0cfa794721665d7973dd728c78aff7bd836d58f10f6d7a03568eccb0a22e0` |
| 模板复用与输入保护 | `python scripts/selftest.py` | 隔离临时目录创建 SecondApp、生成工程、拒绝重复覆盖/Bundle ID/路径越界 |
| IPA 校验器正负例 | 同上，共 4 个 unittest 测试方法通过 | 人造测试夹具；正确头可读，错误架构/平台/缺失程序/普通 ZIP/危险路径被拒绝；没有生成真实 App IPA |
| Windows 构建边界 | 同上 | ci_build.py 在 Windows 上明确拒绝 Xcode 构建 |
| PowerShell | `pwsh -File scripts/test-powershell.ps1` | 8 个 ps1 解析通过；计费确认缺失、外部非零退出、非 IPA 部署均正确失败 |
| Python 语法 | `python -m compileall -q scripts` | 脚本可解析；不是 Swift 编译 |
| 工作流静态检查 | `.tools/actionlint/actionlint.exe .github/workflows/build-ios.yml` | actionlint 1.7.12 无错误；工具 ZIP 也核对官方 SHA256 |
| 原生工程格式 | openstep-parser 2.0.3 解析 project.pbxproj | 15 个对象、根类型 PBXProject；不是 Xcode 构建验证 |
| Action 固定版本 | git ls-remote 对比两份官方 release tag | checkout v7.0.1 与 upload-artifact v7.0.2 SHA 对应 |
| Git 文件边界 | git diff --cached --check、git check-ignore | 33 个项目文件；工具、产物、凭据扩展和缓存被忽略，暂存差异无空白错误 |
| 私有 GitHub 仓库 | https://github.com/severus-S/ios-workspace | 已创建 PRIVATE，main 已推送 |
| 手动触发与失败上报 | Run 41439468904 | build-ios.ps1 返回准确 run ID、等待并传播失败；Swift 编译成功，lipo 参数错误已定位修正 |
| push 自动构建 | https://github.com/severus-S/ios-workspace/actions/runs/41439595434 | 事件 push，提交 8657f9de37a20ed7b736cbddf452efb1b5b15640，最终 success |
| 真实 IPA 生成 | 上述成功运行 | Xcode 16.4 / iPhoneOS SDK 18.5，Swift 编译、plutil、lipo、otool、codesign 未签名检查、ditto 打包、IPA 校验、Artifact 上传均通过 |
| Windows 下载/部署准备 | download-ipa.ps1 指定 RunId 及默认最新成功两种方式；deploy-ios.ps1 不带 -Open | Manifest 来源、SHA256、Bundle ID、arm64 校验通过；只输出人工安装指引，未安装到手机 |

最终复测：Run [41439857459](https://github.com/severus-S/ios-workspace/actions/runs/41439857459)，push 事件、提交 e5ac14a1e9aa1adb9770584b4dcb32215a69893a、success，job 用时 18 秒（不含排队）。
publish-ios.ps1 已真实提交/推送；download-ipa.ps1 无 -Repo/RunId 自动解析 origin、选择最新成功并整理到稳定目录，均通过。
当前真实产物：`artifacts/latest/MyFirstApp/MyFirstApp-unsigned.ipa`，版本 1.0.0 (3)，最低 iOS 17.0，Bundle ID com.sjx13.ios.myfirstapp。
SHA256：`b4ad77ff7fdd0171862df5bd0be0053ecc71c71a0b20a665f7f33691a2e3f886`。
后续下载可能更新稳定路径，须以旁边 manifest.json 的 runId/commit/hash 为准。

## 当前阻塞和未验证

- GitHub CLI 已登录 severus-S。本人已授权创建私有仓库 severus-S/ios-workspace 并首次构建；本人确认免费额度和超额阻断预算（代理未读取账单）。
- 云端构建至 USB 签名安装、真机启动与持久化已通过；升级新构建并覆盖保留旧数据尚未验证（同版本刷新保留数据已通过）。
- Apple USB 538 x64 驱动和 Apple 服务正常；Bonjour 已升到 3.1.0.1，Sideloadly 当前截图版本 v0.72。
- 更新检查超时已通过进程级代理启动器恢复进入主界面；不代表所有后续网络请求均已验证。
- 无线层的 mDNS 发现、地址解析、独立 Wi-Fi 信任认证已通过；iTunes/Sideloadly 自动无线登记仍失败。已尝试的方法与无效结果见 WIFI_DIAGNOSIS.md，不能声称已解决。
- 未修改 OpenWrt、防火墙或全局代理；家庭 SSID 私有地址曾临时关闭测试但无效，已建议恢复原设置。
- Daemon 已登记 MyFirstApp、界面自启动选项已勾选，USB Refresh All Manually 提示成功且数据保留；临近到期无人值守刷新、重启自启动实际行为、精确到期时间前移和跨原到期日运行仍待验证。

## 后续验收填写（无证据保持待验证）

| 环节 | 需要的证据 | 结果 |
|---|---|---|
| 第一次云端编译 | 仓库、run URL、commit、Xcode/SDK、成功状态 | 已通过，见上表 |
| IPA 下载 | RunId、manifest、SHA256、内部结构检查 | 已通过，见上表 |
| 首次 USB 安装 | Sideloadly Done/100%，用户开启开发者模式后成功打开，版本 1.0.0 (3) | 已通过（工具截图 + 用户真机反馈） |
| 持久化 | 用户确认计数与便签在后台划掉 App 后重开仍保留 | 已通过（用户真机反馈） |
| 覆盖更新 | 新版本号 + 原有数据，未卸载 | 待验证 |
| 无线安装/刷新 | 拔掉 USB 后发现设备且日志成功 | 待验证 |
| USB 手动刷新 | 用户执行 Refresh All Manually，报告成功提示且计数/便签保留 | 已通过（用户反馈） |
| 自然后台续签 | 自动执行时间、新到期时间、跨原到期日可运行 | 待验证 |

日志保存前删除邮箱、设备唯一标识、认证数据和其他个人信息。签名密码不记录。

## 首次安装准备补充

2026-11-02：再次校验现有 1.0.0 (3) IPA 通过。后台未检测到 Sideloadly/iTunes 运行进程或 Apple 手机服务，尚无安装成功证据。
发现 Store 版 iCloud 15.10.39.0，保持原样；Sideloadly 官网要求网页版 Apple 组件，后续遇冲突应先说明影响并由用户处理。
屏幕自动控制已被用户中止；后续电脑界面和手机操作均由用户执行，等待人工安装软件及 USB 配对。

后续用户完成软件安装/插线并确认信任：检测到 iTunes 12.13.12.3、Apple Mobile Device Support 20.0.1.47、Sideloadly 运行进程（用户截图版本 v0.72）。
Apple Mobile Device Service 已运行；Apple iPhone USB 枚举状态 OK/问题码 0，当前驱动 wpdmtp.inf（Microsoft）。两应用仍未识别设备，配对可用性、签名安装和续签仍待验证。

2026-11-02 20:22 复测：用户截图证实 iTunes 与 Sideloadly 已识别 USB 手机；后台 Apple USB 复合设备和通信接口为 Apple 538.0.0.0 / oem8.inf，状态 OK/问题码 0。USB 识别环节通过。
MyFirstApp 1.0.0 (3) IPA 再校验通过。签名安装、首次启动、持久化、Wi-Fi 和后台续签仍待验证；上方历史“未检测到服务/设备”记录是此前状态。

后续用户完成 Apple 2FA，并提供 Sideloadly Done / 100% 截图：USB 签名安装在工具层面报告成功，手机运行仍待确认。
成功时所用账号与原失败账号不同，未保存邮箱；当前证据不能证明原账号 -22406 已解决，也不能单独证明模式切换的因果。
下一步手机信任开发者/开发者模式按实际提示处理，启动 MyFirstApp 检查 1.0.0 (3)、计数/便签及结束进程重开；再配置 Wi-Fi 同步与确认 Daemon 登记。

用户随后完成开发者模式，明确反馈已进入 MyFirstApp，显示版本 1.0.0 (3)。首次 USB 签名安装与真机启动通过。
计数/便签持久化、覆盖更新保留数据、无线发现/刷新和自然后台续签尚未验证。

用户随后确认计数与便签在结束进程重开后仍保留，当前版本 AppStorage 持久化通过。
这不代表覆盖更新保留数据已通过；Wi-Fi 发现、Daemon 登记/实际刷新及自然后台续签仍需验证。

用户无线复测报告拔线后设备消失。后台确认 Daemon/iTunes/Sideloadly 与 Apple 服务运行、Bonjour 未安装；Apple 官方 Bonjour 安装包已下载并核签，Bonjour64.msi 已提取，待用户安装和复测。无线及续签验收保持未通过。

后续 Bonjour 已安装，服务 Running/Automatic；用户确认手机 192.168.1.229，Wi-Fi 同步已勾选应用。电脑 192.168.1.207/24 实际收到手机 _apple-mobdev2._tcp.local 广播回复，TCP 62078 可连接；这只验证发现报文路径与 TCP 连通，不验证应用层配对。
当时 iTunes/Sideloadly 主程序未运行，仅 Daemon 和 mDNSResponder 在运行，待用户重新打开两主程序后复测无线设备列表。无线刷新和自然续签仍待验证。

后续两软件打开及重启 Apple 服务均未恢复无线列表。更深诊断已验证 USB 既有信任及直接 Wi-Fi 的既有信任认证，均能读取 EnableWifiConnections=true；仍无自动 Network 设备登记。
因此“无线协议认证”通过，但“iTunes/Sideloadly 无线发现、无线安装/刷新、Daemon 自然续签”均未通过。完整证据见 WIFI_DIAGNOSIS.md，待完整重启 Windows 后复测。

完整重启后用户反馈仍失败，后台已确认新开机时间。完整原生 Bonjour 解析/地址查询通过；手机公告 MAC 与系统配对 MAC 重复规范化比较均不一致（仅记录布尔结果，无原始 MAC/设备标识）。待家庭 SSID 私有地址临时关闭对比测试，无线 UI/续签仍未通过。

私有地址关闭对比测试后手机 IP 192.168.1.148，广播已有与配对记录相匹配的 MAC、无线认证仍成功，但两软件仍无无线设备、usbmux 列表仍空。该测试未解决问题，应恢复原设置；当前仍只确认 USB 安装/运行/持久化和独立无线协议认证，无线侧载与续签不标通过。

Bonjour 3.1.0.1 已核实安装和运行，但未解决无线设备自动枚举。代理启动器用户实测可进入 Sideloadly 主界面，更新检查超时启动问题已绕过；不因此将无线或续签标记通过。原生 USB 重新配对功能待人工验证。

用户完成原生 Re-Pair，收到修复提示，但无线实际仍失败，配对工具成功提示未作为无线验收通过。日志新增启动时序证据：新版 Bonjour 21:51:32 才就绪，AMDS 启动仍为 21:50:11；待正确顺序重新加载后复测。
补充检查确认 AMDS 已连接 Bonjour 本机 TCP 5354，不依据上述时序继续要求重启。无线自动登记仍未解决；Daemon 是否登记该 App、USB 刷新和自然后台续签均待验证。

后续 Daemon 菜单截图确认：Automatically Launch on System Boot 已勾选；Current Installs 列出 MyFirstApp，设备 online,usb，显示 6 days left。
App 刷新登记及开机启动配置在界面层面通过；这不证明重启后自启动已实测，也不证明刷新成功或后台自然续签已执行。
菜单中的有效 Bundle ID 带 Sideloadly 自动签名后缀，应继续使用同一成功 Apple ID/自动 ID 设置覆盖更新；不在仓库记录个人签名账号/设备标识。
下一步用户在 USB 连接下执行 Refresh All Manually，按完成提示/日志及 App 启动与数据保持验收。同日重签后天数可能仍取整显示 6，不以是否出现 7 作为唯一判断。

用户随后明确反馈 Refresh All Manually 提示成功，数据保留。USB 手动刷新路径通过；未取得精确新到期时间或跨原到期日运行证据，不把它升级为自然后台续签通过。
当前可用恢复办法：到期前在电脑开机、Daemon 运行时用 USB 连接并保持手机可用，执行 Refresh All Manually，核对成功与数据。未验证仅接线后是否会在临近到期时自动刷新。
