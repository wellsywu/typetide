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
    /// 单词且离线词典查不到：要求模型首行输出 /IPA/
    var phonetic = false
    /// 解释：联网搜索结果（WebSearch.formatResults），空 = 未联网
    var webContext = ""
    /// 解释且未联网（关闭或缺 Key）：模型不了解时建议开启联网搜索
    var suggestWebSearch = false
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
            return system(target: request.target, source: request.source, style: request.style,
                          phonetic: request.phonetic)
        case .explain(let detail):
            return ExplainPrompt.system(language: request.target, detail: detail, text: request.text,
                                        phonetic: request.phonetic, webSearch: !request.webContext.isEmpty,
                                        suggestWebSearch: request.suggestWebSearch)
        }
    }

    /// OpenAI 兼容的 user 消息：翻译为原文；解释可能附带联网搜索结果
    static func user(for request: TranslationRequest) -> String {
        switch request.task {
        case .translate: return request.text
        case .explain: return ExplainPrompt.userContent(request.text, webContext: request.webContext)
        }
    }

    /// 按请求任务选择纯 generate 提示词（Ollama）
    static func plain(for request: TranslationRequest) -> String {
        switch request.task {
        case .translate:
            return plain(request.text, target: request.target, source: request.source, style: request.style,
                         phonetic: request.phonetic)
        case .explain(let detail):
            return ExplainPrompt.plain(request.text, language: request.target, detail: detail,
                                       phonetic: request.phonetic, webContext: request.webContext,
                                       suggestWebSearch: request.suggestWebSearch)
        }
    }

    /// 与 Windows kPhoneticTranslateLine 逐字一致（contracts 守护）
    static let phoneticTranslateLine = " The text is a single word: on the first line output only its pronunciation in IPA between "
        + "slashes (for example /ˈæpəl/), then put the translation on the next line."

    static func system(target: Language, source: Language?, style: RewriteStyle = .faithful,
                       phonetic: Bool = false) -> String {
        let from = source?.promptName ?? "the detected language"
        let styleLine = style.instruction.map { " " + $0 } ?? ""
        let fidelity = style == .readable
            ? "Preserve the original meaning; do not add or omit information."
            : "Preserve the original meaning and formatting."
        return "You are a professional translation engine. Translate the user's text from \(from) into "
            + "\(target.promptName).\(styleLine) Output ONLY the translation, with no quotes, no explanations, "
            + "no extra notes. \(fidelity)" + (phonetic ? phoneticTranslateLine : "")
    }

    /// 用于不支持 system role 的纯 generate 接口
    static func plain(_ text: String, target: Language, source: Language?, style: RewriteStyle = .faithful,
                      phonetic: Bool = false) -> String {
        let from = source?.promptName ?? "the source language"
        let styleLine = style.instruction.map { " " + $0 } ?? ""
        return "Translate the following text from \(from) to \(target.promptName).\(styleLine) "
            + "Only output the translation, no explanation." + (phonetic ? phoneticTranslateLine : "")
            + "\n\n" + text
    }
}
