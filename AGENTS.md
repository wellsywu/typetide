# TypeTide — Agent Guide

System-wide **AI translation + inline rewrite**, native on two platforms:

- `macos/` — SwiftUI menu-bar app (Xcode project)
- `windows/` — Win32 C++20 tray app (CMake, no third-party deps)

Both do the same things:

- **Read**: select text → shortcut / floating icon / auto → translation popup. Selections are cleaned first (PDF hard wraps / hyphenation joined); read style defaults to **Readable** (natural wording, long paragraphs split client-side, half-line paragraph spacing). A single word shows its pronunciation (offline CMUdict IPA, model fallback) in translation and explanation popups, and Listen reads the word itself.
- **Write**: type in native language → shortcut → translated & replaced in place.
- **Speak**: popup Listen / auto-speak after translation / read-aloud shortcut (toggle) → offline system TTS.
- **Explain**: select a term → ⌥E / Alt+E, or **Explain** in the translation popup → streamed explanation in the native language from a separately configured model (follow translation / Ollama / OpenAI-compatible; built-in TranslateGemma cannot explain). Optional **web search** before explaining (Tavily / Bocha, off by default): results go to the model as reference data, sources are appended, web-backed explanations are never cached. Popup is draggable by its header and keeps its position for its lifetime.

## Shared architecture

```
Shortcut / SelectionMonitor ─► SelectionCapture ─► TranslationService ─► provider
                                      │                                     │
                              Popup / TextReplacer  ◄──────────── streamed result
```

Backends: macOS defaults to built-in MLX / TranslateGemma 4B (Apple Silicon, one-time model download). Ollama (`http://127.0.0.1:11434`) remains selectable on both platforms, as does any OpenAI-compatible
endpoint (`/chat/completions`, SSE streaming). 11 languages, native/foreign
pair, per-shortcut direction (auto-detect or fixed), 4 rewrite styles.

## macOS (`macos/`)

