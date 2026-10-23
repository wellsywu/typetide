//
//  ExplainPrompt.swift
//  TypeTide
//
//  名词解释提示词（与 Windows translator::ExplainSystemPrompt 逐字一致，contracts 守护）。
//

import Foundation

enum ExplainPrompt {
    /// 超过该字符数按"段落"解释（提取关键术语）
    static let passageThreshold = 120

    static func system(language: Language, detail: ExplainDetail, text: String) -> String {
        let l = language.promptName
        let subject = text.count > passageThreshold
            ? "The user's text is a passage: identify its key terms and explain each in \(l)."
            : "Explain the user's text in \(l)."
        switch detail {
        case .detailed:
            return "You are a thorough terminology explainer. \(subject) Give: 1) a clear definition; "
                + "2) its meaning in common contexts; 3) its origin or word formation, if known; "
                + "4) related or easily confused terms; 5) two or three example sentences in the original "
                + "language, each followed by its \(l) translation. Use plain text with short numbered "
                + "sections and no Markdown, under 300 words."
        case .concise:
            return "You are a concise terminology explainer. \(subject) Give: 1) a one- or two-sentence "
                + "definition; 2) what it means in common contexts; 3) one short example sentence in the "
                + "original language followed by its \(l) translation. Use plain text without Markdown, "
                + "under 120 words."
        }
    }

    /// 用于不支持 system role 的纯 generate 接口（Ollama）
    static func plain(_ text: String, language: Language, detail: ExplainDetail) -> String {
        system(language: language, detail: detail, text: text) + "\n\nText:\n" + text
    }
}
