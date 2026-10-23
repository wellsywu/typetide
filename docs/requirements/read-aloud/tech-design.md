# 朗读功能 — 技术实现方案

> 编写时间：2026-10-23
> Plan Type: 已选 Plan A（系统 TTS），接口按 Plan B 设计成可切换引擎

## 0. 已确认的决策（2026-10-23）

- 本期做 Plan A，接口按 Plan B 设计成可切换引擎。
- Speak selection 默认快捷键：Alt+S / ⌥S。
- Windows 测试沿用 `src/SelfTest.cpp`（项目现有约定和发布门禁），不新建 tests/。
- 本期包含「翻译完成后自动朗读」，默认关闭。
- 不建 Plane 议题，只用本地文档跟踪。

## 1. 范围

| 本期（MVP） | 二期 |
|------------|------|
| S1 弹窗「Listen」按钮朗读译文 | S3 边译边读（流式按句入队） |
| S2 独立快捷键「Speak selection」：朗读选中文字，再按一次停止 | 逐词高亮（接口已留 `wordRange` 事件） |
| S4 停止：关闭弹窗 / Esc / 发起新翻译 / 再按快捷键 / 关闭 TypeTide | Plan B 云端 Provider |
| 设置：语速、各语言音色、「翻译完成后自动朗读」 | |

## 2. 分层与接口（对齐 Plan B）

```
TriggerController/App ─► SpeechService ─► SpeechProvider（协议/抽象类）
   PopupView 按钮 ─────┘   │  路由 engine        ├─ SystemSpeechProvider   ← 本期
                          │  选音色/清洗文本     └─ OpenAISpeechProvider   ← Plan B 追加
                          │  状态 + 诊断
                          └─► SpeechVoiceSelector（纯函数，双平台 contracts 测试）
```

调用方只依赖 `SpeechService`；做 Plan B 时只需要新增一个 Provider，加一个 `SpeechEngine` 枚举值。

### macOS

```swift
enum SpeechEngine: String { case system /* , openai (Plan B) */ }

struct SpeechVoice: Hashable { let id: String; let name: String; let locale: String; let quality: Int }
struct SpeechRequest { let id: UInt64; let text: String; let language: Language?; let voiceID: String?; let rate: Double; let mode: Mode
    enum Mode { case replace, enqueue } }          // enqueue 留给二期边译边读
enum SpeechEvent { case started, wordRange(NSRange), finished, cancelled, failed(SpeechError) }
enum SpeechError: Error { case noVoice(Language?), engine(String) }

@MainActor protocol SpeechProvider: AnyObject {
    var engine: SpeechEngine { get }
    func voices() -> [SpeechVoice]
    func speak(_ request: SpeechRequest, onEvent: @escaping (UInt64, SpeechEvent) -> Void)
    func stop()
}

@MainActor final class SpeechService {
    static let shared: SpeechService
    var onStateChanged: (() -> Void)?                        // TriggerController 据此切换弹窗 Listen/Stop
    private(set) var speakingRequestID: UInt64?
    func speak(_ text: String, language: Language?, source: SpeechSource) throws
    func stop()
    func voices(for language: Language) -> [SpeechVoice]
}
```

- `SystemSpeechProvider`：`AVSpeechSynthesizer` + delegate（`didStart/didFinish/didCancel/willSpeakRange`）。
  - 语速：`AVSpeechUtteranceDefaultSpeechRate × rate`，限制在 Min/Max 之间。
  - 音质排序：`premium > enhanced > default`。

### Windows

```cpp
namespace speech {
enum class Engine { System /* , OpenAI (Plan B) */ };
struct Voice { std::wstring id, name, locale; int quality; };
struct Request { uint64_t id; std::wstring text; std::optional<Language> lang; std::wstring voiceId; double rate; bool enqueue; };
enum class EventType { Started, WordRange, Finished, Cancelled, Failed };
struct Event { uint64_t id; EventType type; size_t pos, len; std::wstring error; };

class Provider {            // 所有方法只在主线程调用
public:
    virtual ~Provider() = default;
    virtual std::vector<Voice> voices() = 0;
    virtual bool speak(const Request&) = 0;
    virtual void stop() = 0;
    virtual void drainEvents(std::vector<Event>& out) = 0;   // 处理 WM_APP_TTS_EVENT 时调用
};
class Service { /* shared(), init(HWND), speak(), stop(), isSpeaking(), onStateChanged */ };

// 纯函数（SelfTest + contracts）
std::wstring Bcp47(Language);
std::optional<Voice> SelectVoice(const std::vector<Voice>&, std::optional<Language>, const std::wstring& preferredId);
int SapiRate(double multiplier);   // round(10·ln(m)/ln 3)，限制在 [-10, 10]
}
```

