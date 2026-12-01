import Foundation
import XCTest
@testable import TypeTide

final class SharedContractTests: XCTestCase {
    private struct Contracts: Decodable {
        struct Detection: Decodable { let text: String; let expected: String }
        struct Prompt: Decodable {
            let source: String
            let target: String
            let style: String
            let phonetic: Bool?
            let required: [String]
            let forbidden: [String]
        }
        struct Direction: Decodable {
            let text: String
            let mode: String
            let isWrite: Bool
            let native: String
            let foreign: String
            let source: String?
            let target: String
        }
        struct LineAssembly: Decodable { let fragments: [String]; let expectedLines: [String] }
        struct SSE: Decodable { let line: String; let content: String? }
        let languageDetection: [Detection]
        let directionCases: [Direction]
        let lineAssembly: LineAssembly
        let sseCases: [SSE]
        let promptCases: [Prompt]
    }

    func testSharedLanguageAndPromptContracts() throws {
        let testFile = URL(fileURLWithPath: #filePath)
        let root = testFile.deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
        let data = try Data(contentsOf: root.appendingPathComponent("contracts/translation-contracts.json"))
        let contracts = try JSONDecoder().decode(Contracts.self, from: data)

        for item in contracts.languageDetection {
            XCTAssertEqual(Language.detect(in: item.text)?.rawValue, item.expected, item.text)
        }
        for item in contracts.directionCases {
            let mode = try XCTUnwrap(TranslationDirection(rawValue: item.mode))
            let native = try XCTUnwrap(Language(rawValue: item.native))
            let foreign = try XCTUnwrap(Language(rawValue: item.foreign))
            let target = try XCTUnwrap(Language(rawValue: item.target))
            let expectedSource = item.source.flatMap(Language.init(rawValue:))
            let route = TranslationRouting.resolve(
                text: item.text, mode: mode, isWrite: item.isWrite,
                native: native, foreign: foreign
            )
            XCTAssertEqual(route, TranslationRoute(source: expectedSource, target: target), item.text)
        }
        var assembler = StreamingLineAssembler()
        var lines: [String] = []
        for fragment in contracts.lineAssembly.fragments {
            lines += assembler.feed(Data(fragment.utf8))
        }
        lines += assembler.finish()
        XCTAssertEqual(lines, contracts.lineAssembly.expectedLines)
        for item in contracts.sseCases {
            XCTAssertEqual(OpenAISSEDecoder.content(from: item.line), item.content, item.line)
        }
        for item in contracts.promptCases {
            let source = try XCTUnwrap(Language(rawValue: item.source))
            let target = try XCTUnwrap(Language(rawValue: item.target))
            let style = try XCTUnwrap(RewriteStyle(rawValue: item.style))
            let prompt = TranslationPrompt.system(target: target, source: source, style: style,
                                                  phonetic: item.phonetic ?? false)
            for marker in item.required { XCTAssertTrue(prompt.contains(marker), marker) }
            for marker in item.forbidden { XCTAssertFalse(prompt.contains(marker), marker) }
        }
    }

    private struct SpeechContracts: Decodable {
        struct Voice: Decodable { let id: String; let locale: String; let quality: Int }
        struct Selection: Decodable {
            let name: String
            let language: String
            let preferred: String
            let voices: [Voice]
            let expected: String?
        }
        let speechLocales: [String: String]
        let voiceSelection: [Selection]
    }

    func testSharedSpeechContracts() throws {
        let testFile = URL(fileURLWithPath: #filePath)
        let root = testFile.deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
        let data = try Data(contentsOf: root.appendingPathComponent("contracts/translation-contracts.json"))
        let contracts = try JSONDecoder().decode(SpeechContracts.self, from: data)

        XCTAssertEqual(contracts.speechLocales.count, Language.allCases.count)
        for (code, locale) in contracts.speechLocales {
            let language = try XCTUnwrap(Language(rawValue: code))
            XCTAssertEqual(SpeechVoiceSelector.preferredLocale(for: language), locale, code)
        }
        for item in contracts.voiceSelection {
            let language = try XCTUnwrap(Language(rawValue: item.language))
            let voices = item.voices.map { SpeechVoice(id: $0.id, name: $0.id, locale: $0.locale, quality: $0.quality) }
            let chosen = SpeechVoiceSelector.select(from: voices, language: language, preferredID: item.preferred)
            XCTAssertEqual(chosen?.id, item.expected, item.name)
        }
    }

    private struct ExplainContracts: Decodable {
        struct PromptCase: Decodable {
            let language: String
            let detail: String
            let text: String
            let phonetic: Bool?
            let required: [String]
            let forbidden: [String]
            let exact: String?
            let webSearch: Bool?
            let suggestWebSearch: Bool?
        }
        struct Settings: Decodable {
            let backend: String
            let ollamaModel: String
            let openAIBaseURL: String
            let openAIKey: String
            let openAIModel: String
        }
        struct Profile: Decodable {
            let backend: String
            let model: String
            let openAIBaseURL: String
            let openAIKey: String
        }
        struct ProfileCase: Decodable {
            let name: String
            let translation: Settings
            let explain: Settings
            let expected: Profile?
            let errorContains: String?
        }
        let explainPromptCases: [PromptCase]
        let explainProfileCases: [ProfileCase]
    }

    private struct UnknownBackend: Error { let code: String }

    private func translationBackend(_ code: String) throws -> TranslationBackend {
        switch code {
        case "builtin": return .builtIn
        case "ollama": return .ollama
        case "openai": return .openai
        default: throw UnknownBackend(code: code)
        }
    }

    func testSharedExplainContracts() throws {
        let previous = UserDefaults.standard.object(forKey: "uiLanguage")
        UserDefaults.standard.set("en", forKey: "uiLanguage")
        defer { UserDefaults.standard.set(previous, forKey: "uiLanguage") }
        let testFile = URL(fileURLWithPath: #filePath)
        let root = testFile.deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
        let data = try Data(contentsOf: root.appendingPathComponent("contracts/translation-contracts.json"))
        let contracts = try JSONDecoder().decode(ExplainContracts.self, from: data)

        for item in contracts.explainPromptCases {
            let language = try XCTUnwrap(Language(rawValue: item.language))
            let detail = try XCTUnwrap(ExplainDetail(rawValue: item.detail))
            let prompt = ExplainPrompt.system(language: language, detail: detail, text: item.text,
                                              phonetic: item.phonetic ?? false, webSearch: item.webSearch ?? false,
                                              suggestWebSearch: item.suggestWebSearch ?? false)
            for marker in item.required { XCTAssertTrue(prompt.contains(marker), "\(marker) ∉ \(prompt)") }
            for marker in item.forbidden { XCTAssertFalse(prompt.contains(marker), "\(marker) ∈ \(prompt)") }
            if let exact = item.exact { XCTAssertEqual(prompt, exact) }
        }
        for item in contracts.explainProfileCases {
            let t = item.translation, e = item.explain
            let translationChoice = try translationBackend(t.backend)
            let explainChoice = try XCTUnwrap(ExplainBackend(rawValue: e.backend), item.name)
            let translation = BackendSettings(backend: translationChoice,
                                              ollamaModel: t.ollamaModel, openAIBaseURL: t.openAIBaseURL,
                                              openAIKey: t.openAIKey, openAIModel: t.openAIModel)
            let explain = ExplainSettings(backend: explainChoice,
                                          ollamaModel: e.ollamaModel, openAIBaseURL: e.openAIBaseURL,
                                          openAIKey: e.openAIKey, openAIModel: e.openAIModel)
            do {
                let profile = try ModelProfileResolver.explain(explain, translation: translation)
                let expected = try XCTUnwrap(item.expected, "\(item.name): expected an error")
                let expectedBackend = try translationBackend(expected.backend)
                XCTAssertEqual(profile, ModelProfile(backend: expectedBackend,
                                                     model: expected.model,
                                                     openAIBaseURL: expected.openAIBaseURL,
                                                     openAIKey: expected.openAIKey), item.name)
            } catch let error as TranslationError {
                let marker = try XCTUnwrap(item.errorContains, "\(item.name): unexpected \(error)")
                XCTAssertTrue((error.errorDescription ?? "").contains(marker), item.name)
            }
        }
    }
}
