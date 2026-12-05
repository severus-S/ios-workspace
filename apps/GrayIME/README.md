# Gray-IME for iOS

0.1.2 会显示共享钥匙串的系统错误码。若提示 -34018，安装签名缺少 `group.com.sjx13.ios.grayime` 对应的 App Groups 权限。主应用和键盘扩展必须同时拥有此权限，才能共享配置和 API Key。安装时核对两个签名后的组件及其描述文件。仅有未签名构建产物不能证明安装签名具备权限。

0.1.1 调整了中文键盘布局。候选栏下方采用五列网格，底部左侧的 ABC 与右侧回车跨两行，空格占中间两列，地球仪位于最下方。按键大小由键盘容器的可用宽高和约束共同决定。

简体中文九键键盘，支持 iPhone 和 iOS 17.0 及以上。输入序列先由本地词库解释，候选立即出现。可选在线模型根据当前光标附近的语境重排本地候选，选字后才上屏。

## 使用

1. 安装并打开 Gray-IME。到「设置 → 通用 → 键盘 → 键盘 → 添加新键盘」，启用 Gray-IME。在备忘录等支持第三方键盘的应用里长按地球仪选择它。
2. 例如按 `64426` 可选「你好」，按 `94664486` 可选「中国」。候选可横滑，点数字序列可按拼音筛选。按 1 打开数字和符号页，0 和底部空格用于输入空格。中文组正在等待选字时，空格和回车会保留组字，直接点候选即可提交。用删除键撤销一个数字。
3. 需要在线排序时输入自有 Base URL、模型和 API Key，保存设置。Base URL 接受 HTTPS 根地址、带版本路径的地址，以及完整的 `/chat/completions` 地址。无需认证的本机服务可留空 API Key。手机上的 `localhost` 指向手机本机，运行在电脑上的模型应使用手机可达的 HTTPS 地址。
4. 可显式执行「测试 API」。它发送固定示例，可能消耗用户服务额度。要启用上下文排序，同时打开「AI 候选排序」「允许发送光标前后文字」，并在系统键盘设置中允许完全访问。

首次安装及远程编译见 [签名与安装](#签名与安装)。测试用例与证据见 [测试报告](TEST_REPORT.md)。词库许可和源码见 [第三方许可](THIRD_PARTY.md)。

## 工程与数据

`GrayIME.xcodeproj` 包含 SwiftUI 主 App 和 UIKit Keyboard Extension。主 App 和扩展通过 App Groups 共享配置，通过同一 App Group 的钥匙串访问组共享 API Key。键盘保留独立的离线资源，完全访问关闭时仍可输入。

本地引擎采用雾凇拼音 `t9` 方案的标准数字映射，使用 8105 字表和带拼音的基础词条。构建时生成只读数字索引，查询用内存映射、二分查找和词频排序，支持精确读音、多字词、末音节前缀与短词组合。它没有嵌入 librime，也没有使用 librime Lua、个性学习、全量词库或所有模糊音变体。

Windows Gray-IME 使用 Windows TSF/Weasel、Rime 和流式模型候选。本项目复用本地优先与过期响应校验的思路。Hamster 通过 librime 接候选，并让九键前端配合雾凇 `t9` schema 的数字映射。目前采用轻量索引以减少键盘扩展运行时依赖和首启部署。请求默认送 40 个候选，以严格 JSON 全排列校验。网络超时、无效回复、切换输入框或快速重输时，本地候选继续有效。

开启「允许发送光标前后文字」后，请求最多附带前 80 字和后 20 字，长度可调。关闭后上下文字段为空。限制通过系统 `UITextDocumentProxy` 读取附近文字。API 结果只调整候选顺序。候选结果在键盘内存中缓存，离开键盘时释放。隐私详情也能从主应用查看。

- [Gray-IME Windows](https://github.com/Komeiji-Shiki/Gray-IME)
- [Hamster iOS](https://github.com/imfuxiao/Hamster)
- [雾凇拼音九键方案](https://github.com/iDvel/rime-ice/blob/88bf44d41b4f33ed2578b896e9d9606b572f7592/t9.schema.yaml)
- [Apple 自定义键盘](https://developer.apple.com/documentation/uikit/creating-a-custom-keyboard)
- [Apple 完全访问](https://developer.apple.com/documentation/uikit/configuring-open-access-for-a-custom-keyboard)
- [Apple 共享钥匙串](https://developer.apple.com/documentation/xcode/configuring-keychain-sharing)

## 签名与安装

### 有 Xcode 的 Mac

1. 打开 `GrayIME.xcodeproj`。在两个 target 的「Signing & Capabilities」选择同一可为 App Groups 签名的 Team。Apple Developer 账号为两个显式 Bundle ID 开启同一个 App Group。
2. Host Bundle ID 为 `com.sjx13.ios.grayime`，扩展为 `com.sjx13.ios.grayime.keyboard`。共享 App Group 为 `group.com.sjx13.ios.grayime`。钥匙串直接使用同一个 App Group 作为访问组。若你不能注册这些 ID，统一替换工程配置、签名文件和 `SharedStorage.swift`，保留宿主与扩展的 ID 前缀关系。
3. 选择 **GrayIME** scheme 和已连接且已开启开发者模式的 iPhone，再 Run。两个 target 必须签名一致，签名后核对二者持有相同的 App Group 权限。普通 Personal Team 账号的 App Groups 能力受限，以 Xcode 和描述文件检查结果为准。
4. 按「使用」的方法启用键盘。API 测试能通时仍需在另一个输入框中验证扩展读取设置和系统完全访问权限。

### 通过本项目 Actions 产物

现有 `build-ios.yml` 可构建 arm64 Host 与内嵌的 `.appex`。下载得到的是 unsigned IPA，需分别正确签名宿主和扩展才能安装。若签名器自动移除扩展或 App Groups 权限，完整输入法功能无法验收。用支持扩展签名及正确描述文件的方式安装，优先从 Xcode 直接部署。

签名、安装和续签的状态需要设备证据确认。macOS 可用 `codesign -d --entitlements :- 路径` 检查已签名的 App 和其 `PlugIns/GrayIMEKeyboard.appex`，再用 `security cms -D -i embedded.mobileprovision` 检查双方描述文件。账号无需把密钥交给构建环境。

- [Apple 支持的 iOS 签名能力](https://developer.apple.com/help/account/reference/supported-capabilities-ios)
- [Apple 添加或更改 iPhone 键盘](https://support.apple.com/zh-cn/guide/iphone/-iph73b71eb/ios)

## 本地重现

在工作区根目录运行 `python scripts/project.py GrayIME` 可重建工程，`python scripts/selftest.py` 可检查工作区惯例。macOS 可执行 `swift test --package-path apps/GrayIME`。重建词库时解压归档，再运行：

```powershell
python apps/GrayIME/Tools/build_lexicon.py 路径/rime-ice-88bf44d apps/GrayIME/Keyboard/Resources/T9.graylex
```
