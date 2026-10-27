# Windows interface localization delivery

> 编写时间：2026-10-27

Added a General → Interface language selector with English, 简体中文, and a system default. Switching refreshes the existing settings window and popup without restarting. The preference is saved independently of native/foreign translation languages.

Localized application-authored settings, tray menus, popup controls, translation/backend status, model download messages, and speech errors. Technical identifiers, prompts, user text, and provider-supplied errors remain intact. No dependencies were added.

The settings refresh retains the top-level HWND for asynchronous replies, current navigation page, control geometry, pending edit text, available Ollama models, and active operation state. Completed successful backend checks refresh their text and timing labels in the selected language. Failed checks retain their diagnostic details instead of disappearing during a language switch; provider error text remains unchanged.

Validation: MSVC Release build succeeded. Full `--selftest` passed with 237 checks, including locale fallback/overrides, old and invalid preference handling, persistence, translation-language independence, live English/Chinese switching, unsaved edit preservation, completed backend status refresh, failure-detail preservation, and the existing popup drag regressions. `git diff --check` passed.

Not verified: visual layout across all DPI settings, live model downloads during language switching, and macOS (unchanged). Windows-owned dialogs and provider-returned diagnostics follow their own language. The running old app was not replaced; the verified executable is `windows/build/TypeTide-localized.exe`.
