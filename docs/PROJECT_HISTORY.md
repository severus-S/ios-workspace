# 项目变更记录

## 2026-11-02 — 创建长期复用基础设施

- 在当前目录直接建立工作区和永久 AGENTS.md，避免再嵌套目录。
- 创建完整工作流、开发、构建、签名续签、排错与来源文档。
- 创建 MyFirstApp（Bundle ID `com.sjx13.ios.myfirstapp`），SwiftUI 欢迎页、版本、计数和 AppStorage 便签。
- 提供模板复制器、原生 Xcode 工程生成器；无需 XcodeGen/Homebrew 或第三方 iOS 库。
- 创建 main push / workflow_dispatch → macos-15 → Xcode arm64 → unsigned Payload IPA → 结构校验 → Artifact 流程。
- 固定已查证的 Action 发布 SHA，最小 contents:read 权限，20 分钟超时与 3 天保留。
- 创建 PowerShell 检查、提交推送、dispatch/等待、下载校验和人工部署入口。
- 下载并校验工作区便携 GitHub CLI 2.103.3 和 actionlint 1.7.12；未改 PATH。
- 下载官网 Sideloadly x64 安装器，记录 SHA256 和 NotSigned 结果，未执行安装；Apple 组件仍待安装。
- 本地离线模板/IPA 负例、PowerShell 解析/失败路径、工作流静态和 PBX OpenStep 解析通过，具体见 VALIDATION.md。
- 初始化本地 Git main，并保存 `Initialize reusable iOS workspace` 初始提交 `936447d`。
- 随后本人完成 GitHub severus-S 登录，授权创建私有仓库 severus-S/ios-workspace 并运行构建；本人确认免费额度和超额阻断预算。最终云端结果见 VALIDATION.md。
- 未修改 OpenWrt、Windows 网络/防火墙/电源设置，未购买服务，未采集 Apple 凭据。
- iPhone 配对、签名、安装、覆盖保留数据和至少一轮自然后台续签尚待本人操作与实测。

后续每次变更附上触发原因、修改文件、验证命令、结果和未验证范围；不要把计划当作事实。

## 2026-11-02 — 首次云端编译修正

私有仓库已创建并推送。手动 dispatch Run 41439468904 证实 SwiftUI 在 Xcode 16.4/iPhoneOS 18.5 SDK 编译成功。
后续 lipo 参数顺序错误导致作业失败；已修正 ci_build.py 并通过 main push 复测。

Run 41439595434（push，提交 8657f9d）最终 success，完整未签名构建/打包/上传通过。
Windows 使用指定 RunId 和默认最新成功两条路径下载，来源、SHA256、Bundle ID 和 arm64 均校验通过。
生成 MyFirstApp 1.0.0 (2)。下载器增加 `artifacts/latest/<App>` 稳定路径与 manifest/SHA256 整理。
deploy-ios.ps1 已用真实 IPA 执行校验并输出指引；手机签名/安装和续签仍未执行。

最终使用 publish-ios.ps1 提交推送 e5ac14a，自动触发 Run 41439857459 再次成功（job 18 秒，不含排队）。
默认下载命令自动解析 origin 并下载最新版，稳定路径更新为 MyFirstApp 1.0.0 (3)。全部验证详情及哈希已保存。

## 2026-11-02 — 首次安装准备与人工界面操作

重新核对 MyFirstApp 1.0.0 (3) IPA，校验通过。未检测到 Apple Mobile Device/Bonjour 服务或可识别的 iPhone。
检测到现有 Store 版 iCloud 15.10.39.0，未卸载。已从 Apple 官网下载 iTunes64Setup.exe，Authenticode 有效、签名者 Apple Inc.；安装尚未确认完成。
用户同意运行 Sideloadly 安装器后，屏幕控制被 Escape 中止，不能认定安装已完成。
用户明确要求今后所有电脑屏幕操作由本人完成；代理仅提供步骤，并执行后台文件、日志与连接检查。此规则已写入 AGENTS.md。

## 2026-11-02 — USB 识别故障排查

