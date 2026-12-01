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
    @AppStorage(AppSettings.Keys.explainWebSearch) private var webSearchRaw = WebSearchProvider.off.rawValue
    @State private var tavilyKey = AppSettings.tavilyAPIKey
    @State private var bochaKey = AppSettings.bochaAPIKey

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
                SettingsNote(text: L10n.text("Concise: a term's meaning and background; for a passage, its key terms, what it means and its impact. Detailed: goes deeper — history, related concepts, short- and long-term impact.", "简洁：术语的含义与背景；段落的关键术语、内容解读与影响。详细：更深入——来历、相关概念、短期与长期影响。"))
            } header: {
                SettingsSectionHeader(symbol: "text.alignleft", color: .blue, title: L10n.text("Explanation detail", "解释详略"))
            }

            Section {
                Picker(L10n.text("Search service", "搜索服务"), selection: $webSearchRaw) {
                    ForEach(WebSearchProvider.allCases) { provider in
                        Text(provider.displayName).tag(provider.rawValue)
                    }
                }
                .pickerStyle(.segmented)
                if let provider = WebSearchProvider(rawValue: webSearchRaw), let page = provider.apiKeyPage {
                    Link(provider == .tavily ? L10n.text("Get a Tavily API key ↗", "获取 Tavily API 密钥 ↗")
                                             : L10n.text("Get a Bocha API key ↗", "获取博查 API 密钥 ↗"),
                         destination: page)
                }
                if webSearchRaw == WebSearchProvider.tavily.rawValue {
                    SecureField(L10n.text("Tavily API Key", "Tavily API 密钥"), text: $tavilyKey)
                        .textFieldStyle(.roundedBorder)
                        .onChange(of: tavilyKey) { _, value in
                            AppSettings.tavilyAPIKey = value.trimmingCharacters(in: .whitespacesAndNewlines)
                        }
                } else if webSearchRaw == WebSearchProvider.bocha.rawValue {
                    SecureField(L10n.text("Bocha API Key", "博查 API 密钥"), text: $bochaKey)
                        .textFieldStyle(.roundedBorder)
                        .onChange(of: bochaKey) { _, value in
                            AppSettings.bochaAPIKey = value.trimmingCharacters(in: .whitespacesAndNewlines)
                        }
                }
                if webSearchRaw == WebSearchProvider.off.rawValue {
                    SettingsNote(text: L10n.text("Explanations use only the model's own knowledge, which may be out of date.", "解释只依赖模型自身知识，可能不是最新的。"))
                } else {
                    SettingsNote(text: L10n.text("Before each explanation, the selected text is sent to this search service; the results and the text then go to the explanation model.", "每次解释前，选中的文本会发送给该搜索服务，搜索结果与原文再交给解释模型。"),
                                 symbol: "exclamationmark.shield.fill", tint: .orange)
                }
            } header: {
                SettingsSectionHeader(symbol: "globe", color: .teal, title: L10n.text("Web search", "联网搜索"),
                                      subtitle: L10n.text("Up-to-date facts for explanations", "让解释用上最新信息"))
            }
        }
        .settingsPage(L10n.text("Explain", "解释"))
    }
}
