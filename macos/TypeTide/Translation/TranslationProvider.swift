//
//  TranslationProvider.swift
//  TypeTide
//
//  翻译后端抽象：所有 provider 输出流式增量文本。
//

import Foundation

enum TranslationError: LocalizedError {
    case notConfigured(String)
    case network(String)
    case empty

    var errorDescription: String? {
        switch self {
        case .notConfigured(let m): return m
        case .network(let m): return m
        case .empty: return L10n.backgroundText("Empty translation", "译文为空")
        }
    }

    var category: String {
        switch self {
        case .notConfigured: return "configuration"
        case .empty: return "emptyResponse"
        case .network(let message):
            let lower = message.lowercased()
            if lower.contains("timed out") || lower.contains("timeout") { return "timeout" }
            if lower.contains("http 401") || lower.contains("http 403") || lower.contains("unauthorized") {
                return "authentication"
            }
            if lower.contains("could not connect") || lower.contains("cannot connect") ||
                lower.contains("network connection") || lower.contains("not connected") {
                return "connectivity"
            }
            return "provider"
        }
    }
}

/// 请求要做的事：翻译 / 名词解释（解释时 target = 解释所用语言）
enum TranslationTask: Equatable {
    case translate
    case explain(ExplainDetail)
}

/// 一次翻译请求
struct TranslationRequest {
    let text: String
    /// 源语言；nil 表示让模型自动判断
    let source: Language?
    let target: Language
    /// 风格（仅改写用；读翻译为 faithful）
    var style: RewriteStyle = .faithful
    /// 任务类型（默认翻译）
    var task: TranslationTask = .translate
}

protocol TranslationProvider {
    var id: String { get }
    /// 返回译文增量（流式）。调用方负责拼接。
    func stream(_ request: TranslationRequest) -> AsyncThrowingStream<String, Error>
}

/// 统一的提示词构造。支持风格（faithful 为纯翻译）。
enum TranslationPrompt {
    /// 按请求任务选择 system 提示词（OpenAI 兼容）
    static func system(for request: TranslationRequest) -> String {
        switch request.task {
        case .translate:
            return system(target: request.target, source: request.source, style: request.style)
        case .explain(let detail):
            return ExplainPrompt.system(language: request.target, detail: detail, text: request.text)
        }
    }

    /// 按请求任务选择纯 generate 提示词（Ollama）
    static func plain(for request: TranslationRequest) -> String {
        switch request.task {
        case .translate:
            return plain(request.text, target: request.target, source: request.source, style: request.style)
        case .explain(let detail):
            return ExplainPrompt.plain(request.text, language: request.target, detail: detail)
        }
    }

    static func system(target: Language, source: Language?, style: RewriteStyle = .faithful) -> String {
        let from = source?.promptName ?? "the detected language"
        let styleLine = style.instruction.map { " " + $0 } ?? ""
        return """
        You are a professional translation engine. Translate the user's text from \(from) into \(target.promptName).\(styleLine) \
        Output ONLY the translation, with no quotes, no explanations, no extra notes. Preserve the original meaning and formatting.
        """
    }

    /// 用于不支持 system role 的纯 generate 接口
    static func plain(_ text: String, target: Language, source: Language?, style: RewriteStyle = .faithful) -> String {
        let from = source?.promptName ?? "the source language"
        let styleLine = style.instruction.map { " " + $0 } ?? ""
        return """
        Translate the following text from \(from) to \(target.promptName).\(styleLine) Only output the translation, no explanation.

        \(text)
        """
    }
}
