//
//  BehaviorSettingsView.swift
//  TypeTide
//
//  触发、改写与朗读行为设置。
//

import SwiftUI
import AppKit

struct BehaviorSettingsView: View {
    @AppStorage(AppSettings.Keys.backend) private var backendRaw = TranslationBackend.builtIn.rawValue
    @AppStorage(AppSettings.Keys.selectionTrigger) private var selectionRaw = SelectionTrigger.none.rawValue
    @AppStorage(AppSettings.Keys.rewritePreview) private var rewritePreview = false
    @AppStorage(AppSettings.Keys.rewriteStyle) private var rewriteStyleRaw = RewriteStyle.faithful.rawValue
    @AppStorage(AppSettings.Keys.readStyle) private var readStyleRaw = RewriteStyle.readable.rawValue
    @AppStorage(AppSettings.Keys.speechRate) private var speechRate = 1.0
    @AppStorage(AppSettings.Keys.autoSpeakTranslation) private var autoSpeak = false
    @AppStorage(AppSettings.Keys.popupDismiss) private var popupDismissRaw = PopupDismiss.clickOutside.rawValue
    @AppStorage(AppSettings.Keys.popupMaxWidth) private var popupMaxWidth = Double(PopupSizeLimits.defaultMaxWidth)
    @AppStorage(AppSettings.Keys.popupMaxHeight) private var popupMaxHeight = Double(PopupSizeLimits.defaultMaxHeight)
    @State private var voiceChoices = AppSettings.speechVoices
    @State private var speechError: String?
    @State private var voiceListID = 0

    var body: some View {
        Form {
            Section {
                Picker(L10n.text("After selecting text", "选中文字后"), selection: $selectionRaw) {
                    ForEach(SelectionTrigger.allCases) { t in
                        Text(t.displayName).tag(t.rawValue)
                    }
                }
                .onChange(of: selectionRaw) { _, _ in
                    TriggerController.shared.applyEnabledState()
                }
                SettingsNote(text: L10n.text("“Show floating icon” pops a small button next to your selection; “Auto-translate” shows the translation immediately. The shortcut always works regardless.", "“显示悬浮图标”会在选区旁显示小按钮；“自动翻译”会立即显示译文。快捷键始终可用。"))

                Picker(L10n.text("Read style", "阅读翻译风格"), selection: $readStyleRaw) {
                    ForEach(RewriteStyle.readChoices) { s in
                        Text(s.displayName).tag(s.rawValue)
                    }
                }
                SettingsNote(text: L10n.text("Readable asks for natural wording and splits long paragraphs; single words also show their pronunciation.", "“易读”会要求地道表达并对长段落分段；单个单词还会显示音标。"))

            } header: {
                SettingsSectionHeader(symbol: "text.viewfinder", color: .blue,
                                      title: L10n.text("Selection translation", "划词翻译"), subtitle: L10n.text("Choose what happens after selecting text", "选择选中文字后的操作"))
            }

            Section {
                Toggle(isOn: $rewritePreview) {
                    SettingsLabel(symbol: "eye.fill", color: .teal, title: L10n.text("Preview before replacing", "替换前预览"))
                }
                SettingsNote(text: rewritePreview
                             ? L10n.text("Rewrite shows the result in a popup; click Replace to apply.", "改写结果会显示在弹窗中，点击“替换”后应用。")
                             : L10n.text("Rewrite replaces the text in place immediately (undo with ⌘Z).", "改写会立即替换原文，可按 ⌘Z 撤销。"))

                Picker(L10n.text("Style", "风格"), selection: $rewriteStyleRaw) {
                    ForEach(RewriteStyle.rewriteChoices) { s in
                        Text(s.displayName).tag(s.rawValue)
                    }
                }
                if backendRaw == TranslationBackend.builtIn.rawValue {
                    SettingsNote(text: L10n.text("The built-in model supports Faithful translation only. Select Faithful here, or choose Ollama/API in Backend for other styles.", "内置模型仅支持忠实翻译。请选择“忠实”，或在“后端”中选择 Ollama/API 使用其他风格。"), tint: .orange)
                }
            } header: {
                SettingsSectionHeader(symbol: "pencil.and.outline", color: .purple,
                                      title: L10n.text("Rewrite & replace", "改写并替换"), subtitle: L10n.text("Control preview and writing style", "设置预览及写作风格"))
            }

            Section {
                Picker(L10n.text("Speed", "语速"), selection: $speechRate) {
                    ForEach(SpeechVoiceSelector.rates, id: \.self) { rate in
                        Text(rate.formatted() + "×").tag(rate)
                    }
                }
                voicePicker(title: L10n.text("Native voice", "母语音色"), language: LanguageConfig.sourceLanguage)
                voicePicker(title: L10n.text("Foreign voice", "外语音色"), language: LanguageConfig.targetLanguage)
                Toggle(isOn: $autoSpeak) {
                    SettingsLabel(symbol: "play.circle.fill", color: .orange,
                                  title: L10n.text("Read the translation aloud when it finishes", "翻译完成后自动朗读"))
                }
                if let speechError {
                    SettingsNote(text: speechError, symbol: "exclamationmark.triangle.fill", tint: .orange)
                }
                SettingsNote(text: L10n.text("Uses macOS system voices offline — text never leaves this Mac. Download Enhanced or Premium voices in System Settings → Accessibility → Spoken Content.", "离线使用 macOS 系统语音，文本不会离开本机。可在“系统设置 → 辅助功能 → 朗读内容”中下载增强或优质音色。"))
                Button(L10n.text("Open Spoken Content Settings", "打开朗读内容设置")) {
                    if let url = URL(string: "x-apple.systempreferences:com.apple.Accessibility-Settings.extension") {
                        NSWorkspace.shared.open(url)
                    }
                }
            } header: {
                SettingsSectionHeader(symbol: "speaker.wave.2.fill", color: .orange,
                                      title: L10n.text("Read aloud", "朗读"), subtitle: L10n.text("System voices · offline", "系统语音 · 离线"))
            }

            Section {
                Picker(L10n.text("Close popup", "关闭弹窗"), selection: $popupDismissRaw) {
                    ForEach(PopupDismiss.allCases) { mode in
                        Text(mode.displayName).tag(mode.rawValue)
                    }
                }
                SettingsNote(text: L10n.text("Keep open: the next translation reuses the open popup.", "常驻时，新的翻译会复用当前弹窗。"))
                HStack {
                    Text(L10n.text("Size", "尺寸"))
                    Spacer()
                    TextField("", value: sizeBinding($popupMaxWidth, minimum: PopupSizeLimits.minWidth),
                              format: .number, prompt: Text(L10n.text("Auto", "自动")))
                        .frame(width: 70)
                        .multilineTextAlignment(.trailing)
                    Text("×")
                    TextField("", value: sizeBinding($popupMaxHeight, minimum: PopupSizeLimits.minHeight),
                              format: .number, prompt: Text(L10n.text("No limit", "不限")))
                        .frame(width: 70)
                        .multilineTextAlignment(.trailing)
                    Text(L10n.text("pt", "点"))
                        .foregroundStyle(.secondary)
                }
                SettingsNote(text: L10n.text("Width is fixed; height grows with the text up to the limit, then scrolls. Leave empty for automatic: default width, no height limit. Dragging the popup's edges updates these values.",
                                             "宽度固定；高度随内容增长，到上限后滚动。留空为自动：默认宽度，高度不限。拖动弹窗边缘会同步更新这两个值。"))
            } header: {
                SettingsSectionHeader(symbol: "macwindow", color: .indigo,
                                      title: L10n.text("Popup", "弹窗"), subtitle: L10n.text("Size and how it closes", "尺寸与关闭方式"))
            }
        }
        .settingsPage(L10n.text("Behavior", "行为"))
        .onAppear {
            AppSettings.migrateLegacyPopupSize()
            // 用户可能刚下载了新语音：重新枚举并刷新下拉框
            SpeechService.shared.refreshVoices()
            voiceListID += 1
        }
    }

