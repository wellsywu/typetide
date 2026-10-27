//
//  PreferencesSection.swift
//  TypeTide
//

import SwiftUI

enum PreferencesSection: String, CaseIterable, Identifiable {
    case general = "General"
    case behavior = "Behavior"
    case backend = "Backend"
    case explain = "Explain"
    case language = "Language"
    case shortcuts = "Shortcuts"
    case skipApps = "Skip Apps"
    case diagnostics = "Diagnostics"
    case about = "About"

    var id: String { rawValue }

    var displayName: String {
        switch self {
        case .general: return L10n.text("General", "常规")
        case .behavior: return L10n.text("Behavior", "行为")
        case .backend: return L10n.text("Backend", "后端")
        case .explain: return L10n.text("Explain", "解释")
        case .language: return L10n.text("Language", "翻译语言")
        case .shortcuts: return L10n.text("Shortcuts", "快捷键")
        case .skipApps: return L10n.text("Skip Apps", "排除应用")
        case .diagnostics: return L10n.text("Diagnostics", "诊断")
        case .about: return L10n.text("About", "关于")
        }
    }

    var icon: String {
        switch self {
        case .general: return "gearshape.fill"
        case .behavior: return "wand.and.stars"
        case .backend: return "server.rack"
        case .explain: return "book.fill"
        case .language: return "globe"
        case .shortcuts: return "keyboard.fill"
        case .skipApps: return "nosign"
        case .diagnostics: return "waveform.path.ecg"
        case .about: return "info.circle.fill"
        }
    }

    /// 侧栏彩色徽标的 tint（与各页面分区标题保持一致）
    var tint: Color {
        switch self {
        case .general: return .blue
        case .behavior: return .purple
        case .backend: return .teal
        case .explain: return .orange
        case .language: return .green
        case .shortcuts: return .pink
        case .skipApps: return .red
        case .diagnostics: return .purple
        case .about: return .gray
        }
    }
}
