//
//  AppSettings.swift
//  TypeTide
//
//  统一配置入口（替代散落的 UserDefaults 读写）。
//

import AppKit

struct StoredShortcutPreference: Codable {
    let shortcut: KeyboardShortcutPreference?

    private enum CodingKeys: String, CodingKey { case shortcut }

    init(shortcut: KeyboardShortcutPreference?) {
        self.shortcut = shortcut
    }

    init(from decoder: Decoder) throws {
        let container = try decoder.container(keyedBy: CodingKeys.self)
        guard container.contains(.shortcut) else {
            throw DecodingError.keyNotFound(
                CodingKeys.shortcut,
                .init(codingPath: decoder.codingPath,
                      debugDescription: "Stored shortcut wrapper requires a shortcut key")
            )
        }
        shortcut = try container.decodeIfPresent(KeyboardShortcutPreference.self, forKey: .shortcut)
    }

    func encode(to encoder: Encoder) throws {
        var container = encoder.container(keyedBy: CodingKeys.self)
        if let shortcut {
            try container.encode(shortcut, forKey: .shortcut)
        } else {
            try container.encodeNil(forKey: .shortcut)
        }
    }

    static func decode(_ data: Data,
                       defaultValue: KeyboardShortcutPreference) -> KeyboardShortcutPreference? {
        if let stored = try? JSONDecoder().decode(Self.self, from: data) {
            return stored.shortcut
        }
        // Migration: older releases encoded KeyboardShortcutPreference directly.
        return (try? JSONDecoder().decode(KeyboardShortcutPreference.self, from: data)) ?? defaultValue
    }
}

/// 翻译后端
enum TranslationBackend: String, CaseIterable, Identifiable {
    case builtIn
    case ollama
    case openai

    var id: String { rawValue }
    var displayName: String {
        switch self {
        case .builtIn: return L10n.text("Built-in (Offline)", "内置（离线）")
        case .ollama: return "Ollama"
        case .openai: return L10n.text("OpenAI-compatible", "兼容 OpenAI")
        }
    }
}

/// 划词触发方式
enum SelectionTrigger: String, CaseIterable, Identifiable {
    case none      // 仅快捷键
    case icon      // 划词后显示小图标，点击翻译
    case auto      // 划词后直接弹出翻译

    var id: String { rawValue }
    var displayName: String {
        switch self {
        case .none: return L10n.text("Off (shortcut only)", "关闭（仅快捷键）")
        case .icon: return L10n.text("Show floating icon", "显示悬浮图标")
        case .auto: return L10n.text("Auto-translate", "自动翻译")
        }
    }
}

enum ShortcutAction: String, CaseIterable, Identifiable {
    case smartPopup
    case nativePopup
    case foreignPopup
    case smartReplace
    case nativeReplace
    case foreignReplace

    var id: String { rawValue }
    var displayName: String {
        switch self {
        case .smartPopup: return L10n.text("Smart translate · popup", "智能翻译 · 弹窗")
        case .nativePopup: return L10n.text("Translate to native language · popup", "翻译为母语 · 弹窗")
        case .foreignPopup: return L10n.text("Translate to foreign language · popup", "翻译为外语 · 弹窗")
        case .smartReplace: return L10n.text("Smart translate · replace", "智能翻译 · 替换")
        case .nativeReplace: return L10n.text("Translate to native language · replace", "翻译为母语 · 替换")
        case .foreignReplace: return L10n.text("Translate to foreign language · replace", "翻译为外语 · 替换")
        }
    }
    var usesPopup: Bool {
        switch self {
        case .smartPopup, .nativePopup, .foreignPopup: return true
        case .smartReplace, .nativeReplace, .foreignReplace: return false
        }
    }
}

