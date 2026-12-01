# TypeTide for Windows

Native Win32 C++20 port of TypeTide — system-wide AI translation & inline
rewrite. WinHTTP handles networking, UI Automation captures selections, and a
bundled llama.cpp CPU runtime powers the built-in model. No Electron.

## Feature parity with macOS

| | macOS | Windows |
|---|---|---|
| Read · translate selection | ⌥D → popup | Alt+D → popup |
| Write · rewrite in place | ⌥R | Alt+R |
| Read aloud (popup Listen · auto-speak · shortcut) | AVSpeechSynthesizer · ⌥S | SAPI 5 (Desktop + OneCore voices) · Alt+S |
| Explain term / passage (separate model) | ⌥E | Alt+E |
| Explain web search (Tavily / Bocha, opt-in) | ✅ | ✅ |
| Explain hand-off (Claude / ChatGPT / CLI agents / links / programs) | — | ✅ |
| Single-word pronunciation (offline IPA) | ✅ | ✅ |
| Selection capture | AX API → clipboard fallback | UI Automation TextPattern → clipboard fallback |
| Undo-safe replace | synthetic ⌘V | synthetic Ctrl+V |
| Backends | Built-in TranslateGemma · Ollama · OpenAI-compatible | same |
| Ollama model picker / auto-resolve | ✅ | ✅ (dropdown from /api/tags; invalid model auto-replaced at startup) |
| Floating icon / auto-translate on select | ✅ | ✅ (low-level mouse hook) |
| Retarget language in popup | ✅ | ✅ |
| Pick source language in error popup | — | ✅ |
| Draggable / resizable popup, keep-open mode | ✅ | ✅ (edge drags write width / max height) |
| Styles (Faithful/Formal/Casual/Polished) | ✅ | ✅ |
| Menu bar / tray | menu bar | system tray |
| Launch at login | SMAppService | HKCU Run key |
| Per-app skip list | ✅ | ✅ (exe name) |
| Update check | GitHub Releases | same |
| Settings | SwiftUI window | native tabbed window |
| Shortcut actions / verification | ✅ | ✅ |
| First-run backend check | ✅ | ✅ |
| Local privacy-safe diagnostics | ✅ | ✅ |
| System light/dark settings UI | ✅ | ✅ |
| Interface language (English / 简体中文 / system) | ✅ | ✅ |
| Elevated target apps | — | detected; offers **Restart as Administrator** |
| Run log | — | `log\typetide-*.log` beside the exe |
| Permissions needed | Accessibility | none |

Settings persist to `%APPDATA%\TypeTide\settings.json`
(override the dir with the `TYPETIDE_DATA_DIR` env var). The run log is
`log\typetide-YYYYMMDD-HHMMSS.log` next to `TypeTide.exe` (falls back to
`%LOCALAPPDATA%\TypeTide\log`; `TYPETIDE_LOG_DIR` overrides). It records
INFO and above; set `TYPETIDE_DEBUG=1` to add DEBUG lines. It never contains
selected text, translations or keys.

Cloud API presets are available for OpenAI, OpenRouter, and DeepSeek, alongside
any custom OpenAI-compatible `/chat/completions` endpoint. In normal use the API
key is stored in Windows Credential Manager; it is never written back to
`settings.json`. Ollama models are preloaded at startup and kept warm for 10
minutes to avoid cold-start delays.

The shortcut editor supports Ctrl, Shift, Alt, and the Windows key. There are four
shortcuts (defaults Alt+D / Alt+R / Alt+S / Alt+E): the translate and rewrite
shortcuts each independently choose smart/native/foreign direction and popup or
in-place replacement; the third reads the selection aloud; the fourth explains it.
Any shortcut can be cleared; keep at least one configured for keyboard triggering.
If a combination is taken by another app or duplicated, the Shortcuts page shows
the problem inline (and Settings opens on that page at startup) — nothing blocks.
The Ollama picker also recommends an installed model size from the machine's
physical memory; it never downloads or changes models by itself.

The settings window pages are: General, Translation, Explain, Read aloud,
Selection, Popup, Languages, Shortcuts, Excluded apps, Diagnostics, About.
**General → Interface language** switches the UI between English and
简体中文 live.

## Read aloud

Offline, using the voices Windows already has — selected text never leaves the PC.

- **Popup** — when a translation finishes, click **🔊 Listen** (it turns into
  **■ Stop**). Escape, clicking outside, changing the target language, or
  starting a new translation stops playback.
- **Shortcut** — select any text and press **Alt+S** to hear it in a voice that
  matches its detected language; press **Alt+S** again to stop. No popup appears
  unless something goes wrong.
- **Auto-speak** — Settings → Read aloud → *Read the translation aloud when it
  finishes*.
