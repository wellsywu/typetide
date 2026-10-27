import Foundation
import Observation

nonisolated enum InterfaceLanguage: String, CaseIterable, Identifiable, Sendable {
    case system
    case english = "en"
    case simplifiedChinese = "zh-CN"

    static let preferenceKey = "uiLanguage"
    var id: String { rawValue }

    var displayName: String {
        switch self {
        case .system: return "跟随系统 / System"
        case .english: return "English"
        case .simplifiedChinese: return "简体中文"
        }
    }

    init(storedValue: String?) {
        self = storedValue.flatMap(Self.init(rawValue:)) ?? .system
    }

    func resolve(preferredLanguages: [String]) -> Self {
        guard self == .system else { return self }
        let primary = preferredLanguages.first?.lowercased()
            .replacingOccurrences(of: "_", with: "-").split(separator: "-").first
        return primary == "zh" ? .simplifiedChinese : .english
    }

    func text(_ english: String, _ chinese: String, preferredLanguages: [String]) -> String {
        resolve(preferredLanguages: preferredLanguages) == .simplifiedChinese && !chinese.isEmpty
            ? chinese : english
    }
}

extension Notification.Name {
    static let interfaceLanguageChanged = Notification.Name("TypeTideInterfaceLanguageChanged")
}

/// SwiftUI tracks these reads through text(), preserving existing view identity
/// and drafts when the interface language changes. Background errors use a
/// separate thread-safe UserDefaults read rather than accessing UI state.
@MainActor
@Observable
final class L10n {
    static let shared = L10n(defaults: .standard, observeChanges: true)

    private(set) var preference: InterfaceLanguage
    private(set) var preferredLanguages: [String]
    @ObservationIgnored private let defaults: UserDefaults
    // Only the process-lifetime singleton installs observers.
    @ObservationIgnored private var observers: [NSObjectProtocol] = []

    init(defaults: UserDefaults, preferredLanguages: [String] = Locale.preferredLanguages,
         observeChanges: Bool = false) {
        self.defaults = defaults
        self.preference = InterfaceLanguage(storedValue: defaults.string(forKey: InterfaceLanguage.preferenceKey))
        self.preferredLanguages = preferredLanguages
        if observeChanges {
            for name in [UserDefaults.didChangeNotification, NSLocale.currentLocaleDidChangeNotification] {
                observers.append(NotificationCenter.default.addObserver(forName: name, object: nil, queue: .main) {
                    [weak self] _ in
                    Task { @MainActor [weak self] in self?.reload() }
                })
            }
        }
    }

    func setPreference(_ value: InterfaceLanguage) {
        defaults.set(value.rawValue, forKey: InterfaceLanguage.preferenceKey)
        reload()
    }

    func reload(preferredLanguages: [String] = Locale.preferredLanguages) {
        let value = InterfaceLanguage(storedValue: defaults.string(forKey: InterfaceLanguage.preferenceKey))
        guard preference != value || self.preferredLanguages != preferredLanguages else { return }
        preference = value
        self.preferredLanguages = preferredLanguages
        NotificationCenter.default.post(name: .interfaceLanguageChanged, object: self)
    }

    func text(_ english: String, _ chinese: String) -> String {
        preference.text(english, chinese, preferredLanguages: preferredLanguages)
    }

    static func text(_ english: String, _ chinese: String) -> String {
        shared.text(english, chinese)
    }

    nonisolated static func backgroundText(_ english: String, _ chinese: String) -> String {
        InterfaceLanguage(storedValue: UserDefaults.standard.string(forKey: InterfaceLanguage.preferenceKey))
            .text(english, chinese, preferredLanguages: Locale.preferredLanguages)
    }
}
