import Foundation
import MLX
import MLXLLM
import MLXLMCommon
import Tokenizers

struct LocalTranslationProvider: TranslationProvider {
    let id = "builtin-\(BuiltInModel.revision)"
    func stream(_ request: TranslationRequest) -> AsyncThrowingStream<String, Error> {
        AsyncThrowingStream { continuation in
            let task = Task {
                do {
                    try await LocalTranslationEngine.shared.translate(request, continuation: continuation)
                    continuation.finish()
                } catch { continuation.finish(throwing: error) }
            }
            continuation.onTermination = { _ in task.cancel() }
        }
    }
}

/// Mirrors the upstream TranslateGemma text template; raw tokenization avoids a
/// generic chat processor changing its structured source/target language fields.
@MainActor
enum LocalTranslationPrompt {
    static func make(_ request: TranslationRequest) throws -> String {
        // TranslateGemma 只会翻译，不能做名词解释
        guard request.task == .translate else {
            throw TranslationError.notConfigured(ModelProfileResolver.builtInCannotExplain)
        }
        // 易读只是给大模型的措辞提示；内置模板固定，按忠实翻译处理（分段兜底在客户端做）
        guard request.style == .faithful || request.style == .readable else {
            throw TranslationError.notConfigured(L10n.backgroundText("The built-in model supports Faithful translation. Choose Faithful in Behavior settings, or use Ollama/API for other writing styles.", "内置模型支持忠实翻译。请在行为设置中选择忠实风格，或使用 Ollama/API 进行其他风格的改写。"))
        }
        guard let source = request.source ?? Language.detect(in: request.text) else {
            throw TranslationError.notConfigured(L10n.backgroundText("Couldn't detect the source language. Choose a fixed translation direction in Language settings.", "无法检测源语言，请在语言设置中选择固定翻译方向。"))
        }
        let from = source.promptName, to = request.target.promptName
        return """
        <bos><start_of_turn>user
        You are a professional \(from) (\(source.rawValue)) to \(to) (\(request.target.rawValue)) translator. Your goal is to accurately convey the meaning and nuances of the original \(from) text while adhering to \(to) grammar, vocabulary, and cultural sensitivities.
        Produce only the \(to) translation, without any additional explanations or commentary. Please translate the following \(from) text into \(to):


        \(request.text.trimmingCharacters(in: .whitespacesAndNewlines))<end_of_turn>
        <start_of_turn>model

        """
    }
}

actor LocalTranslationEngine {
    static let shared = LocalTranslationEngine()
    private var container: ModelContainer?
    private var busy = false
    private var idleTask: Task<Void, Never>?

    func translate(_ request: TranslationRequest,
                   continuation: AsyncThrowingStream<String, Error>.Continuation,
                   directory: URL = BuiltInModel.directory) async throws {
        guard BuiltInModel.supported else {
            throw TranslationError.notConfigured(L10n.backgroundText("Built-in translation requires an Apple Silicon Mac. Choose Ollama or an API backend on this Mac.", "内置翻译需要 Apple 芯片 Mac。请在此 Mac 上选择 Ollama 或 API 后端。"))
        }
        let prompt = try await LocalTranslationPrompt.make(request)
        guard BuiltInModel.isInstalled(at: directory) else {
            throw TranslationError.notConfigured(L10n.backgroundText("Download the built-in model in Settings → Backend (2.22 GB). After download, translations work offline without Ollama.", "请在“设置 → 后端”中下载内置模型（2.22 GB）。下载后无需 Ollama 即可离线翻译。"))
        }
        // Serialize loading and generation. Waiting never blocks the UI, and is cancellable.
        while busy { try await Task.sleep(for: .milliseconds(25)) }
        try Task.checkCancellation()
        busy = true
        idleTask?.cancel()
        defer {
            busy = false
            idleTask = Task {
                do {
                    try await Task.sleep(for: .seconds(120))
                    self.unload()
                } catch {}
            }
        }
        if container == nil {
            container = try await LLMModelFactory.shared.loadContainer(configuration: .init(
                directory: directory, extraEOSTokens: ["<end_of_turn>"]
            ))
        }
        try Task.checkCancellation()
        guard let container else { return }
        try await container.perform { context in
            let tokens = context.tokenizer.encode(text: prompt, addSpecialTokens: false)
            // TranslateGemma was trained with 2K input context. Never silently truncate a selection.
            guard tokens.count <= 2048 else {
                throw TranslationError.notConfigured(L10n.backgroundText("This selection is too long for the built-in model. Translate a shorter passage or choose Ollama/API.", "所选文本超出内置模型的长度限制，请翻译较短的段落或选择 Ollama/API。"))
            }
            let iterator = try TokenIterator(input: LMInput(tokens: MLXArray(tokens)), model: context.model,
                                             parameters: .init(maxTokens: 2048, temperature: 0))
            let (stream, generationTask) = MLXLMCommon.generateTask(
                promptTokenCount: tokens.count, modelConfiguration: context.configuration,
                tokenizer: context.tokenizer, iterator: iterator)
            try await withTaskCancellationHandler {
                var reachedLimit = false
                for await event in stream {
                    if Task.isCancelled { break }
                    switch event {
                    case .chunk(let text): continuation.yield(text)
                    case .info(let info): reachedLimit = info.stopReason == .length
                    default: break
                    }
                }
                if Task.isCancelled { generationTask.cancel() }
                await generationTask.value
                try Task.checkCancellation()
                if reachedLimit {
                    throw TranslationError.notConfigured(L10n.backgroundText("Translation exceeded the built-in model's output limit. Select a shorter passage; the partial translation has not been applied.", "译文超出内置模型的输出限制，请选择较短的段落。未应用不完整的译文。"))
                }
            } onCancel: { generationTask.cancel() }
        }
    }

    private func unload() {
        guard !busy else { return }
        container = nil
        Memory.clearCache()
    }
}
