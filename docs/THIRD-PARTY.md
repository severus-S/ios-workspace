# 第三方来源

Gray-IME 的 Windows 前端派生自 [小狼毫](https://github.com/rime/weasel)，固定提交 d73f6295e8252ed2f7b9c12bae32e9001b1afdaa，许可证 GPL-3.0；修改保存在源码 `native/weasel.patch`，新增模块位于 `native/windows`。本包附有其许可证。

基础方案来自 [雾凇拼音](https://github.com/iDvel/rime-ice)，固定提交 fbb516b2786e4d5444383706d13c31c2e4d10c08，许可证 GPL-3.0。词库及词条的进一步来源说明保留在原始 YAML 文件中。本包附有其许可证。

萌娘百科补充词库来自 outloudvi 等维护者的 [mw2fcitx 20260812 发布](https://github.com/outloudvi/mw2fcitx/releases/tag/20260812)，原始词条由[萌娘百科](https://zh.moegirl.org.cn/)贡献者编写。数据按照上游 [pkg-moegirl 来源说明](https://github.com/outloudvi/mw2fcitx/blob/pkg-moegirl/README.md) 使用 CC BY-NC-SA，含非商业使用限制；此数据许可与生成器代码许可分别适用。原始文件的 SHA-256 见 `rime/lexicons.lock.json`。本包保留全部 129,096 个有效词条与读音组合，仅补充来源说明和版本号。

中文维基百科补充来自 felixonmars 等维护者的 [fcitx5-pinyin-zhwiki 0.3.0 发布](https://github.com/felixonmars/fcitx5-pinyin-zhwiki/releases/tag/0.3.0)，文件为 `zhwiki-20260416.dict.yaml`，词条由[中文维基百科](https://zh.wikipedia.org/)贡献者编写。数据遵循 [Wikimedia 文本许可](https://dumps.wikimedia.org/legal.html)，通常为 CC BY-SA 4.0 与 GFDL，具体例外按原条目适用；生成器的 Unlicense 不替代数据许可。本包移除了两行空编码记录，保留其余 1,673,007 行读音和词频，并补充来源说明和版本号。

两份百科原件由构建脚本按固定下载地址和 SHA-256 获取。数据各自保留上游许可，不改为本项目代码的许可证；来源和修改数量随包记录在 `data/gray_lexicons.sources.json`。中文和英文 AI 术语表由 Gray-IME 自行整理，术语拼写参考现有技术名称与 [Hugging Face Transformers 文档](https://huggingface.co/docs/transformers/main/zh/llm_tutorial)。

人物姓名与常用原名参考[清华大学杨植麟校友报道](https://www.tsinghua.edu.cn/info/1175/112786.htm)、[MiniMax 管理团队](https://ir.minimax.io/zh/corporate-information/management)、[刘知远个人主页](https://lzy.thunlp.org/index_cn.html)和 [Anthropic 公司页面](https://www.anthropic.com/company)等公开资料；推理术语参考 [vLLM 官方文档](https://docs.vllm.ai/en/latest/)。本项目只整理名称与输入编码，不复制人物介绍、职务或产品版本描述。

微软导入器的拼音索引表依据 [nopdan/rose 的 mspy_udl/pinyin_list.go](https://github.com/nopdan/rose/blob/main/format/mspy_udl/pinyin_list.go)，GPL-3.0，保留原有 413 项顺序；解析入口参考其微软格式说明。采用的公开表已保存在源码 `internal/microsoftimport/pinyin.go`，本项目另行实现边界检查、原始元数据、批次管理和 Rime 输出。包内附 GPL-3.0 许可证。用户导出的实际词条属于个人数据，不进入源码或安装包。

引擎采用 [librime 1.17.0](https://github.com/rime/librime/releases/tag/1.17.0) 官方 Windows 构建，BSD-3-Clause；其中包含 [librime-lua](https://github.com/hchunhui/librime-lua) 和语法模型支持。完整引擎来源及下载校验值见源码 `native/upstream.json`。

前端依赖 [Boost 1.84](https://www.boost.org/users/history/version_1_84_0.html)（Boost Software License 1.0），JSON 解析使用 [nlohmann/json 3.12.0](https://github.com/nlohmann/json/tree/v3.12.0)（MIT）。Weasel 随附的 WinSparkle、WTL、WIL 等依赖保留上游许可约定。

候选与外观配置的 YAML 读写采用 [go-yaml v3.0.1](https://github.com/go-yaml/yaml/tree/v3.0.1)，MIT / Apache-2.0，依赖版本固定在 `go.mod` 与 `go.sum`；本包附有其许可证。

可选下载的 [万象 LTS 简体语法模型](https://github.com/amzxyz/RIME-LMDG/releases/tag/LTS) 作者为 amzxyz 等项目贡献者，采用 CC-BY-4.0。模型未经修改，默认安装包不含模型。`internal/localmodel/catalog.json` 记录所选 LTS 来源、文件名及初始版本信息。由于上游会更新同名附件，明确下载时从官方 GitHub 发布接口读取当前附件大小和 SHA-256，文件校验通过后将附件编号、大小、校验值及修改时间保存到个人目录的 `local-model.json`。后续离线状态按这份收据识别已验证的文件，不因内置版本较旧而失效。
