# 故障排查与证据边界

每个新增条目记录：现象 → 证据 → 原因 → 修复 → 复测命令/结果。以下除“已实测”外是排查路径，不是已解决事件。

| 现象 | 检查与处理 |
|---|---|
| Windows 找不到 Xcode | 正常；使用 Actions。ci_build.py 明确拒绝 Windows 构建 |
| 找不到 gh | 系统安装，或用 `.tools/gh/bin/gh.exe`；脚本自动寻找两处 |
| GitHub 未登录 | 本机运行 gh auth login --web；不粘贴 token 到聊天/仓库 |
| 无 origin / 无仓库 | 按 IOS_WORKFLOW.md 选择授权仓库，设置 origin；不猜仓库名 |
| push 未触发 | 检查 main、路径过滤、Actions 是否禁用；文档变更不会自动触发 |
| 手动 dispatch 404/403 | 默认分支中需有 workflow_dispatch；检查 repo 和 Actions 写权限 |
| dispatch 无 run ID | API 版本/服务器可能不兼容；查 gh run list，不假设最近的一次就是本次 |
| xcodebuild 失败 | gh run view RUN_ID --log-failed；查 SDK/源码错误，Artifact build.log 保留完整诊断 |
| 签名/profile 报错 | 核对 CODE_SIGNING_ALLOWED=NO/REQUIRED=NO；不添加 Apple Secrets 解决未签名编译 |
| 工程不含新 Swift 文件 | 重跑 python scripts/project.py AppName；CI 也会生成 |
| 未配置图片/资源 | 当前生成器只配置 Swift；扩展资源构建阶段并云端验证，不能只把图片放目录 |
| 无 Artifact/已过期 | 3 天保留；重新构建，或指定保留期内成功 RunId |
| 只有 build.log 没 IPA | 失败构建不是可用产物；先修构建 |
| 下载旧版本 | 脚本选择成功构建；核对 commit 与目标。最新失败/进行中时可能下载上一次成功结果 |
| 哈希/Bundle/Manifest 不符 | 停止安装，检查来源和运行，不跳过校验 |
| IPA 无 Payload/可执行文件 | 不要改 ZIP 后缀；必须先真实 Xcode 构建，再正确打包 |
| iPhone 未识别 | 数据线/解锁/USB 信任 → iTunes 识别 → Apple 服务/官方驱动 → Sideloadly 日志 |
| 开发者模式未显示 | 先排查开发签名安装/配对，重连/重启后核对官方步骤；不承诺某入口必定即时出现 |
| Wi-Fi 不显示手机 | 先 USB 成功；iTunes Wi-Fi 同步应用、亮屏、Bonjour、同 LAN/SSID/VLAN、AP/访客隔离 |
| Apple 登录/Anisette 错误 | 查官方 FAQ 当前版本指引和日志；核对网页版 Apple 组件/2FA，不把认证内容发出 |
| 3 App/App ID 限制 | 删除不再需要的侧载 App 前先备份；等待配额恢复，以服务报错为准，不反复随机换 ID |
| 7 天后打不开 | 电脑/Daemon/设备可见性/认证/日志；USB 同身份覆盖重签，不先卸载 |
| 续签后仍是旧版本 | 正常缓存续签行为；下载新版手动覆盖并启用自动刷新 |
| 覆盖安装变成另一个 App | 对比源码 ID、Sideloadly 有效 ID、自定义 ID 和 Apple 身份；停止删除旧 App，先备份 |
| 覆盖后数据消失 | 查看是否卸载过、ID/身份是否变化、AppStorage key 是否变更、是否有迁移缺陷 |

## 本次已实测的工具问题

2026-11-02：PowerShell Invoke-WebRequest 的 `.Content` 可能是字节数组，直接用字符串正则比较下载校验和会误报。
改为先把官方 checksums.txt 下载到文件，再 Get-Content 比较对应平台条目与 Get-FileHash。
本次 gh ZIP 的 SHA256 与官方对应条目一致；这只是下载完整性验证，不代表 GitHub 已登录或云构建通过。

## 首次云端实测：lipo 参数顺序

