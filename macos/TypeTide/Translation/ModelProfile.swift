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

    /// 当前翻译设置；只在翻译后端是 OpenAI 兼容时读 Keychain
    static var current: BackendSettings {
        current(includingOpenAIKey: AppSettings.backend == .openai)
    }

    /// includingOpenAIKey = false 时不读 Keychain（Key 置空），避免无关请求触发钥匙串访问
    static func current(includingOpenAIKey: Bool) -> BackendSettings {
        BackendSettings(backend: AppSettings.backend, ollamaModel: AppSettings.ollamaModel,
                        openAIBaseURL: AppSettings.openAIBaseURL,
                        openAIKey: includingOpenAIKey ? AppSettings.openAIKey : "",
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

    /// 当前解释设置；只在解释后端是 OpenAI 兼容时读 Keychain
    static var current: ExplainSettings {
        let backend = AppSettings.explainBackend
        return ExplainSettings(backend: backend, ollamaModel: AppSettings.explainOllamaModel,
                               openAIBaseURL: AppSettings.explainOpenAIBaseURL,
                               openAIKey: backend == .openai ? AppSettings.explainOpenAIKey : "",
                               openAIModel: AppSettings.explainOpenAIModel)
    }
}

enum ModelProfileResolver {
    static var builtInCannotExplain: String {
        L10n.backgroundText("The built-in model can only translate. Choose Ollama or an OpenAI-compatible API in Explain settings.", "内置模型仅支持翻译。请在解释设置中选择 Ollama 或兼容 OpenAI 的 API。")
    }

    /// 按当前设置解析解释配置档（只读需要的 Keychain 条目）
    static func currentExplain() throws -> ModelProfile {
        let e = ExplainSettings.current
        // 是否需要翻译 Key：follow 看翻译后端；openai 可能沿用翻译 Key；ollama 不需要任何 Key
        let needsTranslationKey: Bool
        switch e.backend {
        case .follow: needsTranslationKey = AppSettings.backend == .openai
        case .openai: needsTranslationKey = true
        case .ollama: needsTranslationKey = false
        }
        return try explain(e, translation: .current(includingOpenAIKey: needsTranslationKey))
    }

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
