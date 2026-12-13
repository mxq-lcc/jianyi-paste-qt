<p align="center">
  <img src="docs/images/cover.png" alt="简一星环贴。Alt+C 搜索常用语，Alt+V 找回复制记录。右侧为深色速贴菜单。" width="100%">
</p>

# 简一星环贴 · JianYi Paste Qt

[**下载 Windows x64 便携版**](https://github.com/mxq-lcc/jianyi-paste-qt/releases/download/v0.9.6/JianYiOrbitPaste-0.9.6-windows-x64.zip)　·　[所有版本](https://github.com/mxq-lcc/jianyi-paste-qt/releases)　·　[使用指南](docs/guide.md)　·　[English](README.en.md)　·　[反馈问题](https://github.com/mxq-lcc/jianyi-paste-qt/issues)

刚复制的会议链接，被下一次复制的地址盖掉了？按 **Alt+V**，搜关键词就能再拿回来。每周都要写同一段通知？把它存成模板，按 **Alt+C**，下次只填变化的部分。

简一星环贴是 Windows 10 / 11 x64 上的开源剪贴板管理器和常用语工具。用 Qt 6 和 C++20 开发，解压即用。日常搜索、模板和复制记录都能离线使用，无需注册。

## 先试一次

1. 下载上方的 ZIP，**完整解压**到固定目录，双击 `JianYiOrbitPaste.exe`。请保留同目录 DLL 和插件文件夹。
2. 打开记事本，按 <kbd>Alt</kbd> + <kbd>C</kbd>，输入 `hyjy`，选中「会议纪要」后按 <kbd>Enter</kbd>。这个例子会粘贴一段整理会议纪要的提示词。
3. 分别复制两段文字，按 <kbd>Alt</kbd> + <kbd>V</kbd>，输入第一段里的几个字。选中后回车，就能再次使用它。

默认会尝试贴回原窗口。目标程序权限较高、焦点变化或修饰键未松开时，请确认剪贴板内容后手动按 <kbd>Ctrl</kbd> + <kbd>V</kbd>。在「偏好设置」中可关闭自动粘贴。

> 首次启动默认收录新复制的文本、图片和本地文件路径。处理密码或其他敏感内容前，请在「偏好设置 → 复制记录」关闭相应类型。已有记录需在「复制记录」页单独清理。

## 两个快捷键，两种用法

| | <kbd>Alt</kbd> + <kbd>C</kbd>　提示词库 | <kbd>Alt</kbd> + <kbd>V</kbd>　复制记录 |
| --- | --- | --- |
| 放什么 | 常用回复、工作模板、截图、AI 提示词 | 最近复制的文本、图片和文件路径 |
| 怎么找 | 按名称、正文、拼音首字母或分类筛选 | 按关键词、文件名、拼音首字母或类型筛选 |
| 如何整理 | 拖动排序、频率优先、卡片与列表切换 | 重复合并、置顶、删除、转存为词条 |

偏好用鼠标时，点桌面的三叶草。上叶打开词库，右下叶打开记录，左下叶打开 AI 判断。拖动可换位置，右键可隐藏或退出。

![浅色词条管理窗口，带分类、拼音搜索和卡片视图](docs/images/library.png)

### 把常用回复写成模板

新建一条「进度回复」，正文填入下面这句话。

```text
{姓名}，你好！{日期} 已收到你提交的「{项目}」，我会在{回复时间}前反馈。
```

下次选择它时，应用会自动填入日期，只问你姓名、项目和回复时间。同名字段填一次即可。还可以用 `{时间}`、`{日期时间}` 和 `{剪贴板}`。内置的「润色剪贴板」会把刚复制的文字和提示词拼在一起，适合粘贴到你常用的写作工具里。

首发内置 [62 条提示词](https://github.com/mxq-lcc/jianyi-paste-qt/blob/main/presets.json)，涵盖办公写作、文档处理、分析和开发等 8 个分类。可以自行编辑、删除或补充。

### 把临时复制变成长期收藏

看到常用回复，右键选「存为词条」。图片可以直接保存为图片词条。复制记录里的文件只保存路径，原文件移动或删除后无法再复制原文件。

![复制记录示例，包含置顶文本、文件组和图片](docs/images/history.png)

### 可选的 AI 判断

在「AI 设置」填写兼容接口、模型名和自己的 API 密钥，启用后即可使用。粘贴原文，点「分析方向」，再选「正式回复」「提取要点」等方向生成正文。结果可以手动复制。

AI 默认关闭。主动使用时，原文会发给你选择的模型服务，服务商可能收费。下图使用本机模拟响应演示流程。

<details>
<summary>查看 AI 判断、深色速贴菜单和偏好设置</summary>

![AI 判断演示，使用模拟模型返回](docs/images/ai.png)

![深色速贴菜单](docs/images/quick-menu.png)

![偏好设置，包含主题、悬浮球和快捷键](docs/images/preferences.png)

</details>

## 数据、备份与迁移

- Windows 当前账户通过 DPAPI 加密本地复制记录和已保存的模型密钥。词库和导出的备份是明文，请妥善保管。
- 「导入导出」支持 JSON、Excel、CSV 和 Espanso YAML 导入。完整词库备份选 JSON，导出文本表格选 Excel。
- 已有简一星环贴用户可导入旧版 JSON。使用同步盘时只切换词库目录，复制记录与密钥留在本机。请避免多台电脑同时编辑。
- 管理窗口关闭后会驻留托盘。升级前从托盘退出，解压新版本后启动。更多细节见[使用指南](docs/guide.md)。

## 开发与参与

使用 Qt 6.5+、Visual Studio 2022 C++ x64 工具链、CMake 3.25+、Ninja 和 PowerShell 7。安装依赖后在仓库根目录运行以下命令。

```powershell
pwsh -File .\scripts\build-portable.ps1 -QtRoot C:\Qt\6.5.3\msvc2019_64
```

脚本会编译、运行测试、打包并验证解压启动。详见[构建与测试](docs/build.md)。欢迎通过 [Issues](https://github.com/mxq-lcc/jianyi-paste-qt/issues) 提交改进建议，附图前请遮盖剪贴板内容、文件路径和密钥。

[项目介绍与分享素材](docs/media-kit.md) · [木兰宽松许可证第 2 版](LICENSE) · [来源与第三方许可](NOTICE.md)
