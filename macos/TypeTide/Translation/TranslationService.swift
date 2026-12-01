//
//  TranslationService.swift
//  TypeTide
//
//  根据设置选择 provider，做缓存与流式输出（翻译 / 名词解释共用同一链路）。
//

import Foundation

@MainActor
final class TranslationService {
    static let shared = TranslationService()
    private init() {}

#if DEBUG
    /// XCTest seam used to keep network behavior deterministic.
    var providerOverride: TranslationProvider?
#endif

    private func provider(for profile: ModelProfile) -> TranslationProvider {
#if DEBUG
        if let providerOverride { return providerOverride }
#endif
        switch profile.backend {
        case .builtIn: return LocalTranslationProvider()
        case .ollama: return OllamaProvider(profile: profile)
        case .openai: return OpenAIProvider(profile: profile)
        }
    }

    /// 解释用 provider：按解释配置档解析；无法解释（跟随内置模型）时抛出可操作的提示。
    private func explainProvider() throws -> TranslationProvider {
#if DEBUG
        // 测试替身优先于配置解析，避免测试结果依赖本机解释设置
        if let providerOverride { return providerOverride }
#endif
        let profile = try ModelProfileResolver.currentExplain()
        return provider(for: profile)
    }

    /// 流式翻译。命中缓存时一次性 yield 全文；否则边流边累积，结束后写缓存。
    func stream(text: String, from: Language?, to: Language, style: RewriteStyle = .faithful,
                phonetic: Bool = false) -> AsyncThrowingStream<String, Error> {
        var request = TranslationRequest(text: text, source: from, target: to, style: style)
        request.phonetic = phonetic
        return run(request, provider: provider(for: ModelProfileResolver.translation(.current)), event: .translation)
    }

    /// 解释流的阶段（联网搜索时先 searching，再 generating）
    enum ExplainStatus { case searching, generating }

    /// 流式名词解释：用解释配置档（可与翻译后端不同），解释语言 = language。
    /// 开启联网搜索时先搜索再解释，末尾追加来源或"未能联网"提示；联网解释不走缓存。
    func explain(text: String, in language: Language, detail: ExplainDetail,
                 phonetic: Bool = false,
                 onStatus: (@MainActor (ExplainStatus) -> Void)? = nil) -> AsyncThrowingStream<String, Error> {
        var request = TranslationRequest(text: text, source: nil, target: language, task: .explain(detail))
        request.phonetic = phonetic
        let provider: TranslationProvider
        do {
            provider = try explainProvider()
        } catch {
            Self.recordConfigurationFailure(name: .explanation, characterCount: text.count)
            return AsyncThrowingStream { $0.finish(throwing: error) }
        }
        let search = AppSettings.explainWebSearch
        let apiKey = search.apiKey  // .off 时不读钥匙串
        // 关闭或选了服务没填 Key：按未联网处理，提示词里让模型在不了解时建议开启并配置
        guard search != .off, !apiKey.isEmpty else {
            request.suggestWebSearch = true
            return run(request, provider: provider, event: .explanation)
        }
        let baseRequest = request

        return AsyncThrowingStream { continuation in
            let task = Task { @MainActor in
                var request = baseRequest
                onStatus?(.searching)
                var footer: String
                do {
                    let results = try await WebSearch.search(provider: search, apiKey: apiKey,
                                                             query: WebSearch.buildQuery(text))
                    if results.isEmpty {
                        footer = "\n\n" + L10n.backgroundText(
                            "(Web search found nothing relevant — this explanation uses the model's own knowledge.)",
                            "（联网搜索没有找到相关结果，以上解释基于模型自身知识。）")
                    } else {
                        request.webContext = WebSearch.formatResults(results)
                        footer = WebSearch.sourcesFooter(results, label: L10n.backgroundText("Sources:", "来源："))
                    }
                } catch {
                    if Task.isCancelled {
                        continuation.finish(throwing: CancellationError())
                        return
                    }
                    footer = "\n\n" + L10n.backgroundText(
                        "(Web search unavailable — this explanation uses the model's own knowledge.)",
                        "（未能联网搜索，以上解释基于模型自身知识。）")
                }
                onStatus?(.generating)
                do {
                    for try await delta in self.run(request, provider: provider, event: .explanation, cache: false) {
                        continuation.yield(delta)
                    }
                    continuation.yield(footer)
                    continuation.finish()
                } catch {
                    continuation.finish(throwing: error)
                }
            }
            continuation.onTermination = { _ in task.cancel() }
        }
    }

