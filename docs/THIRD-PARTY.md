# 第三方来源

Gray-IME 的 Windows 前端派生自 [小狼毫](https://github.com/rime/weasel)，固定提交 d73f6295e8252ed2f7b9c12bae32e9001b1afdaa，许可证 GPL-3.0；修改保存在源码 `native/weasel.patch`，新增模块位于 `native/windows`。本包附有其许可证。

基础方案来自 [雾凇拼音](https://github.com/iDvel/rime-ice)，固定提交 fbb516b2786e4d5444383706d13c31c2e4d10c08，许可证 GPL-3.0。词库及词条的进一步来源说明保留在原始 YAML 文件中。本包附有其许可证。

微软导入器的拼音索引表依据 [nopdan/rose 的 mspy_udl/pinyin_list.go](https://github.com/nopdan/rose/blob/main/format/mspy_udl/pinyin_list.go)，GPL-3.0，保留原有 413 项顺序；解析入口参考其微软格式说明。采用的公开表已保存在源码 `internal/microsoftimport/pinyin.go`，本项目另行实现边界检查、原始元数据、批次管理和 Rime 输出。包内附 GPL-3.0 许可证。用户导出的实际词条属于个人数据，不进入源码或安装包。

引擎采用 [librime 1.17.0](https://github.com/rime/librime/releases/tag/1.17.0) 官方 Windows 构建，BSD-3-Clause；其中包含 [librime-lua](https://github.com/hchunhui/librime-lua) 和语法模型支持。完整引擎来源及下载校验值见源码 `native/upstream.json`。

前端依赖 [Boost 1.84](https://www.boost.org/users/history/version_1_84_0.html)（Boost Software License 1.0），JSON 解析使用 [nlohmann/json 3.12.0](https://github.com/nlohmann/json/tree/v3.12.0)（MIT）。Weasel 随附的 WinSparkle、WTL、WIL 等依赖保留上游许可约定。

候选与外观配置的 YAML 读写采用 [go-yaml v3.0.1](https://github.com/go-yaml/yaml/tree/v3.0.1)，MIT / Apache-2.0，依赖版本固定在 `go.mod` 与 `go.sum`；本包附有其许可证。

可选下载的 [万象 LTS 简体语法模型](https://github.com/amzxyz/RIME-LMDG/releases/tag/LTS) 作者为 amzxyz 等项目贡献者，采用 CC-BY-4.0。模型未经修改，默认安装包不含模型。下载地址、大小与 SHA-256 在源码 `internal/localmodel/catalog.json` 中固定。
