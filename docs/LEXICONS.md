# 补充词库

雾凇拼音和万象语法方案共用以下公开补充词库。它们在本地参与候选和原生学习，无需调用在线模型。

| 内容 | 固定版本 | 有效词条与读音组合 |
| --- | --- | ---: |
| [萌娘百科](https://github.com/outloudvi/mw2fcitx/releases/tag/20260812) | 2026-08-12 | 129,096 |
| [中文维基百科](https://github.com/felixonmars/fcitx5-pinyin-zhwiki/releases/tag/0.3.0) | 数据文件 zhwiki-20260416 | 1,673,007 |
| Gray-IME 中文 AI 术语 | 2026-09-11 | 127 |
| Gray-IME 英文 AI 名称与缩写 | 2026-09-11 | 71 |

以上是各补充表的行数，包含与基础词库和其他来源重叠的词，不代表独立新增词数。维基百科原文件有两行空编码，生成时移除；其余拼音和已有词频保持原样。萌娘百科保留全部有效行。上游百科的自动注音可能存在多音字错误，可以在个人词表中补充正确读音。

中文补充依次位于雾凇基础表、微软导入个人表之后，重复词与读音优先使用前面的词频。原生学习仍使用 `rime_ice` 用户数据库，自定义短语继续使用独立的 `gray_user_phrases`。英文补充通过原来的 `melt_eng` 翻译器加载，不增加新的选词或按键处理逻辑。

输入示例：`zangsongdefulilian` → 葬送的芙莉莲，`feijiaohuanjihe` → 非交换几何，`moxingshangxiawenxieyi` → 模型上下文协议，`jiansuozengqiangshengcheng` → 检索增强生成，`deepseek` → DeepSeek，`vllm` → vLLM。中文沿用方案已有的全拼与简拼规则。

## 按需调整

程序数据目录为 `C:\Program Files\Gray-IME\0.1.1\data`，个人目录为 `%APPDATA%\Gray-IME`。要关闭某一中文来源，将程序目录中的 `gray_ime.dict.yaml` 复制到个人目录，在副本的 `import_tables` 中移除对应的 `moegirl`、`zhwiki` 或 `gray_llm`，保留基础表和 `gray_user_words`。个人副本会在升级时保留；以后安装包增加来源时，需要同步调整这个个人副本。各表直接挂在主词典下，不使用嵌套的 `import_tables`。

要关闭英文 AI 补充，将程序目录中的 `melt_eng.dict.yaml` 复制到个人目录，从副本的 `import_tables` 中移除 `gray_llm_en`，保留原有两张英文词表。

修改后，在设置界面点击“保存并应用”，或运行：

```powershell
Start-Process -FilePath "$env:ProgramFiles\Gray-IME\0.1.1\GrayIMEDeployer.exe" -ArgumentList '/deploy' -WindowStyle Hidden -Wait
```

## 构建与更新

`rime/lexicons.lock.json` 固定官方发布附件的版本、大小、SHA-256 与数据许可。打包时 `scripts/lexicons.py` 首次下载到 `work/dictionaries`，后续复用并核验原件；输出保留来源与修改说明，实际数量记录在包内的 `data/gray_lexicons.sources.json`。上游大文件不提交到 Git。更新时修改锁定条目，再替换缓存中的对应原件并重新打包。

AI 术语分别维护在 `rime/profiles/gray_llm.dict.yaml` 和 `gray_llm_en.dict.yaml`，词条由本项目整理并明确标注编码。它们是固定词表。在线 LLM 的临时建议继续沿用既有流程，不会自动写入这两份公开词库。

本次使用包内 librime 1.17.0 和独立数据目录验证：雾凇与万象方案分别检查六个补充词及“计算机”“你好”，共 16 项候选查询与提交均通过，示例词全部位于首位。该检查直接调用引擎，不操作用户的键盘或真实在线模型；万象检查未启用另行下载的语法模型。
