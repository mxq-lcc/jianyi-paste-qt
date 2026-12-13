# 从源码构建简一星环贴

[项目首页](../README.md) · [使用指南](guide.md)

## Windows x64

本次验证使用 Windows 11、Qt 6.5.3 MSVC 64 位、Visual Studio 2022 Build Tools、Windows SDK、CMake 4.4 和 Ninja。建议使用 PowerShell 7。

1. 安装 Visual Studio 2022 的「使用 C++ 的桌面开发」组件，包括 MSVC、Windows SDK 和 x64 VC 运行库。
2. 安装 Qt 6.5 或更高版本的 MSVC 64 位开发包，包含 Core、Gui、Widgets、Network、Concurrent、Svg、Test、GuiPrivate 开发头文件和 windeployqt。
3. 确认 Git、CMake 3.25+、Ninja 和 PowerShell 7 在 PATH 中。

```powershell
git clone https://github.com/mxq-lcc/jianyi-paste-qt.git
Set-Location -LiteralPath .\jianyi-paste-qt
pwsh -File .\scripts\build-portable.ps1 -QtRoot C:\Qt\6.5.3\msvc2019_64
```

脚本会尝试自动加载 x64 MSVC 环境。首次构建会从 GitHub 获取 QXlsx v1.4.8 和 yaml-cpp 0.8.0，由 CMake 校验固定的 SHA-256。离线构建可提前将下列文件放进仓库根目录的 `.tmp/`。

| 本地文件 | 下载来源 |
| --- | --- |
| `QXlsx.tar.gz` | [QXlsx v1.4.8](https://codeload.github.com/QtExcel/QXlsx/tar.gz/refs/tags/v1.4.8) |
| `yaml-cpp.tar.gz` | [yaml-cpp 0.8.0](https://codeload.github.com/jbeder/yaml-cpp/tar.gz/refs/tags/0.8.0) |

脚本生成 `build/release/bin/JianYiOrbitPaste.exe` 和 `build/JianYiOrbitPaste-版本号-windows-x64.zip`，生成压缩包前运行 CTest，并验证解压后能否启动。若开发版正在运行，可加 `-BuildName verify-release` 使用独立的 `build/verify-release/`，新的压缩包也会放在该目录。

## 手工编译与测试

在已加载 x64 MSVC 环境的 PowerShell 终端中执行以下命令。

```powershell
$qt = 'C:\Qt\6.5.3\msvc2019_64'
cmake --preset release "-DCMAKE_PREFIX_PATH=$qt"
cmake --build --preset release --parallel 10
ctest --test-dir build/release --output-on-failure
```

| 测试组 | 主要内容 |
| --- | --- |
| `orbit` | 单实例、快捷键、词库、模板、导入导出、窗口操作和本机模拟 AI |
| `orbit_copy` | 连续复制、失败恢复、频率排序、后台保存和历史重读 |
| `orbit_startup` | 临时目录中的管理窗口、悬浮球、速贴菜单和 AI 窗口 |
| `orbit_windows_clipboard` | 独立 Windows 窗口站中的 Unicode 文本、原生编辑框粘贴、位图、多文件及剪贴板占用 |

默认测试使用临时数据和离屏剪贴板。Windows 原生测试先检查独立窗口站，隔离失败后会报告跳过。占用测试会故意触发一次 Qt 的 `OleSetClipboard` 失败诊断。常规测试无需模型密钥。要单独验证公开预置库和最新发行版接口，可为本次测试设置 `ORBIT_TEST_GITHUB=1`。

## 性能基准

```powershell
$env:PATH = "$qt\bin;$env:PATH"
$env:QT_QPA_PLATFORM_PLUGIN_PATH = "$qt\plugins\platforms"
cmake --build build/release --target bench_orbit --parallel 10
& .\build\release\bin\bench_orbit.exe .\build\release\benchmark.json
```

基准使用合成数据和离屏剪贴板。每项预热 3 次，界面交互测 31 次，连续复制后重读测 11 次。JSON 中保留中位数、P95 和原始毫秒数。界面交互指标包含本轮事件处理，连续操作指标包含强制等待保存及重读。两者衡量不同环节。

## 源码导览

- `src/app` 处理启动、托盘和窗口联动。`src/widgets` 包含 Qt Widgets 窗口与页面。
- `src/managers` 协调操作与主题。`src/services` 负责词库、剪贴板、保存、导入导出和模型通信。
- `src/platform` 封装 Windows API。`src/core` 和 `src/utils` 保存数据结构、配置和模板逻辑。
- `resources/` 保存主题、英文翻译、图标和拼音表。`presets.json` 是内置提示词来源。

提交改动时请补充对应测试。涉及 UI 的改动请附使用示例数据生成的截图。请勿上传个人词库、历史文件、密钥或含真实业务数据的日志。
