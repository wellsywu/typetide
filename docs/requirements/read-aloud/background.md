# 朗读功能 — 需求背景

> 编写时间：2026-10-23

## 目标

在现有"读 / 写"两条链路之外，增加 **朗读（Text-to-Speech）**，帮助用户听外语发音、听译文。

## 场景拆解

| # | 场景 | 入口 | 朗读内容 |
|---|------|------|----------|
| S1 | 弹窗里听译文 / 原文 | 弹窗 🔊 按钮（译文、原文各一个） | 译文或原文 |
| S2 | 只听不译 | 新快捷键动作 `Speak selection` | 当前选中文字 |
| S3 | 翻译完自动读 | 设置项 "Auto speak translation" | 译文（可以边流式输出边按句朗读） |
| S4 | 停止 | 再按一次快捷键 / Esc / 关闭弹窗 / 发起新翻译 | — |

## 现有代码的接入点

- 弹窗回调模式：`TranslationPopupModel.onCopy/onReplace…`（macOS）、`PopupWindow::onReplace…`（Windows），加 `onSpeak` 即可。
- 快捷键动作：`ShortcutAction` 枚举（两端），加 `speakSelection`。
- 语言：`Language` 枚举已有 10 种语言和检测逻辑，补一个 `Language → BCP-47`（`zh-CN`、`en-US`…）映射就能选音色。
- 取词：直接复用 `SelectionCapture.readSelection()` / `capture::` 的结果。

## 约束

- Windows **零三方依赖**、主线程不能 sleep；macOS 无沙盒、macOS 26+。
- 隐私优先：文本要发到网络的话，必须明确告诉用户（AGENTS.md 产品优先级）。
- 两端功能对齐，`contracts/` 补充分句、语言→音色映射的一致性用例。
- 诊断只记事件和耗时（首音延迟、失败），不记文本。

## 待确认问题

1. MVP 的范围：先做 S1+S2+S4，S3（自动读、边译边读）放到第二期？
2. 是否需要"高质量云端音色"（会把文本发到网络）？
3. 是否需要逐词高亮（karaoke）？系统 TTS 支持词边界事件，但会增加弹窗渲染的工作量。
