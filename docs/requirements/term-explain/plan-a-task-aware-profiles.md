# 方案 A：任务化请求 + 模型配置档（推荐）

> 编写时间：2026-10-23
> Plan Type: 架构扩展

## 方案描述

把"做什么"（任务）和"用谁做"（模型配置档）从现有翻译链路中抽出来，翻译与解释共用同一套 provider / 流式 / 缓存 / 诊断：

```
请求 = { task: translate | explain, text, source, target, style | detail }
配置档 ModelProfile = { backend, ollamaModel, openAIBaseURL, openAIModel, apiKey }

TranslationService.stream(request)
   ├─ profile = resolve(task)      // translate → 现有设置；explain → 解释设置或"跟随翻译"
   ├─ provider = make(profile)     // Provider 由 profile 构造，不再读全局设置
   └─ prompt  = Prompt.build(task) // 翻译/解释各自提示词
```

### 设置项（两端同名语义）

| 键 | 取值 | 默认 |
|----|------|------|
| explainBackend | follow / ollama / openai | follow |
| explainOllamaModel | string | 空 = 用翻译的 Ollama 模型 |
| explainOpenAIBaseURL / explainOpenAIModel | string | 空 = 用翻译的值 |
| explainOpenAIKey | Keychain / Windows Credentials 独立条目 | 空 = 用翻译的 Key |
| explainDetail | concise / detailed | concise |
| explainShortcut | 快捷键 | ⌥E / Alt+E |

`follow` 且翻译后端为内置 → 报 `notConfigured("内置模型只支持翻译，请在 设置 › 解释 中选择 Ollama 或 API")`。

### 提示词（双平台一致，写入 contracts）

- 简洁：用 {native} 解释；1–2 句定义 + 该词在常见语境下的含义 + 1 个例句（原文语言）+ 译文。
- 详细：在简洁基础上加词源/构词、近义/易混词、2–3 个例句。
- 输入超过 200 字符时提示词改为"解释这段文字中的关键术语"。

### UI

- 弹窗：复用翻译弹窗，标题区显示 `Explain · <模型名>`（网络后端带云标识）；翻译弹窗新增 Explain 按钮，点击后对**原文**发起解释，弹窗内切换为解释视图（可切回译文）。
- 设置：新增「Explain」页（macOS SettingsView 新 tab；Windows SettingsWindow 新 tab），含后端、模型、详略、快捷键；后端页不动。

## 优点

- 翻译/解释共享流式、缓存、取消、诊断、`think:false` 重试等全部现有能力，无重复代码。
- Provider 改为由 profile 构造，顺带消除"worker 读全局设置"的隐患，Windows 已有 `BackendConfig` 快照模式可直接沿用。
- 以后加"总结 / 润色"等任务只需加 task + 提示词。

## 缺点

- 改动面较大：Provider 构造方式、TranslationService、缓存 key、Windows `Translator` 接口都要动，需回归翻译链路。

## 实现步骤

1. contracts：新增 `explainPrompts` 用例（concise/detailed/长文本），两端先写失败测试。
2. macOS：`TranslationRequest` 加 `task`/`detail`；新增 `ModelProfile` + `ExplainPrompt`；Provider 改为接收 profile；`TranslationService` 按 task 解析 profile、缓存 key 加 task/detail。
3. macOS：AppSettings 解释键 + 独立 Keychain 条目；Explain 设置页；`GlobalShortcutCenter` 注册 ⌥E；`TriggerController.handleExplain`；弹窗 Explain 按钮与视图切换。
4. Windows：`TranslationRequest`/`BackendConfig` 加 task 与 profile；`Settings` 增字段 + JSON 读写 + Credentials 独立条目；SettingsWindow 新 tab；App 注册 Alt+E 与 `HandleExplain`；PopupWindow 加 Explain 按钮。
5. 双平台诊断记录 task 字段（不记录用户文本）。
6. 回归：翻译/改写/朗读原有测试 + Windows `--selftest` + e2e 脚本；更新 README、AGENTS.md、overview 文档。

## 预估工作量

约 3–4 人日（macOS 1.5、Windows 1.5、联调与文档 0.5–1）；复杂度中。