/// 改写/翻译风格（仅改写使用；读翻译固定 faithful）
enum RewriteStyle: String, CaseIterable, Identifiable {
    case faithful  // 纯翻译
    case formal    // 正式
    case casual    // 口语
    case polished  // 润色
    case readable  // 易读：仅用于阅读翻译（地道、拆长句、分段）；内置模型按忠实处理

    var id: String { rawValue }
    /// 阅读翻译可选的风格（易读在首位）
    static let readChoices: [RewriteStyle] = [.readable, .faithful, .formal, .casual, .polished]
    /// 改写（原地替换）可选的风格：不提供易读——分段会改变原文结构
    static let rewriteChoices: [RewriteStyle] = [.faithful, .formal, .casual, .polished]
    var displayName: String {
        switch self {
        case .faithful: return L10n.text("Faithful (plain translation)", "忠实（直接翻译）")
        case .formal: return L10n.text("Formal", "正式")
        case .casual: return L10n.text("Casual / spoken", "轻松 / 口语")
        case .polished: return L10n.text("Polished", "润色")
        case .readable: return L10n.text("Readable (natural, paragraphed)", "易读（地道、分段）")
        }
    }
    /// 注入到 prompt 的风格指令；faithful 返回 nil
    var instruction: String? {
        switch self {
        case .faithful: return nil
        case .formal: return "Use a professional, formal tone."
        case .casual: return "Use a natural, casual, conversational tone."
        case .polished: return "Improve clarity and flow so it reads polished and native, while keeping the original meaning."
        case .readable:
            return "Write it the way a native speaker of the target language would: natural, idiomatic wording "
                + "rather than the source word order. Split long sentences into shorter ones and separate "
                + "paragraphs by topic with a blank line. On the first occurrence of a technical term, keep the "
                + "original term in parentheses after its translation."
        }
    }
}

/// 名词解释用哪个后端：follow = 跟随翻译后端
enum ExplainBackend: String, CaseIterable, Identifiable {
    case follow
    case ollama
    case openai

    var id: String { rawValue }
    var displayName: String {
        switch self {
        case .follow: return L10n.text("Same as translation", "跟随翻译设置")
        case .ollama: return "Ollama"
        case .openai: return L10n.text("OpenAI-compatible", "兼容 OpenAI")
        }
    }
}

/// 名词解释详略
enum ExplainDetail: String, CaseIterable, Identifiable {
    case concise
    case detailed

    var id: String { rawValue }
    var displayName: String { self == .concise ? L10n.text("Concise", "简洁") : L10n.text("Detailed", "详细") }
}

/// 弹窗关闭方式：点外部关闭 / 仅手动（✕ 或 Esc，常驻）
enum PopupDismiss: String, CaseIterable, Identifiable {
    case clickOutside
    case manual

    var id: String { rawValue }
    var displayName: String {
        self == .clickOutside ? L10n.text("Click outside or press Esc", "点击外部或按 Esc")
                              : L10n.text("Only ✕ or Esc (keep open)", "仅 ✕ 或 Esc（常驻）")
    }
}

/// 弹窗尺寸取值范围（点；与 Windows 的逻辑像素一致）
enum PopupSizeLimits {
    static let minWidth: CGFloat = 360
    static let minHeight: CGFloat = 200
    static let limitMax: CGFloat = 9999  // 只防异常值；实际尺寸再夹进可见区域
    static let defaultMaxWidth: CGFloat = 520
    static let defaultMaxHeight: CGFloat = 440

    /// 设置里的宽/高：≤0 为自动（nil），其余夹进 [最小, limitMax]
    static func sanitize(_ v: Double, minimum: CGFloat) -> CGFloat? {
        guard v > 0 else { return nil }
        return min(max(CGFloat(v), minimum), limitMax)
    }

