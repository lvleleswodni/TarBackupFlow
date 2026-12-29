# 第三方组件与致谢

TarBackupFlow 在实现中使用了以下开源组件，并参考了相关开源项目的设计。各组件的许可证适用于其自身代码。

## 设计参考

本项目的批量流式归档、gzip/zstd 压缩与 `.mf` 校验清单设计参考了开源项目 **tar-backup-gui**（Python + PySide6 实现，与本品归档及 `.mf` 清单格式兼容）。

该项目的许可证全文如下：

```
MIT License

Copyright (c) 2026 Nicole

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## zlib 1.3.1

源码位于 `third_party/zlib/`，许可证为 zlib License，版权归 Jean-loup Gailly 与 Mark Adler 所有。许可证原文随附于 `third_party/zlib/zlib.h` 文件头部。

## zstd 1.6.0

源码位于 `third_party/zstd/`（单文件合并版），采用 BSD-3-Clause 与 GPL-2.0 双许可证，版权归 Meta Platforms, Inc. 及其关联方所有。许可证原文见 `third_party/zstd/LICENSE` 与 `third_party/zstd/COPYING`。
