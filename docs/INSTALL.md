# Gray-IME 试用版

支持 Windows 10/11 x64，包含 64 位与 32 位应用使用的 TSF 组件。

双击 `install.cmd`，在 Windows 权限提示中允许注册输入法。安装完成后，用 `Win+空格` 选择 Gray-IME。程序目录位于 `C:\Program Files\Gray-IME\0.1.0`，默认输入法保持不变。程序未签名，这是本地试用构建。

基础输入使用雾凇全拼。空格选择第一项，数字键选择候选；箭头移动或翻页后，本次候选顺序冻结。模型建议从第二位开始更新，本地首选保留。

开始菜单的“Gray-IME 设置”可以填写 API URL、密钥、模型和请求参数。支持从服务器获取模型列表，也可以手动填写模型名称。密钥通过 Windows DPAPI 按当前用户加密保存。基础地址或完整 `/chat/completions` 地址使用 Chat Completions；填写完整 `/responses` 地址则使用 Responses API，两种协议均支持流式建议。地址前缀和查询参数保留，模型列表地址也可单独填写。启用在线预测会发送当前拼音、候选及本次输入会话中由 Gray-IME 上屏的文字；当前版本不截屏、不读取其他窗口内容。

Responses 请求使用 `instructions`、`input` 和 `max_output_tokens`，设置中的思考强度转换为 `reasoning.effort`；“关闭思考”转换为 `none`，是否支持取决于所选模型。高级参数可以直接填写 Responses 原生字段。默认发送 `store: false`，不串联服务端对话。接口适配依据 [OpenAI 官方迁移说明](https://developers.openai.com/api/docs/guides/migrate-to-responses)。

读取模型列表时会携带填写或已保存的 API Key。如果 `/models` 未返回有效列表，会再尝试同一服务的 `/v1/models`；手动填写的 `/model` 同样可尝试 `/v1/model`。两次尝试共用十秒截止时间，保留路径前缀和查询参数，已有 `/v1` 不重复添加。

预测接口遇到 404/405 时也会尝试补充 `/v1`，Chat Completions 和 Responses 均支持。成功路径在当前配置对应的客户端中复用；其他生成错误不通过重复提交来重试。

在线预测和万象语法增强默认均关闭。选择本地增强页的下载按钮才会下载约 420 MB 的万象 LTS 简体语法模型，下载验证成功后可以启用并保存。该模型独立运行，无需在线 API；本版仍使用雾凇词库。关闭增强后恢复普通雾凇方案。初次部署词库可能需要稍等片刻。

个人设置、学习词库和可选模型保存在 `%APPDATA%\Gray-IME`。卸载可以使用 Windows 的“已安装的应用”，也可以执行 `install.cmd -Uninstall`；卸载会保留个人目录。微软拼音词库迁移、屏幕语境及真实在线模型效果尚未包含在本版验证范围内。
