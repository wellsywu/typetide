//
//  SpeechProvider.swift
//  TypeTide
//
//  朗读引擎抽象：SpeechService 只依赖这个协议。
//  本期只有系统引擎（SystemSpeechProvider）；云端等引擎只需再实现一个 SpeechProvider。
//

import Foundation

enum SpeechEngine: String, CaseIterable, Identifiable {
    case system

    var id: String { rawValue }
}

/// 谁发起的朗读：弹窗按钮据此切换 Listen / Stop
enum SpeechSource {
    case popup
    case shortcut
    case preview
}

struct SpeechRequest {
    let id: UInt64
    let text: String
    let voiceID: String?   // nil = 引擎默认音色
    let rate: Double       // 0.5–2.0 倍速
}

enum SpeechEvent {
    case started
    case wordRange(NSRange)   // 二期逐词高亮
    case finished
}

enum SpeechError: LocalizedError, Equatable {
    case empty
    case noVoice(Language)
    case engine(String)

    var errorDescription: String? {
        switch self {
        case .empty:
            return "There is no text to read aloud."
        case .noVoice(let language):
            return "No \(language.promptName) voice is installed. Add one in System Settings → Accessibility → Spoken Content → System Voice → Manage Voices."
        case .engine(let message):
            return "Couldn’t read aloud: \(message)"
        }
    }

    var diagnosticCategory: String {
        switch self {
        case .empty: return "empty"
        case .noVoice: return "noVoice"
        case .engine: return "engine"
        }
    }
}

protocol SpeechProvider: AnyObject {
    var engine: SpeechEngine { get }
    func voices() -> [SpeechVoice]
    /// 开始朗读（打断正在读的内容）；事件回调在主线程
    func speak(_ request: SpeechRequest, onEvent: @escaping (UInt64, SpeechEvent) -> Void) throws
    func stop()
}