    /// 把尺寸夹进 [最小, 设置上限]，再夹进可见区域（四周留 margin）；下限优先
    static func clamp(_ size: CGSize, maxWidth: CGFloat, maxHeight: CGFloat,
                      visible: CGRect, margin: CGFloat) -> CGSize {
        let hiW = max(minWidth, min(maxWidth, visible.width - margin * 2))
        let hiH = max(minHeight, min(maxHeight, visible.height - margin * 2))
        return CGSize(width: min(max(size.width, minWidth), hiW),
                      height: min(max(size.height, minHeight), hiH))
    }
}

/// 全局设置。非 View 代码用静态访问；View 用 @AppStorage 直接绑定同名 key。
enum AppSettings {
    static let defaultReadShortcut = KeyboardShortcutPreference(keyCode: 2, modifiers: [.option])
    static let defaultRewriteShortcut = KeyboardShortcutPreference(keyCode: 15, modifiers: [.option])
    static let defaultSpeakShortcut = KeyboardShortcutPreference(keyCode: 1, modifiers: [.option])
    static let defaultExplainShortcut = KeyboardShortcutPreference(keyCode: 14, modifiers: [.option])  // ⌥E

    enum Keys {
        static let uiLanguage = InterfaceLanguage.preferenceKey
        static let enabled = "isTypeTideEnabled"
        static let backend = "translationBackend"

        // OpenAI 兼容
        static let openAIBaseURL = "openAIBaseURL"
        static let openAIKey = "openAIKey"
        static let openAIModel = "openAIModel"

        // Ollama
        static let ollamaModel = "selectedModel"

        // 语言：sourceLanguage = 用户母语，targetLanguage = 外语（见 LanguageConfig）
        // 触发快捷键
        static let readShortcut = "readShortcut"
        static let rewriteShortcut = "rewriteShortcut"
        static let readShortcutAction = "readShortcutAction"
        static let rewriteShortcutAction = "rewriteShortcutAction"
        static let speakShortcut = "speakShortcut"

        // 翻译方向（读 / 写 各自独立；默认 auto 双向）
        static let readDirection = "readDirection"
        static let rewriteDirection = "rewriteDirection"

        // 行为
        static let selectionTrigger = "selectionTrigger"
        static let rewritePreview = "rewritePreview"
        static let rewriteStyle = "rewriteStyle"
        static let readStyle = "readStyle"
        static let skipApps = "appSkipList"

        // 朗读
        static let speechEngine = "speechEngine"
        static let speechRate = "speechRate"
        static let speechVoices = "speechVoices"
        static let autoSpeakTranslation = "autoSpeakTranslation"
        static let hasCompletedFirstLaunch = "hasCompletedFirstLaunch"

        // 名词解释（空字段 = 沿用翻译设置）
        static let explainBackend = "explainBackend"
        static let explainOllamaModel = "explainOllamaModel"
        static let explainOpenAIBaseURL = "explainOpenAIBaseURL"
        static let explainOpenAIModel = "explainOpenAIModel"
        static let explainDetail = "explainDetail"
        static let explainShortcut = "explainShortcut"
        static let explainWebSearch = "explainWebSearch"
        // 弹窗
        static let popupDismiss = "popupDismiss"
        static let popupMaxWidth = "popupMaxWidth"
        static let popupMaxHeight = "popupMaxHeight"
        // 旧版单独保存的拖动尺寸，只用于迁移
        static let popupWidth = "popupWidth"
        static let popupHeight = "popupHeight"
    }

    private static let d = UserDefaults.standard

    static var uiLanguage: InterfaceLanguage {
        get { L10n.shared.preference }
        set { L10n.shared.setPreference(newValue) }
    }

    static var isEnabled: Bool {
        get { d.object(forKey: Keys.enabled) as? Bool ?? true }
        set { d.set(newValue, forKey: Keys.enabled) }
    }

    static var backend: TranslationBackend {
        get { TranslationBackend(rawValue: d.string(forKey: Keys.backend) ?? "") ?? .builtIn }
        set { d.set(newValue.rawValue, forKey: Keys.backend) }
    }

