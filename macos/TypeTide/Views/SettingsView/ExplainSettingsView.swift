//
//  ExplainSettingsView.swift
//  TypeTide
//
//  名词解释设置：解释模型（可与翻译后端不同）+ 详略。
//

import SwiftUI

struct ExplainSettingsView: View {
    @AppStorage(AppSettings.Keys.explainBackend) private var backendRaw = ExplainBackend.follow.rawValue
    @AppStorage(AppSettings.Keys.explainDetail) private var detailRaw = ExplainDetail.concise.rawValue
    @AppStorage(AppSettings.Keys.explainOllamaModel) private var ollamaModel = ""
    @AppStorage(AppSettings.Keys.explainOpenAIBaseURL) private var openAIBaseURL = ""
    @AppStorage(AppSettings.Keys.explainOpenAIModel) private var openAIModel = ""
    @AppStorage(AppSettings.Keys.backend) private var translationBackendRaw = TranslationBackend.builtIn.rawValue
    @State private var openAIKey = AppSettings.explainOpenAIKey

    var body: some View {
        Form {
            Section {
                Picker("Explanation model", selection: $backendRaw) {
                    ForEach(ExplainBackend.allCases) { backend in
                        Text(backend.displayName).tag(backend.rawValue)
                    }
                }
                .pickerStyle(.segmented)
                if backendRaw == ExplainBackend.follow.rawValue {
                    if translationBackendRaw == TranslationBackend.builtIn.rawValue {
                        SettingsNote(text: "The built-in model can only translate. Choose Ollama or an OpenAI-compatible API to explain terms.",
                                     symbol: "exclamationmark.triangle.fill", tint: .orange)
                    } else {
                        SettingsNote(text: "Uses the same backend and model as translation.")
                        if translationBackendRaw == TranslationBackend.openai.rawValue {
                            SettingsNote(text: "Text you explain is sent to the translation API endpoint. Avoid cloud backends for sensitive text.",
                                         symbol: "exclamationmark.shield.fill", tint: .orange)
                        }
                    }
                }
            } header: {
                SettingsSectionHeader(symbol: "book.fill", color: .orange,
                                      title: "Explanation model", subtitle: "Separate from the translation backend")
            }

            if backendRaw == ExplainBackend.ollama.rawValue {
                Section {
                    TextField("Ollama model", text: $ollamaModel, prompt: Text(AppSettings.ollamaModel))
                        .textFieldStyle(.roundedBorder)
                    SettingsNote(text: "Leave empty to use the translation model. Larger instruction models (e.g. qwen2.5:7b) explain better than small ones.")
                    SettingsNote(text: "Ollama processes selected text on this Mac. TypeTide does not send it to a TypeTide service.",
                                 symbol: "hand.raised.fill", tint: .green)
                } header: {
                    SettingsSectionHeader(symbol: "desktopcomputer", color: .green, title: "Ollama", subtitle: "Local and private")
                }
            } else if backendRaw == ExplainBackend.openai.rawValue {
                Section {
                    TextField("Base URL", text: $openAIBaseURL, prompt: Text(AppSettings.openAIBaseURL))
                        .textFieldStyle(.roundedBorder)
                    SecureField("API Key", text: $openAIKey)
                        .textFieldStyle(.roundedBorder)
                        .onChange(of: openAIKey) { _, value in AppSettings.explainOpenAIKey = value }
                    TextField("Model", text: $openAIModel, prompt: Text(AppSettings.openAIModel))
                        .textFieldStyle(.roundedBorder)
                    SettingsNote(text: "Empty fields reuse the translation API settings. The translation API key is reused only when the base URL is the same.")
                    SettingsNote(text: "Text you explain is sent to this endpoint. Avoid cloud backends for sensitive text.",
                                 symbol: "exclamationmark.shield.fill", tint: .orange)
                } header: {
                    SettingsSectionHeader(symbol: "cloud.fill", color: .indigo, title: "OpenAI-compatible")
                }
            }

            Section {
                Picker("Detail", selection: $detailRaw) {
                    ForEach(ExplainDetail.allCases) { detail in
                        Text(detail.displayName).tag(detail.rawValue)
                    }
                }
                .pickerStyle(.segmented)
                SettingsNote(text: "Concise: definition, meaning in context, one example. Detailed: adds word origin, related terms and more examples.")
            } header: {
                SettingsSectionHeader(symbol: "text.alignleft", color: .blue, title: "Explanation detail")
            }
        }
        .settingsPage("Explain")
    }
}
