//
//  SpeechService.swift
//  TypeTide
//
//  朗读服务：选音色 / 状态 / 诊断，具体发声交给可切换的 SpeechProvider（对应 Windows speech::Service）。
//

import Foundation

@MainActor
final class SpeechService {
    static let shared = SpeechService()
    private init() {}

    /// 朗读开始 / 结束时回调（TriggerController 用来切换弹窗按钮）
    var onStateChanged: (() -> Void)?

    private(set) var speakingRequestID: UInt64?
    private(set) var source: SpeechSource = .popup

    private var provider: SpeechProvider?
    private var cachedVoices: [SpeechVoice]?
    private var nextID: UInt64 = 0
    private var startedAt = Date()
    private var firstAudioMilliseconds: Int?
    private var characterCount = 0

    var isSpeaking: Bool { speakingRequestID != nil }

    func isSpeaking(from source: SpeechSource) -> Bool {
        isSpeaking && self.source == source
    }

    /// 某语言可用的音色（设置页下拉框用）
    func voices(for language: Language) -> [SpeechVoice] {
        allVoices().filter { SpeechVoiceSelector.language(forLocale: $0.locale) == language }
    }

    /// 重新枚举系统音色（用户可能刚下载了新语音）
    func refreshVoices() {
        cachedVoices = nil
    }

    /// 朗读 text；language 为 nil 时用系统默认音色。
    func speak(_ text: String, language: Language?, source: SpeechSource) throws {
        let prepared = SpeechVoiceSelector.prepare(text)
        do {
            guard !prepared.isEmpty else { throw SpeechError.empty }
            var voiceID: String?
            if let language {
                let preferred = AppSettings.speechVoices[language.rawValue]
                guard let voice = SpeechVoiceSelector.select(from: allVoices(), language: language,
                                                             preferredID: preferred) else {
                    cachedVoices = nil   // 下次重新枚举，用户可能正去下载语音
                    throw SpeechError.noVoice(language)
                }
                voiceID = voice.id
            }

            if isSpeaking { finish(outcome: "cancelled") }
            nextID &+= 1
            let request = SpeechRequest(id: nextID, text: prepared, voiceID: voiceID, rate: AppSettings.speechRate)
            try currentProvider().speak(request) { [weak self] id, event in
                self?.handle(id: id, event: event)
            }
            speakingRequestID = request.id
            self.source = source
            startedAt = Date()
            firstAudioMilliseconds = nil
            characterCount = prepared.count
            onStateChanged?()
        } catch let error as SpeechError {
            record(outcome: "failure", errorCategory: error.diagnosticCategory, characters: prepared.count)
            onStateChanged?()
            throw error
        }
    }

    func stop() {
        guard isSpeaking else { return }
        provider?.stop()
        finish(outcome: "cancelled")
        onStateChanged?()
    }

    // MARK: - 内部

    private func currentProvider() -> SpeechProvider {
        // Plan B 时按 AppSettings.speechEngine 选择；目前只有系统引擎
        if let provider { return provider }
        let created = SystemSpeechProvider()
        provider = created
        return created
    }

    private func allVoices() -> [SpeechVoice] {
        if let cachedVoices { return cachedVoices }
        let voices = currentProvider().voices()
        cachedVoices = voices
        return voices
    }

    private func handle(id: UInt64, event: SpeechEvent) {
        guard id == speakingRequestID else { return }   // 已被打断的旧请求
        switch event {
        case .started:
            break   // 开始时还没出声，首音延迟以第一个词为准
        case .wordRange:
            if firstAudioMilliseconds == nil { firstAudioMilliseconds = elapsedMilliseconds() }
        case .finished:
            finish(outcome: "success")
            onStateChanged?()
        }
    }

    private func finish(outcome: String) {
        record(outcome: outcome, firstAudio: firstAudioMilliseconds, total: elapsedMilliseconds(),
               characters: characterCount)
        speakingRequestID = nil
    }

    private func elapsedMilliseconds() -> Int {
        Int(Date().timeIntervalSince(startedAt) * 1_000)
    }

    private func record(outcome: String, errorCategory: String? = nil, firstAudio: Int? = nil,
                        total: Int? = nil, characters: Int) {
        let event = DiagnosticEvent(name: .speech, outcome: outcome, backend: SpeechEngine.system.rawValue,
                                    errorCategory: errorCategory, firstTokenMilliseconds: firstAudio,
                                    totalMilliseconds: total, inputCharacterCount: characters)
        Task { await LocalDiagnostics.shared.record(event) }
    }
}
