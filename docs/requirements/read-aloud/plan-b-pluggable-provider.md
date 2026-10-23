# Plan B：可插拔 SpeechProvider（系统 TTS + OpenAI 兼容云端）

> 编写时间：2026-10-23
> Plan Type: 混合 / 可扩展

## 方案描述

在 Plan A 的基础上抽象出 `SpeechProvider` 接口，仿照现有 `TranslationProvider` 的结构：

```
SpeechService ──► SystemSpeechProvider   （AVSpeechSynthesizer / SAPI，默认）
              └─► OpenAISpeechProvider   （POST {baseURL}/audio/speech）
```

- 云端：复用现有 OpenAI 兼容配置（baseURL / Key），请求 `model`、`voice`、`input`、`response_format`。
  - macOS：`URLSession` 拿音频 → `AVAudioPlayer`/`AVAudioEngine` 播放。
  - Windows：WinHTTP 工作线程下载（复用 `Http.cpp`），用 `response_format=wav` 或 `pcm`，避免 MP3 解码依赖；播放用 `waveOut*`（winmm，系统库）或 `PlaySound` 内存模式。
- 隐私：选了云端 TTS 后，弹窗朗读按钮上显示"☁"标识，首次使用弹确认，和产品优先级"明确告知网络使用"一致。
- 缓存：按 `(provider, voice, text hash)` 做内存 LRU，重复播放不重复请求。

## 优点
- 云端音色自然度明显更好（多语种覆盖也更全）。
- 接口抽象好，以后接 Plan C 的本地神经 TTS 只需要再加一个 Provider。
- 复用现有 OpenAI 配置和 HTTP 层。

## 缺点
- 文本出本机，产生费用；需要额外的隐私提示和设置 UI。
- 首音延迟取决于网络（整段合成 1–3s）；流式播放需要处理分块 PCM，复杂度上升。
- Windows 侧要自己写 PCM 播放和中断逻辑（waveOut 缓冲管理）。
- 不是所有"OpenAI 兼容"服务都实现了 `/audio/speech`，需要做探测和错误降级。

## 实现步骤
1. 先完成 Plan A（系统 Provider 就是 B 的默认实现）。
2. 抽象 `SpeechProvider` 接口，`SpeechService` 负责路由、缓存、停止。
3. 实现 OpenAI Provider（下载 + 播放 + 取消）。
4. 设置页 Backend 增加 "Speech engine" 选项、voice 选择、隐私提示。
5. 失败自动回退到系统 TTS，并记诊断事件。

## 预估工作量
- 在 Plan A 之上：macOS 约 1.5 天，Windows 约 2.5 天（主要花在 waveOut 播放 / 取消）。
