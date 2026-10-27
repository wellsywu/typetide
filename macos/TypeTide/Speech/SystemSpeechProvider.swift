//
//  SystemSpeechProvider.swift
//  TypeTide
//
//  系统朗读引擎（AVSpeechSynthesizer，离线、文本不出本机）。
//

import AVFoundation

final class SystemSpeechProvider: NSObject, SpeechProvider {
    let engine: SpeechEngine = .system

    private let synthesizer = AVSpeechSynthesizer()
    /// 正在 / 排队朗读的 utterance → 请求 id（持有 utterance，避免 ObjectIdentifier 被复用）
    private var pending: [ObjectIdentifier: (utterance: AVSpeechUtterance, id: UInt64)] = [:]
    private var onEvent: ((UInt64, SpeechEvent) -> Void)?

    override init() {
        super.init()
        synthesizer.delegate = self
    }

    func voices() -> [SpeechVoice] {
        AVSpeechSynthesisVoice.speechVoices().map { voice in
            SpeechVoice(id: voice.identifier, name: voice.name, locale: voice.language,
                        quality: Self.rank(voice.quality))
        }
    }

    func speak(_ request: SpeechRequest, onEvent: @escaping (UInt64, SpeechEvent) -> Void) throws {
        let utterance = AVSpeechUtterance(string: request.text)
        if let voiceID = request.voiceID {
            guard let voice = AVSpeechSynthesisVoice(identifier: voiceID) else {
                throw SpeechError.engine(L10n.backgroundText("the selected voice is no longer installed", "所选语音已被移除"))
            }
            utterance.voice = voice
        }
        let rate = AVSpeechUtteranceDefaultSpeechRate * Float(min(max(request.rate, 0.5), 2.0))
        utterance.rate = min(max(rate, AVSpeechUtteranceMinimumSpeechRate), AVSpeechUtteranceMaximumSpeechRate)

        stop()
        self.onEvent = onEvent
        pending[ObjectIdentifier(utterance)] = (utterance, request.id)
        synthesizer.speak(utterance)
    }

    func stop() {
        pending.removeAll()   // 被打断的 utterance 之后的回调都会被忽略
        if synthesizer.isSpeaking || synthesizer.isPaused {
            synthesizer.stopSpeaking(at: .immediate)
        }
    }

    private static func rank(_ quality: AVSpeechSynthesisVoiceQuality) -> Int {
        switch quality {
        case .premium: return 2
        case .enhanced: return 1
        default: return 0
        }
    }

    fileprivate func deliver(_ key: ObjectIdentifier, _ callback: Callback) {
        guard let entry = pending[key] else { return }
        switch callback {
        case .started:
            onEvent?(entry.id, .started)
        case .word(let range):
            onEvent?(entry.id, .wordRange(range))
        case .finished:
            pending[key] = nil
            onEvent?(entry.id, .finished)
        }
    }
}

/// 委托回调可能不在主线程：只带可跨线程的值回主线程处理
private nonisolated enum Callback: Sendable {
    case started
    case word(NSRange)
    case finished
}

extension SystemSpeechProvider: AVSpeechSynthesizerDelegate {
    nonisolated func speechSynthesizer(_ synthesizer: AVSpeechSynthesizer, didStart utterance: AVSpeechUtterance) {
        forward(utterance, .started)
    }

    nonisolated func speechSynthesizer(_ synthesizer: AVSpeechSynthesizer,
                                       willSpeakRangeOfSpeechString characterRange: NSRange,
                                       utterance: AVSpeechUtterance) {
        forward(utterance, .word(characterRange))
    }

    nonisolated func speechSynthesizer(_ synthesizer: AVSpeechSynthesizer, didFinish utterance: AVSpeechUtterance) {
        forward(utterance, .finished)
    }

    private nonisolated func forward(_ utterance: AVSpeechUtterance, _ callback: Callback) {
        let key = ObjectIdentifier(utterance)
        Task { @MainActor [weak self] in self?.deliver(key, callback) }
    }
}
