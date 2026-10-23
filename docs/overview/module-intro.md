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
| 朗读 | `Speech/SpeechService.swift` → `SystemSpeechProvider` | `src/Speech.cpp` → `src/SapiSpeech.cpp` |
| 诊断 | `Services/LocalDiagnostics.swift` | `src/LocalDiagnostics.cpp` |