Run `41439468904`：Xcode 16.4 / iPhoneOS SDK 18.5 输出 BUILD SUCCEEDED，随后架构校验失败。
`lipo -verify_arch arm64 <file>` 把文件路径当作架构参数；已改成 `xcrun lipo <file> -verify_arch arm64`。
此次失败不是 Swift 编译错误；最终复测结果记录在 VALIDATION.md。

## 首次连接：Windows 能看到 iPhone，但 iTunes/Sideloadly 看不到

2026-11-02 实测：USB VID_05AC/PID_12A8 枚举为 Apple iPhone，设备状态 OK/问题码 0；绑定微软 wpdmtp.inf/WUDFWpdMtp（10.0.26100.8521）。
Apple Mobile Device Service 正在运行；已安装 iTunes 12.13.12.3 和 Apple Mobile Device Support 20.0.1.47。
用户确认手机已点“信任”并输入密码。未在本机 Driver Store 及 Apple 安装目录找到 usbaapl 驱动。
这些证据将排查重点指向 Apple USB 驱动匹配/安装，尚不能认定已找到并修复全部原因。
使用 `pwsh -File scripts/diagnose-device.ps1` 重查，输出省略设备序列号。
优先使用设备管理器自动更新或 Windows Update 的 Apple 驱动；不从第三方驱动站下载，不盲目更换服务/恢复手机。
所有设备管理器/安装界面操作由用户执行；更新后重新插线，并以 iTunes/Sideloadly 真实显示设备复测。
Windows Update 只读 COM 扫描成功（ResultCode=2），返回适用但未下载的 `Apple, Inc. - USBDevice - 538.0.0.0` 和 `Apple, Inc. USBDevice Driver Update (552.0.0.0)`。
下一步由用户在 Windows 更新 → 高级选项 → 可选更新中检查 Apple 驱动并安装；没有在后台安装更新。安装后需重查实际绑定驱动并复测两应用，不能把扫描到更新当作修复成功。

后续用户选择不通过该页面更新，已准备微软官方 x64 独立驱动包，见 APPLE_USB_DRIVER.md。单独核对后发现 552 是 ARM64，当前 x64 选用匹配硬件 ID 的 538；不要仅按版本号或扫描返回列表判断架构适用。

复测已通过：用户安装独立 538 x64 驱动后，两应用截图均显示手机；后台看到 Apple USB 复合设备及 USB Device 接口绑定 oem8.inf / Apple 538.0.0.0，状态 OK。
关键区别是从“仅 MTP”恢复为完整 Apple USB 复合接口；正常情况下 MTP 子接口仍存在，不应因看到 wpdmtp.inf 就再次强制更换该子接口。

## Sideloadly 登录 -22406（待解决）

用户截图出现 Login failed (-22406)，在 Apple 账号登录阶段失败。用户等待至少 10 分钟后仍失败，并确认密码正确；不能继续把错误等同于密码输错，也不能视为 IPA/USB 安装错误。
当前确认安装的是 Store iCloud 15.10.39.0；未检测到网页版 iCloud 注册项或常见 Internet Services 认证组件路径。这与官网要求网页版 iTunes/iCloud 的指引有差异，但尚未证明是本次错误原因。
官方 FAQ 区分 Local/Remote Anisette；下一步先请用户提供主界面齿轮设置里的认证模式区域，确定实际模式后再排查。
不读取保存的密码/认证缓存，不让用户提供密码/验证码，不反复登录试错，不未经确认卸载现有 iCloud 或启用付费服务。
来源：https://sideloadly.io/faq 、https://sideloadly.io/changelog （2026-11-02 查证）。登录、签名和真机安装仍未通过。

用户随后提供 v0.72 设置截图：Anisette Authentication 当前 Auto，可选 Local、Fake2 Anisette、Fake Anisette、Remote；Signing Mode 为 Apple ID Sideload。
官方 changelog v0.71.0 确认 Windows 支持 Fake Anisette，且 iTunes Anisette 优先。下一步让用户手动选 Fake Anisette（保持 Apple ID Sideload），确认后仅做一次登录对比测试；不是已验证修复，不据此卸载 iCloud或切换未知收费服务。