- **Voices & speed** — Settings → Read aloud: speed (0.5×–2×), a voice for your
  native and foreign language (*Automatic* picks the best match), lead-in
  silence (default 400 ms, so Bluetooth outputs don't swallow short words), and
  **Preview**. Desktop and OneCore voices are both listed.
- **Single words** — the popup shows the word's pronunciation (offline IPA) and
  Listen reads the word itself.
- **Missing language** — if no voice is installed for a language (Bengali,
  Hindi, Indonesian… are often absent), TypeTide says so. Add one in
  **Windows Settings → Time & language → Language & region / Speech**, then
  reopen TypeTide Settings.

## Explain

Select a term or a passage and press **Alt+E**, or click **Explain** in the
translation popup. The explanation streams in your native language from a
separately configured model (Settings → Explain: follow translation, Ollama, or
an OpenAI-compatible API; the built-in TranslateGemma can't explain).

- **Web search** (off by default) — Tavily or Bocha with your own API key
  (stored in Credential Manager). Results go to the model as reference data and
  sources are listed under the explanation; web-backed results are never cached.
  The selected text is sent to that search service.
- **Hand off ▾** — pass the text and explanation to Claude Desktop, ChatGPT,
  Claude Code / Codex (new console, model-condensed brief), a custom link scheme,
  or up to 3 desktop programs. Each target can have its own working folder
  (default → `~/.typetide`). Text is never built into a command line unescaped.

## Build

Requirements: Windows 10+, Visual Studio 2022+ / Build Tools (MSVC toolset,
CMake, Ninja — all bundled with the "Desktop development with C++" workload).

Build from a plain PowerShell (the script loads the VS developer environment
itself):

```powershell
windows\scripts\build-dev.ps1           # → windows\build\TypeTide.exe, then --selftest
windows\scripts\build-dev.ps1 -Clean    # full rebuild
```

Use the script rather than calling `cmake --build` yourself. Localized
(e.g. Chinese) MSVC prints the `/showIncludes` prefix in the console code page,
and CMake stores the bytes it saw at configure time. Building under a different
code page silently drops Ninja's header dependencies: header edits then rebuild
only some objects, and the exe crashes because objects disagree on class layouts.
The script pins UTF-8 and reconfigures automatically when the stored prefix
does not match.

Rebuilding after a code change:

1. **Quit the running TypeTide first** (tray icon → *Quit TypeTide*). A running
   `build\TypeTide.exe` is locked and linking fails with
   `LNK1104: cannot open file 'TypeTide.exe'`. Because TypeTide is single-instance,
   launching a new build while the old one runs only opens the old one's Settings.
2. `windows\scripts\build-dev.ps1` (ends with `all tests passed`), then start
   `windows\build\TypeTide.exe`.

## Package (installer + portable zip)

No VS environment needed — the script finds Visual Studio and Inno Setup itself.

```powershell
# one-time prerequisites
winget install JRSoftware.InnoSetup          # Inno Setup 6 (ISCC.exe)
windows\scripts\prepare-llama-runtime.ps1    # bundled llama.cpp CPU runtime → windows\build\llama

# build Release exe + self-test gate + installer + zip (version comes from the root VERSION file)
windows\scripts\build-release.ps1
```

Artifacts land in `windows\build\`: `TypeTide-Setup-x.y.z.exe` (per-user installer,
no admin prompt) and `TypeTide-Windows-x.y.z.zip` (portable). Quit TypeTide before
packaging for the same file-lock reason. To publish a GitHub release, bump the
version with `scripts/bump-version.sh` and run `scripts/release-windows.ps1`
(see the root README).

The tray icon (`assets/app.ico`) is generated from the macOS icon set with
`scripts\make-icon.ps1`.

## Test

```powershell
# unit-style self-tests (JSON, language detection, settings, shared contracts,
# privacy-safe diagnostics, prompts, explain / web search / hand-off, popup
# placement, localization, logger, elevation). build-dev.ps1 runs this.
build\TypeTide.exe --selftest

# + a real streaming translation through the configured backend
build\TypeTide.exe --selftest-translate

# list system voices per language and speak an English + Chinese sample (audible)
build\TypeTide.exe --selftest-speech

# download the built-in model if needed and run zh→en / en→zh (opt-in, slow)
build\TypeTide.exe --selftest-builtin
```

New self-tests go in `tests/` (mirrors `src/`) and are linked into `--selftest`.

End-to-end (drives the real app + a mock backend + a scratch editor window;
uses synthetic input, so keep hands off the keyboard while it runs):

```powershell
# terminal 1 — mock backend (OpenAI SSE + Ollama NDJSON on :8199)
scripts\mock-openai.ps1

# terminal 2 — point the app at a scratch data dir with mock settings, then:
$env:TYPETIDE_DATA_DIR = "$env:TEMP\typetide-e2e"
scripts\test-e2e.ps1        # WinForms host → clipboard-fallback capture path
scripts\test-e2e-wpf.ps1    # WPF host → UI Automation TextPattern path
```

For the complete release-candidate matrix (hotkey conflicts, first-run checks,
dark mode, clipboard restoration, cloud/Ollama streaming, and installer smoke
tests), follow [`TESTING.md`](TESTING.md) on a Windows machine.

## Architecture

```
main.cpp             single instance, COM init, message loop
App                  orchestrator: hotkeys, flows, thread marshaling (WM_APP_*)
SelectionCapture     UIA TextPattern selection (+ rect) → synthetic Ctrl+C fallback
TextReplacer         clipboard paste replace (undo-safe), clipboard restored
Translator           translate / explain tasks · model profiles · prompts ·
                     Ollama NDJSON · OpenAI SSE · LRU cache (worker threads)
BuiltInModel         TranslateGemma GGUF download + bundled llama.cpp runtime
WebSearch            explain web search (Tavily / Bocha), query + result formatting
Handoff / HandoffLaunch  explain hand-off targets, link building, safe launching
OllamaModels         /api/tags model list · auto-resolve · async preload/keep-alive
Http                 WinHTTP streaming POST / GET
ReadText / Phonetics read-path text rules · offline IPA lookup (embedded TSV)
Speech / SapiSpeech  read aloud: Service (voice choice, state, diagnostics) → Provider;
                     SAPI 5 async, events via WM_APP_TTS_EVENT, SPF_IS_NOT_XML
PopupWindow          no-activate topmost popup: streaming text, Listen/Copy/Replace,
                     retarget / source menus, drag & resize, Esc / click-outside
                     dismiss, dark mode, DPI
SelectionIcon        floating icon next to selection
SelectionMonitor     WH_MOUSE_LL mouse-up → UIA selection (icon / auto trigger)
SettingsWindow       native settings pages (instant apply), ThemedButton dark-mode
                     check boxes / radios
Localization         interface language (i18n::Text English / 简体中文)
Elevation            detect elevated foreground app, restart as administrator
Logger               run log (rolling files, crash-safe fatal path)
Credentials          API keys in Windows Credential Manager
TrayIcon / Hotkeys / LaunchAtLogin / UpdateChecker / Settings / Json / Language
```

Threading rule: all UI on the main thread, and the main thread **never
sleeps** — a stalled message loop gets the low-level hooks silently removed
by the OS. Anything that waits (clipboard-fallback capture, paste
replacement, HTTP) runs on worker threads and posts `WM_APP_*` messages with
heap payloads (receiver frees). Workers never read `Settings::shared()`
directly; config is snapshotted on the main thread and passed in.

Reliability notes:
- Paste replacement uses clipboard delayed rendering (`WM_RENDERFORMAT`) to
  know when the target actually consumed the paste before restoring the
  original clipboard.
- `settings.json` writes are atomic (temp file + rename).
- Unhandled exceptions write a minidump to `%APPDATA%\TypeTide\crashes\`
  (the 5 most recent are kept) — attach one when reporting a crash.
- The tray icon re-registers itself after an explorer.exe restart.
- Selections over 5000 characters are rejected with a friendly message.

Thinking models (qwen3 family etc.) are handled: the Ollama request sends
`"think": false` (and retries without it for models that reject the field) —
otherwise a 2-second translation silently burns minutes on hidden reasoning.

## Known limitations

- Some apps (many Electron apps, some WinForms controls) don't expose UIA
  TextPattern — capture falls back to an invisible copy and the popup anchors
  at the cursor instead of the selection.
- `RegisterHotKey` fails if another app owns the combo; Settings → Shortcuts
  shows which one failed. Pick a different combination and click
  **Verify shortcuts**.
- A normal TypeTide can't read from or type into an app running as
  administrator; the popup offers **Restart as Administrator** instead.
- **"Couldn't read selected text"** means both capture paths came back empty:
  UIA found no selection *and* the synthetic Ctrl+C didn't change the clipboard
  within ~400 ms. Typical causes: nothing is actually selected (focus moved);
  the target runs **as administrator** (Windows blocks a normal-integrity app
  from sending keys to / reading an elevated one); Ctrl+C isn't "copy" there
  (consoles, Vim, games, some remote-desktop/VM windows); or the app copies too
  slowly. **Terminal apps that capture the mouse** (Claude Code, tmux/vim with
  mouse mode) draw their own highlight — the terminal itself has no selection,
  so nothing can read it; **hold Shift while dragging** to make a real terminal
  selection (TypeTide shows this tip when the failure happens in Windows
  Terminal or a console). Check whether Alt+D fails in the same place; set
  `TYPETIDE_DEBUG=1` and restart to see UI Automation / clipboard-fallback
  details in the run log.

## Built-in offline translation

On a fresh install, the Translation page offers TranslateGemma 4B as the default backend.
Click **Download model** once (2.49 GB). TypeTide checks the pinned GGUF file's
size and SHA-256 before enabling inference. Selected text stays on the PC; only
the model download contacts Hugging Face. The bundled CPU llama.cpp runtime is
started on loopback when needed and requires no Ollama installation or account.
The built-in model supports Faithful translation and Replace; choose Ollama or
an OpenAI-compatible backend for Formal, Casual, and Polished styles. CPU-only
inference may be slow on older hardware.

The release script downloads and verifies a pinned llama.cpp Windows CPU
archive and packages `build/llama/` beside `TypeTide.exe`. Development builds
can prepare it with `scripts/prepare-llama-runtime.ps1`. The opt-in live gate
`build/TypeTide.exe --selftest-builtin` downloads the model if needed and runs
Chinese→English and English→Chinese translations.