    // MARK: OpenAI 兼容
    static var openAIBaseURL: String {
        get { d.string(forKey: Keys.openAIBaseURL) ?? "https://api.openai.com/v1" }
        set { d.set(newValue, forKey: Keys.openAIBaseURL) }
    }
    static var openAIKey: String {
        get {
            let stored = Credentials.cloudAPIKey()
            if !stored.isEmpty { return stored }
            // One-time migration from legacy plaintext UserDefaults storage.
            let legacy = d.string(forKey: Keys.openAIKey) ?? ""
            if !legacy.isEmpty, Credentials.saveCloudAPIKey(legacy) {
                d.removeObject(forKey: Keys.openAIKey)
            }
            return legacy
        }
        set {
            if Credentials.saveCloudAPIKey(newValue) {
                d.removeObject(forKey: Keys.openAIKey)
            }
        }
    }
    static var openAIModel: String {
        get { d.string(forKey: Keys.openAIModel) ?? "gpt-4o-mini" }
        set { d.set(newValue, forKey: Keys.openAIModel) }
    }

    // MARK: Ollama
    static var ollamaModel: String {
        get { d.string(forKey: Keys.ollamaModel) ?? "qwen2.5:3b" }
        set { d.set(newValue, forKey: Keys.ollamaModel) }
    }
    static var ollamaHost: String { OllamaConfig.host }
    static var ollamaPort: Int { OllamaConfig.port }

    // MARK: 快捷键
    static var readShortcut: KeyboardShortcutPreference? {
        get { shortcut(forKey: Keys.readShortcut, defaultValue: defaultReadShortcut) }   // ⌥D
        set { saveShortcut(newValue, forKey: Keys.readShortcut) }
    }
    static var rewriteShortcut: KeyboardShortcutPreference? {
        get { shortcut(forKey: Keys.rewriteShortcut, defaultValue: defaultRewriteShortcut) } // ⌥R
        set { saveShortcut(newValue, forKey: Keys.rewriteShortcut) }
    }
    static var speakShortcut: KeyboardShortcutPreference? {
        get { shortcut(forKey: Keys.speakShortcut, defaultValue: defaultSpeakShortcut) }      // ⌥S
        set { saveShortcut(newValue, forKey: Keys.speakShortcut) }
    }
    static var readShortcutAction: ShortcutAction {
        get { ShortcutAction(rawValue: d.string(forKey: Keys.readShortcutAction) ?? "") ?? .smartPopup }
        set { d.set(newValue.rawValue, forKey: Keys.readShortcutAction) }
    }
    static var rewriteShortcutAction: ShortcutAction {
        get { ShortcutAction(rawValue: d.string(forKey: Keys.rewriteShortcutAction) ?? "") ?? .smartReplace }
        set { d.set(newValue.rawValue, forKey: Keys.rewriteShortcutAction) }
    }

    // MARK: 翻译方向
    static var readDirection: TranslationDirection {
        get { TranslationDirection(rawValue: d.string(forKey: Keys.readDirection) ?? "") ?? .auto }
        set { d.set(newValue.rawValue, forKey: Keys.readDirection) }
    }
    static var rewriteDirection: TranslationDirection {
        get { TranslationDirection(rawValue: d.string(forKey: Keys.rewriteDirection) ?? "") ?? .auto }
        set { d.set(newValue.rawValue, forKey: Keys.rewriteDirection) }
    }

