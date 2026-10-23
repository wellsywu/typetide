# 名词解释（Term Explain）需求背景

> 编写时间：2026-10-23

## 需求

在现有"划词翻译 / 原地改写 / 朗读"之外，新增**名词解释**：选中一个词或短语，让模型用母语解释其含义。解释所用模型与翻译模型**分开配置**。

## 已确认的范围

| 项 | 决定 |
|----|------|
| 触发 | ① 独立快捷键（macOS ⌥E / Windows Alt+E，可改）；② 翻译弹窗新增 Explain 按钮 |
| 模型配置 | 解释有独立后端：`跟随翻译` / `Ollama` / `OpenAI 兼容`，各自的模型、端点、Key 独立 |
| 输出 | 用母语（native language）解释，流式输出；详略可配置：简洁 / 详细 |
| 平台 | macOS + Windows 同步实现，保持一致 |
| 方案 | 已选 **方案 A**（任务化请求 + 模型配置档），实施计划见 `implementation-plan.md` |
| 附带优化 | 翻译/解释弹窗可用鼠标拖动（拖标题栏；拖动后本次弹窗不再吸附选区，下次弹出仍贴选区） |

## 现状约束（来自代码）

- 后端全局唯一：macOS `AppSettings.backend`，Windows `Settings::backend`；provider 内部直接读全局设置（`OpenAIProvider.init` 默认参数、Windows `BackendConfig` 快照）。
- 内置模型是 **TranslateGemma**（`LocalTranslationProvider` / Windows llama runtime），只会翻译，macOS 端连非 Faithful 风格都拒绝 → **解释不能用内置模型**，"跟随翻译"且翻译为内置时须明确提示用户配置解释模型。
- 提示词写死"只输出译文、不要解释"（`TranslationPrompt` / `SystemPrompt`），解释需要独立提示词。
- OpenAI Key 只有一份（macOS Keychain `Credentials.cloudAPIKey`，Windows `Credentials.*`），解释若用不同端点需独立凭据。
- 缓存 key 只含 backend/方向/style/文本（`TranslationCache.key`），需加入任务类型与详略。
- AGENTS.md 要求：网络 provider 使用须对用户显式可见；双平台 parity 测试覆盖提示词构造。

## 成功标准

1. 选中 "idempotent" 按 ⌥E → 弹窗流式输出中文解释（定义 + 语境含义 + 例句）。
2. 翻译弹窗点 Explain → 对**原文**生成解释，弹窗内切换展示。
3. 翻译用内置模型、解释用 Ollama/云端，可同时工作、互不影响。
4. 解释后端未配置时给出可操作的提示，而不是静默失败。
5. 双平台 contracts 测试覆盖解释提示词构造。
