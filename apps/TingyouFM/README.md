# 播客

原生 SwiftUI 听书客户端，工程与 target 均为 `TingyouFM`。版本 1.3.2 (8)，Bundle ID 为 `com.personal.tingyoufm`，仅面向 iOS 27.0 及以上的 iPhone。

- `Sources/App/` 管理标签页、外观和播放器入口。
- `Sources/Models/` 将喜马拉雅网页数据映射为原生专辑和章节。
- `Sources/Services/` 管理网络、章节缓存、后台音频和本机资料库。每次切集按喜马拉雅声音 ID 请求播放地址。地址只留在播放会话中，失败时最多自动换一次地址。
- `Sources/Views/` 包含发现、分类、搜索、资料库、专辑详情和播放界面。
- `Resources/` 包含紫调 AppIcon 和深色启动背景。首次启动由 SwiftUI 默认深色，Info.plist 的 `Automatic` 保留「跟随系统」所需的外观变化通知。

## 喜马拉雅账号

「账号」支持喜马拉雅 App 扫码确认，也保留网页登录入口；两种方式都只用于取得同一份登录会话，凭据经网站验证后保存在本机钥匙串。播放只有一套音源：登录会话 + 声音 ID 调 `mobile-playpage/track/v3/baseInfo`（`xm-sign`、`device=www2`、`trackQualityLevel=1`、网页 XHR 头），由平台按账号权限返回地址，再用插件的加密地址解码还原；未获授权或未登录时直接显示原因，不再回退到其他播放接口。播放一律使用 HTTPS。搜索、分类和章节仍走原生网页接口，章节遇到 407 时改用移动端分页目录；公开 RSS 目录与网页播放接口已移除。旧资料文件保留，新音源单独记录收藏与进度。

## 构建

`python scripts/project.py TingyouFM` 重新生成工程。现有 GitHub Actions 的 `Build unsigned iOS IPA` 使用标准 `xcode-27` runner，读取 `apps/TingyouFM/app.json`。手动运行时将 `app` 设为 `TingyouFM`，脚本按 target 构建并沿用现有 IPA 校验与 Artifact 上传。运行需选用已包含本项目的 GitHub ref，并按工作区流程核对额度。

1.1.0 默认打开资料库，首次选中「发现」时发起榜单请求。冷启动时如果当前为蓝牙音频输出且已有收听记录，继续播上次的内容。此功能可在设置中关闭。片头和片尾秒数在「设置 → 自动跳过」分别设定，初始均为关闭。

在「设置 → iCloud 同步」打开系统文件选择器。从「浏览 → iCloud Drive」点进要同步的子文件夹，点右上角「打开」。回到设置后可查看文件夹名称和同步结果。每台设备选择同一文件夹，应用同步收藏、收听进度及对应的删除记录。目录权限保存在本机，无需向应用输入 Apple ID，也无需额外 iCloud 签名权限。搜索历史和设备播放设置继续保存在本机。
