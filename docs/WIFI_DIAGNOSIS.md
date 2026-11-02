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

## 可复用命令

```powershell
pwsh -File scripts/diagnose-device.ps1
python scripts/diagnose-wifi.py --local-ip 192.168.1.207
python scripts/diagnose-bonjour.py
python scripts/diagnose-bonjour.py --dll 'C:/Program Files/iTunes/dnssd.dll'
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

让用户保存工作后完整重启 Windows，重新加载所有 Apple/Bonjour 组件。重启后 USB 确认同步选项仍在，再拔线复测；尚未执行这一轮，不承诺能修复。
若仍失败，保留 USB 签名/续签恢复路径，继续调查 Apple 软件自动登记，不以临时直连诊断冒充 Sideloadly 无线安装能力。

技术来源：
- https://github.com/doronz88/pymobiledevice3/blob/master/docs/guides/troubleshooting.md （广播重新发布、设备开关与主机枚举的区分）
- https://github.com/apple-oss-distributions/mDNSResponder/blob/main/mDNSShared/dns_sd.h （Bonjour API）
- https://github.com/libimobiledevice/libusbmuxd/blob/master/src/libusbmuxd.c （只读 ListDevices 协议）
- https://support.apple.com/en-ie/102347 （Apple 服务重启与电脑重启排错）
