# 技术栈

> 编写时间：2026-10-23

## 内容

| 平台 | 语言/框架 | 依赖 | 系统 API |
|------|-----------|------|----------|
| macOS 26+ | Swift 5.9+ / SwiftUI / AppKit | SPM：`mlx-swift-lm`（内置 TranslateGemma）、`ollama-swift` | AX（Accessibility）、CGEvent、Carbon 热键、UserDefaults |
| Windows 10+ | C++20 / Win32 | 无（自带 `src/Json.h`） | UI Automation、WinHTTP、RegisterHotKey、WH_*_LL 钩子、注册表 Run 键 |

- 翻译后端：内置本地模型 / Ollama（NDJSON 流）/ OpenAI 兼容（SSE 流）。
- 构建：`xcodebuild`；`cmake -G Ninja`。发布：Inno Setup 安装包、notarized DMG。
- 测试：macOS `TypeTideTests`、`TypeTideE2ETests`；Windows 内置 `SelfTest.cpp`（发布前门禁），两端共享 `contracts/`。
