//
//  TriggerController.swift
//  TypeTide
//
//  编排主链路：
//  - 读·划词翻译：快捷键 / 划词图标 / 自动 → 弹窗流式显示译文。
//  - 写·输入改写：快捷键 → 译为目标语言 → 直接替换或先预览。
//  - 朗读：快捷键朗读选中文字（再按停止）/ 弹窗 Listen / 翻译完成自动朗读。
//  - 解释：快捷键 / 翻译弹窗 Explain → 用解释模型流式解释原文。
//

import AppKit
import ApplicationServices

@MainActor
final class TriggerController {
    static let shared = TriggerController()
    private init() {}

    private let readHotkeyID: UInt32 = 1
    private let rewriteHotkeyID: UInt32 = 2
    private let speakHotkeyID: UInt32 = 3
    private let explainHotkeyID: UInt32 = 4
    private let maximumInputCharacters = 5_000

    private var streamTask: Task<Void, Never>?
    private var rewriteTask: Task<Void, Never>?
    /// 当前阅读文本是单个单词：显示音标、朗读只读原词
    private var currentSingleWord = false
    /// 离线词典音标（nil = 词典没有）
    private var currentPhonetic: String?
    private var rewriteRequestID: UInt64 = 0

    private(set) var readShortcutStatus: ShortcutRegistrationStatus = .inactive
    private(set) var rewriteShortcutStatus: ShortcutRegistrationStatus = .inactive
    private(set) var speakShortcutStatus: ShortcutRegistrationStatus = .inactive
    private(set) var explainShortcutStatus: ShortcutRegistrationStatus = .inactive

    var shortcutsReady: Bool {
        ShortcutConfiguration.isReady([
            (AppSettings.readShortcut, readShortcutStatus),
            (AppSettings.rewriteShortcut, rewriteShortcutStatus),
            (AppSettings.speakShortcut, speakShortcutStatus),
            (AppSettings.explainShortcut, explainShortcutStatus),
        ])
    }

    /// 母语（读模式的目标 / 写模式的源）
    private var nativeLanguage: Language { LanguageConfig.sourceLanguage }
    /// 外语（写模式的目标）
    private var foreignLanguage: Language { LanguageConfig.targetLanguage }

    // MARK: - 生命周期

    func start() {
        SpeechService.shared.onStateChanged = {
            PopupController.shared.currentModel?.isSpeaking = SpeechService.shared.isSpeaking(from: .popup)
        }
        applyEnabledState()
    }

    /// 根据开关 + 快捷键 + 划词设置重新装配触发。
    func applyEnabledState() {
        GlobalShortcutCenter.shared.unregisterAll()
        SelectionMonitor.shared.stop()
        SelectionIconWindow.shared.hide()
        readShortcutStatus = .inactive
        rewriteShortcutStatus = .inactive
        speakShortcutStatus = .inactive
        explainShortcutStatus = .inactive

        guard AppSettings.isEnabled else {
            SpeechService.shared.stop()
            return
        }

        let readShortcut = AppSettings.readShortcut
        let rewriteShortcut = AppSettings.rewriteShortcut
        let speakShortcut = AppSettings.speakShortcut
        let explainShortcut = AppSettings.explainShortcut
        if ShortcutConfiguration.hasDuplicates([readShortcut, rewriteShortcut, speakShortcut, explainShortcut]) {
            readShortcutStatus = .duplicate
            rewriteShortcutStatus = .duplicate
            speakShortcutStatus = .duplicate
            explainShortcutStatus = .duplicate
            return
        }

        if let readShortcut {
            readShortcutStatus = GlobalShortcutCenter.shared.register(id: readHotkeyID, shortcut: readShortcut) { [weak self] in
                Task { @MainActor in self?.performShortcutAction(AppSettings.readShortcutAction) }
            }
        } else {
            readShortcutStatus = .notConfigured
        }
        if let rewriteShortcut {
            rewriteShortcutStatus = GlobalShortcutCenter.shared.register(id: rewriteHotkeyID, shortcut: rewriteShortcut) { [weak self] in
                Task { @MainActor in self?.performShortcutAction(AppSettings.rewriteShortcutAction) }
            }
        } else {
            rewriteShortcutStatus = .notConfigured
        }
        if let speakShortcut {
            speakShortcutStatus = GlobalShortcutCenter.shared.register(id: speakHotkeyID, shortcut: speakShortcut) { [weak self] in
                Task { @MainActor in self?.handleSpeak() }
            }
        } else {
            speakShortcutStatus = .notConfigured
        }
        if let explainShortcut {
            explainShortcutStatus = GlobalShortcutCenter.shared.register(id: explainHotkeyID, shortcut: explainShortcut) { [weak self] in
                Task { @MainActor in self?.handleExplain() }
            }
        } else {
            explainShortcutStatus = .notConfigured
        }

        setupSelectionTrigger()
    }

