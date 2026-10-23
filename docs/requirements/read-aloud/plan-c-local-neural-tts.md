# Plan C：本地神经网络 TTS（Kokoro / Piper）

> 编写时间：2026-10-23
> Plan Type: 离线高音质 / 重型

## 方案描述

和内置 TranslateGemma 一样，下载本地 TTS 模型，离线生成高质量语音：

- **macOS**：MLX 上跑 Kokoro-82M（社区已有 MLX 移植），复用 `BuiltInModelManager` 的固定版本 + 校验下载流程。
- **Windows**：Piper（VITS，ONNX）或 Kokoro ONNX，需要 ONNX Runtime 推理 + espeak-ng 音素化。

## 优点
- 离线、隐私、音质接近云端。
- 和"内置本地模型"的产品定位一致。

## 缺点
- **违反 Windows 零三方依赖**：ONNX Runtime + espeak-ng（GPL）有体积和许可证问题。
- 模型下载 80–300MB / 语言；Kokoro 多语种覆盖有限（没有孟加拉语、印尼语等）。
- macOS 需要额外维护 MLX 音频推理代码和 G2P（文本→音素）。
- 工作量大，两端很难对齐。

## 实现步骤
1. 验证 Kokoro-MLX 在 macOS 上的效果和延迟（PoC）。
2. 模型分发：扩展 `docs/model-delivery.md`，固定版本 + 校验。
3. 作为 Plan B 里的一个 Provider 接入。
4. Windows 评估 ONNX Runtime 引入方案（或者只在 macOS 提供）。

## 预估工作量
- macOS PoC 2–3 天，完整接入 1 周以上；Windows 1–2 周，且要先确认依赖策略。
