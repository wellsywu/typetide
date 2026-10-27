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
    @AppStorage(AppSettings.Keys.speechRate) private var speechRate = 1.0
    @AppStorage(AppSettings.Keys.autoSpeakTranslation) private var autoSpeak = false
    @AppStorage(AppSettings.Keys.popupDismiss) private var popupDismissRaw = PopupDismiss.clickOutside.rawValue
    @AppStorage(AppSettings.Keys.popupMaxWidth) private var popupMaxWidth = Double(PopupSizeLimits.defaultMaxWidth)
    @AppStorage(AppSettings.Keys.popupMaxHeight) private var popupMaxHeight = Double(PopupSizeLimits.defaultMaxHeight)
    @State private var popupSizeReset = false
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
                    ForEach(RewriteStyle.allCases) { s in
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
                    Text(L10n.text("Max size", "最大尺寸"))
                    Spacer()
                    TextField("", value: $popupMaxWidth, format: .number)
                        .frame(width: 70)
                        .multilineTextAlignment(.trailing)
                        .onChange(of: popupMaxWidth) { _, value in
                            let fixed = Self.clampLimit(value, minimum: PopupSizeLimits.minWidth,
                                                        fallback: PopupSizeLimits.defaultMaxWidth)
                            if fixed != value { popupMaxWidth = fixed }
                        }
                    Text("×")
                    TextField("", value: $popupMaxHeight, format: .number)
                        .frame(width: 70)
                        .multilineTextAlignment(.trailing)
                        .onChange(of: popupMaxHeight) { _, value in
                            let fixed = Self.clampLimit(value, minimum: PopupSizeLimits.minHeight,
                                                        fallback: PopupSizeLimits.defaultMaxHeight)
                            if fixed != value { popupMaxHeight = fixed }
                        }
                    Text(L10n.text("pt", "点"))
                        .foregroundStyle(.secondary)
                }
                Button(L10n.text("Reset to auto size", "恢复自动大小")) {
                    AppSettings.popupManualSize = nil
                    popupSizeReset = true
                }
                SettingsNote(text: popupSizeReset
                             ? L10n.text("The next popup sizes itself to its content again.", "下一个弹窗将重新按内容自动调整大小。")
                             : L10n.text("Grows with the text up to this size. Drag the left, right or bottom edge to set your own size; it's remembered.",
                                         "弹窗随内容变大，不超过此尺寸；拖动左、右、下边缘可自定义大小，并会记住。"))
            } header: {
                SettingsSectionHeader(symbol: "macwindow", color: .indigo,
                                      title: L10n.text("Popup", "弹窗"), subtitle: L10n.text("Size and how it closes", "尺寸与关闭方式"))
            }
        }
        .settingsPage(L10n.text("Behavior", "行为"))
        .onAppear {
            // 用户可能刚下载了新语音：重新枚举并刷新下拉框
            SpeechService.shared.refreshVoices()
            voiceListID += 1
        }
    }

    /// 输入的最大宽/高：非正数回落默认值，其余夹进 [最小, 1200]
    static func clampLimit(_ value: Double, minimum: CGFloat, fallback: CGFloat) -> Double {
        guard value > 0 else { return Double(fallback) }
        return min(max(value, Double(minimum)), Double(PopupSizeLimits.limitMax))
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