    // MARK: 行为
    static var selectionTrigger: SelectionTrigger {
        get { SelectionTrigger(rawValue: d.string(forKey: Keys.selectionTrigger) ?? "") ?? .none }
        set { d.set(newValue.rawValue, forKey: Keys.selectionTrigger) }
    }
    static var rewritePreview: Bool {
        get { d.bool(forKey: Keys.rewritePreview) }   // 默认 false = 直接替换
        set { d.set(newValue, forKey: Keys.rewritePreview) }
    }
    static var rewriteStyle: RewriteStyle {
        get {
            let style = RewriteStyle(rawValue: d.string(forKey: Keys.rewriteStyle) ?? "") ?? .faithful
            return style == .readable ? .faithful : style  // 易读仅用于阅读
        }
        set { d.set(newValue.rawValue, forKey: Keys.rewriteStyle) }
    }
    /// 阅读（划词翻译）风格，默认易读（与 Windows readStyle 一致）
    static var readStyle: RewriteStyle {
        get { RewriteStyle(rawValue: d.string(forKey: Keys.readStyle) ?? "") ?? .readable }
        set { d.set(newValue.rawValue, forKey: Keys.readStyle) }
    }
    // MARK: 朗读
    static var speechEngine: SpeechEngine {
        get { SpeechEngine(rawValue: d.string(forKey: Keys.speechEngine) ?? "") ?? .system }
        set { d.set(newValue.rawValue, forKey: Keys.speechEngine) }
    }
    /// 0.5–2.0 倍速
    static var speechRate: Double {
        get {
            let rate = d.object(forKey: Keys.speechRate) as? Double ?? 1.0
            return (0.5...2.0).contains(rate) ? rate : 1.0
        }
        set { d.set(newValue, forKey: Keys.speechRate) }
    }
    /// 语言代码 → 音色 id；缺省 = 自动选择
    static var speechVoices: [String: String] {
        get { d.dictionary(forKey: Keys.speechVoices) as? [String: String] ?? [:] }
        set { d.set(newValue, forKey: Keys.speechVoices) }
    }
    static var autoSpeakTranslation: Bool {
        get { d.bool(forKey: Keys.autoSpeakTranslation) }   // 默认 false
        set { d.set(newValue, forKey: Keys.autoSpeakTranslation) }
    }

    // MARK: 名词解释
    static var explainBackend: ExplainBackend {
        get { ExplainBackend(rawValue: d.string(forKey: Keys.explainBackend) ?? "") ?? .follow }
        set { d.set(newValue.rawValue, forKey: Keys.explainBackend) }
    }
    static var explainOllamaModel: String {
        get { d.string(forKey: Keys.explainOllamaModel) ?? "" }
        set { d.set(newValue, forKey: Keys.explainOllamaModel) }
    }
    static var explainOpenAIBaseURL: String {
        get { d.string(forKey: Keys.explainOpenAIBaseURL) ?? "" }
        set { d.set(newValue, forKey: Keys.explainOpenAIBaseURL) }
    }
    static var explainOpenAIModel: String {
        get { d.string(forKey: Keys.explainOpenAIModel) ?? "" }
        set { d.set(newValue, forKey: Keys.explainOpenAIModel) }
    }
    /// 解释专用 Key（Keychain 独立条目）；空 = 同 base URL 时沿用翻译 Key
    static var explainOpenAIKey: String {
        get { Credentials.explainAPIKey() }
        set { Credentials.saveExplainAPIKey(newValue) }
    }
    static var explainDetail: ExplainDetail {
        get { ExplainDetail(rawValue: d.string(forKey: Keys.explainDetail) ?? "") ?? .concise }
        set { d.set(newValue.rawValue, forKey: Keys.explainDetail) }
    }
    /// 解释前联网搜索（默认关闭）；Key 存钥匙串
    static var explainWebSearch: WebSearchProvider {
        get { WebSearchProvider(rawValue: d.string(forKey: Keys.explainWebSearch) ?? "") ?? .off }
        set { d.set(newValue.rawValue, forKey: Keys.explainWebSearch) }
    }
    static var tavilyAPIKey: String {
        get { Credentials.tavilyAPIKey() }
        set { Credentials.saveTavilyAPIKey(newValue) }
    }
    static var bochaAPIKey: String {
        get { Credentials.bochaAPIKey() }
        set { Credentials.saveBochaAPIKey(newValue) }
    }
    static var explainShortcut: KeyboardShortcutPreference? {
        get { shortcut(forKey: Keys.explainShortcut, defaultValue: defaultExplainShortcut) }  // ⌥E
        set { saveShortcut(newValue, forKey: Keys.explainShortcut) }
    }

