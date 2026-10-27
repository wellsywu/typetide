# macOS interface localization continuation

Extend the completed Windows interface-language behavior to macOS: system default, English, and Simplified Chinese. Keep `uiLanguage` independent of native/foreign languages and preserve SwiftUI view identity during switching.

Use an observable main-actor locale preference for live UI labels and an independent UserDefaults read for background error formatting. Add a General/onboarding selector, localize settings/menu/popup text, and update the AppKit settings title by notification. Retain model prompt strings and provider values unchanged.

Add XCTest coverage for preference fallback, persistence, observation, system-language refresh, and prompt independence. Pin existing English-message assertions to English. This Windows environment has no Swift/Xcode toolchain; static validation can run here, but a signed macOS build and XCTest run remain required on a Mac.