- `SapiSpeechProvider`（`src/SapiSpeech.cpp`）：
  - `ISpVoice::Speak(text, SPF_ASYNC | SPF_PURGEBEFORESPEAK | SPF_IS_NOT_XML)`。**`SPF_IS_NOT_XML` 必须加**，防止选中文字被当成 SSML/XML 解析。
  - `SetNotifyWindowMessage(hwnd, WM_APP_TTS_EVENT)` + `SetInterest(START/END_INPUT_STREAM | WORD_BOUNDARY)`；收到消息后 `GetEvents` 取出事件，并手动释放 `SPEVENT` 的 lParam（不引入依赖 ATL 的 `sphelper.h`）。
  - 停止：`Speak(L"", SPF_ASYNC | SPF_PURGEBEFORESPEAK)`。
  - 音色：同时枚举 `Speech\Voices` 和 `HKLM\SOFTWARE\Microsoft\Speech_OneCore\Voices`（`ISpObjectTokenCategory::SetId`），按 `Language` 属性（LCID 十六进制）匹配。
  - COM 已在 `main.cpp` 里以 STA 初始化。`SpVoice` 等到第一次朗读时才创建，不拖慢启动。
- 线程：SAPI 异步播放，事件以窗口消息回到主线程，**不新开线程，主线程不会被阻塞**。
- CMake：加 `src/Speech.cpp src/SapiSpeech.cpp`，链接 `sapi`（Windows SDK 系统库，不算三方依赖）。

## 3. 音色选择规则（两端一致，写进 contracts）

1. 用户为该语言手动选过音色，且这个音色还在 → 用它。
2. 否则优先匹配首选区域：`en-US zh-CN hi-IN es-ES fr-FR ar-SA bn-IN ru-RU pt-BR id-ID`，同区域里按音质高低选。
3. 否则选语言前缀相同的音色（如 `es-MX`），按音质高低。
4. 语言未知（检测失败）→ 系统默认音色。
5. 都没有 → `noVoice`，弹窗提示"系统未安装 X 语音"，并给出跳转系统设置的链接（mac：辅助功能 › 朗读内容；Win：`ms-settings:speech`）。

## 4. 交互接入

| 场景 | macOS | Windows |
|------|-------|---------|
| 弹窗按钮 | `TranslationPopupModel.onSpeak`；按钮放在 Copy 左侧，`speaker.wave.2` / `stop.fill`，只在有译文时显示 | `Region::Listen`、`rcListen_`，绘制方式同 Copy；`PopupWindow::setSpeaking(bool)` 切换文案 |
| 朗读语言 | 用弹窗的 `targetLanguage`（重新选目标语言后跟着变） | `PopupWindow::target()` |
| 自动朗读 | `runTranslationStream` 完成且非空，并且开了设置 → `speak(translation)` | `WM_APP_TR_DONE` 成功分支 |
| 快捷键 | 第 3 个热键 `speakHotkeyID = 3`；在说话就 stop，否则 `readSelection()` → `Language.detect` → speak | `kSpeakHotkeyId`；取词走现有的工作线程 → 新消息 `WM_APP_SPEAK_CAPTURED` |
| 停止 | `PopupController.close()` 的 `onDismiss`、新的 `presentRead`、`applyEnabledState()` 关闭时 | `onClosed`、`presentRead`、`quit()` |
| 重复快捷键校验 | `ShortcutConfiguration.isDuplicate` 扩展成三个热键两两比较 | `applyEnabledState` 同上 |

快捷键朗读没有弹窗；取词失败或者没有音色时，沿用 `presentCaptureFailure` / `showErrorPopup` 提示。

## 5. 设置项

