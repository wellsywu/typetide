<h1 align="center">TypeTide</h1>
<p align="center"><b>用你的语言输入，在 macOS 和 Windows 的任何应用里原地改写。</b></p>

<p align="center">
  <img src="https://img.shields.io/badge/macOS-26+-black.svg" />
  <img src="https://img.shields.io/badge/Windows-10+-0078d4.svg" />
  <img src="https://img.shields.io/badge/Swift-6.2+-orange.svg" />
  <img src="https://img.shields.io/badge/C++-20-00599c.svg" />
  <img src="https://img.shields.io/badge/AI-Ollama%20%7C%20OpenAI--compatible-7c5cff.svg" />
  <img src="https://img.shields.io/badge/License-MIT-green.svg" />
</p>

<p align="center">
  <a href="docs/blog/typetide-project-introduction.zh.md">📝 项目介绍</a> ·
  <a href="README.md">English</a> · <b>简体中文</b>
</p>

> 本仓库（[wellsywu/typetide](https://github.com/wellsywu/typetide)）是 [everettjf/typetide](https://github.com/everettjf/typetide)（[项目官网](https://atomsprout.com/typetide/)）的分支，在其基础上增加了**解释**（可选联网搜索与转交）、可调大小的弹窗、英文 / 简体中文界面，以及 Windows 管理员权限处理和运行日志。默认快捷键保持 **Alt+D / Alt+R / Alt+S / Alt+E**。

TypeTide 把翻译变成一个原地完成的系统动作。它常驻菜单栏（macOS）或系统托盘（Windows），在**任何**应用里都能用：

- **读** — 选中外语文字，按下快捷键，译文就在旁边弹出。
- **写** — **用母语输入**，按下快捷键，文字原地改写成目标语言，直接可以发送。

不用打开浏览器标签页，也不用在翻译网站之间来回复制粘贴。Apple Silicon Mac 默认使用**内置离线模型**，下载一次即可使用，无需 Ollama 或 API Key。也可以选择 **Ollama** 或自己的 API；Windows 同样内置离线后端，安装包和便携版包含推理运行时；Intel Mac 使用 Ollama 或 API。

<p align="center">
  <img src="assets/screenshots/settings-windows.png" alt="TypeTide Windows 设置界面" width="760" />
  <br/><sub><i>Windows 设置界面：翻译后端、解释、朗读、弹窗、快捷键等，界面支持英文 / 简体中文。</i></sub>
</p>

<p align="center">
  <img src="assets/screenshots/icon.png" alt="选区旁的浮动翻译图标" width="520" />
  <br/><sub><i>可选的浮动图标，紧贴你的选区出现。</i></sub>
</p>

---

## ✨ 功能

- **读 · 翻译** — 在任意位置选中文字 → 弹窗显示译文。可用快捷键、选区旁的浮动图标或划词自动翻译触发。
- **写 · 原地改写** — 用母语写字，按改写快捷键，输入框内容被替换成译文。可直接替换，也可先预览。
- **解释** — 选中术语或一段内容按 `⌥E` / `Alt+E`，或在翻译弹窗点 **Explain**，用母语流式解释：术语给出含义与背景（领域、来历、相关机构或事件）；段落给出关键术语及背景、内容解读和可能的影响。简洁 / 详细可选。可开启**联网搜索**（Tavily 或博查，使用自己的 API 密钥），解释最新事件并列出来源——开启后选中文本会发送给该搜索服务。解释模型与翻译分开配置：跟随翻译后端，或单独选 Ollama / OpenAI 兼容 API（内置翻译模型不能做解释）。Windows 上解释弹窗的 **转交 ▾** 可把原文和解释交给 Claude Desktop / ChatGPT（预填；ChatGPT 在工作目录中打开）、Claude Code / Codex（新控制台，参数是模型整理的简报）、任何支持链接协议的 Agent（填写链接地址、接收转交提示词的参数名，需要时再填工作空间的参数名和目录，以及其他固定参数），或你添加的任意桌面程序（复制后，确认输入框获得焦点再自动粘贴）。ChatGPT、Claude Code、Codex 和链接目标可以各设工作目录，没设时用默认工作目录，再没有就用 `~/.typetide`；目录不存在时转交时自动创建（只限本地盘符开头的完整路径）。
- **弹窗可拖动、可调大小** — 拖动弹窗标题栏即可移动，关闭前保持在你放的位置。在 **设置 → 行为**（macOS）/ **弹窗**（Windows）中可设置宽度和最大高度（留空为自动宽度、高度不限），弹窗高度随内容增长到该值；拖动左、右、下边缘会同步更新这两个值。还可设为常驻，只在点 ✕ 或按 Esc 时关闭，新的翻译会复用它。
- **朗读** — 弹窗里点 **Listen** 收听译文，也可以设置翻译完成后自动朗读，或按朗读快捷键直接朗读任意选中文字（再按一次停止）。使用系统自带的离线语音（AVSpeechSynthesizer / SAPI），文字不离开本机；设置里可按语言选择音色和语速。
- **每个应用都能用** — 通过 Accessibility API（macOS）/ UI Automation（Windows）读取选区，对 Electron/网页类应用自动降级为剪贴板复制，文字接口不可用时也能工作。原剪贴板内容总会被还原。
- **替换不破坏撤销** — 替换通过粘贴完成，保留每个应用原生的撤销栈（Ctrl+Z / ⌘Z 随时可撤销）。
- **本地或云端** — 可插拔后端：**内置 TranslateGemma 模型**（Apple Silicon Mac 使用 MLX，Windows 包含 CPU 推理运行时）、**Ollama**（离线、私密）或任意 **OpenAI 兼容** API（`/chat/completions`，流式）。设置里一键切换。
- **模型选择** — 设置里列出已安装的 Ollama 模型，根据机器内存推荐合适尺寸；配置模型没装时自动换成已安装模型。思考型模型（qwen3 系等）会自动关闭隐藏推理，翻译保持秒回。
- **风格** — 内置模型支持忠实翻译与原位替换；正式、口语和润色改写需要 Ollama 或 API 后端。
- **四个全局快捷键** — 读、写、朗读、解释。读和写快捷键各自选择智能方向或固定母语/外语目标，并决定弹窗展示或原地替换。快捷键被其他应用占用或互相重复时，问题直接显示在快捷键设置页，不会卡住启动。
- **出错时选源语言（Windows）** — 翻译失败（例如识别不出语言）时，错误弹窗里有 **源语言** 下拉，选好后只对这一次重新翻译，不改设置。
- **内置可用性检查** — 首次设置会检查权限、后端翻译和快捷键注册；后端测试只发送固定合成文本，不读取剪贴板。
- **本地隐私诊断** — 运行结果、耗时、后端和取词方式只保存在本机，可查看、导出或清空；不会记录选中文字、译文、剪贴板、应用名、URL 或凭据。
- **只住菜单栏 / 托盘** — 不占 Dock、不占任务栏。全局快捷键、开机自启、按应用跳过列表。
- **双平台全原生** — macOS 用 SwiftUI，Windows 用 Win32 C++。没有 Electron；本地推理组件随安装包提供。

## 💡 为什么选 TypeTide

| | TypeTide | 浏览器翻译网站 | 系统自带翻译 |
|---|---|---|---|
| 任何应用里都能用（邮件、聊天、IDE、终端） | ✅ | ❌（来回粘贴） | ⚠️ 仅菜单 |
| 回复场景**原地改写** | ✅ | ❌ | ❌ |
| 100% 离线 / 私密 | ✅（内置模型或本地 Ollama） | ❌ | ⚠️ |
| 自选模型 / 接口 | ✅ | ❌ | ❌ |
| 流式输出 | ✅ | ⚠️ | ❌ |

## 🌍 语言

在**设置 → 常规 → 界面语言**里可以选 **English**、**简体中文** 或 **跟随系统**（macOS 和 Windows 都支持）。默认跟随系统界面语言（中文用简体中文，其他语言用英文），这一项与翻译语言对分开保存。

macOS 和 Windows 使用完全相同的 11 种检测与翻译语言：**English（英语，`en`）、中文（`zh`）、हिन्दी（印地语，`hi`）、Español（西班牙语，`es`）、Français（法语，`fr`）、العربية（阿拉伯语，`ar`）、বাংলা（孟加拉语，`bn`）、Русский（俄语，`ru`）、Português（葡萄牙语，`pt`）、Bahasa Indonesia（印尼语，`id`）、Tiếng Việt（越南语，`vi`）**。

在**设置 → 语言**里选好你的母语和外语。读/写快捷键（macOS 为 `⌥D / ⌥R`，Windows 为 `Alt+D / Alt+R`）各有独立方向：**自动**检测选中文字的语言并翻译成另一种，混合语言容易误判时也可以钉死**固定**方向。

## 🚀 快速开始

**1. 安装 TypeTide**

本分支的功能只包含在用本仓库代码构建的版本里。本仓库发布过版本时，可以在 [Releases](../../releases) 下载 `TypeTide-Setup-x.y.z.exe` / `TypeTide-Windows-x.y.z.zip` / `TypeTide-x.y.z.dmg`；否则自行构建（见[构建与发布](#-构建与发布)）：

```powershell
windows\scripts\build-dev.ps1     # Windows → windows\build\TypeTide.exe
windows\scripts\build-release.ps1 # Windows 安装包 + 便携 zip
```

Windows 安装包按用户安装，无需管理员权限。如果 SmartScreen 提示无法识别的应用，点**更多信息 → 仍要运行**。上游的官方版本（Homebrew `everettjf/tap/typetide`、[官网下载](https://atomsprout.com/typetide/#top)）不包含本分支的改动。

**2. 选一个后端**

**Apple Silicon Mac：**保留默认的 **Built-in (Offline)**，在首次设置或 **设置 → Backend** 中从 Hugging Face 下载模型（约 2.22 GB）。下载使用双连接，显示速度与预计剩余时间；暂停或退出后可续传已保存的 16 MiB 分片。安装期间请预留约 4.5 GB 空间，所有文件校验通过后才会使用。下载后可离线翻译，无需账号、API Key、Ollama 或 Python。支持忠实翻译；超过 2K 输入 token 的长文本需要分段。模型遵循 [Gemma 使用条款](https://ai.google.dev/gemma/terms)。

**Windows：**保留 **Built-in (Offline)**，在 **设置 → 翻译** 下载约 2.49 GB 的 TranslateGemma GGUF 模型。安装包和便携版包含 CPU 推理运行时，无需另装 Ollama 或填写 API Key。支持忠实翻译与原位替换，其他风格可切换到 Ollama/API。

**Intel Mac，或任一平台希望使用其他本地模型：**先安装 [Ollama](https://ollama.com/download)，然后：
```bash
# macOS: brew install ollama · Windows: winget install Ollama.Ollama
ollama pull qwen3.5:4b   # 或任何你喜欢的对话模型
ollama serve             # 通常已作为服务在运行
```
……或者用云端：在**设置 → Backend**（macOS）/ **翻译**（Windows）里选 *Cloud API*。Windows 内置 OpenAI、OpenRouter、DeepSeek 预设，也可以填自定义的 OpenAI 兼容接口；API key 存在 Windows 凭据管理器里，不写进设置 JSON。

TypeTide 会在同一个设置页里列出你已安装的模型；配置的模型没装时会自动换成已装的——拉取*任意*一个对话模型就能跑起来。

**3. 首次运行**

macOS：在**系统设置 → 隐私与安全性 → 辅助功能**里允许 TypeTide（读取选区和替换文字需要）。若列表里没有 TypeTide，点击应用中的 **Show Current App**，将显示的当前应用拖入权限列表并开启；若旧副本授权失效，移除旧条目后重新添加。权限状态会自动刷新。Windows 无需任何特殊权限。然后：

- 选中文字 → **⌥D**（macOS）/ **Alt+D**（Windows）→ 看译文。
- 用母语输入 → **⌥R** / **Alt+R** → 原地改写。

快捷键及其动作、触发方式、风格、语言都可以在**设置**里改；任意快捷键都可以清空，想用键盘触发就至少保留一个。Windows 组合键也可以加入 Windows 键。可用**测试连接**和**验证快捷键**在正式使用前确认整条链路。

## ⌨️ 默认快捷键

| 操作 | macOS | Windows |
|---|---|---|
| 翻译选中文字（读） | <kbd>⌥</kbd><kbd>D</kbd> | <kbd>Alt</kbd><kbd>D</kbd> |
| 改写并替换（写） | <kbd>⌥</kbd><kbd>R</kbd> | <kbd>Alt</kbd><kbd>R</kbd> |
| 朗读选中文字（再按一次停止） | <kbd>⌥</kbd><kbd>S</kbd> | <kbd>Alt</kbd><kbd>S</kbd> |
| 解释选中词语 | <kbd>⌥</kbd><kbd>E</kbd> | <kbd>Alt</kbd><kbd>E</kbd> |

这只是默认值，并非强制设置。你可以在**设置 → 快捷键**中彻底清空任意一项；如果全部清空，TypeTide 会提醒键盘触发已不可用，建议至少保留一个。该页的**恢复默认**会恢复上表的组合。

## 🧠 工作原理

```
选中 / 输入  ─►  快捷键 · 浮动图标 · 自动
                        │
        取词（AX / UI Automation 选区 ─► 剪贴板兜底）
                        │
          翻译（内置 MLX / Ollama / OpenAI 兼容，流式）
                        │
      读：弹窗展示  ·  写：原地粘贴（可撤销）
```

## 🔒 隐私与系统权限

TypeTide 能跨应用读取和替换选中文字，因此 macOS 需要辅助功能权限；Windows 通过 UI Automation 工作，无需单独授权。只有在触发快捷键、点击浮动图标或开启划词自动翻译后，应用才会取词。可在**设置 → 排除应用**中停用包含敏感信息的应用；如果不希望监听选区，请使用**仅快捷键**模式。

- 在 Apple Silicon Mac 或 Windows 使用**内置离线模型**时，文字在本机处理；首次使用需联网下载模型。
- 使用 **Ollama** 时，取到的文字只会发往本机 `127.0.0.1` 上的 Ollama 服务；TypeTide 没有中转服务器或遥测服务。
- 使用 **OpenAI 兼容后端**时，触发翻译后，取到的文字会发往你配置的 base URL，并受该服务商的数据保留与隐私政策约束。密码、密钥和敏感对话不应使用云端后端处理。
- 某些应用不通过辅助功能接口暴露选区。TypeTide 会临时复制选区，读取后恢复原剪贴板；剪贴板历史或第三方剪贴板管理器仍可能记录这次临时复制。
- API key 在 macOS 中存入钥匙串，在 Windows 中存入 Windows Credential Manager。

## 🏗️ 项目结构

```
macos/                     # SwiftUI 应用（Xcode 工程）
├── TypeTide/
│   ├── Core/              # SelectionCapture、TextReplacer、TriggerController、
│   │                      # SelectionMonitor、PopupPositioner、LaunchAtLogin 等
│   ├── Translation/       # provider（内置 MLX / Ollama / OpenAI）、TranslationService、
│   │                      # 解释模型与提示词、WebSearch、ReadText、Phonetics、缓存
│   ├── Speech/            # SpeechService、系统语音 provider、音色选择
│   ├── UI/                # 翻译弹窗、拖动 / 调整大小、浮动选区图标
│   ├── Config/            # AppSettings、主题、品牌图标、界面本地化
│   ├── Services/          # GlobalShortcutCenter、LanguageConfig、凭据、UpdateChecker、
│   │                      # 后端健康检查、本地诊断、系统服务
│   ├── Views/             # 菜单栏 + 各设置页
│   └── Assets.xcassets/   # 应用图标、品牌标识
├── TypeTideTests/         # 单元测试（契约、解释、本地化、内置模型等）
├── TypeTideE2ETests/      # 端到端：取词 → 翻译 → 替换
├── TypeTide.xcodeproj/
└── scripts/               # 构建 / 签名 / 公证 / 版本号脚本

windows/                   # 原生 Win32 C++20 应用（CMake，无第三方依赖）
├── src/                   # 托盘、热键、UIA 取词、弹窗、provider、解释 / 联网搜索 / 转交、
│                          # 设置窗口、替换器、朗读、日志、管理员权限
├── tests/                 # 自检用例，链接进 --selftest（目录结构对应 src/）
├── scripts/               # build-dev / build-release / e2e / 模拟后端 / 崩溃转储
├── installer/             # Inno Setup 脚本（TypeTide.iss）
├── assets/                # app.ico
├── CMakeLists.txt
├── README.md              # Windows 编译、打包、架构说明
└── TESTING.md             # 发版前测试清单

contracts/                 # 双平台共用的测试契约（提示词、语言检测、联网搜索等）
data/phonetics/            # 离线 CMUdict 音标表及许可证（单词发音）
scripts/                   # 版本号同步、Windows / macOS 发布、音标表生成
assets/screenshots/        # README 与博客使用的截图、动图
docs/                      # 官网、博客、架构说明、需求方案
.github/workflows/         # CI 与发布校验
VERSION                    # 双平台共用的版本号
```

## 🔨 构建与发布

macOS：
```bash
cd macos
open TypeTide.xcodeproj          # ⌘R 运行

# 签名发布 + 公证 DMG（先导出 APPLE_ID、APPLE_SPECIFIC_PASSWORD、APPLE_TEAM_ID）
./scripts/build-release.sh      # → build/TypeTide-x.y.z.dmg
```

要求：macOS 26+、Xcode 26+（Swift 6.2+ 工具链）以及 Metal Toolchain（`xcodebuild -downloadComponent MetalToolchain`）。内置 MLX 翻译需要 Apple Silicon。应用**未**沙盒化（需要辅助功能权限 + 合成键盘事件）。本地开发构建请用你的 Apple Development 团队签名，这样辅助功能授权在重新构建后依然有效。

Windows：
```powershell
windows\scripts\build-dev.ps1   # → windows/build/TypeTide.exe，并跑 --selftest
```

要求：Windows 10+、Visual Studio 2022+（MSVC、CMake、Ninja）。脚本会自己定位 Visual Studio，并保证中文版 MSVC 下增量编译正确；重新编译前先退出正在运行的 TypeTide（exe 会被锁住）。打安装包和便携 zip：`windows\scripts\build-release.ps1`。界面使用 Win32 + WinHTTP + UI Automation；发行包包含固定版本的 llama.cpp CPU 运行时，用于离线翻译。编译、打包、朗读用法、架构与测试体系见 [windows/README.md](windows/README.md)。

**发版** —— 双端共享一个版本号（根目录 `VERSION` 文件），可以以任意先后顺序附着到同一个 GitHub release：

```bash
./scripts/bump-version.sh            # patch +1，同步 pbxproj / CMake / rc / manifest
# 提交后，在各自平台上：
./scripts/release-windows.ps1        # Windows：构建安装包 + zip，创建/补传 release
./scripts/release-macos.sh           # macOS：构建公证 DMG，创建/补传 release
```

哪个平台先发就由它创建 `vX.Y.Z` tag，另一个平台稍后把自己的产物传到同一个 release 上。需要先 `gh auth login` 一次。

**同步上游** —— 拉取 `everettjf/typetide` 后合并进本分支。上游改了默认设置（快捷键等）时，以本分支为准；合并后用 `build-dev.ps1` 重新编译并跑自检。

## 🔧 常见问题

- **提示 "Couldn't read selected text"** → 两种取词方式都没拿到文字：UI Automation 读不到选区，模拟 Ctrl+C 也没让剪贴板变化。常见原因：其实没选中（焦点已经移走）；目标程序**以管理员身份运行**（普通权限的 TypeTide 无法向它发按键、读选区）；在终端、Vim、远程桌面等环境里 Ctrl+C 不是"复制"；或者应用复制太慢。在接管鼠标的终端程序里（例如 Claude Code 命令行），高亮是程序自己画的，终端本身没有选区，请**按住 Shift 拖动**来选中。先看同一处 Alt+D 是否也失败；Windows 上运行日志（见下）会记录每次取词，设置 `TYPETIDE_DEBUG=1` 后还能看到 UI Automation 细节。
- **提示“……正以管理员身份运行”（Windows）** → Windows 不允许普通权限程序读取或输入到管理员程序。在弹窗（或托盘菜单）中点 **以管理员身份重启**，在 UAC 中确认后由管理员实例接手；退出前一直保持管理员身份，开机自启仍以普通权限启动。
- **日志（Windows）** → `TypeTide.exe` 所在目录下的 `log\typetide-YYYYMMDD-HHMMSS.log`（以第一条记录的时间命名；安装目录不可写时退回 `%LOCALAPPDATA%\TypeTide\log`）。记录取词、模型错误、快捷键与钩子失败和崩溃，不记录选中文字、译文和密钥。堆损坏类崩溃绕过 TypeTide 自己的 dump；以管理员身份运行一次 `windows\scripts\enable-crash-dumps.ps1`，完整 dump 会写到 `%LOCALAPPDATA%\CrashDumps`。
- **快捷键没反应** → macOS：确认辅助功能已授权（设置 → 常规 显示 *已授权*）且菜单栏里 TypeTide 处于开启状态。Windows：可能有其他应用占用了该热键——**设置 → 快捷键**页底部会显示哪个组合失败，换一个后点**验证快捷键**。
- **没有译文** → Ollama：`ollama serve` 在运行吗？模型装了吗？（配置的模型没装时 TypeTide 会自动换成已装的。）OpenAI：检查 base URL / key / 模型名。
- **qwen3 之类的模型翻译特别慢** → TypeTide 已为 Ollama 模型自动关闭隐藏「思考」，并预加载所选模型、保持 10 分钟不卸载；如果还是慢，可能是模型对你的硬件太大了——在**设置 → Backend**（macOS）/ **翻译**（Windows）的下拉框里换个小的。
- **某些应用里弹窗位置不准** → 这些应用不暴露文字边界；弹窗会退回到光标位置。
- **Sequoia 或更早的 macOS 提示无法打开** → TypeTide 要求 **macOS 26+**。它基于当前的 SwiftUI 菜单栏和设置 API 构建，保持单一现代基线是小项目可靠性的前提。暂无支持旧版 macOS 的计划。
- **哪个语言填哪里？** → 在**设置 → 语言**里选你的**母语**和**外语**（没有容易搞反的“源/目标”概念）。每个快捷键有自己的方向；**自动**会检测选中文字的语言并翻译成另一种。

## 🤝 参与贡献

本分支的 Issue 和 PR 请提到 [wellsywu/typetide](https://github.com/wellsywu/typetide/issues)；上游版本同样存在的问题可以反馈到 [everettjf/typetide](https://github.com/everettjf/typetide/issues)。目前持续维护英文和简体中文 README。

## 📄 许可证

[MIT](LICENSE) —— 原始作品版权归 TypeTide 贡献者 / [everettjf/typetide](https://github.com/everettjf/typetide)；本分支的改动沿用同一许可证。

## Star History

[![Star History Chart](https://api.star-history.com/svg?repos=wellsywu/typetide&type=Date)](https://star-history.com/#wellsywu/typetide&Date)
