# 模块介绍

> 编写时间：2026-10-23

## 内容

完整清单见 @AGENTS.md，这里只列入口和关键依赖。

| 职责 | macOS | Windows |
|------|-------|---------|
| 编排 | `Core/TriggerController.swift` | `src/App.cpp` |
| 取词 | `Core/SelectionCapture.swift` | `src/SelectionCapture.cpp` |
| 替换 | `Core/TextReplacer.swift` | `src/TextReplacer.cpp` |
| 翻译服务 | `Translation/TranslationService.swift` + Providers | `src/Translator.cpp` |
| 方向决策 | `Services/TranslationRouting.swift` | `src/Language.cpp` |
| 弹窗 | `UI/PopupController.swift` + `TranslationPopupView.swift` | `src/PopupWindow.cpp` |
| 设置 | `Config/AppSettings.swift` + `Views/SettingsView/*` | `src/Settings.*` + `src/SettingsWindow.cpp` |
| 热键 | `Services/GlobalShortcutCenter.swift` | `src/App.cpp`（RegisterHotKey） |
| 解释 | `Translation/ModelProfile.swift` + `ExplainPrompt.swift` | `src/Translator.cpp`（`ResolveExplainProfile` / `ExplainSystemPrompt`） |
| 解释联网搜索 | `Translation/WebSearch.swift`（`TranslationService.explain` 前置搜索） | `src/WebSearch.cpp`（`translator::Stream` 工作线程前置搜索） |
| 解释转交 Agent | 二期 | `src/Handoff.cpp`（交接文本、参数清洗、命令行、链接校验与拼接，contracts `handoffCases`）+ `src/HandoffLaunch.cpp`（发现目标、启动、校验后自动粘贴）；`App::startHandoff` 编排，精简走 `TranslationTask::Condense` |
| 阅读文本处理 | `Translation/ReadText.swift` | `src/ReadText.cpp`（规则由 `contracts/` 共享用例守护） |
| 单词音标 | `Translation/Phonetics.swift`（app 资源） | `src/Phonetics.cpp`（RCDATA），数据 `data/phonetics/en-us-ipa.tsv` |
| 朗读 | `Speech/SpeechService.swift` → `SystemSpeechProvider` | `src/Speech.cpp` → `src/SapiSpeech.cpp` |
| 诊断 | `Services/LocalDiagnostics.swift` | `src/LocalDiagnostics.cpp` |