    private func setupSelectionTrigger() {
        let mode = AppSettings.selectionTrigger
        guard mode != .none else { return }

        SelectionMonitor.shared.onSelection = { [weak self] text, location, element, range in
            guard let self, AppSettings.isEnabled, AccessibilityPermission.isGranted,
                  !AppSettings.shouldSkipFrontmostApplication() else { return }
            switch mode {
            case .none:
                break
            case .icon:
                // 图标贴合选区：优先用选区屏幕矩形，拿不到再退回鼠标点
                let anchor = PopupPositioner.anchorRect(element: element, range: range)
                SelectionIconWindow.shared.show(near: anchor, fallback: location) {
                    self.presentRead(text: text, element: element, range: range)
                }
            case .auto:
                self.presentRead(text: text, element: element, range: range)
            }
        }
        SelectionMonitor.shared.start()
    }

    // MARK: - 读·划词翻译

    private func performShortcutAction(_ action: ShortcutAction) {
        if action.usesPopup { handleRead(action: action) }
        else { handleRewrite(action: action) }
    }

    func handleRead(action: ShortcutAction = .smartPopup) {
        guard AppSettings.isEnabled else { return }
        guard AccessibilityPermission.isGranted else {
            AccessibilityPermission.request()
            return
        }
        guard !AppSettings.shouldSkipFrontmostApplication() else { return }
        Task { @MainActor in
            guard let cap = await SelectionCapture.readSelection() else {
                presentCaptureFailure(L10n.text("Couldn’t read selected text. The app may not expose its selection and the clipboard fallback received no text.", "无法读取选中文字。应用可能未提供选区信息，剪贴板备用方式也未获取到文本。"))
                return
            }
            guard cap.text.count <= maximumInputCharacters else {
                presentCaptureFailure(L10n.text("The selection is too long (\(cap.text.count) characters; maximum \(maximumInputCharacters)).", "所选文字过长（\(cap.text.count) 个字符，最多 \(maximumInputCharacters) 个）。"))
                return
            }
            presentRead(text: cap.text, element: cap.element, range: cap.range,
                        targetOverride: targetOverride(for: action))
        }
    }

    private func presentCaptureFailure(_ message: String) {
        let mouse = NSEvent.mouseLocation
        let anchor = NSRect(x: mouse.x, y: mouse.y, width: 1, height: 1)
        let model = PopupController.shared.show(original: L10n.text("No selection", "未选中文字"), target: nativeLanguage,
                                                anchor: anchor, onReplace: nil)
        model.failTranslation(message)
    }

