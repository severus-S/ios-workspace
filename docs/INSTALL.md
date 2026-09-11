# Gray-IME 试用版

支持 Windows 10/11 x64，包含 64 位与 32 位应用使用的 TSF 组件。

双击 `install.cmd`，在 Windows 权限提示中允许注册输入法。安装完成后，用 `Win+空格` 选择 Gray-IME。程序目录位于 `C:\Program Files\Gray-IME\0.1.1`，默认输入法保持不变。程序未签名，这是本地试用构建。

升级成功后会将同一安装目录下、占用当前用户管道的旧版辅助进程切换为新版本，避免新设置页连到旧后台。设置窗口仍可保留；此前加载失败的页面重新进入后会重试读取。

基础输入使用雾凇全拼。空格选择第一项，数字键选择候选；箭头移动或翻页后，本次候选顺序冻结。模型建议从第二位开始更新，本地首选保留。

包内另含萌娘百科、中文维基百科和中英文 AI 术语补充词库，两套中文方案共用；首次部署需要编译这些词表。独立来源开关和输入示例见源码文档 `docs/LEXICONS.md`，安装包中也附有“词库说明.md”。

开始菜单的“Gray-IME 设置”可以填写 API URL、密钥、模型和请求参数。支持从服务器获取模型列表，也可以手动填写模型名称。密钥通过 Windows DPAPI 按当前用户加密保存。基础地址或完整 `/chat/completions` 地址使用 Chat Completions；填写完整 `/responses` 地址则使用 Responses API，两种协议均支持流式建议。地址前缀和查询参数保留，模型列表地址也可单独填写。启用在线预测会发送当前拼音、候选与当前输入框提供的正文，包括原有和粘贴的文本；当前版本不截屏，也不读取其他窗口。

Responses 请求使用 `instructions`、`input` 和 `max_output_tokens`，设置中的思考强度转换为 `reasoning.effort`；“关闭思考”转换为 `none`，是否支持取决于所选模型。高级参数可以直接填写 Responses 原生字段。默认发送 `store: false`，不串联服务端对话。接口适配依据 [OpenAI 官方迁移说明](https://developers.openai.com/api/docs/guides/migrate-to-responses)。

读取模型列表时会携带填写或已保存的 API Key。如果 `/models` 未返回有效列表，会再尝试同一服务的 `/v1/models`；手动填写的 `/model` 同样可尝试 `/v1/model`。两次尝试共用十秒截止时间，保留路径前缀和查询参数，已有 `/v1` 不重复添加。

预测接口遇到 404/405 时也会尝试补充 `/v1`，Chat Completions 和 Responses 均支持。成功路径在当前配置对应的客户端中复用；其他生成错误不通过重复提交来重试。

在线预测和万象语法增强默认均关闭。选择本地增强页的下载按钮才会下载约 420 MB 的万象 LTS 简体语法模型，下载验证成功后可以启用并保存。该模型独立运行，无需在线 API；本版仍使用雾凇词库。关闭增强后恢复普通雾凇方案。初次部署词库可能需要稍等片刻。

生成设置中的“触发停顿”默认为 600 ms，持续打字会重新计时；“最小发送间隔”独立控制发送频率，默认 1000 ms。全局最多一个预测请求在途，继续输入时合并最新状态，不逐键取消重发。模型输出中的完整行成为候选，未完成的一行只显示生成预览。允许相邻字母纠错时，本地首选仍保持不变；纠错候选带有单独标记。“查看预测诊断”打开本地状态文件，其中包含错误和拒绝原因，不记录输入正文或密钥。

“文字语境”控制输入框正文的总长度，默认 1000 字，可设 0–4096 字；0 表示主动关闭正文上下文。短输入框保留全部可读取文本，长输入框优先保留光标前 75%、后 25%，一侧不足时补给另一侧。正在组合的拼音单独传递，不重复充当正文。有后文时，请求明确说明待转换输入在前后文之间；无后文时省略后文和位置说明。

文本由 Windows TSF 的只读编辑接口提供。如果当前应用不公开文本、拒绝读取或属于受保护输入范围，该次 AI 请求暂停，本地输入继续可用；诊断会记录原因。不同应用对 TSF 的实现有差异，不能承诺所有程序都提供整个编辑框。升级涉及 TSF DLL 时，已打开的程序可能仍持有旧组件，新启动的应用会使用新版本。

“候选与外观”页可以设置每页 1–10 个候选、候选 / 编号 / 注释字号、字体、横竖排列，以及常规和深色模式配色。配色列表读取安装包与个人目录中的现有皮肤；不会改变未编辑的自定义布局。点击“保存并应用”后自动重新部署，候选窗会短暂刷新。原来的配置文件方式继续有效，个人目录中的 `default.custom.yaml` 管理 `menu/page_size`，`weasel.custom.yaml` 管理字体、配色和布局。

个人设置、学习词库和可选模型保存在 `%APPDATA%\Gray-IME`。卸载可以使用 Windows 的“已安装的应用”，也可以执行 `install.cmd -Uninstall`；卸载会保留个人目录。屏幕语境和真实在线模型效果尚未包含在本版验证范围内。

## 微软拼音导入

在 PowerShell 中运行，替换导出文件的实际路径：

```powershell
$grayDirectory = "$env:ProgramFiles\Gray-IME\0.1.1"
& "$grayDirectory\gray-dict.exe" import 'C:\导出\ChsPinyinUDL.dat' 'C:\导出\UserDefinedPhrase.dat' 'C:\导出\custom_dictionary.txt'
Start-Process -FilePath "$grayDirectory\GrayIMEDeployer.exe" -ArgumentList '/deploy' -WindowStyle Hidden -Wait
& "$grayDirectory\gray-dict.exe" list
```

可以只提供已有的文件。DAT 自学习词保留拼音，自定义短语保留编码和候选位置。纯文本中已经被 DAT 覆盖的词标记为已覆盖，其余没有编码的行只保存为参考，不猜测编码。原始词频保留为未知，不将短语候选位置当作使用频次。

每次导入返回 `ms-...` 批次编号。源文件副本和转换明细在个人目录的 `imports` 下；生成的词典属于本地个人数据。基础词典通过 `gray_ime` 加载自学习补充词，用户学习继续使用原来的 `rime_ice` 数据库，自定义短语使用独立的固定词表。

撤销时使用查询得到的实际编号，再重新部署：

```powershell
& "$grayDirectory\gray-dict.exe" undo 'ms-实际批次编号'
Start-Process -FilePath "$grayDirectory\GrayIMEDeployer.exe" -ArgumentList '/deploy' -WindowStyle Hidden -Wait
```

撤销按其他有效批次重新生成词表，保留其他来源的共同词条、源文件和 Rime 后续学习。工具检测到生成文件被手动修改时会停止，避免覆盖手动内容。
