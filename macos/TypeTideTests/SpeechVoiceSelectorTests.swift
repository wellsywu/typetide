import XCTest
@testable import TypeTide

final class SpeechVoiceSelectorTests: XCTestCase {
    func testLocaleToLanguage() {
        XCTAssertEqual(SpeechVoiceSelector.language(forLocale: "zh-CN"), .chinese)
        XCTAssertEqual(SpeechVoiceSelector.language(forLocale: "ES_mx"), .spanish)
        XCTAssertNil(SpeechVoiceSelector.language(forLocale: "ja-JP"))
        for language in Language.allCases {
            XCTAssertEqual(SpeechVoiceSelector.language(forLocale: SpeechVoiceSelector.preferredLocale(for: language)),
                           language)
        }
    }

    func testPrepareTrimsAndCaps() {
        XCTAssertEqual(SpeechVoiceSelector.prepare("  hello \r\n"), "hello")
        XCTAssertEqual(SpeechVoiceSelector.prepare(String(repeating: "a", count: 6_000)).count,
                       SpeechVoiceSelector.maximumCharacters)
    }

    func testEverySupportedLanguageHasSampleText() {
        for language in Language.allCases {
            XCTAssertFalse(SpeechVoiceSelector.sampleText(for: language).isEmpty, language.rawValue)
        }
    }

    func testSpeechErrorsAreActionableAndCategorized() {
        XCTAssertTrue(SpeechError.noVoice(.bengali).errorDescription?.contains("Bengali") ?? false)
        XCTAssertEqual(SpeechError.noVoice(.bengali).diagnosticCategory, "noVoice")
        XCTAssertEqual(SpeechError.empty.diagnosticCategory, "empty")
    }
}
