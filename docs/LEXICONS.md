# 补充词库

雾凇拼音和万象语法方案共用以下公开补充词库。它们在本地参与候选和原生学习，无需调用在线模型。

| 内容 | 固定版本 | 有效词条与读音组合 |
| --- | --- | ---: |
| [萌娘百科](https://github.com/outloudvi/mw2fcitx/releases/tag/20260812) | 2026-08-12 | 129,096 |
| [中文维基百科](https://github.com/felixonmars/fcitx5-pinyin-zhwiki/releases/tag/0.3.0) | 数据文件 zhwiki-20260416 | 1,673,007 |
| Gray-IME 中文 AI 人物与术语 | 2026-09-11 | 265 |
| Gray-IME 英文 AI 名称与缩写 | 2026-09-11 | 142 |

以上是各补充表的行数，包含与基础词库和其他来源重叠的词，不代表独立新增词数。维基百科原文件有两行空编码，生成时移除；其余拼音和已有词频保持原样。萌娘百科保留全部有效行。上游百科的自动注音可能存在多音字错误，可以在个人词表中补充正确读音。

中文补充依次位于雾凇基础表、微软导入个人表之后，重复词与读音优先使用前面的词频。原生学习仍使用 `rime_ice` 用户数据库，自定义短语继续使用独立的 `gray_user_phrases`。英文补充通过原来的 `melt_eng` 翻译器加载，不增加新的选词或按键处理逻辑。

输入示例：`zangsongdefulilian` → 葬送的芙莉莲，`feijiaohuanjihe` → 非交换几何，`moxingshangxiawenxieyi` → 模型上下文协议，`jiansuozengqiangshengcheng` → 检索增强生成，`deepseek` → DeepSeek，`vllm` → vLLM。中文沿用方案已有的全拼与简拼规则。

AI 补充覆盖杨植麟、梁文锋、闫俊杰、姜大昕、唐杰、林俊旸、姚顺雨等人物，以及常见海外人物的中文译名和英文原名。输入 `yangzhilin`、`liangwenfeng`、`yanjunjie`、`linjunyang`、`samaltman` 即可查询；术语包含可验证奖励强化学习、多头潜在注意力、预填充解码分离、智能体记忆等。

## 按需调整

程序数据目录为 `C:\Program Files\Gray-IME\0.1.3\data`，个人目录为 `%APPDATA%\Gray-IME`。要关闭某一中文来源，将程序目录中的 `gray_ime.dict.yaml` 复制到个人目录，在副本的 `import_tables` 中移除对应的 `moegirl`、`zhwiki` 或 `gray_llm`，保留基础表和 `gray_user_words`。个人副本会在升级时保留；以后安装包增加来源时，需要同步调整这个个人副本。各表直接挂在主词典下，不使用嵌套的 `import_tables`。

要关闭英文 AI 补充，将程序目录中的 `melt_eng.dict.yaml` 复制到个人目录，从副本的 `import_tables` 中移除 `gray_llm_en`，保留原有两张英文词表。

修改后，在设置界面点击“保存并应用”，或运行：

```powershell
Start-Process -FilePath "$env:ProgramFiles\Gray-IME\0.1.3\GrayIMEDeployer.exe" -ArgumentList '/deploy' -WindowStyle Hidden -Wait
```

## 构建与更新

`rime/lexicons.lock.json` 固定官方发布附件的版本、大小、SHA-256 与数据许可。打包时 `scripts/lexicons.py` 首次下载到 `work/dictionaries`，后续复用并核验原件；输出保留来源与修改说明，实际数量记录在包内的 `data/gray_lexicons.sources.json`。上游大文件不提交到 Git。更新时修改锁定条目，再替换缓存中的对应原件并重新打包。

AI 术语分别维护在 `rime/profiles/gray_llm.dict.yaml` 和 `gray_llm_en.dict.yaml`，词条由本项目整理并明确标注编码。它们是固定词表。在线 LLM 的临时建议继续沿用既有流程，不会自动写入这两份公开词库。

## 个人词和可撤销学习

微软自学习导入词作为个人词优先参与同一输入范围的候选排序。0.1.3 起，个人词、自定义短语和新学习词统一按实际使用次数排序；其他词使用得更多时，可以超过个人词和自定义短语，次数相同时保留原顺序。候选上的“个人”表示个人导入来源，“常用”表示本地新增的使用记录。微软导出的真实使用次数仍标记为未知，个人词优先不伪装成已经恢复了微软的历史频次。

新客户端在文本成功写入输入框后记录一次学习。新记录保存在个人目录的 `gray_learning.userdb`，原来的 `rime_ice` 学习库仍保留并参与查询。每次上屏有独立编号，删改只撤销对应的一次增量；重复回执或重复撤销不会重复改变计数。AI 临时新词被选中后也可在本地继续召回。

同一活动输入上下文内，可识别的退格、Delete、选中替换、剪切和撤销快捷键会检查实际文本变化；词只改动一部分，也撤销这个词本次的学习。继续在词后输入不会误撤销，应用发送后自动清空不扣减计数。未经过可识别键盘编辑的程序修改或菜单操作不推测为用户删改；切换到其他输入法、关闭应用后不会继续监视文本。

客户端更新需要应用重新加载输入法 DLL。已打开且仍加载旧 DLL 的应用保留原有学习方式，新打开的应用使用上屏回执与删改回退。

## 确认实际生效

选择 Gray-IME，暂时关闭在线辅助后输入 `zangsongdefulilian`、`feijiaohuanjihe` 或 `moxingshangxiawenxieyi`，分别检查“葬送的芙莉莲”“非交换几何”“模型上下文协议”。这些词没有作为独立条目出现在本包固定的雾凇中文基础表中，补充表和实际引擎均已验证可召回。

需要排查实际运行状态时，启用在线辅助并输入后，打开“生成设置 → 查看预测诊断”。其中的 `program_directory`、`server_pid`、`schema_id`、`page_size` 和 `visible_candidates` 来自处理该次输入的服务和引擎；`requests_started`、`received`、`accepted` 与 `error` 用于区分没有请求、收到后被拼音约束拒绝及成功接受。该文件不记录输入正文。

本次使用包内 librime 1.17.0 和独立数据目录验证：雾凇与万象方案分别检查六个补充词及“计算机”“你好”，共 16 项候选查询与提交均通过，示例词全部位于首位。该检查直接调用引擎，不操作用户的键盘或真实在线模型；万象检查未启用另行下载的语法模型。