    /// 显示读翻译弹窗并流式填充（供快捷键 / 图标 / 自动模式共用）。
    func presentRead(text rawText: String, element: AXUIElement?, range: CFRange?, targetOverride: Language? = nil,
                     dismissOnInteraction: Bool = true) {
        let anchor = PopupPositioner.anchorRect(element: element, range: range)
        // PDF/网页复制的句中硬换行先合并，模型拿到的是完整句子
        let text = ReadText.normalize(rawText)
        prepareReadText(text)
        let dir = targetOverride.map { (from: Language.detect(in: text), to: $0) }
            ?? resolveDirection(text: text, mode: AppSettings.readDirection, isWrite: false)
        SpeechService.shared.stop()   // 新翻译开始，停止之前的朗读
        let model = PopupController.shared.show(original: text, target: dir.to, anchor: anchor,
                                                onReplace: nil, dismissOnInteraction: dismissOnInteraction)
        model.onDismiss = { [weak self] in
            self?.streamTask?.cancel()
            self?.stopPopupSpeech()
        }
        model.onSpeak = { [weak self, weak model] in
            guard let self, let model else { return }
            self.speakPopupTranslation(model, toggle: true)
        }
        configureReadTranslation(model, text: text, dir: dir)
    }

    /// 读弹窗的翻译模式：Replace / 改目标语言 / Explain 切换。
    private func configureReadTranslation(_ model: TranslationPopupModel, text: String,
                                          dir: (from: Language?, to: Language)) {
        model.mode = .translation
        let style = AppSettings.readStyle
        let phonetic = wantsModelPhonetic(explain: false)
        model.setReadingOptions(phonetic: currentPhonetic, parsePhoneticLine: phonetic,
                                paragraphize: style == .readable)
        model.onShowTranslation = nil
        model.onReplace = { [weak model] in
            guard let model, !model.replaceText.isEmpty else { return }
            let text = model.replaceText
            Task { @MainActor in
                PopupController.shared.close()
                await TextReplacer.replace(with: text, selectAll: false)
            }
        }
        model.onRetarget = { [weak self, weak model] newTarget in
            guard let self, let model else { return }
            self.stopPopupSpeech()
            model.targetLanguage = newTarget
            self.runTranslationStream(text: text, from: dir.from, to: newTarget,
                                      style: style, phonetic: phonetic, into: model)
        }
        model.onExplain = { [weak self, weak model] in
            guard let self, let model else { return }
            // 记住当前译文语言（可能已在弹窗里改过），回到译文时沿用
            let translatedTo = model.targetLanguage
            self.configureExplanation(model, text: text) { [weak self, weak model] in
                guard let self, let model else { return }
                self.stopPopupSpeech()
                model.targetLanguage = translatedTo
                // 译文已缓存，回到译文几乎瞬时
                self.configureReadTranslation(model, text: text, dir: (from: dir.from, to: translatedTo))
            }
        }
        runTranslationStream(text: text, from: dir.from, to: dir.to,
                             style: style, phonetic: phonetic, into: model)
    }

    /// 弹窗切到解释模式；back 为 nil（快捷键直接进入）时不显示 Translation 按钮。
    private func configureExplanation(_ model: TranslationPopupModel, text: String, back: (() -> Void)?) {
        stopPopupSpeech()
        let language = nativeLanguage
        model.mode = .explanation
        model.webStatus = WebSearchProvider.currentStatusLabel
        let phonetic = wantsModelPhonetic(explain: true)
        model.setReadingOptions(phonetic: currentPhonetic, parsePhoneticLine: phonetic, paragraphize: false)
        model.targetLanguage = language
        model.onReplace = nil
        model.onExplain = nil
        model.onShowTranslation = back
        model.onRetarget = { [weak self, weak model] newLanguage in
            guard let self, let model else { return }
            self.stopPopupSpeech()
            model.targetLanguage = newLanguage
            self.runExplanationStream(text: text, language: newLanguage, phonetic: phonetic, into: model)
        }
        runExplanationStream(text: text, language: language, phonetic: phonetic, into: model)
    }

    // MARK: - 方向决策与共用流式

    /// 按模式决定 from/to。
    /// - auto：检测选中文字语言；母语→外语、外语→母语、第三种/检测不确定→（读:母语 / 写:外语）。
    /// - 固定模式：跳过检测，直接用配置好的方向（对中英混排等检测易错场景更稳）。
    private func resolveDirection(text: String, mode: TranslationDirection, isWrite: Bool) -> (from: Language?, to: Language) {
        let route = TranslationRouting.resolve(
            text: text, mode: mode, isWrite: isWrite,
            native: nativeLanguage, foreign: foreignLanguage
        )
        return (route.source, route.target)
    }

