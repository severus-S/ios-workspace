# 无线连接诊断实测

日期 2026-11-02。所有电脑/手机界面由用户操作，后台诊断脚本仅按以下范围执行。

| 层次 | 实测结果 | 不能据此推断 |
|---|---|---|
| USB 驱动/安装 | Apple 538 x64 正常，App 1.0.0 (3) 真机启动、持久化通过 | 无线安装/续签 |
| Bonjour 服务 | 运行；系统和 iTunes 的 DNSServiceBrowse 都回调成功 | Apple 自动登记成功 |
| 网络 | 收到手机 _apple-mobdev2 服务记录；TCP 62078 可连接 | 已配对 |
| 无线协议 | TCP 62078 QueryType 正常回答 com.apple.mobile.lockdown | 认证成功 |
| USB 既有配对 | 验证成功，EnableWifiConnections=true、SupportsWifiSyncing=true | 无线设备自动列出 |
| 无线既有配对 | 显式从本机 Apple 服务取得既有记录、只在内存使用后，直接 TCP 认证成功，并读取上述两个 true 状态 | GUI 发现/安装和 Daemon 续签 |
| Apple 自动登记 | 拔线后 ListDevices 持续为空；用户截图两软件均无设备 | 原因已确定或已修复 |

EnableWifiDebugging=false 保持原样：当前目标是同步/侧载，不因该字段为 false 就擅自开启调试能力。

## 已做过但未解决

- 安装官方 Bonjour 2.0.2，签名有效、服务运行；之后两应用仍无无线设备。
- 用户重新启动 Apple Mobile Device Service，后台确认进程时间变化，仍无无线设备。
- 通过有效 USB 信任会话发送一次 com.apple.mobile.lockdown.BonjourServiceChanged 通知，成功发送；用户拔线复测仍不可见。
- 手机无线身份 MAC 比较探测未取得可比较记录（空数组），不能据此判断私有 Wi-Fi 地址不匹配，也没有建议关闭该隐私功能。
- 用户完整重启 Windows（后台确认本次开机时间 21:26:17）后仍失败，不能继续把未重启当成原因。

## 可复用命令

```powershell
pwsh -File scripts/diagnose-device.ps1
python scripts/diagnose-wifi.py --local-ip 192.168.1.207
python scripts/diagnose-bonjour.py
python scripts/diagnose-bonjour.py --dll 'C:/Program Files/iTunes/dnssd.dll'
# 完整 Bonjour 服务解析及 A/AAAA 地址查询，输出省略主机名和设备标识
python scripts/diagnose-bonjour-resolution.py --dll 'C:/Program Files/iTunes/dnssd.dll'
python scripts/diagnose-usbmux.py
# 一次性准备独立诊断环境，不用于 GitHub 构建
python -m venv .tools/ios-diagnostics
.tools/ios-diagnostics/Scripts/python.exe -m pip install pymobiledevice3==11.49.2
# USB 上验证已有信任；autopair=False，不创建新配对
.tools/ios-diagnostics/Scripts/python.exe scripts/diagnose-pairing.py
# 已有设备配对只有一份时，直接测试手机 IPv4 的无线信任
.tools/ios-diagnostics/Scripts/python.exe scripts/diagnose-pairing.py --host 192.168.1.229
# 故障恢复通知，主动执行前说明此项会让手机重新发布无线服务
.tools/ios-diagnostics/Scripts/python.exe scripts/diagnose-pairing.py --reannounce
```

地址是当前实测值，网络变化后重新核对。脚本不打印设备标识、证书、密码或配对私钥；认证使用系统已有信任记录，临时证书由库清理。
`.local/pmd-pairing` 实测无缓存文件；`.tools`/`.local` 均 Git 忽略，不上传认证资料。
TCP 诊断自动获取记录与显式传入记录曾出现不同验证结果，故早先单次 false 不作为无线信任无效的证据；显式复测 true 才是确认结果。

## 当前下一步

