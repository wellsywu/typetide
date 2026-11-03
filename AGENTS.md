# TypeTide — Agent Guide

System-wide **AI translation + inline rewrite**, native on two platforms:

- `macos/` — SwiftUI menu-bar app (Xcode project)
- `windows/` — Win32 C++20 tray app (CMake, no third-party deps)

Both do the same things:

- **Read**: select text → shortcut / floating icon / auto → translation popup.
- **Write**: type in native language → shortcut → translated & replaced in place.
- **Speak**: popup Listen / auto-speak after translation / read-aloud shortcut (toggle) → offline system TTS.
- **Explain**: select a term → ⌥E / Alt+E, or **Explain** in the translation popup → streamed explanation in the native language from a separately configured model (follow translation / Ollama / OpenAI-compatible; built-in TranslateGemma cannot explain). Popup is draggable by its header and keeps its position for its lifetime.

## Shared architecture

```
Shortcut / SelectionMonitor ─► SelectionCapture ─► TranslationService ─► provider
                                      │                                     │
                              Popup / TextReplacer  ◄──────────── streamed result
```

Backends: macOS defaults to built-in MLX / TranslateGemma 4B (Apple Silicon, one-time model download). Ollama (`http://127.0.0.1:11434`) remains selectable on both platforms, as does any OpenAI-compatible
endpoint (`/chat/completions`, SSE streaming). 10 languages, native/foreign
pair, per-shortcut direction (auto-detect or fixed), 4 rewrite styles.

## macOS (`macos/`)

- `Core/` — `SelectionCapture` (AX `kAXSelectedText` + synthetic-⌘C fallback, restores clipboard), `TextReplacer` (synthetic paste, undo-safe), `TriggerController` (orchestrates read/write), `SelectionMonitor` (global mouse-up → AX selection), `PopupPositioner`, `Keyboard`, `Pasteboard`, `AccessibilityPermission`, `LaunchAtLogin`.
- `Translation/` — `TranslationProvider` protocol; `LocalTranslationProvider` (MLX, faithful translation), `BuiltInModelManager` (pinned and verified downloads), `OllamaProvider`, `OpenAIProvider` (SSE); `TranslationService` (routing + cache + style; `explain(text:in:detail:)`); `ModelProfile` + `ModelProfileResolver` (explain backend resolution — translation key reused only for the same base URL); `ExplainPrompt`; `TranslationCache`; `OllamaModelResolver` (auto-pick installed model).
- `Speech/` — `SpeechService` (voice choice, state, diagnostics) → `SpeechProvider` protocol; `SystemSpeechProvider` (AVSpeechSynthesizer); `SpeechVoiceSelector` (pure, shared contract with Windows). Add cloud TTS as another provider.
- `UI/` — `TranslationPopupView` + `PopupController` (width = `popupMaxWidth`, body grows up to `popupMaxHeight`; 0 = auto width / no height limit; edge drags write back to these two settings; `popupDismiss` = clickOutside / manual — manual reuses the open panel), `PopupResizeHandle` (left/right/bottom edge strips), `SelectionIconWindow`.
- `Config/` — `AppSettings` (single source of truth, UserDefaults-backed), `LanguageConfig`.
- `Services/` — `GlobalShortcutCenter` (Carbon, multi-hotkey), `UpdateChecker`, `SystemServiceProvider`.
- `Views/` — `MenuBarView`, `SettingsView/*` (General, Behavior, Backend, Language, Models, Shortcuts, Skip Apps, About).

### Conventions & gotchas

- **No sandbox** (`TypeTide.entitlements` empty) — needs Accessibility + CGEvent posting. `LSUIElement = true` (menu-bar only).
- **Sign dev builds** (Apple Development team is configured) so the Accessibility grant persists across rebuilds; an unsigned/ad-hoc build’s grant won’t stick.
- Carbon hotkeys fire without Accessibility, but capture/replace are guarded by `AccessibilityPermission.isGranted`.
- Read direction: detected → `LanguageConfig.sourceLanguage` (native). Write: native → `targetLanguage`.
- Settings via `@AppStorage(AppSettings.Keys.*)`; behavior changes call `TriggerController.shared.applyEnabledState()`.

### Build

```bash
cd macos
xcodebuild -scheme TypeTide -configuration Debug build   # signed
./scripts/build-release.sh                              # notarized DMG (needs .env)
```

