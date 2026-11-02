# Bonjour 服务组件兼容性测试

2026-11-02：已安装的 Apple 独立 Bonjour Print Services 提取件为 Bonjour 2.0.2.0；iTunes 12.13.12.3 自带 dnssd.dll 为 3.1.0.2。
两版本基础发现 API 已实测成功，不代表所有 Apple 设备服务调用路径都已验证；版本差异尚未证明是无线自动枚举失败原因。

## 已准备的测试组件

- 仅准备升级 Bonjour 服务为 3.1.0.1，不降级 iTunes 或 Apple Mobile Device Support。
- Apple 官方来源页：https://support.apple.com/en-us/106372 （Windows 64 位 iTunes 12.10.11 原版包）。
- 官网链接 secure-appldnld.apple.com 同路径下载在本机发生 EOF/超时；切到 Apple 官方 appldnld.apple.com 同路径，断点续传后获得完整 200998888 字节安装包，Authenticode Valid / Apple Inc.。
- 下载 URL：https://appldnld.apple.com/itunes12/001-80053-20210422-E8A3B28C-A3B2-11EB-BE07-CE1B67FC6302/iTunes64Setup.exe
- 仅从包中解出 Bonjour64.msi，已核对 ProductName=Bonjour、ProductVersion=3.1.0.1、Authenticode Valid / Apple Inc.。
- 用户应运行的文件：`D:\CodexWorking\iOS\.tools\apple-packages\bonjour-itunes\Bonjour64.msi`。
- 不运行整个旧 iTunes 安装器。该 MSI 尚未执行，不将其写为已修复或已验证兼容。

## 用户操作和复测

1. 私有 Wi-Fi 地址关闭测试已失败，可恢复家庭 SSID 的原设置。
2. 退出 iTunes/Sideloadly，运行上述单独 Bonjour64.msi。遇到旧版本冲突或要求卸载时先记录提示，不批量卸载 Apple 软件。
3. 安装后在 Windows“服务”中重新启动 Apple Mobile Device Service，让其重连 Bonjour；再打开 iTunes 和 Sideloadly。
4. 手机保持同一家庭 Wi-Fi、亮屏、拔线，等待 30 秒查看设备。
5. 后台核对 Bonjour 实际版本、服务状态与 `python scripts/diagnose-usbmux.py`；两应用可见后仍需真实刷新才能确认 Wi-Fi 续签路径。

这是有限范围兼容性试验，不保证修复。当前可靠完成的仍是 USB 签名安装、启动和持久化；无线自动枚举及自然续签未通过。

后续实测已确认：Bonjour 注册版本为 3.1.0.1，服务 Running，mDNSResponder.exe 位于 Program Files/Bonjour。组件升级完成；无线识别是否改善仍需单独复测。Sideloadly 启动更新检查 TLS 超时与组件安装结果应区分。
