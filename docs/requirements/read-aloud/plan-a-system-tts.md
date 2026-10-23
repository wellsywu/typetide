# Plan A：系统原生 TTS（推荐 MVP）

> 编写时间：2026-10-23
> Plan Type: 离线 / 零依赖

## 方案描述

两端都用操作系统自带的语音合成：

- **macOS**：`AVSpeechSynthesizer`（AVFoundation）。按 `AVSpeechSynthesisVoice(language:)` 选音色，优先用 Premium/Enhanced；delegate 的 `willSpeakRangeOfSpeechString` 给出词边界。
- **Windows**：SAPI 5 `ISpVoice`（`sapi.h`，COM，属于系统组件，不违反零依赖）。
  - `Speak(text, SPF_ASYNC | SPF_PURGEBEFORESPEAK)` 异步播放，主线程不阻塞。
  - `SetNotifyWindowMessage(hwnd_, WM_APP_TTS_EVENT)` 把开始 / 结束 / 词边界事件投递回主窗口，和现有 `WM_APP_*` 模型一致，**不需要新开线程**。
  - 音色：除了 `Speech\Voices`，还要枚举 `Speech_OneCore\Voices` 下的令牌（Win10/11 自带的 OneCore 音色覆盖语言更多）。

### 新增模块

| macOS | Windows | 职责 |
|-------|---------|------|
| `Speech/SpeechService.swift` | `src/Speech.{h,cpp}` | speak / stop / isSpeaking，选音色，事件回调 |
| `Language.bcp47`（扩展） | `lang::Bcp47()` | 语言 → locale |
| `SentenceChunker`（S3 用） | `speech::ChunkSentences` | 流式文本按句切分，两端共享 contracts |

### 接入点

- 弹窗：加 🔊 按钮（播放中变 ⏹）、`onSpeak` 回调；关闭弹窗时调用 `stop()`。
- `ShortcutAction` 加 `speakSelection`：取词 → 检测语言 → 直接朗读（不弹窗，或者弹一个小的播放指示）。
- 设置（Behavior 页）：语速、各语言音色（默认 Auto）、"自动朗读译文"开关。
- 诊断：`DiagnosticEvent.speech`（首音延迟、失败原因、取消）。

## 优点
- 完全离线、零成本、文本不出本机，符合隐私优先。
- Windows 不引入三方库，事件走窗口消息，和现有架构契合。
- 两端 API 都支持词边界，以后可以做逐词高亮。
- 工作量小，风险可控。

## 缺点
- 音质取决于系统音色；Windows SAPI 默认音色偏机械。
- 小语种覆盖不全：孟加拉语 / 印地语 / 印尼语在部分系统上没有音色，需要降级提示（"系统未安装该语言语音" + 打开系统设置的链接）。
- OneCore 令牌枚举在 SAPI 里不属于官方文档化用法，需要在 Win10/11 上实测。

## 实现步骤
1. 两端补 `Language → BCP-47` 映射 + contracts 用例。
2. 实现 `SpeechService` / `speech::` 核心（speak/stop/选音色/事件）。
3. 弹窗加朗读按钮和 `onSpeak`，关闭时停止。
4. 加 `ShortcutAction.speakSelection`，设置页能选到。
5. 设置项：语速、音色、自动朗读。
6. 诊断事件 + Windows SelfTest / macOS 单测（音色选择、BCP-47、停止逻辑）。
7. （第二期）S3 边译边读：`SentenceChunker` 按句入队。

## 预估工作量
- MVP（步骤 1–6）：macOS 约 1.5 天，Windows 约 2.5 天。
- S3 边译边读：+1 天。