    // MARK: 弹窗
    static var popupDismiss: PopupDismiss {
        get { PopupDismiss(rawValue: d.string(forKey: Keys.popupDismiss) ?? "") ?? .clickOutside }
        set { d.set(newValue.rawValue, forKey: Keys.popupDismiss) }
    }
    /// 弹窗宽度（点）：固定宽度；nil = 自动。存 0 表示自动，未存过取默认值。拖左右边缘会改写
    static var popupMaxWidth: CGFloat? {
        get { sizeSetting(Keys.popupMaxWidth, minimum: PopupSizeLimits.minWidth, fallback: PopupSizeLimits.defaultMaxWidth) }
        set { d.set(Double(newValue ?? 0), forKey: Keys.popupMaxWidth) }
    }
    /// 弹窗高度上限（点）：随内容长到此值后滚动；nil = 不限。拖下边缘会改写
    static var popupMaxHeight: CGFloat? {
        get { sizeSetting(Keys.popupMaxHeight, minimum: PopupSizeLimits.minHeight, fallback: PopupSizeLimits.defaultMaxHeight) }
        set { d.set(Double(newValue ?? 0), forKey: Keys.popupMaxHeight) }
    }

    private static func sizeSetting(_ key: String, minimum: CGFloat, fallback: CGFloat) -> CGFloat? {
        guard d.object(forKey: key) != nil else { return fallback }
        return PopupSizeLimits.sanitize(d.double(forKey: key), minimum: minimum)
    }

    /// 旧版另存的拖动尺寸并入宽高设置，然后删除
    static func migrateLegacyPopupSize() {
        let w = d.double(forKey: Keys.popupWidth), h = d.double(forKey: Keys.popupHeight)
        if w > 0, h > 0 {
            popupMaxWidth = PopupSizeLimits.sanitize(w, minimum: PopupSizeLimits.minWidth)
            popupMaxHeight = PopupSizeLimits.sanitize(h, minimum: PopupSizeLimits.minHeight)
        }
        d.removeObject(forKey: Keys.popupWidth)
        d.removeObject(forKey: Keys.popupHeight)
    }

    /// 跳过列表兼容现有逗号分隔存储；匹配应用名、bundle id 或 .app 名称。
    static var skipApps: [String] {
        d.string(forKey: Keys.skipApps)?
            .split(separator: ",")
            .map { $0.trimmingCharacters(in: .whitespacesAndNewlines) }
            .filter { !$0.isEmpty } ?? []
    }

    static func shouldSkipFrontmostApplication() -> Bool {
        guard !skipApps.isEmpty, let app = NSWorkspace.shared.frontmostApplication else { return false }
        let candidates = [
            app.localizedName,
            app.bundleIdentifier,
            app.bundleURL?.deletingPathExtension().lastPathComponent
        ].compactMap { $0?.trimmingCharacters(in: .whitespacesAndNewlines).lowercased() }

        return skipApps.contains { entry in
            var normalized = entry.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
            if normalized.hasSuffix(".app") { normalized.removeLast(4) }
            return candidates.contains(normalized)
        }
    }

    private static func shortcut(forKey key: String,
                                 defaultValue: KeyboardShortcutPreference) -> KeyboardShortcutPreference? {
        guard let data = d.data(forKey: key) else { return defaultValue }
        return StoredShortcutPreference.decode(data, defaultValue: defaultValue)
    }
    private static func saveShortcut(_ shortcut: KeyboardShortcutPreference?, forKey key: String) {
        if let data = try? JSONEncoder().encode(StoredShortcutPreference(shortcut: shortcut)) {
            d.set(data, forKey: key)
        }
    }
}
