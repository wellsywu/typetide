# 方案 B：独立 ExplanationService

> 编写时间：2026-10-23
> Plan Type: 并行模块

## 方案描述

翻译链路完全不动，新建与之平行的解释模块：

```
macOS:   Explain/ExplanationService + ExplainOllamaClient + ExplainOpenAIClient
Windows: src/Explainer.* （自带 Ollama/OpenAI 流式请求）
```

解释模块有自己的设置、提示词、缓存（或不缓存）、Provider 实现；仅复用底层工具（SSE/NDJSON 行解析、`Http.cpp`、`Credentials`）。设置项、触发方式、UI 与方案 A 相同。

## 优点

- 对现有翻译链路零侵入，回归风险最低。
- 解释模块可独立演进（如以后加上下文、多轮追问）。

## 缺点

- Ollama/OpenAI 请求、流式拼接、取消、错误分类、`think:false` 重试、HTTPS 校验等逻辑要复制一份，两端共 4 份近似代码，后续修 bug 需改两处。
- 诊断、缓存需重新接入。

## 实现步骤

1. contracts 增加解释提示词用例。
2. macOS：新建 `Explain/` 目录（Service、两个 client、Prompt），抽出可复用的行解析函数；设置、快捷键、弹窗按钮同方案 A。
3. Windows：新建 `Explainer.*`，复用 `Http`/`Json`/`Credentials`；设置、热键、弹窗同方案 A。
4. 测试与文档同方案 A。

## 预估工作量

约 3–4 人日；复杂度中，但长期维护成本高于 A。
