# JianYi Paste Qt

[**Windows x64 installer v0.9.8**](https://github.com/mxq-lcc/jianyi-paste-qt/releases/download/v0.9.8/JianYiOrbitPaste-0.9.8-windows-x64-setup.exe) · [Portable ZIP](https://github.com/mxq-lcc/jianyi-paste-qt/releases/download/v0.9.8/JianYiOrbitPaste-0.9.8-windows-x64.zip) · [All releases](https://github.com/mxq-lcc/jianyi-paste-qt/releases) · [简体中文](README.md) · [Report an issue](https://github.com/mxq-lcc/jianyi-paste-qt/issues)

A native Windows clipboard manager and snippet launcher built with Qt 6 and C++20. Press **Alt+C** to reuse a saved reply or **Alt+V** to find something you copied earlier. Search, templates and clipboard history work offline without an account.

![Quick menu showing the included Chinese prompt collection](docs/images/quick-menu.png)

**New in v0.9.8** — The app and system tray now use a new orbit icon. We trimmed the default library from 62 prompts to [9 Chinese prompts](./presets.json) in three categories.

**Upgrading from v0.9.7?** Quit from the tray and run the installer or extract the new ZIP into a fresh folder. Your library and clipboard history are preserved. Choose **Presets → Merge all** to add the new prompts to your library. Existing entries stay in place.

> **Upgrading from v0.9.6?** Quit from the tray and back up your data folder first. On startup, the app migrates `history.dat` to SQLite and removes the old file after verification.

## Get started

1. On Windows 10 or 11 x64, run the installer and launch 简一星环贴 from Start. For the portable edition, extract the entire ZIP and run `JianYiOrbitPaste.exe`. Keep the DLLs and plugin folders beside the executable.
2. For English menus, open **偏好设置** in the sidebar, choose **English** under **语言（重启生效）**, quit from the tray and relaunch. The 9 bundled prompts are written in Chinese.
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

History shows 50 items per page. Use PgUp and PgDn to move between pages. Search covers all pages. The tray menu can pause recording. Optional size and age limits preserve pinned items.

Large searches show progress. Changing the query or hiding the window cancels the previous search. The first search of older records may take longer while the app builds an encrypted cache for compressible long text. Removing the original records also removes their cached copies. The main window and floating clover adapt to the available screen area when you switch monitors.

![Clipboard history with synthetic sample data](docs/images/20261214-1005-历史分页.png)

## Privacy and network activity

- Text, image and file-path capture are enabled by default. Turn off sensitive categories in Preferences and clear existing history separately.
- If you used the first SQLite preview, quit and back up `history.db` before upgrading. This build adds an encrypted catalog. The earlier preview cannot read the updated database.
- The default folder is `%APPDATA%\JianYi\JianYiOrbitPaste\`. Local SQLite history uses Windows DPAPI for text, images and file paths. Saved API keys also use DPAPI. Metadata such as last capture time, counts and pins, snippets and exported backups are plain text. Back up `history.dat` before upgrading if you might roll back. The app removes it after verifying and committing the migration to `history.db`.
- Refreshing presets and checking releases contact GitHub. The startup update check is off by default.
- AI is optional and disabled by default. Bring your own compatible endpoint, model and key. Analyzing and generating send the supplied text to that provider. The current generation prompt requests Simplified Chinese output.

## Build

Install Qt 6.5+ with Widgets, Network, Concurrent, SQL, the SQLite driver, Svg and Test, MSVC 2022 x64, a Windows SDK, CMake 3.25+, Ninja and PowerShell 7. Run the following command in the repository root, changing the Qt path as needed.

```powershell
pwsh -File .\scripts\build-portable.ps1 -QtRoot C:\Qt\6.5.3\msvc2019_64
```

The script runs automated tests, produces a portable ZIP under `build/` and checks that the extracted application starts. See the [build notes in Chinese](docs/build.md), [Mulan PSL v2 license](LICENSE) and [third-party notices](NOTICE.md).
