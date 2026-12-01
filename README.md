<h1 align="center">TypeTide</h1>
<p align="center"><b>Type in your language. Rewrite in place — in any app on macOS &amp; Windows.</b></p>

<p align="center">
  <img src="https://img.shields.io/badge/macOS-26+-black.svg" />
  <img src="https://img.shields.io/badge/Windows-10+-0078d4.svg" />
  <img src="https://img.shields.io/badge/Swift-6.2+-orange.svg" />
  <img src="https://img.shields.io/badge/C++-20-00599c.svg" />
  <img src="https://img.shields.io/badge/AI-Ollama%20%7C%20OpenAI--compatible-7c5cff.svg" />
  <img src="https://img.shields.io/badge/License-MIT-green.svg" />
</p>

<p align="center">
  <a href="docs/blog/introducing-typetide.md">📝 Read the intro</a> ·
  <b>English</b> · <a href="README.zh-CN.md">简体中文</a>
</p>

> This repository ([wellsywu/typetide](https://github.com/wellsywu/typetide)) is a fork of [everettjf/typetide](https://github.com/everettjf/typetide) ([project website](https://atomsprout.com/typetide/)). It adds **Explain** (with optional web search and hand-off), a resizable popup, an English / 简体中文 interface, and Windows elevation handling and run logs. Default shortcuts stay **Alt+D / Alt+R / Alt+S / Alt+E**.

TypeTide turns translation into an in-place system action. It lives in your menu bar (macOS) or system tray (Windows) and works in **any** app:

- **Read** — select foreign text, hit a shortcut, and a translation pops up next to it.
- **Write** — **type in your own language**, hit a shortcut, and it’s rewritten in place into the target language, ready to send.

No browser tab and no copy-paste loop. On Apple Silicon Macs, translation defaults to an **integrated MLX model**, downloaded once and run offline without Ollama. You can also choose **Ollama** or an **OpenAI-compatible** endpoint. Windows also includes a built-in offline backend, with its inference runtime bundled in the installer and portable ZIP. Intel Macs use Ollama or an API.

<p align="center">
  <img src="assets/screenshots/settings-windows.png" alt="TypeTide settings on Windows" width="760" />
  <br/><sub><i>Settings on Windows: translation backend, explain, read aloud, popup, shortcuts and more, with an English / 简体中文 interface.</i></sub>
</p>

<p align="center">
  <img src="assets/screenshots/icon.png" alt="Floating translate icon next to a selection" width="520" />
  <br/><sub><i>Optional floating icon appears right next to your selection.</i></sub>
</p>

---

## ✨ Features

- **Read · translate** — select text anywhere → popup with the translation. Trigger by shortcut, a floating icon next to the selection, or auto-translate on select.
- **Write · rewrite in place** — write in your native language, press the rewrite shortcut, and the input field is replaced with the translation. Replace immediately or preview first.
- **Explain** — select a term or a passage and press `⌥E` / `Alt+E`, or click **Explain** in the translation popup, for a streamed explanation in your native language: a term gets its meaning and background (field, origin, related organizations or events); a passage gets its key terms with background, what it means, and its possible impact. Concise or detailed. Turn on **web search** (Tavily or Bocha, your own API key) to explain recent events with up-to-date sources — the selected text is then sent to that search service. The explanation model is configured separately from translation — follow the translation backend, or pick Ollama or an OpenAI-compatible API (the built-in translation model can't explain). On Windows, **Hand off ▾** in the explanation popup passes the text and explanation to Claude Desktop or ChatGPT (prefilled; ChatGPT opens in your working folder), Claude Code or Codex (a new console with a model-condensed brief as its argument), any agent with a link scheme (you enter its link address, the parameter name it reads the prompt from, optionally a workspace parameter and folder, and any extra fixed parameters), or any desktop program you add (copied, then pasted after checking that the program's input box has focus). ChatGPT, Claude Code, Codex and link targets can each have their own working folder; otherwise they use the default folder, or `~/.typetide`. A missing folder is created at hand-off (full local drive paths only).
- **Draggable, resizable popup** — drag the popup by its header; it stays where you put it until it closes. In **Settings → Behavior** (macOS) / **Popup** (Windows) set its width and maximum height (leave them empty for automatic width and no height limit); it grows with its content up to that height. Dragging its left, right or bottom edge updates those values. You can also keep it open until you press ✕ or Esc; a new translation then reuses it.
- **Read aloud** — hear the translation with the popup’s **Listen** button, have it read automatically when it finishes, or press the read-aloud shortcut to hear any selected text (press again to stop). Uses the system’s offline voices (AVSpeechSynthesizer / SAPI), so text never leaves your device; pick a voice and speed per language in Settings.
- **Works in every app** — uses the Accessibility API (macOS) / UI Automation (Windows) to read the selection, with a clipboard-copy fallback for Electron/web apps, so it works even where text APIs don’t. The original clipboard is always restored.
- **Undo-safe replacement** — replacements are pasted, preserving each app’s native undo stack.
- **Local or cloud** — pluggable backends: **Built-in TranslateGemma** (MLX on Apple Silicon Mac; bundled CPU runtime on Windows), **Ollama** (offline, private), or any **OpenAI-compatible** API (`/chat/completions`, streaming). Switch in Settings.
- **Model picker** — Settings lists your installed Ollama models, recommends a comfortable size from physical memory, and auto-selects an installed model when the configured one is missing. Thinking models (qwen3 family, …) are handled — hidden reasoning is disabled so translations stay instant.
- **Styles** — the built-in model supports Faithful translation. Formal, Casual, and Polished rewriting require Ollama or an API backend.
- **Four global shortcuts** — read, rewrite, read aloud and explain. The read and rewrite shortcuts each choose smart direction or a fixed native/foreign target, then show a popup or replace in place. If a shortcut is taken by another app or duplicated, the Shortcuts page shows the problem inline instead of blocking startup.
- **Source language on errors (Windows)** — when a translation fails (e.g. the language can't be detected), the error popup offers a **Source** picker that retries with that source for this request only.
- **Built-in checks** — first-run setup verifies permissions, backend translation, and shortcut registration. The backend check uses fixed synthetic text, never the clipboard.
- **Private diagnostics** — optional operational events stay on the device and can be reviewed, exported, or cleared. They contain timing, outcome, backend, and capture method only—never selected text, translations, clipboard contents, app names, URLs, or credentials.
- **Menu-bar / tray only** — no Dock or taskbar clutter. Global shortcuts, launch at login, per-app skip list.
- **Native on both platforms** — SwiftUI on macOS, Win32 C++ on Windows. No Electron; local inference components are included.

## 💡 Why TypeTide

| | TypeTide | Browser translate sites | OS built-in translate |
|---|---|---|---|
| Works in any app (mail, chat, IDE, terminal) | ✅ | ❌ (paste in/out) | ⚠️ menu only |
| Rewrite **in place** for replies | ✅ | ❌ | ❌ |
| Runs 100% offline / private | ✅ (built-in model or local Ollama) | ❌ | ⚠️ |
| Bring your own model / endpoint | ✅ | ❌ | ❌ |
| Streaming output | ✅ | ⚠️ | ❌ |

## 🌍 Languages

**Settings → General → Interface language** lets you choose **English**, **简体中文**, or **Follow system** (macOS and Windows). The default follows the system UI language (Chinese uses Simplified Chinese; other languages use English). This preference is saved separately from your translation language pair.

Detection and translation use the same 11-language set on macOS and Windows: **English (`en`), 中文 (`zh`), हिन्दी (`hi`), Español (`es`), Français (`fr`), العربية (`ar`), বাংলা (`bn`), Русский (`ru`), Português (`pt`), Bahasa Indonesia (`id`), and Tiếng Việt (`vi`)**.

Pick your native and foreign language in **Settings → Language**. Each Read/Write shortcut (`⌥D / ⌥R` on macOS, `Alt+D / Alt+R` on Windows) has its own direction: **auto** detects the selected text's language and translates the other way, or pin a **fixed** direction for mixed-language text.

## 🚀 Quick start

**1. Install TypeTide**

This fork's features ship only in builds made from this repository. Download `TypeTide-Setup-x.y.z.exe` / `TypeTide-Windows-x.y.z.zip` / `TypeTide-x.y.z.dmg` from this repository's [Releases](../../releases) when one is published, or build it yourself (see [Build & release](#-build--release)):

```powershell
windows\scripts\build-dev.ps1     # Windows → windows\build\TypeTide.exe
windows\scripts\build-release.ps1 # Windows installer + portable zip
```

The Windows installer is per-user (no admin needed). If SmartScreen warns about an unrecognized app, choose **More info → Run anyway**. Upstream's official builds (Homebrew `everettjf/tap/typetide`, [website downloads](https://atomsprout.com/typetide/#top)) do not include this fork's changes.

**2. Pick a backend**

**macOS (Apple Silicon):** keep the default **Built-in (Offline)** backend and click **Download Model** in first-run setup or **Settings → Backend**. The pinned TranslateGemma 4B 4-bit model downloads about 2.22 GB from Hugging Face; selected text never leaves the Mac. Downloads use two connections, show transfer speed and estimated time, and save completed 16 MiB segments. Pause or quit and resume later without downloading saved segments again. Allow about 4.5 GB of free space during installation; all files are verified before use. No Ollama, Python, account, or API key is needed. Model memory is released after two idle minutes. This backend supports Faithful translation and in-place replacement; other writing styles require Ollama/API. Long selections over the model's 2K input-token limit produce an actionable error instead of being silently truncated. Model use is subject to the [Gemma terms](https://ai.google.dev/gemma/terms).

**Windows:** keep **Built-in (Offline)** and download the TranslateGemma GGUF model (about 2.49 GB) in **Settings → Translation**. The installer and portable ZIP include the CPU inference runtime. No Ollama installation or API key is required. Faithful translation and Replace are supported; choose Ollama/API for other writing styles.

**Intel Macs, or an optional backend on either platform:** install [Ollama](https://ollama.com/download), then:
```bash
# macOS: brew install ollama · Windows: winget install Ollama.Ollama
ollama pull qwen3.5:4b   # or any compact chat model that fits your hardware
ollama serve             # usually already running as a service
```
…or cloud: in **Settings → Backend** (macOS) / **Translation** (Windows), choose *Cloud API*. Windows includes presets for
OpenAI, OpenRouter, and DeepSeek plus a custom OpenAI-compatible endpoint; API keys are
kept in Windows Credential Manager rather than the settings JSON.

TypeTide lists your installed models in the same settings page and auto-picks an installed one if the configured model is missing — pulling *any* chat model is enough to get going.

**3. First run**

macOS: allow TypeTide under **System Settings → Privacy & Security → Accessibility** (required to read selections and replace text). If TypeTide is missing, click **Show Current App** in setup and drag that copy into the permission list, then enable it. If an older copy has a stale grant, remove its entry and add the current copy again. Permission status refreshes automatically. Windows needs no special permission. Then:

- Select text → **⌥D** (macOS) / **Alt+D** (Windows) → see the translation.
- Type in your language → **⌥R** / **Alt+R** → it’s rewritten in place.

Shortcuts, their actions, triggers, styles, and languages are all configurable in **Settings**. Any shortcut can be cleared completely; keep at least one configured if you want keyboard triggering. Windows combinations may also include the Windows key. Use **Test Connection** and **Verify Shortcuts** to confirm the complete path before relying on it.

## ⌨️ Default shortcuts

| Action | macOS | Windows |
|---|---|---|
| Translate selection (read) | <kbd>⌥</kbd><kbd>D</kbd> | <kbd>Alt</kbd><kbd>D</kbd> |
| Rewrite & replace (write) | <kbd>⌥</kbd><kbd>R</kbd> | <kbd>Alt</kbd><kbd>R</kbd> |
| Read selection aloud (press again to stop) | <kbd>⌥</kbd><kbd>S</kbd> | <kbd>Alt</kbd><kbd>S</kbd> |
| Explain selected term | <kbd>⌥</kbd><kbd>E</kbd> | <kbd>Alt</kbd><kbd>E</kbd> |

These are defaults, not requirements. Clear any shortcut in **Settings → Shortcuts**; if all are cleared, TypeTide warns that keyboard triggering is unavailable. **Restore defaults** on that page brings back the combinations above.

## 🧠 How it works

```
Select / type  ─►  Shortcut · floating icon · auto
                          │
      Capture (AX / UI Automation selection ─► clipboard fallback)
                          │
              Translate (built-in MLX / Ollama / OpenAI-compatible, streaming)
                          │
        Read: popup  ·  Write: paste in place (undo-safe)
```

## 🔒 Privacy and system access

TypeTide can read and replace selected text across applications, so macOS requires Accessibility permission; Windows uses UI Automation without a separate permission prompt. Capture happens only after a configured shortcut, floating-icon click, or auto-translate selection event. Apps containing sensitive text can be disabled in **Settings → Excluded apps**; use **shortcut only** mode when you do not want passive selection monitoring.

- With **Built-in (Offline)** on Apple Silicon Macs or Windows, selected text is processed on the computer. Download the model once before offline use.
- With **Ollama**, captured text is sent only to the Ollama service on `127.0.0.1`. TypeTide has no hosted relay or telemetry service.
- With an **OpenAI-compatible backend**, captured text is sent to the configured base URL when translation is triggered. That provider's retention and privacy policy applies; do not use a cloud backend for secrets or sensitive text.
- Some apps do not expose their selection through accessibility APIs. TypeTide then briefly copies the selection, reads it, and restores the previous clipboard contents. Clipboard managers may still record that temporary copy.
- API keys are stored in Keychain on macOS and Windows Credential Manager on Windows.

## 🏗️ Project structure

```
macos/                     # SwiftUI app (Xcode project)
├── TypeTide/
│   ├── Core/              # SelectionCapture, TextReplacer, TriggerController,
│   │                      # SelectionMonitor, PopupPositioner, LaunchAtLogin, …
│   ├── Translation/       # Providers (built-in MLX / Ollama / OpenAI), TranslationService,
│   │                      # explain profile + prompt, WebSearch, ReadText, Phonetics, cache
│   ├── Speech/            # SpeechService, system TTS provider, voice selector
│   ├── UI/                # Translation popup, drag / resize handles, floating selection icon
│   ├── Config/            # AppSettings, theme, brand icon, interface localization
│   ├── Services/          # GlobalShortcutCenter, LanguageConfig, Credentials, UpdateChecker,
│   │                      # backend health check, local diagnostics, system service
│   ├── Views/             # Menu bar + Settings pages
│   └── Assets.xcassets/   # App icon, brand mark
├── TypeTideTests/         # Unit tests (contracts, explain, localization, built-in model, …)
├── TypeTideE2ETests/      # End-to-end selection → translation → replacement
├── TypeTide.xcodeproj/
└── scripts/               # Build / sign / notarize / version scripts

windows/                   # Native Win32 C++20 app (CMake, no third-party deps)
├── src/                   # Tray, hotkeys, UIA capture, popup, providers, explain / web search /
│                          # hand-off, settings window, replacer, speech, logger, elevation
├── tests/                 # Self-tests linked into --selftest (mirrors src/)
├── scripts/               # build-dev / build-release / e2e / mock backend / crash dumps
├── installer/             # Inno Setup script (TypeTide.iss)
├── assets/                # app.ico
├── CMakeLists.txt
├── README.md              # Windows build, packaging, architecture
└── TESTING.md             # Release-candidate test matrix

contracts/                 # Cross-platform test contracts (prompts, detection, web search, …)
data/phonetics/            # Offline CMUdict IPA table + license (word pronunciation)
scripts/                   # bump-version, release-windows / release-macos, phonetics builder
assets/screenshots/        # Screenshots and GIFs used by the README and blog
docs/                      # Website, blog, architecture notes, feature plans
.github/workflows/         # CI and release validation
VERSION                    # Single version shared by both platforms
```

## 🔨 Build & release

macOS:
```bash
cd macos
open TypeTide.xcodeproj          # ⌘R to run

# Signed release + notarized DMG (export APPLE_ID, APPLE_SPECIFIC_PASSWORD, APPLE_TEAM_ID first)
./scripts/build-release.sh      # → build/TypeTide-x.y.z.dmg
```

Requirements: macOS 26+, Xcode 26+ (Swift 6.2+ toolchain) and the Metal Toolchain (`xcodebuild -downloadComponent MetalToolchain`). Built-in MLX translation requires Apple Silicon. The app is **not** sandboxed (it needs Accessibility + synthetic key events). For local dev builds, sign with your Apple Development team so the Accessibility grant persists across rebuilds.

Windows:
```powershell
windows\scripts\build-dev.ps1   # → windows/build/TypeTide.exe, then runs --selftest
```

Requirements: Windows 10+, Visual Studio 2022+ (MSVC, CMake, Ninja). The script finds Visual Studio itself and keeps incremental builds correct on non-English MSVC; quit a running TypeTide before rebuilding (the exe is locked). Installer + portable zip: `windows\scripts\build-release.ps1`. The UI uses Win32 + WinHTTP + UI Automation; the release build bundles a pinned llama.cpp CPU runtime for offline translation. See [windows/README.md](windows/README.md) for build, packaging, read-aloud usage, architecture and the test harness.

**Releasing** — both platforms share one version (root `VERSION` file) and attach to the same GitHub release tag, in either order:

```bash
./scripts/bump-version.sh            # patch +1, syncs pbxproj / CMake / rc / manifest
# commit, then on each platform:
./scripts/release-windows.ps1        # Windows: builds installer + zip, creates/updates release
./scripts/release-macos.sh           # macOS: builds notarized DMG, creates/updates release
```

Whichever platform releases first creates the `vX.Y.Z` tag; the other uploads its asset to the same release later. Requires `gh auth login` once.

**Syncing upstream** — fetch `everettjf/typetide` and merge it into this fork. Keep this fork's default settings (shortcuts and other defaults) when upstream changes them, then rebuild with `build-dev.ps1` so the self-tests run.

## 🔧 Troubleshooting

- **"Couldn't read selected text"** → both capture paths came back empty (no UI Automation/Accessibility selection, and the synthetic copy didn't change the clipboard). Usually nothing is actually selected, the target app runs **as administrator** (a normal TypeTide can't send keys to or read from it), Ctrl+C / ⌘C isn't "copy" there (terminals, Vim, remote desktops), or the app copies slowly. In terminal apps that capture the mouse (e.g. Claude Code CLI) the highlight is drawn by the app, not the terminal — hold **Shift** while dragging to make a real terminal selection. Check whether the translate shortcut fails in the same place; on Windows the run log (see below) records every capture attempt, and `TYPETIDE_DEBUG=1` adds UI Automation details.
- **"… is running as administrator" (Windows)** → Windows blocks a normal app from reading or typing into an elevated one. Click **Restart as Administrator** in the popup (or in the tray menu) and accept the UAC prompt; the elevated TypeTide takes over. It stays elevated until you quit it — login autostart still launches it normally.
- **Logs (Windows)** → `log\typetide-YYYYMMDD-HHMMSS.log` next to `TypeTide.exe` (named after its first record; falls back to `%LOCALAPPDATA%\TypeTide\log` when the install folder isn't writable). It records captures, provider errors, shortcut and hook failures and crashes — never selected text, translations or keys. Heap-corruption crashes bypass TypeTide's own dump writer; run `windows\scripts\enable-crash-dumps.ps1` once (as administrator) to get full dumps in `%LOCALAPPDATA%\CrashDumps`.
- **Shortcut does nothing** → macOS: confirm Accessibility is granted (Settings → General shows *Granted*) and TypeTide is enabled in the menu bar. Windows: another app may own the hotkey — **Settings → Shortcuts** shows which combination failed; pick a different one and click **Verify shortcuts**.
- **No translation** → Ollama: is `ollama serve` running and the model installed? (TypeTide auto-picks an installed model if your configured one is missing.) OpenAI: check base URL / key / model.
- **Translation is very slow on a qwen3-class model** → TypeTide disables hidden “thinking”, preloads the selected model, and keeps it warm for 10 minutes. If it still crawls, the model may be too big for your hardware — try a smaller one from **Settings → Backend** (macOS) / **Translation** (Windows).
- **Misaligned popup in some apps** → those apps don’t expose text bounds; the popup falls back to the cursor position.
- **“Can’t be opened on this Mac” on Sequoia or earlier** → TypeTide requires **macOS 26+**. It’s built against the current SwiftUI menu-bar and Settings APIs, and keeping a single modern baseline is what lets a small project stay reliable. Support for older macOS isn’t planned right now.
- **Which language goes where?** → In **Settings → Language**, pick your **native** and **foreign** language (there is no “source/target” pair to get backwards). Each shortcut has its own direction; **auto** detects the selected text and translates the other way.

## 🤝 Contributing

Issues and PRs for this fork go to [wellsywu/typetide](https://github.com/wellsywu/typetide/issues). Problems that also happen in the upstream app can be reported to [everettjf/typetide](https://github.com/everettjf/typetide/issues). The maintained README languages are English and Simplified Chinese.

## 📄 License

[MIT](LICENSE) — original work © TypeTide contributors / [everettjf/typetide](https://github.com/everettjf/typetide); fork changes under the same license.

## Star History

[![Star History Chart](https://api.star-history.com/svg?repos=wellsywu/typetide&type=Date)](https://star-history.com/#wellsywu/typetide&Date)
