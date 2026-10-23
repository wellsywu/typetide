//
//  ModelProfile.swift
//  TypeTide
//
//  一次请求实际使用的后端配置。翻译用当前翻译后端；解释由 ModelProfileResolver
//  从"解释设置 + 翻译设置"解析（与 Windows translator::ResolveExplainProfile 一致，contracts 守护）。
//

import Foundation

struct ModelProfile: Equatable {
    let backend: TranslationBackend
    /// Ollama / OpenAI 模型名；内置为空
    let model: String
    let openAIBaseURL: String
    let openAIKey: String
}

/// 翻译后端设置快照
struct BackendSettings: Equatable {
    let backend: TranslationBackend
    let ollamaModel: String
    let openAIBaseURL: String
    let openAIKey: String
    let openAIModel: String

    static var current: BackendSettings {
        BackendSettings(backend: AppSettings.backend, ollamaModel: AppSettings.ollamaModel,
                        openAIBaseURL: AppSettings.openAIBaseURL, openAIKey: AppSettings.openAIKey,
                        openAIModel: AppSettings.openAIModel)
    }
}

/// 解释设置快照（空字段 = 沿用翻译设置）
struct ExplainSettings: Equatable {
    let backend: ExplainBackend
    let ollamaModel: String
    let openAIBaseURL: String
    let openAIKey: String
    let openAIModel: String

    static var current: ExplainSettings {
        ExplainSettings(backend: AppSettings.explainBackend, ollamaModel: AppSettings.explainOllamaModel,
                        openAIBaseURL: AppSettings.explainOpenAIBaseURL, openAIKey: AppSettings.explainOpenAIKey,
                        openAIModel: AppSettings.explainOpenAIModel)
    }
}

enum ModelProfileResolver {
    static let builtInCannotExplain =
        "The built-in model can only translate. Choose Ollama or an OpenAI-compatible API in Explain settings."

    static func translation(_ s: BackendSettings) -> ModelProfile {
        switch s.backend {
        case .builtIn:
            return ModelProfile(backend: .builtIn, model: "", openAIBaseURL: "", openAIKey: "")
        case .ollama:
            return ModelProfile(backend: .ollama, model: s.ollamaModel, openAIBaseURL: "", openAIKey: "")
        case .openai:
            return ModelProfile(backend: .openai, model: s.openAIModel,
                                openAIBaseURL: s.openAIBaseURL, openAIKey: s.openAIKey)
        }
    }

    /// 翻译 Key 只在 base URL 相同时沿用，避免把一个服务商的 Key 发给另一个。
    static func explain(_ e: ExplainSettings, translation t: BackendSettings) throws -> ModelProfile {
        switch e.backend {
        case .follow:
            guard t.backend != .builtIn else { throw TranslationError.notConfigured(builtInCannotExplain) }
            return Self.translation(t)
        case .ollama:
            return ModelProfile(backend: .ollama, model: e.ollamaModel.trimmed(or: t.ollamaModel),
                                openAIBaseURL: "", openAIKey: "")
        case .openai:
            let base = e.openAIBaseURL.trimmed(or: t.openAIBaseURL)
            let inheritedKey = normalized(base) == normalized(t.openAIBaseURL) ? t.openAIKey : ""
            return ModelProfile(backend: .openai, model: e.openAIModel.trimmed(or: t.openAIModel),
                                openAIBaseURL: base, openAIKey: e.openAIKey.trimmed(or: inheritedKey))
        }
    }

    private static func normalized(_ url: String) -> String {
        var s = url.trimmingCharacters(in: .whitespacesAndNewlines)
        while s.hasSuffix("/") { s.removeLast() }
        return s.lowercased()
    }
}

private extension String {
    /// 去首尾空白；为空时返回 fallback
    func trimmed(or fallback: String) -> String {
        let value = trimmingCharacters(in: .whitespacesAndNewlines)
        return value.isEmpty ? fallback : value
    }
}