## Windows (`windows/`)

Pure Win32 + WinHTTP + UI Automation, C++20, CMake + Ninja, zero third-party
dependencies (tiny JSON parser included in `src/Json.h`).

- `src/App.*` — orchestrator (TriggerController equivalent), owns the message-only window that receives hotkeys and worker notifications.
- `src/SelectionCapture.*` — UI Automation TextPattern selection + synthetic Ctrl+C clipboard fallback (clipboard always restored); also returns the selection's screen rect for popup anchoring.
- `src/TextReplacer.*` — synthetic Ctrl+V paste (undo-safe), clipboard restored after.
- `src/Translator.*` — task-aware (`TranslationTask::Translate/Explain`) provider interface; `ModelProfile`, `ResolveExplainProfile`, `ExplainSystemPrompt`; Ollama NDJSON + OpenAI SSE streaming over WinHTTP; in-memory LRU cache. Ollama requests send `"think": false` (retry without on 400) — thinking models (qwen3 family) otherwise stall for minutes on hidden reasoning.
- `src/OllamaModels.*` — `/api/tags` model list (settings dropdown) + auto-replace an uninstalled configured model at startup.
- `src/Language.*` — 10 languages, prompts, detection (script ranges + Latin stopword scoring).
- `src/PopupWindow.*` — streaming translation popup (Listen / Copy / Replace, Esc / click-outside dismiss). Placement is decided once at open (`popupplacement::ChooseFrame`): the top edge never moves, height only grows while streaming (body capped at 320 px, then scrolls and follows the tail), deltas are re-laid out at most every 50 ms; very tall selections anchor to the pointer. Size (settings, logical px): width = `popupMaxWidth` (0 = 1/3 of the work area), height grows with the content up to `popupMaxHeight` (0 = work area only). Dragging the left/right edge writes `popupMaxWidth`, the bottom edge writes `popupMaxHeight` and pins that popup's height (saved on release); legacy `popupWidth`/`popupHeight` migrate on load. `popupDismiss = manual` skips click-outside closing (✕ and Esc still close) and reuses the open popup for the next request. Esc is a `RegisterHotKey` while the popup is open (low-level hooks miss keys sent to elevated windows); the keyboard hook is only the fallback when another app holds Esc.
- `src/ThemedButton.*` — dark-mode check box / radio labels via `NM_CUSTOMDRAW` (the dark theme ignores `WM_CTLCOLORBTN` and draws them near-black).
- `src/Speech.*` / `src/SapiSpeech.cpp` — read aloud: `speech::Service` → `speech::Provider`; SAPI 5 (Desktop + OneCore voices), async with `WM_APP_TTS_EVENT` notifications, `SPF_IS_NOT_XML` always. `TypeTide.exe --selftest-speech` speaks a real sample.
- `src/SelectionIcon.*` / `src/SelectionMonitor.*` — floating icon & auto-translate triggers (WH_MOUSE_LL).
- `src/SettingsWindow.*` — native settings dialog (tabs: General, Backend, Explain, Language, Shortcuts, Behavior, About); General → Interface language switches the UI live.
- `src/Localization.h` — UI language (`system` / `en` / `zh-CN`, saved as `uiLanguage`, independent of translation languages); `i18n::Text(english, chinese)` literal pairs with English fallback, atomic snapshot safe for workers.
- `src/Settings.*` — JSON settings at `%APPDATA%\TypeTide\settings.json`.
- `src/Logger.*` — run log `<exe dir>\log\typetide-YYYYMMDD-HHMMSS.log` (named after its first record; falls back to `%LOCALAPPDATA%\TypeTide\log` when the exe dir isn't writable; 5 MB roll, keep 20; `TYPETIDE_LOG_DIR` overrides). INFO+ always, DEBUG (`util::Log`) only with `TYPETIDE_DEBUG`. Never log selected text, translations or keys. Crash path uses `WriteFatalRaw` (no lock, no heap).
- `src/Elevation.*` — UIPI guard: `ForegroundTarget()` compares the foreground process integrity level with ours; capture entry points stop before UIA/clipboard and show the "running as administrator" popup with **Restart as Administrator** (`ShellExecuteEx runas` on a worker, `--elevated-restart` waits for the old instance's mutex).
- `src/TrayIcon.*`, `src/Hotkeys.*`, `src/LaunchAtLogin.*` (HKCU Run key), `src/UpdateChecker.*`.

### Conventions & gotchas

- New self-tests live in `windows/tests/` (mirrors `src/`, linked into `--selftest`).
- All UI on the main thread, and the main thread NEVER sleeps (a stalled message loop gets WH_*_LL hooks silently removed). Waiting work (clipboard-fallback capture, paste replace, HTTP) lives on worker threads posting `WM_APP_*` messages with heap payloads (receiver frees).
- Workers must not read `Settings::shared()` — snapshot config on the main thread and pass it in (see `BackendConfig` in Translator.cpp, `FetchInstalledAsync`).
- Paste replace uses clipboard delayed rendering (WM_RENDERFORMAT = "target consumed the paste"); settings saves are atomic (tmp+rename); crashes dump minidumps to `%APPDATA%\TypeTide\crashes` (fail-fast/heap corruption skip that filter — VEH logs a FATAL line; `scripts/enable-crash-dumps.ps1` turns on WER full dumps).
- Single instance: a normal instance started next to an elevated one gets `ERROR_ALREADY_EXISTS` (measured); `ERROR_ACCESS_DENIED` is still treated as "already running" defensively. Its "open Settings" message is dropped by UIPI unless the elevated main window allows it — so it allows `WM_APP_TRAY`, `WM_APP_OPEN_SETTINGS` and `TaskbarCreated` through UIPI (`ChangeWindowMessageFilterEx`).
- `RegisterHotKey` fails if another app owns the combo — surface it, don't crash.
- Keep feature parity with macOS where it makes sense; follow Windows conventions where they differ (tray vs menu bar, Alt vs ⌥, registry Run key vs SMAppService).

### Build

```powershell
windows\scripts\build-dev.ps1          # build windows/build + --selftest; -Clean for a full rebuild
```

Always build through `build-dev.ps1` (`build-release.ps1` uses it too). Localized MSVC prints the `/showIncludes` prefix in the console code page, and CMake stores the bytes it saw at configure time. If you configure and build under different code pages, Ninja records no header dependencies, so header edits leave stale objects with an old class layout, and the app crashes at runtime. The script pins UTF-8, compares the `cl` prefix with `rules.ninja`, and reconfigures from scratch when they differ. It also checks with `ninja -t deps` that `App.cpp.obj` has recorded header dependencies; objects built outside the script (another terminal code page, an IDE) have none, so it does a full rebuild.

## Releases

Both platforms share ONE version: the root `VERSION` file, synced everywhere by
`scripts/bump-version.sh` (default patch+1; `--minor` / `--major` / explicit).
It writes pbxproj MARKETING_VERSION, windows CMakeLists/rc/manifest — when
touching the manifest remember only the app's own assemblyIdentity may change;
the Common-Controls `version="6.0.0.0"` must stay or the exe fails SxS at start.

Release per platform, either order, onto the same `vX.Y.Z` tag:
- `scripts/release-windows.ps1` (on Windows) → builds via
  `windows/scripts/build-release.ps1` (Release exe + self-test gate + Inno
  Setup installer from `windows/installer/TypeTide.iss` + portable zip), then
  `gh release create`-if-missing + upload.
- `scripts/release-macos.sh` (on a Mac) → notarized DMG via
  `macos/scripts/build-release.sh`, then create-if-missing + upload
  `TypeTide-X.Y.Z.dmg`.
Both need `gh auth login` once. `UpdateChecker` (both apps) reads
`releases/latest` at `everettjf/typetide`.

Keep `README.md` free of the app's release version — link to `../../releases`,
refer to artifacts as `TypeTide-Setup-x.y.z.exe` / `build/TypeTide.dmg` style,
never a pinned literal version. Platform/dependency versions (macOS 26+,
Windows 10+, Swift 5.9+, C++20) are fine.

## Current Product Priorities

- Use **TypeTide** consistently in repository metadata, update feeds, documentation, UI, package names, and website copy; treat Saypick only as historical naming.
- Track selection-capture success, replacement success, time to first translated token, total latency, cancellation, and provider failure locally during development without collecting user text.
- Keep Ollama as a first-class offline path and make network-provider use obvious before selected text leaves the device.
- Maintain parity tests for language direction, smart detection, prompt construction, streaming assembly, and clipboard restoration on macOS and Windows.