    /// 翻译 / 解释共用：缓存、流式输出、诊断。cache = false 时不读不写缓存（联网解释）。
    private func run(_ request: TranslationRequest, provider: TranslationProvider,
                     event: DiagnosticEventName, cache: Bool = true) -> AsyncThrowingStream<String, Error> {
        // 缓存 key 区分任务：翻译为风格（与旧 key 相同），解释为 explain-详略
        var tag: String
        switch request.task {
        case .translate: tag = request.style.rawValue
        case .explain(let detail): tag = "explain-\(detail.rawValue)"
        }
        if request.phonetic { tag += "+ipa" }
        let cacheKey = TranslationCache.shared.key(backend: provider.id, from: request.source,
                                                   to: request.target, text: "\(tag)|\(request.text)")
        let characterCount = request.text.count

        return AsyncThrowingStream { continuation in
            let start = ContinuousClock.now
            if cache, let cached = TranslationCache.shared.value(for: cacheKey) {
                continuation.yield(cached)
                continuation.finish()
                Self.recordTranslation(name: event, outcome: "cacheHit", provider: provider.id, start: start,
                                       firstToken: start, characterCount: characterCount)
                return
            }
            let task = Task {
                var full = ""
                var firstToken: ContinuousClock.Instant?
                do {
                    for try await delta in provider.stream(request) {
                        if firstToken == nil { firstToken = .now }
                        full += delta
                        continuation.yield(delta)
                    }
                    let cleaned = full.trimmingCharacters(in: .whitespacesAndNewlines)
                    guard !cleaned.isEmpty else { throw TranslationError.empty }
                    if cache { TranslationCache.shared.set(cleaned, for: cacheKey) }
                    continuation.finish()
                    Self.recordTranslation(name: event, outcome: "success", provider: provider.id, start: start,
                                           firstToken: firstToken, characterCount: characterCount)
                } catch is CancellationError {
                    continuation.finish(throwing: CancellationError())
                    Self.recordTranslation(name: event, outcome: "cancelled", provider: provider.id, start: start,
                                           firstToken: firstToken, characterCount: characterCount)
                } catch {
                    continuation.finish(throwing: error)
                    Self.recordTranslation(name: event, outcome: "failure", provider: provider.id, start: start,
                                           firstToken: firstToken, characterCount: characterCount,
                                           errorCategory: Self.errorCategory(error))
                }
            }
            continuation.onTermination = { _ in task.cancel() }
        }
    }

    /// 一次性翻译（用于改写：需要完整结果再替换）。
    func translateFully(text: String, from: Language?, to: Language, style: RewriteStyle = .faithful) async throws -> String {
        var full = ""
        for try await delta in stream(text: text, from: from, to: to, style: style) {
            full += delta
        }
        try Task.checkCancellation()
        let cleaned = full.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !cleaned.isEmpty else { throw TranslationError.empty }
        return cleaned
    }

    private static func recordTranslation(
        name: DiagnosticEventName,
        outcome: String,
        provider: String,
        start: ContinuousClock.Instant,
        firstToken: ContinuousClock.Instant?,
        characterCount: Int,
        errorCategory: String? = nil
    ) {
        let event = DiagnosticEvent(
            name: name,
            outcome: outcome,
            backend: provider,
            errorCategory: errorCategory,
            firstTokenMilliseconds: firstToken.map { start.duration(to: $0).milliseconds },
            totalMilliseconds: start.duration(to: .now).milliseconds,
            inputCharacterCount: characterCount
        )
        Task { await LocalDiagnostics.shared.record(event) }
    }

    /// 配置无法解析（例如解释跟随内置模型）时也记一条失败，与 Windows 一致
    private static func recordConfigurationFailure(name: DiagnosticEventName, characterCount: Int) {
        let event = DiagnosticEvent(name: name, outcome: "failure", errorCategory: "configuration",
                                    inputCharacterCount: characterCount)
        Task { await LocalDiagnostics.shared.record(event) }
    }

    private static func errorCategory(_ error: Error) -> String {
        if error is CancellationError { return "cancelled" }
        if let error = error as? TranslationError {
            return error.category
        }
        return "provider"
    }
}
