# JianYi Paste Qt

[**Download for Windows x64**](https://github.com/mxq-lcc/jianyi-paste-qt/releases/download/v0.9.6/JianYiOrbitPaste-0.9.6-windows-x64.zip) · [All releases](https://github.com/mxq-lcc/jianyi-paste-qt/releases) · [简体中文](README.md) · [Report an issue](https://github.com/mxq-lcc/jianyi-paste-qt/issues)

A native Windows clipboard manager and snippet launcher built with Qt 6 and C++20. Press **Alt+C** to reuse a saved reply or **Alt+V** to find something you copied earlier. Search, templates and clipboard history work offline without an account.

![Quick menu showing the included Chinese prompt collection](docs/images/quick-menu.png)

## Get started

1. Extract the entire Windows 10 / 11 x64 ZIP and run `JianYiOrbitPaste.exe`. Keep the DLLs and plugin folders beside the executable.
2. For English menus, open **偏好设置** in the sidebar, choose **English** under **语言（重启生效）**, quit from the tray and relaunch. The 62 bundled prompts are written in Chinese.
3. Open a text editor. Press **Alt+C**, type part of a snippet name or its contents and hit **Enter**. Chinese titles also support pinyin initials. Press **Alt+V** to search recent copies.
4. The floating clover opens snippets from its top leaf, history from the bottom right and the AI assistant from the bottom left. Drag to move it. Right-click to hide it or quit.

The quick menu attempts to paste into your previous window. If focus changes or a target runs with elevated privileges, check the clipboard and paste manually. Automatic pasting can be disabled in Preferences.

## Make a reusable reply

Create a snippet such as `Hi {Name}, I received {Project} on {日期}. I will follow up by {Deadline}.` Repeated fields are requested once. The built-in tokens are literal Chinese words even in the English interface.

| Token | Inserts |
| --- | --- |
| `{日期}` | Local date |
| `{时间}` | Local time |
| `{日期时间}` | Date and time |
| `{剪贴板}` | Current clipboard text |

History groups duplicate copies. Pin important entries, turn a temporary copy into a snippet or save an image for reuse. Files are stored as paths and must still exist. Import JSON, XLSX, CSV or Espanso YAML. Use JSON for a full snippet backup including images.

![Clipboard history with synthetic sample data](docs/images/history.png)

## Privacy and network activity

- Text, image and file-path capture are enabled by default. Turn off sensitive categories in Preferences and clear existing history separately.
- The default folder is `%APPDATA%\JianYi\JianYiOrbitPaste\`. Windows DPAPI protects clipboard history and saved API credentials for the current user. Snippets and exported backups are plain text.
- Refreshing presets and checking releases contact GitHub. The startup update check is off by default.
- AI is optional and disabled by default. Bring your own compatible endpoint, model and key. Analyzing and generating send the supplied text to that provider. The current generation prompt requests Simplified Chinese output.

## Build

Install Qt 6.5+ with Widgets, Network, Concurrent, Svg and Test, MSVC 2022 x64, a Windows SDK, CMake 3.25+, Ninja and PowerShell 7. Run the following command in the repository root, changing the Qt path as needed.

```powershell
pwsh -File .\scripts\build-portable.ps1 -QtRoot C:\Qt\6.5.3\msvc2019_64
```

The script runs automated tests, produces a portable ZIP under `build/` and checks that the extracted application starts. See the [build notes in Chinese](docs/build.md), [Mulan PSL v2 license](LICENSE) and [third-party notices](NOTICE.md).
