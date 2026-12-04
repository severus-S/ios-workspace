# 播客

原生 SwiftUI 听书客户端，工程与 target 均为 `TingyouFM`。版本 1.0.0 (1)，Bundle ID 为 `com.personal.tingyoufm`，仅面向 iOS 27.0 及以上的 iPhone。

- `Sources/App/` 管理标签页、外观和播放器入口。
- `Sources/Models/` 对应听友接口的目录数据。专辑简介分别来自榜单的 `intro`、搜索的 `description` 和详情的 `synopsis`。
- `Sources/Services/` 管理网络、章节缓存、后台音频和本机资料库。每次切集用字符串 `album_id` 和章节 `index` 请求播放地址。地址只留在播放会话中，失败时最多自动换一次地址。
- `Sources/Views/` 包含发现、分类、搜索、资料库、专辑详情和播放界面。
- `Resources/` 包含紫调 AppIcon 和深色启动背景。首次启动由 SwiftUI 默认深色，Info.plist 的 `Automatic` 保留「跟随系统」所需的外观变化通知。

## 构建

`python scripts/project.py TingyouFM` 重新生成工程。现有 GitHub Actions 的 `Build unsigned iOS IPA` 使用标准 `xcode-27` runner，读取 `apps/TingyouFM/app.json`。手动运行时将 `app` 设为 `TingyouFM`，脚本按 target 构建并沿用现有 IPA 校验与 Artifact 上传。运行需选用已包含本项目的 GitHub ref，并按工作区流程核对额度。

目前完成接口实测和 Windows 静态核对。Xcode 编译、IPA 检验、设备签名安装与真机交互仍待验证。详见 [工作区验证记录](../../docs/VALIDATION.md)。
