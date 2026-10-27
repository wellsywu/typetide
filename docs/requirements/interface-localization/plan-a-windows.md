# Windows interface localization plan

> 编写时间：2026-10-27

1. Add a persisted `uiLanguage` preference (`system`, `en`, `zh-CN`) and a thread-safe UI-language snapshot, with English fallback.
2. Localize settings, tray menus, popup actions, and application-authored status/error messages without changing model prompts or transport values.
3. Add the language selector under General and refresh the interface without restarting or losing settings edits.
4. Verify language resolution, preference migration/persistence, translation-language independence, live UI switching, and existing regression tests with a Release build.

No new dependencies. macOS localization and additional UI languages are outside this Windows delivery. External provider error text and Windows-owned dialogs remain in their original language.