后续结果：用户进入 2FA 并最终提供 Done / 100% 截图，但成功截图使用的账号与最初失败账号不同。只能记录最终账号已完成认证并工具报告安装成功，不能将原账号错误标为已修复或把成功归因于单一设置。

## USB 安装成功、拔线后无线设备不可见（待解决）

2026-11-02 用户尝试 Wi-Fi 同步后报告拔线不见设备。iTunes、Sideloadly、Daemon 和 Apple 手机服务运行；未检测到 Bonjour 服务、mDNSResponder、安装注册项或标准安装目录。现有 iTunes 安装器也未包含 Bonjour MSI。
以太网为 Public 网络配置文件，iTunes 入站规则 Allow/Any；未更改防火墙或网络类别，未检查路由器。
根据 Sideloadly 官网 Windows Bonjour 提示，从 Apple 官方页 https://support.apple.com/en-us/106380 下载 BonjourPSSetup.exe，Authenticode Valid/Apple Inc.。
下载 URL：https://download.info.apple.com/Mac_OS_X/061-8098.20100603.gthyu/BonjourPSSetup.exe
只用 tar 提取 Bonjour64.msi 到 `.tools/apple-packages/Bonjour64.msi`，供用户手动安装 Bonjour 服务；不安装打印向导或 AppleSoftwareUpdate。
这是 Apple 仍提供的旧独立包，Windows 11 本机兼容和是否解决无线问题尚待安装后复测，不能保证。
安装后重启 iTunes/Sideloadly，USB 再确认 Wi-Fi 同步已应用，保持手机同 LAN 且亮屏，再拔线。若仍不可见，继续查实际子网、Public 防火墙策略、mDNS 和 OpenWrt 隔离，不先关闭防火墙。

用户安装 Bonjour 后仍反馈无线不见。复查 Bonjour Service 为 Running/Automatic，mDNSResponder 运行；Bonjour Public 入站 Allow 规则存在。
用户确认手机 IPv4 192.168.1.229，Wi-Fi 同步仍勾选并应用；电脑 192.168.1.207/24。
新增只读 `scripts/diagnose-wifi.py --local-ip 192.168.1.207`，实际收到手机 _apple-mobdev2._tcp.local 的 PTR/TXT/SRV 报文；另测手机 TCP 62078 可连接。证据说明对应局域网发现报文和该端口连接可达，不证明无线配对或续签成功。
此时重复两次进程检查均仅有 mDNSResponder 和 sideloadlydaemon，未见 iTunes/Sideloadly 主程序；下一步由用户打开 iTunes 等待设备发现，再打开 Sideloadly，分别核对设备列表。不据此关闭防火墙或改路由器。

用户重新打开两应用后截图仍均无设备。进一步实测系统 dnssd.dll 2.0.2 和 iTunes 自带 dnssd.dll 3.1.0.2 的 DNSServiceBrowse 都成功返回 Apple 无线服务（error=0），因此不是仅 raw UDP 可达。
新增只读 diagnose-bonjour.py，可用 --dll 指定 iTunes 官方 DLL；输出只含服务类型、接口和错误码，省略设备实例名。API 依据 Apple mDNSResponder dns_sd.h。
直接调用本机 Apple 服务 usbmux ListDevices 返回空设备列表（未读任何配对记录/私钥）。新增 diagnose-usbmux.py 保存此只读检查，协议依据 libimobiledevice/libusbmuxd 源码。
AppleMobileDeviceService 进程启动于 20:05，早于 Bonjour 安装；下一步由用户关闭两主程序，在“服务”中重新启动 Apple Mobile Device Service 后再打开两应用复测。这是针对性试验，不是已证实原因/修复。

后续用户已重启服务，后台确认进程启动时间更新，仍无无线设备。USB 认证诊断证实既有信任有效、无线同步开关 true；发送 BonjourServiceChanged 后仍无效。
直接使用系统已有配对记录完成 TCP 无线认证并读取同步状态成功，但 Apple 服务拔线 ListDevices 仍为空。细分证据和复现命令见 WIFI_DIAGNOSIS.md；下一步用户完整重启 Windows 后复测，不宣称重启已解决。

