# Apple USB 驱动独立安装

2026-11-02：用户不希望通过 Windows 更新设置页面操作。使用微软官方目录的独立 CAB 包，安装界面仍由用户操作。

## 已核对和准备

- 本机实际 OSArchitecture 为 X64。
- 当前手机 USB 硬件 ID（省略序列号）：`USB\VID_05AC&PID_12A8`；绑定 wpdmtp.inf。
- 选用 AMD64/x64 Apple USBDevice 538.0.0.0，官方详情：https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=0bc332b5-0655-4d9f-94a2-c338e31ea4b7
- 官方详情和 AppleUsb.inf 均包含当前硬件 ID。
- CAB 来源：https://catalog.s.download.windowsupdate.com/d/msdownload/update/driver/drvs/2023/10/5fb262ea-d52d-46a7-9361-f3260ba57a1a_3e8075a4dded0a795131f82285e2f1a06525ebc2.cab
- 下载位置：`.tools/apple-usb/apple-usb-538-x64.cab`；已用 expand.exe 解包至 `.tools/apple-usb/538-x64/`。
- CAB SHA256：`8ae3b3001e3733f24ef0178f149c6534f94e57d16e8a0d75647ab979e03151ca`。
- appleusb.cat Authenticode 为 Valid，签名者 Microsoft Windows Hardware Compatibility Publisher。
- 解包目录有 AppleUsb.inf、appleusb.cat、两个 sys 和一个 dll；保留完整目录，不单独复制 INF。
- 之前 Windows Update 扫描列出的 552.0.0.0，在目录中查到的是 ARM64 包，不能因版本高就手工选择。此前把扫描返回项统称为适用不够准确，离线安装必须单独核对架构与硬件 ID。

## 用户操作

1. 保持 iPhone 解锁并插线。手动打开“设备管理器”。
2. 找到“便携设备”下的 Apple iPhone，右键 → 更新驱动程序。
3. 选择“浏览我的电脑以查找驱动程序”，填写 `D:\CodexWorking\iOS\.tools\apple-usb\538-x64`，勾选包括子文件夹，下一步。
4. 按系统提示完成；若提示驱动不适用、已有最佳驱动或其他错误，记录文字后继续排查，不禁用驱动签名、不选择不匹配硬件的型号。
5. 如要求重启则重启；重新插线并打开 iTunes/Sideloadly。
6. 运行 `pwsh -File scripts/diagnose-device.ps1`，核对实际驱动及两个软件设备列表。

## 用户安装后的实测结果

2026-11-02 20:22（Asia/Singapore）：用户按本地驱动方式安装后，提供截图确认 iTunes 和 Sideloadly 均显示手机。
后台复查 Apple Mobile Device USB Composite Device 与 Apple Mobile Device USB Device 均绑定 Apple 538.0.0.0（oem8.inf），状态 OK、问题码 0；Apple 服务运行。
MTP 子接口仍使用微软 wpdmtp.inf，这是复合设备中的独立接口，不再是之前仅出现 MTP 的状态。
另有 AppleUSBEthernet 子接口代码 28；当前 USB 设备管理已恢复，本流程不使用 USB 网络共享，未为它额外安装驱动。
结论：本机 USB 识别故障已解决；App 签名/安装/运行和 Wi-Fi 续签仍需单独验收。