| Key（mac `AppSettings.Keys` / win `Settings`） | 类型 | 默认 |
|------|------|------|
| `speechEngine` | `system` | system（本期 UI 不显示，Plan B 时加到 Backend 页） |
| `speakShortcut` | 可选快捷键 | **Alt+S / ⌥S**（mac keyCode 1；被别的应用占用时沿用现有的"快捷键不可用"提示，可以清空） |
| `speechRate` | Double 0.5–2.0 | 1.0 |
| `speechVoices` | `{langCode: voiceId}` | 空 = 自动 |
| `autoSpeakTranslation` | Bool | false |

UI：Behavior 页加一个「Speech」分组（语速滑块、母语 / 外语两个音色下拉、试听按钮、自动朗读开关）；Shortcuts 页加「Speak selection」一行。

## 6. 诊断（不记文本）

新事件 `speech`：`outcome` = success / failure / cancelled，`backend` = system，`errorCategory` = noVoice / engine / captureFailed，`firstTokenMilliseconds` = 调用 speak 到 started 的首音延迟，`totalMilliseconds`，`inputCharacterCount`。同时更新两端的诊断隐私 schema 测试。

## 7. 测试

- `contracts/translation-contracts.json` 新增 `speechLocales`（语言 → BCP-47）和 `voiceSelection`（音色列表样例 → 期望选中的音色）。
- macOS：`TypeTideTests/SpeechVoiceSelectorTests.swift`，扩展 `SharedContractTests`、`DiagnosticsPrivacyTests`、`OptionalShortcutTests`（三键查重）。
- Windows：SelfTest 加 BCP-47、SelectVoice、SapiRate、settings 读写往返、三键查重；`TESTING.md` 加手工测试项（中英文朗读、停止、无音色提示、OneCore 音色）。

## 8. 文件清单

**macOS 新增**（工程用的是 synchronized groups，不用手改 pbxproj）：`Speech/SpeechProvider.swift`、`Speech/SystemSpeechProvider.swift`、`Speech/SpeechService.swift`、`Speech/SpeechVoiceSelector.swift`
**macOS 修改**：`AppSettings`、`TriggerController`、`GlobalShortcutCenter`、`TranslationPopupView`、`LocalDiagnostics`、`BehaviorSettingsView`、`ShortcutsSettingsView`、`GeneralSettingsView`、`FirstLaunchView`、`MenuBarView`、`TypeTideApp`（BCP-47 映射放在 SpeechVoiceSelector，LanguageConfig 无需改动）
**Windows 新增**：`src/Speech.{h,cpp}`、`src/SapiSpeech.cpp`（工厂函数声明在 Speech.h，不单独建头文件）
**Windows 修改**：`App.{h,cpp}`、`PopupWindow.{h,cpp}`、`Settings.{h,cpp}`、`SettingsWindow.cpp`、`TrayIcon.cpp`、`SelfTest.{h,cpp}`、`main.cpp`、`CMakeLists.txt`、`TESTING.md`（BCP-47 映射放在 Speech.cpp，Language/LocalDiagnostics 无需改动）
**共享**：`contracts/translation-contracts.json`、`AGENTS.md`（模块清单）、README（功能说明）

## 9. 风险

| 风险 | 应对 |
|------|------|
| 当前开发机是 Windows，**macOS 代码在这里没法编译和测试** | macOS 部分需要你在 Mac 上 `xcodebuild` 并跑测试；我尽量把逻辑放进纯函数，降低出错的地方 |
| SAPI 读 OneCore 音色不是官方文档化的用法 | 枚举失败时只用 Desktop 音色，并在 Win10/11 上实测 |
| 孟加拉语 / 印地语 / 印尼语可能没有系统音色 | 按 §3 第 5 条给出提示和跳转 |
| 朗读时外部点击会关闭弹窗，朗读跟着停止 | 符合预期；快捷键朗读不受弹窗影响 |

## 10. 实施顺序

1. contracts + Language 的 BCP-47 + 音色选择纯函数 + 测试（两端）
2. Windows：Speech/SAPI → App 接入 → 弹窗 → 设置 → SelfTest，本机编译并跑自测
3. macOS：同样的步骤（你在 Mac 上验证）
4. 文档：AGENTS.md / README / TESTING.md + 执行总结