完整重启后仍失败。原生服务解析和地址查询成功，IPv4/链路本地 IPv6 连接正常；原生公告 MAC 与配对记录 MAC 均格式有效但规范化比较仍不一致。
新增 diagnose-bonjour-resolution.py 保存可复测诊断；基于该证据，下一步让用户仅对家庭 SSID 临时关闭私有 Wi-Fi 地址对比测试，失败恢复，尚未验证修复。具体隐私影响与边界见 WIFI_DIAGNOSIS.md。

## Sideloadly 启动时更新检查 TLS 超时

用户截图：GET https://sideloadly.io/release/windows-amd64.json 的 net/http TLS handshake timeout。这是软件更新检查失败，不是 IPA 签名/安装错误，也不能据此判断 Bonjour 安装失败。
同轮本机 curl 复测该 URL 返回 HTTP 200，TLS 约 1.35 秒，说明此时该命令路径可达；不证明应用采用相同代理路径或不会再次超时。
建议先关闭超时提示/退出启动程序后重开一次观察，不批量改代理、不关闭 TLS 验证、不因该提示重装 Apple 驱动。若持续出现，再分别检查应用与命令实际使用的代理路径。

用户重开仍失败后的实测：Codex 命令进程有 HTTP(S)/ALL_PROXY=127.0.0.1:7897，而 User/Machine 环境中无这些变量；WinINET 系统代理开启同端口，WinHTTP 为 Direct。
显式 HTTP 代理返回 HTTP 200（约 0.98 秒），强制 IPv4 直连返回 200（约 0.88 秒），普通双栈直连在 6 秒连接期限内超时。不能因命令成功就认定 GUI 使用同一路径，也不能仅此认定所有 IPv6/TLS 都故障。
准备根目录 Start-Sideloadly-Proxy.cmd：只为用户启动的 Sideloadly 子进程设置代理环境变量，NO_PROXY 包含本机/私网/局域网域名；不修改注册表、全局环境或 TLS 验证。--check 模式只核对路径与显示配置，不启动应用。
代理端口 7897 来自本机实测，Clash 必须保持运行；若将来端口变化需重新核对。用户需先关闭原失败主程序再自行双击启动器，结果尚待反馈，不当作已修复。
依据 Go net/http ProxyFromEnvironment 官方说明，标准代理路径读取 HTTP_PROXY/HTTPS_PROXY/NO_PROXY：https://pkg.go.dev/net/http#ProxyFromEnvironment 。错误文本符合 Go HTTP 客户端，但 Sideloadly 是否在此路径采用默认代理实现仍以实测为准。

用户实测该启动器可正常打开主界面；仍无设备是既有无线自动登记问题，不应继续围绕官网 TLS 重试。Bonjour 升级到 3.1.0.1 亦未解决。下一步在 USB 正常连接时确认并尝试 Sideloadly 自带 re-pair 入口（官方 changelog v0.23.0），记录工具提示/修复结果，不用未确认的图标含义直接操作。

原生 Re-Pair 已执行，工具显示 Pairing repaired，但用户实测拔线仍失败。日志检查出现新的时序证据：AMDS 启动 21:50:11，新版 Bonjour Service started 为 21:51:32，AMDS 尚未在新服务启动后重新加载。
之前 Bonjour ERROR read_msg errno 10054 发生在组件切换前，不能直接当作持续故障根因；21:37 DNSServiceResolve 活跃过两分钟的日志也可能来自诊断/客户端，不能据此断定网络不通。
下一步针对版本切换顺序重新启动一次 AMDS，记录新的进程时间及 USB/Network 列表结果，不重复卸载安装或清理 App。
同轮进一步核对：AMDS 已连接 Bonjour 本机 TCP 5354，故不采用上述单凭启动时序的追加重启建议；尚无充分根因证据。无线部分保持待解决，接下来先核验 USB Daemon 登记和刷新恢复路径。
