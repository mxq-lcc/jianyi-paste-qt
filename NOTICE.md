# 项目来源与第三方许可

简一星环贴 Qt 桌面版的项目代码和文档采用 [木兰宽松许可证第 2 版](LICENSE)（MulanPSL-2.0）。第三方组件、运行库及其相关文件受各自的许可条款约束。

本项目承接[简一星环贴](https://gitee.com/mxqer6/jianyi-orbit-paste) v0.9.5，沿用三叶草图形。v0.9.8 在原有预置词库基础上精简了提示词，并重新设计了应用图标。桌面窗口按 JianYi-Qt 的组件结构实现，标题栏、单实例、自启动和构建辅助逻辑改编自该框架。此仓库包含独立构建所需的应用代码和资源。

## 依赖

| 组件 | 用途 | 对应版本、源码和许可 |
| --- | --- | --- |
| Qt | 原生窗口、网络、图像、并发、Qt SQL 与 QSQLITE 驱动 | [Qt 6.5.3 官方源代码](https://download.qt.io/archive/qt/6.5/6.5.3/single/) · [LGPL v3](https://www.gnu.org/licenses/lgpl-3.0.html) |
| SQLite | 本地复制记录，由 QSQLITE 驱动提供 | [SQLite 公有领域声明](https://sqlite.org/copyright.html) |
| QXlsx | Excel 导入导出 | [v1.4.8，MIT](https://github.com/QtExcel/QXlsx/blob/v1.4.8/LICENSE) |
| yaml-cpp | Espanso YAML 解析 | [0.8.0，MIT](https://github.com/jbeder/yaml-cpp/blob/0.8.0/LICENSE) |
| pinyin-pro | 按单字生成汉字拼音首字母表 | [3.29.4](https://www.npmjs.com/package/pinyin-pro/v/3.29.4) · [MIT](https://github.com/mxq-lcc/jianyi-paste-qt/blob/main/resources/pinyin-pro.LICENSE) |
| Microsoft Visual C++ Runtime | Windows x64 运行库 | [Microsoft Visual Studio 可再发行文件](https://learn.microsoft.com/en-us/visualstudio/releases/2022/redistribution) |

## Qt 运行库

Windows 便携包使用未修改的 Qt 6.5.3 动态库和插件，以 LGPL v3 条款分发对应 Qt 模块。便携包的 `licenses/` 目录保留 LGPL v3、GPL v3、项目许可和以上 MIT 组件的许可文本。Qt 和各第三方库的版权归各自的权利人所有。

可从 [Qt 官方存档](https://download.qt.io/archive/qt/6.5/6.5.3/single/) 获取对应完整源代码，包括 qtbase 与 qtsvg。可按 [Qt 的 Windows 源码构建说明](https://doc.qt.io/qt-6/windows-building.html) 构建兼容的共享库。程序退出后，可以在解压目录中替换为兼容的 x64 DLL 和插件，也可以按[构建文档](docs/build.md)重新编译。本项目允许为调试对 LGPL 库的修改而进行逆向工程。

Qt is dynamically linked. Users may replace the Qt libraries with compatible modified versions and reverse-engineer the application for debugging those modifications. The matching [Qt 6.5.3 source](https://download.qt.io/archive/qt/6.5/6.5.3/single/) is available from the official Qt archive. See the license texts distributed with the application.
