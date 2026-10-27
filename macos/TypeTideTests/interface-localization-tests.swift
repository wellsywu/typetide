import Foundation
import Observation
import XCTest
@testable import TypeTide

@MainActor
final class InterfaceLocalizationTests: XCTestCase {
    func testSystemResolutionAndExplicitOverrides() {
        XCTAssertEqual(InterfaceLanguage.system.resolve(preferredLanguages: ["zh-Hans-CN"]), .simplifiedChinese)
        XCTAssertEqual(InterfaceLanguage.system.resolve(preferredLanguages: ["zh-Hant-TW"]), .simplifiedChinese)
        XCTAssertEqual(InterfaceLanguage.system.resolve(preferredLanguages: ["de-DE", "zh-CN"]), .english)
        XCTAssertEqual(InterfaceLanguage.system.resolve(preferredLanguages: []), .english)
        XCTAssertEqual(InterfaceLanguage.english.resolve(preferredLanguages: ["zh-CN"]), .english)
        XCTAssertEqual(InterfaceLanguage.simplifiedChinese.resolve(preferredLanguages: ["en-US"]), .simplifiedChinese)
        XCTAssertEqual(InterfaceLanguage(storedValue: nil), .system)
        XCTAssertEqual(InterfaceLanguage(storedValue: "unknown"), .system)
        XCTAssertEqual(InterfaceLanguage.simplifiedChinese.text("Fallback", "", preferredLanguages: []), "Fallback")
    }

    func testPreferencePersistsWithoutChangingTranslationSettings() throws {
        let name = "TypeTide.localization-tests.\(UUID().uuidString)"
        let defaults = try XCTUnwrap(UserDefaults(suiteName: name))
        defer { defaults.removePersistentDomain(forName: name) }
        defaults.set("fr", forKey: "sourceLanguage")
        defaults.set("es", forKey: "targetLanguage")
        defaults.set("test-model", forKey: "selectedModel")
        let localization = L10n(defaults: defaults, preferredLanguages: ["en-US"])
        XCTAssertEqual(localization.preference, .system)
        localization.setPreference(.simplifiedChinese)
        XCTAssertEqual(localization.text("Settings", "设置"), "设置")
        XCTAssertEqual(defaults.string(forKey: "uiLanguage"), "zh-CN")
        XCTAssertEqual(L10n(defaults: defaults).preference, .simplifiedChinese)
        XCTAssertEqual(defaults.string(forKey: "sourceLanguage"), "fr")
        XCTAssertEqual(defaults.string(forKey: "targetLanguage"), "es")
        XCTAssertEqual(defaults.string(forKey: "selectedModel"), "test-model")
        localization.setPreference(.english)
        XCTAssertEqual(localization.text("Settings", "设置"), "Settings")
    }

    func testTextRegistersObservationAndSystemLanguageRefresh() throws {
        let name = "TypeTide.localization-observation.\(UUID().uuidString)"
        let defaults = try XCTUnwrap(UserDefaults(suiteName: name))
        defer { defaults.removePersistentDomain(forName: name) }
        let localization = L10n(defaults: defaults, preferredLanguages: ["en-US"])
        let changed = expectation(description: "UI text invalidated without recreating the view")
        withObservationTracking {
            XCTAssertEqual(localization.text("Settings", "设置"), "Settings")
        } onChange: {
            changed.fulfill()
        }
        localization.reload(preferredLanguages: ["zh-CN"])
        XCTAssertEqual(localization.text("Settings", "设置"), "设置")
        wait(for: [changed], timeout: 1)
    }

    func testInterfaceLanguageDoesNotChangeModelPrompt() {
        let oldValue = UserDefaults.standard.object(forKey: InterfaceLanguage.preferenceKey)
        defer {
            UserDefaults.standard.set(oldValue, forKey: InterfaceLanguage.preferenceKey)
            L10n.shared.reload()
        }
        AppSettings.uiLanguage = .english
        let english = Language.english.translationPrompt(for: "hello", targetLanguage: .chinese)
        let instruction = RewriteStyle.formal.instruction
        AppSettings.uiLanguage = .simplifiedChinese
        XCTAssertEqual(Language.english.translationPrompt(for: "hello", targetLanguage: .chinese), english)
        XCTAssertEqual(RewriteStyle.formal.instruction, instruction)
        XCTAssertEqual(L10n.backgroundText("Error", "错误"), "错误")
    }
}