    /// 共用的流式输出（翻译 / 解释），把结果写入弹窗 model。
    private func runPopupStream(into model: TranslationPopupModel, emptyMessage: String, autoSpeak: Bool,
                                retry: @escaping () -> Void,
                                makeStream: @escaping @MainActor () -> AsyncThrowingStream<String, Error>) {
        streamTask?.cancel()
        model.onRetry = retry
        model.resetTranslation()
        streamTask = Task { @MainActor in
            do {
                for try await delta in makeStream() {
                    if Task.isCancelled { return }
                    model.appendTranslation(delta)
                }
                model.finishTranslation()
                if model.translation.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty {
                    model.failTranslation(emptyMessage)
                } else {
                    if autoSpeak && AppSettings.autoSpeakTranslation { speakPopupTranslation(model, toggle: false) }
                    try? await Task.sleep(for: .milliseconds(420))
                    if !Task.isCancelled { model.finishTide() }
                }
            } catch {
                model.failTranslation((error as? TranslationError)?.errorDescription ?? error.localizedDescription)
            }
        }
    }

    /// 共用的流式翻译（读 / 改写预览 / 弹窗重定向复用）。
    private func runTranslationStream(text: String, from: Language?, to: Language,
                                      style: RewriteStyle, phonetic: Bool = false,
                                      into model: TranslationPopupModel) {
        runPopupStream(into: model, emptyMessage: L10n.text("No translation returned", "未返回译文"), autoSpeak: true,
                       retry: { [weak self, weak model] in
                           guard let self, let model else { return }
                           self.runTranslationStream(text: text, from: from, to: to, style: style,
                                                     phonetic: phonetic, into: model)
                       },
                       makeStream: { TranslationService.shared.stream(text: text, from: from, to: to, style: style,
                                                                      phonetic: phonetic) })
    }

    /// 共用的流式名词解释（快捷键 / 弹窗 Explain / 改解释语言复用）。
    private func runExplanationStream(text: String, language: Language, phonetic: Bool = false,
                                      into model: TranslationPopupModel) {
        let detail = AppSettings.explainDetail
        runPopupStream(into: model, emptyMessage: L10n.text("No explanation returned", "未返回解释"), autoSpeak: false,
                       retry: { [weak self, weak model] in
                           guard let self, let model else { return }
                           self.runExplanationStream(text: text, language: language, phonetic: phonetic, into: model)
                       },
                       makeStream: { [weak model] in
                           TranslationService.shared.explain(text: text, in: language, detail: detail,
                                                             phonetic: phonetic) { status in
                               model?.isSearching = status == .searching
                           }
                       })
    }

    // MARK: - 单词与音标

    /// 设置当前文本的单词/音标状态（阅读、解释入口调用）
    private func prepareReadText(_ text: String) {
        currentSingleWord = ReadText.isSingleWord(text)
        currentPhonetic = currentSingleWord ? Phonetics.lookup(text) : nil
    }

    /// 单词且词典没有：让模型首行输出音标（内置翻译模型不支持）
    private func wantsModelPhonetic(explain: Bool) -> Bool {
        guard currentSingleWord, currentPhonetic == nil else { return false }
        return explain || AppSettings.backend != .builtIn
    }

    // MARK: - 写·输入改写

