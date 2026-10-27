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
                Picker(L10n.text("Explanation model", "解释模型"), selection: $backendRaw) {
                    ForEach(ExplainBackend.allCases) { backend in
                        Text(backend.displayName).tag(backend.rawValue)
                    }
                }
                .pickerStyle(.segmented)
                if backendRaw == ExplainBackend.follow.rawValue {
                    if translationBackendRaw == TranslationBackend.builtIn.rawValue {
                        SettingsNote(text: L10n.text("The built-in model can only translate. Choose Ollama or an OpenAI-compatible API to explain terms.", "内置模型仅支持翻译。解释词语请选择 Ollama 或兼容 OpenAI 的 API。"),
                                     symbol: "exclamationmark.triangle.fill", tint: .orange)
                    } else {
                        SettingsNote(text: L10n.text("Uses the same backend and model as translation.", "使用与翻译相同的后端和模型。"))
                        if translationBackendRaw == TranslationBackend.openai.rawValue {
                            SettingsNote(text: L10n.text("Text you explain is sent to the translation API endpoint. Avoid cloud backends for sensitive text.", "需要解释的文字会发送到翻译 API 地址，敏感文本请勿使用云端后端。"),
                                         symbol: "exclamationmark.shield.fill", tint: .orange)
                        }
                    }
                }
            } header: {
                SettingsSectionHeader(symbol: "book.fill", color: .orange,
                                      title: L10n.text("Explanation model", "解释模型"), subtitle: L10n.text("Separate from the translation backend", "可独立于翻译后端配置"))
            }

            if backendRaw == ExplainBackend.ollama.rawValue {
                Section {
                    TextField(L10n.text("Ollama model", "Ollama 模型"), text: $ollamaModel, prompt: Text(AppSettings.ollamaModel))
                        .textFieldStyle(.roundedBorder)
                    SettingsNote(text: L10n.text("Leave empty to use the translation model. Larger instruction models (e.g. qwen2.5:7b) explain better than small ones.", "留空则使用翻译模型。较大的指令模型（如 qwen2.5:7b）通常比小模型解释得更好。"))
                    SettingsNote(text: L10n.text("Ollama processes selected text on this Mac. TypeTide does not send it to a TypeTide service.", "Ollama 在本机处理所选文字，TypeTide 不会将其发送到 TypeTide 服务。"),
                                 symbol: "hand.raised.fill", tint: .green)
                } header: {
                    SettingsSectionHeader(symbol: "desktopcomputer", color: .green, title: "Ollama", subtitle: L10n.text("Local and private", "本地运行，保护隐私"))
                }
            } else if backendRaw == ExplainBackend.openai.rawValue {
                Section {
                    TextField(L10n.text("Base URL", "基础地址"), text: $openAIBaseURL, prompt: Text(AppSettings.openAIBaseURL))
                        .textFieldStyle(.roundedBorder)
                    SecureField(L10n.text("API Key", "API 密钥"), text: $openAIKey)
                        .textFieldStyle(.roundedBorder)
                        .onChange(of: openAIKey) { _, value in AppSettings.explainOpenAIKey = value }
                    TextField(L10n.text("Model", "模型"), text: $openAIModel, prompt: Text(AppSettings.openAIModel))
                        .textFieldStyle(.roundedBorder)
                    SettingsNote(text: L10n.text("Empty fields reuse the translation API settings. The translation API key is reused only when the base URL is the same.", "留空的字段沿用翻译 API 设置。仅当基础地址相同时，才会复用翻译 API 密钥。"))
                    SettingsNote(text: L10n.text("Text you explain is sent to this endpoint. Avoid cloud backends for sensitive text.", "需要解释的文字会发送到此地址，敏感文本请勿使用云端后端。"),
                                 symbol: "exclamationmark.shield.fill", tint: .orange)
                } header: {
                    SettingsSectionHeader(symbol: "cloud.fill", color: .indigo, title: L10n.text("OpenAI-compatible", "兼容 OpenAI"))
                }
            }

            Section {
                Picker(L10n.text("Detail", "详略"), selection: $detailRaw) {
                    ForEach(ExplainDetail.allCases) { detail in
                        Text(detail.displayName).tag(detail.rawValue)
                    }
                }
                .pickerStyle(.segmented)
                SettingsNote(text: L10n.text("Concise: definition, meaning in context, one example. Detailed: adds word origin, related terms and more examples.", "简洁：定义、上下文含义及一个例句。详细：增加词源、相关词语及更多例句。"))
            } header: {
                SettingsSectionHeader(symbol: "text.alignleft", color: .blue, title: L10n.text("Explanation detail", "解释详略"))
            }
        }
        .settingsPage(L10n.text("Explain", "解释"))
    }
}