用户安装软件并 USB 连接后，两应用仍无设备。后台证实 Apple iPhone 已枚举，Apple 服务运行，但当前绑定微软 MTP 驱动；用户已完成信任。
新增只读 diagnose-device.ps1，记录排查证据到 TROUBLESHOOTING.md。驱动修复及真实安装尚未完成，不把 USB 枚举记为安装通过。
Windows Update 只读扫描找到待安装 Apple USBDevice 538.0.0.0 和 552.0.0.0；告知用户通过更新界面安装，尚未执行驱动安装。

用户要求其他更新方式。已从微软官方更新目录下载并解包 AMD64/x64 538.0.0.0，核对实际硬件 ID 及有效 Microsoft WHCP 目录签名。
目录查证发现 552 包为 ARM64，修正此前“扫描项都适用”的表述；新增 APPLE_USB_DRIVER.md，提供设备管理器本地安装路径，尚待用户执行安装及复测。

2026-11-02 20:22：用户安装驱动后提供两软件识别手机截图；后台证实 Apple USB 复合设备及通信接口均绑定 538.0.0.0，USB 识别故障修复通过。
重新校验 MyFirstApp 1.0.0 (3) IPA 通过，进入人工签名安装步骤；未声称 App 已安装或续签通过。

后续登录出现 -22406；用户等待至少 10 分钟仍失败并确认密码正确。已核对 Store iCloud 状态与官网 Anisette 指引，原因未定；下一步确认实际认证模式，不把等待或密码核对当作已修复。

设置截图确认 v0.72 当前使用 Auto。依据官方 Windows Fake Anisette 支持说明，建议用户手动选择 Fake Anisette 进行一次对比测试；结果尚待反馈，其他签名设置保持不变。

随后用户反馈进入 Apple 双重认证，完成验证码后提供 Sideloadly Done / 100% 截图，安装工具报告成功。
最终成功截图中的签名账号与早先失败截图不同（不记录邮箱）；因此不能单独归因于 Fake Anisette 或等待时间，也不能认定原失败账号已修复。
手机首次启动、持久化、覆盖升级和自动续签尚需独立验证。后续更新必须沿用本次成功安装使用的 Apple ID 和有效 Bundle ID。

用户按提示开启开发者模式后，明确确认 MyFirstApp 已成功打开，版本为 1.0.0 (3)。首次 USB 签名安装及真机启动验收通过（依据安装完成截图与用户反馈）。
后续仍需检查计数/便签持久化、Wi-Fi 同步、Daemon 登记与自然后台续签，未将这些环节记为通过。

用户完成计数/便签输入、划掉 App 并重开的检查，确认数据保留；当前版本持久化测试通过。开始准备 Wi-Fi 同步和 Daemon 自动续签配置，尚未声称续签成功。

用户拔线后无线设备不可见；后台检查发现 Bonjour 缺失，当前 iTunes 安装包不含该组件。已下载核签 Apple 官方独立 Bonjour 包，并只提取 Bonjour64.msi 供用户操作；未执行安装或修改网络配置，尚待无线复测。

Bonjour 安装后确认服务运行但用户仍反馈不见设备；手机/电脑同为 192.168.1.0/24，收到手机 Apple 无线服务 mDNS 报文且 TCP 62078 可达。
增加只读 diagnose-wifi.py 并执行实网探测，省略服务实例中的设备标识。检查时 iTunes/Sideloadly 主程序未运行，要求用户重新打开后分别核对；无线 UI 和刷新仍未通过。

用户重新打开两主程序后仍无无线设备。新增原生 Bonjour API 和本地 usbmux 只读检查：系统/iTunes 两版 Bonjour DLL 均发现服务成功，而 Apple 服务 ListDevices 返回空。
Apple 设备服务一直从 Bonjour 安装前运行；下一步请求用户手动重启该服务后复测，未更改网络/防火墙或配对记录。