    func handleRewrite(action: ShortcutAction = .smartReplace) {
        guard AppSettings.isEnabled else { return }
        guard AccessibilityPermission.isGranted else {
            AccessibilityPermission.request()
            return
        }
        guard !AppSettings.shouldSkipFrontmostApplication() else { return }
        rewriteTask?.cancel()
        rewriteRequestID &+= 1
        let requestID = rewriteRequestID
        rewriteTask = Task { @MainActor [self] in
            guard let cap = await SelectionCapture.captureForRewrite() else {
                guard isCurrentRewrite(requestID) else { return }
                presentCaptureFailure(L10n.text("Couldn’t read text to rewrite. Select text, or place the cursor in an editable text field, then try again.", "无法读取待改写的文本。请选中文字或将光标置于可编辑文本框中，然后重试。"))
                return
            }
            guard isCurrentRewrite(requestID) else { return }
            guard cap.text.count <= maximumInputCharacters else {
                presentCaptureFailure(L10n.text("The text is too long (\(cap.text.count) characters; maximum \(maximumInputCharacters)).", "文本过长（\(cap.text.count) 个字符，最多 \(maximumInputCharacters) 个）。"))
                return
            }
            let style = AppSettings.rewriteStyle
            let dir = targetOverride(for: action).map { (from: Language.detect(in: cap.text), to: $0) }
                ?? resolveDirection(text: cap.text, mode: AppSettings.rewriteDirection, isWrite: true)

            if AppSettings.rewritePreview {
                guard isCurrentRewrite(requestID) else { return }
                // 先预览：弹窗显示译文 + Replace 按钮（顶部可改目标语言）
                let anchor = PopupPositioner.anchorRect(element: cap.element, range: cap.selectedRange)
                SpeechService.shared.stop()
                let model = PopupController.shared.show(original: cap.text, target: dir.to, anchor: anchor, onReplace: nil)
                currentSingleWord = false  // 改写预览不做音标/分段
                currentPhonetic = nil
                model.onDismiss = { [weak self] in
                    self?.streamTask?.cancel()
                    self?.stopPopupSpeech()
                }
                model.onSpeak = { [weak self, weak model] in
                    guard let self, let model else { return }
                    self.speakPopupTranslation(model, toggle: true)
                }
                model.onReplace = { [weak self, weak model] in
                    guard let self, self.isCurrentRewrite(requestID),
                          let model, !model.replaceText.isEmpty else { return }
                    let text = model.replaceText
                    Task { @MainActor in
                        guard self.isCurrentRewrite(requestID) else { return }
                        PopupController.shared.close()
                        await TextReplacer.replace(with: text, selectAll: cap.isWholeField)
                    }
                }
                model.onRetarget = { [weak self, weak model] newTarget in
                    guard let self, let model else { return }
                    self.stopPopupSpeech()
                    model.targetLanguage = newTarget
                    self.runTranslationStream(text: cap.text, from: dir.from, to: newTarget, style: style, into: model)
                }
                runTranslationStream(text: cap.text, from: dir.from, to: dir.to, style: style, into: model)
            } else {
                // 直接替换
                do {
                    let translated = try await TranslationService.shared.translateFully(
                        text: cap.text, from: dir.from, to: dir.to, style: style)
                    guard isCurrentRewrite(requestID) else { return }
                    await TextReplacer.replace(with: translated, selectAll: cap.isWholeField)
                } catch {
                    guard isCurrentRewrite(requestID) else { return }
                    let anchor = PopupPositioner.anchorRect(element: cap.element, range: cap.selectedRange)
                    let model = PopupController.shared.show(original: cap.text, target: dir.to, anchor: anchor, onReplace: nil)
                    model.failTranslation((error as? TranslationError)?.errorDescription ?? error.localizedDescription)
                }
            }
        }
    }

    // MARK: - 名词解释

    /// 解释快捷键：取词 → 弹窗用解释模型流式解释（母语）
    func handleExplain() {
        guard AppSettings.isEnabled else { return }
        guard AccessibilityPermission.isGranted else {
            AccessibilityPermission.request()
            return
        }
        guard !AppSettings.shouldSkipFrontmostApplication() else { return }
        Task { @MainActor in
            guard let cap = await SelectionCapture.readSelection() else {
                presentCaptureFailure(L10n.text("Couldn’t read selected text. Select a word or phrase, then press the explain shortcut again.", "无法读取选中文字。请先选中词语或短语，再按一次解释快捷键。"))
                return
            }
            guard cap.text.count <= maximumInputCharacters else {
                presentCaptureFailure(L10n.text("The selection is too long (\(cap.text.count) characters; maximum \(maximumInputCharacters)).", "所选文字过长（\(cap.text.count) 个字符，最多 \(maximumInputCharacters) 个）。"))
                return
            }
            presentExplain(text: cap.text, element: cap.element, range: cap.range)
        }
    }