    /// 输入的宽/高：留空或非正数存 0（自动 / 不限），其余夹进 [最小, limitMax]
    static func clampLimit(_ value: Double?, minimum: CGFloat) -> Double {
        guard let value, let size = PopupSizeLimits.sanitize(value, minimum: minimum) else { return 0 }
        return Double(size)
    }

    /// 存储里 0 = 自动；输入框里显示为空
    private func sizeBinding(_ stored: Binding<Double>, minimum: CGFloat) -> Binding<Double?> {
        Binding(get: { stored.wrappedValue > 0 ? stored.wrappedValue : nil },
                set: { stored.wrappedValue = Self.clampLimit($0, minimum: minimum) })
    }

    private func voicePicker(title: String, language: Language) -> some View {
        let voices = SpeechService.shared.voices(for: language)
        let selection = Binding<String>(
            get: { voiceChoices[language.rawValue] ?? "" },
            set: { id in
                voiceChoices[language.rawValue] = id.isEmpty ? nil : id
                AppSettings.speechVoices = voiceChoices
            }
        )
        return HStack {
            Picker("\(title) · \(language.shortName)", selection: selection) {
                Text(voices.isEmpty ? L10n.text("No voice installed", "未安装语音") : L10n.text("Automatic", "自动")).tag("")
                ForEach(voices) { voice in
                    Text("\(voice.name) (\(voice.locale))").tag(voice.id)
                }
            }
            Button(L10n.text("Preview", "试听")) { preview(language) }
        }
        .id(voiceListID)
    }

    private func preview(_ language: Language) {
        speechError = nil
        do {
            try SpeechService.shared.speak(SpeechVoiceSelector.sampleText(for: language),
                                           language: language, source: .preview)
        } catch {
            speechError = error.localizedDescription
        }
    }
}