服务重启后台核实生效但未解决。新增独立 pymobiledevice3 11.49.2 环境和 diagnose-pairing.py，USB 既有信任验证通过、无线同步开关 true。
发送一次无线服务重新发布通知后仍不见设备；显式使用本机既有信任记录的直接 Wi-Fi 认证/读取状态成功，Apple 服务自动枚举仍空。
证据与边界写入 WIFI_DIAGNOSIS.md；未创建新配对，未开启无线调试，未保存或提交密钥，后续让用户完整重启电脑再复测。

用户完整重启 Windows 后仍无无线设备；后台确认新开机时间。新增原生 Bonjour 完整解析检查，发现地址解析正常，公告 MAC 与配对保存 MAC 规范化后不一致。
准备让用户针对家庭 SSID 临时关闭私有 Wi-Fi 地址进行可恢复测试；尚未操作或验证，不将其记为稳定方案。

用户完成私有地址关闭测试，手机新 IP 为 192.168.1.148，仍未解决。复测已有匹配配对 MAC 的广播、无线认证通过，但自动列表空；明确将该测试记录为未解决，结束后恢复原隐私设置。
正在核对独立 Bonjour 3.1 组件，作为服务/客户端版本兼容性试验；未替换 iTunes 或手机驱动，不宣称该版本差异已证实为原因。

Apple secure 下载旧包 EOF/超时，改用 Apple 官方 appldnld 同路径并断点续传，完整 200998888 字节原包核签 Valid。
仅提取 Bonjour64.msi，确认 Bonjour 3.1.0.1 / Apple 签名 Valid；新增 BONJOUR_COMPONENT.md，交由用户单独升级该服务并复测。未执行安装，未运行旧 iTunes 安装器。

后续后台确认用户已安装 Bonjour 3.1.0.1，服务运行、路径为 Program Files/Bonjour。用户遇到 Sideloadly 更新元数据 TLS 超时；本机 curl 同 URL 返回 HTTP 200，暂不能认定持续网络故障或与无线识别问题同因。

更新检查仍失败后做连接对比：显式代理与 IPv4 直连可用，普通双栈直连超时；Codex 的代理环境与 Explorer 常规启动环境有差异。
新增 Start-Sideloadly-Proxy.cmd，仅给本次子进程配置已验证代理和局域网 bypass；未全局更改代理或 TLS。用户自行启动后验证，尚未声称解决更新检查或无线枚举问题。

用户确认代理启动器可打开 Sideloadly，启动更新超时路径恢复；仍无无线设备。Bonjour 3.1.0.1 及 Apple 服务运行，后台自动设备列表仍空，故 Bonjour 升级也未解决无线问题。
下一步使用官方支持的 Sideloadly USB 重新配对入口，先由用户通过工具提示确认链条按钮含义，再人工操作并记录结果；尚未执行，不标为修复。

用户确认 Re-Pair 提示并完成修复，截图显示 Pairing repaired，拔线仍不见设备，故原生重新配对未解决。
检查系统事件确认 Bonjour 3.1 于 21:51:32 启动，AMDS 仍是 21:50:11 的进程；准备让用户在新版 Bonjour 就绪后重新加载 AMDS，并后台核对时间与实际枚举，不保证成功。
紧接着核对 AMDS 已有至 Bonjour 的本机 TCP 连接，因此不以该时序要求用户继续重复重启。无线故障未解决，下一步优先确认 Daemon 登记及 USB 实际刷新；未宣称自动续签已可靠。

用户提供托盘菜单截图：Daemon 已勾选开机启动，Current Installs 包含 MyFirstApp，设备为 USB 在线，签名剩余显示 6 天。
确认自动刷新登记存在，准备通过 Refresh All Manually 做一次 USB 刷新验收；尚未执行，不将其等同于自然自动续签已验证。

用户随后执行 Refresh All Manually，确认出现成功提示且 App 数据保留。USB 手动刷新验收通过，可作为当前已验证的续签恢复路径。
无线自动登记仍未解决，开机自启动的实际行为、临近到期自动刷新、精确有效期前移和跨原到期日运行仍未验证；不把手动刷新成功写为无人值守自动续签成功。