- `Core/` — `SelectionCapture` (AX `kAXSelectedText` + synthetic-⌘C fallback, restores clipboard), `TextReplacer` (synthetic paste, undo-safe), `TriggerController` (orchestrates read/write), `SelectionMonitor` (global mouse-up → AX selection), `PopupPositioner`, `Keyboard`, `Pasteboard`, `AccessibilityPermission`, `LaunchAtLogin`.
- `Translation/` — `ReadText` (normalize / paragraphize / single word / model phonetic line — same rules as Windows `ReadText`, contracts-guarded), `Phonetics` (binary search over the bundled `data/phonetics/en-us-ipa.tsv`); `TranslationProvider` protocol; `LocalTranslationProvider` (MLX, faithful translation), `BuiltInModelManager` (pinned and verified downloads), `OllamaProvider`, `OpenAIProvider` (SSE); `TranslationService` (routing + cache + style; `explain(text:in:detail:)`); `ModelProfile` + `ModelProfileResolver` (explain backend resolution — translation key reused only for the same base URL); `ExplainPrompt`; `WebSearch` (Tavily / Bocha client + query / result formatting / parsing, contracts-guarded, same rules as Windows `WebSearch`); `TranslationCache`; `OllamaModelResolver` (auto-pick installed model).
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
- `src/WebSearch.*` — explain web search (Tavily / Bocha over `http::Post` with an 8 s timeout): query building, result formatting, sources footer, response parsing — pure functions shared with macOS via `contracts/translation-contracts.json` (`webSearchCases`). `translator::Stream` runs it on the worker before the model call and reports `StreamStatus::Searching` (→ `WM_APP_TR_STATUS`, popup "Searching the web"). Keys in Credential Manager (`TypeTide/TavilyApiKey`, `TypeTide/BochaApiKey`); log only provider, result count, time.
- `src/Handoff.*` / `src/HandoffLaunch.*` — explain **Hand off ▾** (Windows only for now): link targets — Claude Desktop (`claude://claude.ai/new?q=`), ChatGPT desktop (`codex://threads/new?prompt=&path=`, documented at learn.chatgpt.com) and custom links — all go through `handoff::BuildLink`: a custom link target has a prompt parameter name (required, value = hand-off content), an optional workspace parameter name + folder, and up to 4 extra `name = value` parameters; `HandoffApp::linkSpec()` turns them into the generic `LinkSpec` (`{prompt}` row, `{path}` row, extras), where values are fixed text with the variables `{prompt}` `{text}` `{path}` `{lang}` substituted (the UI no longer offers them; older configs keep working), then percent-encoded; a row whose variable is empty is skipped; `ValidateLink` rejects drive paths / `file:` / script and known-abused schemes / bad, duplicate or empty parameter names / empty values / unknown `{variables}` (prefill only; too long → model-condensed brief → copy + open without the content). Working folder (`handofflaunch::WorkDir`, main thread, only for targets that use one — CLIs and links with `{path}`): the target's own folder → `handoffWorkDir` → `~/.typetide` → user folder; a missing folder is created (with its parents, `SHCreateDirectoryExW`) only at hand-off time — the user's folders only when `CanCreateDir` (full local drive path, no UNC / mapped network drive), otherwise the next one is used; the settings page only shows what will happen, Claude Code / Codex in a new console with a condensed brief (`TranslationTask::Condense`, explain profile, never cached) as the only argument, custom programs (Explain settings, 3 slots) get the full text pasted only after checking foreground process, UIA focused element editable and integrity level — otherwise copy-only. **Never build a command line from raw text**: `handoff::SanitizeArg` maps control chars to spaces and shell-significant ASCII to full-width, caps at 2000; `.cmd` shims go through `cmd.exe /d /s /c` and are re-parsed by cmd, which quoting alone can't make safe. Elevated TypeTide launches targets through Explorer (`IShellDispatch2::ShellExecute`) so they don't inherit admin. Log only target kind, outcome, time. Claude Desktop detection asks `IApplicationAssociationRegistration` first (the store/MSIX build registers `claude://` under an AppX ProgId with no `shell\open\command`).
- `src/OllamaModels.*` — `/api/tags` model list (settings dropdown) + auto-replace an uninstalled configured model at startup.
- `src/Language.*` — 11 languages, prompts, detection (script ranges + Latin stopword scoring).
- `src/ReadText.*` — read-path text rules (normalize selection, paragraphize output, single-word check, split the model's `/IPA/` first line); `src/Phonetics.*` — offline IPA lookup over `data/phonetics/en-us-ipa.tsv` embedded as RCDATA (binary search on the resource, no load). Regenerate the table with `scripts/build-phonetics.py <cmudict.dict>`; keep the TSV LF (`.gitattributes`) and ship `CMUDICT-LICENSE` (installer/zip/app resources).
- `src/PopupWindow.*` — streaming translation popup (Listen / Copy / Replace, Esc / click-outside dismiss). Replace runs on mouse-up (closing on mouse-down let the release reach the editor mid-paste); an error popup with `onSourceChange` set shows a **Source** picker that re-translates with that source for this request only (settings untouched). Placement is decided once at open (`popupplacement::ChooseFrame`): the top edge never moves, height only grows while streaming (body capped at 320 px, then scrolls and follows the tail), deltas are re-laid out at most every 50 ms; very tall selections anchor to the pointer. Painting is layout-once: `layoutAndResize` measures the body into cached text blocks and `paint` draws only the blocks inside the viewport (never `DT_CALCRECT` per frame), into a persistent back buffer with `DC_BRUSH`/`DC_PEN`; the tide timer invalidates only the body viewport. Drag/resize: the mouse hook only records the latest point and keeps at most one `kDragMouse` queued; `WM_MOUSEMOVE` moves directly and an unchanged point is skipped. Size (settings, logical px): width = `popupMaxWidth` (0 = 1/3 of the work area), height grows with the content up to `popupMaxHeight` (0 = work area only). Dragging the left/right edge writes `popupMaxWidth`, the bottom edge writes `popupMaxHeight` and pins that popup's height (saved on release); legacy `popupWidth`/`popupHeight` migrate on load. `popupDismiss = manual` skips click-outside closing (✕ and Esc still close) and reuses the open popup for the next request. Esc is a `RegisterHotKey` while the popup is open (low-level hooks miss keys sent to elevated windows); the keyboard hook is only the fallback when another app holds Esc.
- `src/ThemedButton.*` — dark-mode check box / radio labels via `NM_CUSTOMDRAW` (the dark theme ignores `WM_CTLCOLORBTN` and draws them near-black).
- `src/Speech.*` / `src/SapiSpeech.cpp` — read aloud: `speech::Service` → `speech::Provider`; SAPI 5 (Desktop + OneCore voices), async with `WM_APP_TTS_EVENT` notifications, `SPF_IS_NOT_XML` always. Each utterance is preceded by a fixed `<silence msec="N"/>` (`speechLeadingSilenceMs`, default 400, Read aloud → Lead-in silence): idle Bluetooth outputs drop the first few hundred ms, which swallowed short words. Single words pick their voice via `speech::SingleWordLanguage` (dictionary hit → English, else detect → source → foreign). `TypeTide.exe --selftest-speech` speaks real samples plus one word after 10 s idle.
- `src/SelectionIcon.*` / `src/SelectionMonitor.*` — floating icon & auto-translate triggers (WH_MOUSE_LL).
- `src/SettingsWindow.*` — native settings dialog (pages: General, Translation (model + style), Explain, Read aloud, Selection, Popup, Languages, Shortcuts, Excluded apps, Diagnostics, About — nav label = page title; each page is built by its own `build…Page(s)` (layout + fill from `Settings`), `buildPages` calls them in nav order, `pageName()`); General → Interface language switches the UI live. Pages are laid out with `PageBuilder` (label column 140, controls at x+150, 26 px fields, 34 px rows, section headers; hints in a smaller secondary font, height measured from the text — so a language switch rebuilds and re-stretches instead of restoring old rects). Tall pages scroll with the wheel only (no scroll bar): `scrollPageTo` moves the page's controls under `WM_SETREDRAW FALSE` and the window has `WS_CLIPCHILDREN` (no flicker); combo boxes hand the wheel to the page while it is scrollable. Opening never blocks on slow probes: the window is created hidden and shown after the pages are built (`showPainted`: cloaked with `DWMWA_CLOAK`, painted with all children via `RDW_UPDATENOW`, then uncloaked — otherwise unpainted child areas flash white under `WS_CLIPCHILDREN`; class background brush is null). `WM_SETREDRAW` only through `pauseRedraw` / `resumeRedraw`, which skip hidden windows: `WM_SETREDRAW TRUE` sets `WS_VISIBLE`, so on the hidden window it marked it visible without a real show and the nav stayed white; SAPI voice enumeration (`speech::EnumerateSystemVoices`) and hand-off detection (protocol + PATH scan) run on workers and post `kMsgVoices` / `kMsgHandoffDetection` (results cached; edits reuse them). Closing only hides the window (`WM_CLOSE` commits the focused field, cancels a model download like before, records `Settings::revision()`); reopening returns to the first page and refreshes launch-at-login, built-in model status, voices, hand-off detection and the Ollama list — if anything saved settings while it was hidden (revision changed), page controls are rebuilt from `Settings` (`rebuildPageControls(false, 0)`). Explain → Custom targets (≤ 5, `handoffApps` is a vector): the target combo lists them plus "+ New target…", Delete removes one; the link and program field groups sit at the same place and `applyHandoffVisibility` shows one (also re-applied after `showPage`, which shows every control of a page). Link group: prompt row (name + full / brief), workspace row (name + folder), extra parameter rows pre-built (4 × name / = / value / ✕, 0 shown by default); `layoutHandoffParams` moves Add and the preview to follow the last shown row (offsets captured at build), and `pageContentBottom` ignores hidden controls. Settings JSON: `extraParams` present = current format; otherwise Plan A / C rows migrate on load (`{prompt}` row → prompt name, `{path}` row → workspace name, Plan D `dir` → workspace folder). Folder rows (default, one per ChatGPT / Claude Code / Codex) show the folder used when empty as their cue; labels are greyed with `dimLabel` (secondary colour) instead of `EnableWindow`, since a disabled STATIC draws embossed text in dark mode. The link preview re-validates on every keystroke from the controls, settings are written on kill-focus. Single-line edits are created without `WS_BORDER` (a bordered edit draws its border inside its client and keeps the text at the top): `editCenterProc` reserves a 1px frame plus top/bottom padding in `WM_NCCALCSIZE` and paints the frame itself in `WM_NCPAINT` (gray, accent when focused) — themed borders would ignore the padding.
- `src/Localization.h` — UI language (`system` / `en` / `zh-CN`, saved as `uiLanguage`, independent of translation languages); `i18n::Text(english, chinese)` literal pairs with English fallback, atomic snapshot safe for workers.
- `src/Settings.*` — JSON settings at `%APPDATA%\TypeTide\settings.json`.
- `src/Logger.*` — run log `<exe dir>\log\typetide-YYYYMMDD-HHMMSS.log` (named after its first record; falls back to `%LOCALAPPDATA%\TypeTide\log` when the exe dir isn't writable; 5 MB roll, keep 20; `TYPETIDE_LOG_DIR` overrides). INFO+ always, DEBUG (`util::Log`) only with `TYPETIDE_DEBUG`. Never log selected text, translations or keys. Crash path uses `WriteFatalRaw` (no lock, no heap).
- `src/Elevation.*` — UIPI guard: `ForegroundTarget()` compares the foreground process integrity level with ours; capture entry points stop before UIA/clipboard and show the "running as administrator" popup with **Restart as Administrator** (`ShellExecuteEx runas` on a worker, `--elevated-restart` waits for the old instance's mutex).
- `src/TrayIcon.*` (`NOTIFYICON_VERSION_4`: left click / `NIN_SELECT` / `NIN_KEYSELECT` opens Settings, `WM_CONTEXTMENU` shows the menu — not `WM_RBUTTONUP` too, or the menu opens twice), `src/Hotkeys.*`, `src/LaunchAtLogin.*` (HKCU Run key), `src/UpdateChecker.*`.

### Conventions & gotchas

- New self-tests live in `windows/tests/` (mirrors `src/`, linked into `--selftest`).
- All UI on the main thread, and the main thread NEVER sleeps (a stalled message loop gets WH_*_LL hooks silently removed). Waiting work (clipboard-fallback capture, paste replace, HTTP) lives on worker threads posting `WM_APP_*` messages with heap payloads (receiver frees).
- Workers must not read `Settings::shared()` — snapshot config on the main thread and pass it in (see `BackendConfig` in Translator.cpp, `FetchInstalledAsync`).
- Paste replace uses clipboard delayed rendering (WM_RENDERFORMAT = "target consumed the paste"); settings saves are atomic (tmp+rename); crashes dump minidumps to `%APPDATA%\TypeTide\crashes` (fail-fast/heap corruption skip that filter — VEH logs a FATAL line; `scripts/enable-crash-dumps.ps1` turns on WER full dumps).
- Single instance: a normal instance started next to an elevated one gets `ERROR_ALREADY_EXISTS` (measured); `ERROR_ACCESS_DENIED` is still treated as "already running" defensively. Its "open Settings" message is dropped by UIPI unless the elevated main window allows it — so it allows `WM_APP_TRAY`, `WM_APP_OPEN_SETTINGS` and `TaskbarCreated` through UIPI (`ChangeWindowMessageFilterEx`).
- `RegisterHotKey` fails if another app owns the combo — surface it, don't crash.
- `src/TypeTide.rc` is UTF-8 and starts with `#pragma code_page(65001)`; without it rc.exe reads the file in the system code page (GBK on Chinese Windows) and the version info's "—" shows as "鈥?" in Task Manager.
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
