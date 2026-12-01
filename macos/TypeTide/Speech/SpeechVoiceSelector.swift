//
//  SpeechVoiceSelector.swift
//  TypeTide
//
//  朗读音色选择（纯函数，与 Windows speech::SelectVoice 一致，见 contracts/translation-contracts.json）。
//

import Foundation

struct SpeechVoice: Hashable, Identifiable {
    let id: String       // 引擎内唯一标识（AVSpeechSynthesisVoice.identifier）
    let name: String
    let locale: String   // BCP-47，如 "zh-CN"
    let quality: Int     // 越大越好（premium > enhanced > default）
}

enum SpeechVoiceSelector {
    static let maximumCharacters = 5_000
    static let rates: [Double] = [0.5, 0.75, 1.0, 1.25, 1.5, 1.75, 2.0]

    /// 各语言首选区域
    static func preferredLocale(for language: Language) -> String {
        switch language {
        case .english: return "en-US"
        case .chinese: return "zh-CN"
        case .hindi: return "hi-IN"
        case .spanish: return "es-ES"
        case .french: return "fr-FR"
        case .arabic: return "ar-SA"
        case .bengali: return "bn-IN"
        case .russian: return "ru-RU"
        case .portuguese: return "pt-BR"
        case .indonesian: return "id-ID"
        case .vietnamese: return "vi-VN"
        }
    }

    /// 区域属于哪种语言（"es_MX" → .spanish）；不认识返回 nil
    static func language(forLocale locale: String) -> Language? {
        let prefix = normalize(locale).split(separator: "-").first.map(String.init) ?? ""
        return Language(rawValue: prefix)
    }

    /// 用户为该语言选过且仍安装 → 首选区域 → 同语言其他区域；同档按 quality 高者优先，再按出现顺序
    static func select(from voices: [SpeechVoice], language: Language, preferredID: String?) -> SpeechVoice? {
        let preferredLocale = normalize(preferredLocale(for: language))
        var best: SpeechVoice?
        var bestScore = -1
        for voice in voices where self.language(forLocale: voice.locale) == language {
            if let preferredID, !preferredID.isEmpty, voice.id == preferredID { return voice }
            let score = (normalize(voice.locale) == preferredLocale ? 1_000 : 0) + min(max(voice.quality, 0), 999)
            if score > bestScore {
                best = voice
                bestScore = score
            }
        }
        return best
    }

    /// 去掉首尾空白并限制长度
    static func prepare(_ text: String) -> String {
        String(text.trimmingCharacters(in: .whitespacesAndNewlines).prefix(maximumCharacters))
    }

    /// 设置页试听用的示例句
    static func sampleText(for language: Language) -> String {
        switch language {
        case .english: return "Hello! This is how TypeTide reads English."
        case .chinese: return "你好！这是 TypeTide 朗读中文的效果。"
        case .hindi: return "नमस्ते! TypeTide हिंदी ऐसे पढ़ता है।"
        case .spanish: return "¡Hola! Así lee TypeTide en español."
        case .french: return "Bonjour ! Voici comment TypeTide lit le français."
        case .arabic: return "مرحبا! هكذا يقرأ TypeTide اللغة العربية."
        case .bengali: return "নমস্কার! TypeTide এভাবে বাংলা পড়ে।"
        case .russian: return "Привет! Так TypeTide читает по-русски."
        case .portuguese: return "Olá! É assim que o TypeTide lê em português."
        case .indonesian: return "Halo! Beginilah TypeTide membaca bahasa Indonesia."
        case .vietnamese: return "Xin chào! Đây là cách TypeTide đọc tiếng Việt."
        }
    }

    private static func normalize(_ locale: String) -> String {
        locale.trimmingCharacters(in: .whitespaces).replacingOccurrences(of: "_", with: "-").lowercased()
    }
}
