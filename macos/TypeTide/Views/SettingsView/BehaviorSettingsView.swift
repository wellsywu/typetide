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
    @State private var voiceChoices = AppSettings.speechVoices
    @State private var speechError: String?
    @State private var voiceListID = 0

    var body: some View {
        Form {
            Section {
                Picker("After selecting text", selection: $selectionRaw) {
                    ForEach(SelectionTrigger.allCases) { t in
                        Text(t.displayName).tag(t.rawValue)
                    }
                }
                .onChange(of: selectionRaw) { _, _ in
                    TriggerController.shared.applyEnabledState()
                }
                SettingsNote(text: "“Show floating icon” pops a small button next to your selection; “Auto-translate” shows the translation immediately. The shortcut always works regardless.")

            } header: {
                SettingsSectionHeader(symbol: "text.viewfinder", color: .blue,
                                      title: "Selection translation", subtitle: "Choose what happens after selecting text")
            }

            Section {
                Toggle(isOn: $rewritePreview) {
                    SettingsLabel(symbol: "eye.fill", color: .teal, title: "Preview before replacing")
                }
                SettingsNote(text: rewritePreview
                             ? "Rewrite shows the result in a popup; click Replace to apply."
                             : "Rewrite replaces the text in place immediately (undo with ⌘Z).")

                Picker("Style", selection: $rewriteStyleRaw) {
                    ForEach(RewriteStyle.allCases) { s in
                        Text(s.displayName).tag(s.rawValue)
                    }
                }
                if backendRaw == TranslationBackend.builtIn.rawValue {
                    SettingsNote(text: "The built-in model supports Faithful translation only. Select Faithful here, or choose Ollama/API in Backend for other styles.", tint: .orange)
                }
            } header: {
                SettingsSectionHeader(symbol: "pencil.and.outline", color: .purple,
                                      title: "Rewrite & replace", subtitle: "Control preview and writing style")
            }

            Section {
                Picker("Speed", selection: $speechRate) {
                    ForEach(SpeechVoiceSelector.rates, id: \.self) { rate in
                        Text(rate.formatted() + "×").tag(rate)
                    }
                }
                voicePicker(title: "Native voice", language: LanguageConfig.sourceLanguage)
                voicePicker(title: "Foreign voice", language: LanguageConfig.targetLanguage)
                Toggle(isOn: $autoSpeak) {
                    SettingsLabel(symbol: "play.circle.fill", color: .orange,
                                  title: "Read the translation aloud when it finishes")
                }
                if let speechError {
                    SettingsNote(text: speechError, symbol: "exclamationmark.triangle.fill", tint: .orange)
                }
                SettingsNote(text: "Uses macOS system voices offline — text never leaves this Mac. Download Enhanced or Premium voices in System Settings → Accessibility → Spoken Content.")
                Button("Open Spoken Content Settings") {
                    if let url = URL(string: "x-apple.systempreferences:com.apple.Accessibility-Settings.extension") {
                        NSWorkspace.shared.open(url)
                    }
                }
            } header: {
                SettingsSectionHeader(symbol: "speaker.wave.2.fill", color: .orange,
                                      title: "Read aloud", subtitle: "System voices · offline")
            }
        }
        .settingsPage("Behavior")
        .onAppear {
            // 用户可能刚下载了新语音：重新枚举并刷新下拉框
            SpeechService.shared.refreshVoices()
            voiceListID += 1
        }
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
                Text(voices.isEmpty ? "No voice installed" : "Automatic").tag("")
                ForEach(voices) { voice in
                    Text("\(voice.name) (\(voice.locale))").tag(voice.id)
                }
            }
            Button("Preview") { preview(language) }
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
