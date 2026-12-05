# 第三方许可

| 组件 | 用途 | 许可 |
| --- | --- | --- |
| 雾凇拼音 rime-ice，commit 88bf44d41b4f33ed2578b896e9d9606b572f7592 | 8105 字表和基础词表，编译成 T9.graylex | GPL-3.0-only。原始声明、词表注释和许可保留在源码归档。 |

词库的对应源码随项目提供在 `Tools/rime-ice-88bf44d-source.tar.gz`，转换脚本为 `Tools/build_lexicon.py`。键盘扩展资源内包含上游 GPL 许可全文。词表上游在文件开头标注数据来源和频率调整。Gray-IME for iOS 的打包与分发需保留许可和对应源码，并遵守 GPL-3.0-only 的条件。

Windows Gray-IME、Hamster、LibrimeKit 的 iOS 集成和 librime 候选接口用于调研。此版本链接 Apple 系统框架，键盘使用原生 Swift 查询索引，包内无 Hamster 或 librime 二进制。

- [雾凇拼音源码和许可](https://github.com/iDvel/rime-ice/tree/88bf44d41b4f33ed2578b896e9d9606b572f7592)
- [Windows Gray-IME](https://github.com/Komeiji-Shiki/Gray-IME)
- [Hamster](https://github.com/imfuxiao/Hamster)
- [librime](https://github.com/rime/librime)
