# 项目架构

> 编写时间：2026-10-23

## 内容

双平台原生实现，同一套产品逻辑（详细模块清单见 @AGENTS.md）。

```
macos/      SwiftUI 菜单栏 App（Xcode）
windows/    Win32 C++20 托盘 App（CMake + Ninja，零三方依赖）
contracts/  translation-contracts.json —— 双平台共享的一致性测试用例
scripts/    版本号同步、双平台发布脚本
docs/       官网静态页、博客、模型分发说明
```

主链路（两端一致）：

```
Shortcut / SelectionMonitor ─► SelectionCapture ─► TranslationService/Translator ─► Provider
                                      │                                             │
                              Popup / TextReplacer  ◄────────── 流式结果 ────────────┘
```

- 编排者：macOS `Core/TriggerController.swift`；Windows `src/App.cpp`（隐藏消息窗口）。
- 读：`handleRead → presentRead → runTranslationStream/startStream → 弹窗`。
- 写：`handleRewrite → captureForRewrite → translateFully → TextReplacer`（或先预览）。
- 线程模型：macOS 用 `@MainActor` + `Task`；Windows 主线程只跑消息循环，耗时工作放工作线程，用 `WM_APP_*` + 堆 payload 回主线程。