完整重启已执行且未解决。新增原生 DNSServiceResolve/GetAddrInfo 实测：解析正常，返回手机 IPv4 及 IPv6 地址，IPv4 和链路本地 IPv6 的 TCP 62078 都可达；另一个非链路本地 IPv6 地址不可达，尚未证明其与故障有因果关系。
使用原生 Bonjour 结果与系统既有配对记录进行只输出布尔值的比较，重复确认：两侧 MAC 格式有效、规范化后仍不一致。此前 pymobiledevice3 空数组只是未取得比较样本，不是相等。
项目源码亦说明私有 Wi-Fi 地址可能使公告 MAC 与配对 WiFiMACAddress 不同；这为主机自动识别问题提供了具体线索，但不是已证实根因。
下一步由用户仅针对受信任的家庭 SSID 临时关闭“私有无线局域网地址”、重新加入并拔线复测。此操作会让该网络看到设备硬件地址、减少该网络上的地址随机化保护；其他网络保持原样，测试失败应恢复原设置。尚未执行，不标记稳定方案。
后续实测：用户关闭后地址变为 192.168.1.148，仍未出现在两应用中。原生诊断同时看到缓存旧广播和与配对 MAC 匹配的新广播；显式无线认证仍 true，usbmux 自动列表仍空。该隐私设置改动没有解决问题，不记录为稳定方案，测试结束应恢复原私有地址设置。
下一项兼容性检查为 Bonjour 服务 2.0.2 与 iTunes 客户端库 3.1 的组合。基础 API 已证实兼容，尚无证据证明版本组合是原因；只考虑核签后独立更新 Bonjour，不降级 iTunes/手机支持组件，不批量改网络配置。
现已从 Apple 原版 64 位安装包提取 Bonjour 3.1.0.1，完整原包和 MSI 的 Apple 签名均 Valid；仅准备、未安装。文件与测试步骤见 BONJOUR_COMPONENT.md，待用户执行，不宣称该版本能解决问题。
后续该组件已安装并运行，仍无无线设备，因此升级 Bonjour 的试验未解决问题。
启动器更新 TLS 超时由进程级代理启动后恢复（用户确认能打开），与无线自动枚举应独立记录。
下一步：官方 changelog v0.23.0 明确提供 USB re-pair 功能；让用户插回 USB、确认主界面链条按钮工具提示是否为 Repair pairing / Wi-Fi 配对修复，再执行其原生流程。该功能当前尚未测试；可能需再次确认电脑信任，不能把它等同于已完成的协议会话验证。
用户随后通过截图确认链条提示为 Re-Pair，并执行后收到 Pairing repaired 提示，但拔线仍不见设备。原生重配试验未解决，不将提示中的 should be available 当作成功证据。
进一步日志确认：Apple Mobile Device Service 进程启动于 21:50:11，Bonjour 3.1 服务在 21:51:32 才完成启动，且有明确 Service started 事件。此前服务重启发生在新版 Bonjour 启动之前。
下一步仅重新加载 Apple Mobile Device Service 并核验其启动晚于 Bonjour，再拔线复测；这是新的版本切换时序验证，不重装软件、不删除配对或 App 数据。
随后同轮检查证实 AMDS 已与 Bonjour 的 127.0.0.1:5354 建立 TCP 连接，不能仅凭进程启动先后判定它没有重连。取消以上追加重启建议；该时序未作为根因。
当前无线故障保留为未解决，不重复更改手机/网络设置。先通过现有 USB 路径核验 Daemon 是否登记 MyFirstApp，并执行一次手动刷新以建立可用恢复方案；USB 刷新尚未验证。
若仍失败，保留 USB 签名/续签恢复路径，继续调查 Apple 软件自动登记，不以临时直连诊断冒充 Sideloadly 无线安装能力。

技术来源：
- https://github.com/doronz88/pymobiledevice3/blob/master/docs/guides/troubleshooting.md （广播重新发布、设备开关与主机枚举的区分）
- https://github.com/apple-oss-distributions/mDNSResponder/blob/main/mDNSShared/dns_sd.h （Bonjour API）
- https://github.com/libimobiledevice/libusbmuxd/blob/master/src/libusbmuxd.c （只读 ListDevices 协议）
- https://support.apple.com/en-ie/102347 （Apple 服务重启与电脑重启排错）