    /// 显示解释弹窗并流式填充（快捷键直接进入，无 Translation 返回按钮）。
    func presentExplain(text rawText: String, element: AXUIElement?, range: CFRange?) {
        let anchor = PopupPositioner.anchorRect(element: element, range: range)
        let text = ReadText.normalize(rawText)
        prepareReadText(text)
        SpeechService.shared.stop()
        let model = PopupController.shared.show(original: text, target: nativeLanguage, anchor: anchor, onReplace: nil)
        model.onDismiss = { [weak self] in
            self?.streamTask?.cancel()
            self?.stopPopupSpeech()
        }
        model.onSpeak = { [weak self, weak model] in
            guard let self, let model else { return }
            self.speakPopupTranslation(model, toggle: true)
        }
        configureExplanation(model, text: text, back: nil)
    }

    // MARK: - 朗读

    /// 朗读快捷键：正在读则停止，否则取词并朗读（不弹窗；失败才弹提示）
    func handleSpeak() {
        guard AppSettings.isEnabled else { return }
        if SpeechService.shared.isSpeaking {
            SpeechService.shared.stop()
            return
        }
        guard AccessibilityPermission.isGranted else {
            AccessibilityPermission.request()
            return
        }
        guard !AppSettings.shouldSkipFrontmostApplication() else { return }
        Task { @MainActor in
            guard let cap = await SelectionCapture.readSelection() else {
                presentCaptureFailure(L10n.text("Couldn’t read selected text. Select some text, then press the read-aloud shortcut again.", "无法读取选中文字。请先选中文字，再按一次朗读快捷键。"))
                return
            }
            guard cap.text.count <= maximumInputCharacters else {
                presentCaptureFailure(L10n.text("The selection is too long (\(cap.text.count) characters; maximum \(maximumInputCharacters)).", "所选文字过长（\(cap.text.count) 个字符，最多 \(maximumInputCharacters) 个）。"))
                return
            }
            do {
                try SpeechService.shared.speak(cap.text, language: Language.detect(in: cap.text), source: .shortcut)
            } catch {
                presentCaptureFailure(error.localizedDescription)
            }
        }
    }

    /// 弹窗 Listen（toggle=true，正在读则停止）/ 翻译完成自动朗读
    private func speakPopupTranslation(_ model: TranslationPopupModel, toggle: Bool) {
        if SpeechService.shared.isSpeaking(from: .popup) {
            if toggle { SpeechService.shared.stop() }
            return
        }
        model.notice = nil
        do {
            if currentSingleWord {
                // 单词：只读原词，方便跟读（词典命中即英语，否则检测，再否则外语设置）
                let word = model.original.trimmingCharacters(in: .whitespacesAndNewlines)
                let language = currentPhonetic != nil ? .english : (Language.detect(in: word) ?? foreignLanguage)
                try SpeechService.shared.speak(word, language: language, source: .popup)
            } else {
                try SpeechService.shared.speak(model.translation, language: model.targetLanguage, source: .popup)
            }
        } catch {
            model.notice = error.localizedDescription
        }
    }

    /// 弹窗关闭 / 改目标语言时只停弹窗发起的朗读，快捷键朗读不受影响
    private func stopPopupSpeech() {
        if SpeechService.shared.isSpeaking(from: .popup) { SpeechService.shared.stop() }
    }

    private func isCurrentRewrite(_ requestID: UInt64) -> Bool {
        requestID == rewriteRequestID && !Task.isCancelled
    }

    private func targetOverride(for action: ShortcutAction) -> Language? {
        switch action {
        case .nativePopup, .nativeReplace: return nativeLanguage
        case .foreignPopup, .foreignReplace: return foreignLanguage
        case .smartPopup, .smartReplace: return nil
        }
    }
}
