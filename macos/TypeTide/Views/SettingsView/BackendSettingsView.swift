//
//  BackendSettingsView.swift
//  TypeTide
//
//  翻译后端设置：本地 Ollama / OpenAI 兼容。
//

import SwiftUI

struct BackendSettingsView: View {
    @AppStorage(AppSettings.Keys.backend) private var backendRaw = TranslationBackend.builtIn.rawValue
    @AppStorage(AppSettings.Keys.openAIBaseURL) private var openAIBaseURL = "https://api.openai.com/v1"
    @State private var openAIKey = AppSettings.openAIKey
    @AppStorage(AppSettings.Keys.openAIModel) private var openAIModel = "gpt-4o-mini"
    @AppStorage(AppSettings.Keys.ollamaModel) private var ollamaModel = "qwen2.5:3b"
    @State private var installedModels: [String] = []
    @State private var isLoadingModels = false
    @State private var ollamaError: String?
    @State private var isTestingBackend = false
    @State private var healthResult: BackendHealthResult?

    private var modelRecommendation: OllamaModelResolver.ModelRecommendation? {
        OllamaModelResolver.recommendation(from: installedModels)
    }

    var body: some View {
        Form {
            Section {
                Picker(L10n.text("Translation backend", "翻译后端"), selection: $backendRaw) {
                    ForEach(TranslationBackend.allCases) { backend in
                        Text(backend.displayName).tag(backend.rawValue)
                    }
                }
                .pickerStyle(.segmented)
            } header: {
                SettingsSectionHeader(symbol: "server.rack", color: .teal,
                                      title: L10n.text("Backend", "后端"), subtitle: L10n.text("Where translations are generated", "译文的生成位置"))
            }

            if backendRaw == TranslationBackend.openai.rawValue {
                Section {
                    TextField(L10n.text("Base URL", "基础地址"), text: $openAIBaseURL)
                        .textFieldStyle(.roundedBorder)
                    SecureField(L10n.text("API Key", "API 密钥"), text: $openAIKey)
                        .textFieldStyle(.roundedBorder)
                        .onChange(of: openAIKey) { _, value in AppSettings.openAIKey = value }
                    TextField(L10n.text("Model", "模型"), text: $openAIModel)
                        .textFieldStyle(.roundedBorder)
                    SettingsNote(text: L10n.text("Works with any OpenAI-compatible /chat/completions endpoint (official API, proxies, local servers).", "支持任何兼容 OpenAI 的 /chat/completions 接口，包括官方 API、代理和本地服务。"))
                    SettingsNote(
                        text: L10n.text("When you trigger a translation or rewrite, the selected text is sent to this endpoint. Avoid cloud backends for passwords, private messages, or other sensitive text.", "触发翻译或改写时，所选文字会发送到此地址。密码、私人消息等敏感文本请勿使用云端后端。"),
                        symbol: "exclamationmark.shield.fill",
                        tint: .orange
                    )
                } header: {
                    SettingsSectionHeader(symbol: "cloud.fill", color: .indigo, title: L10n.text("OpenAI-compatible", "兼容 OpenAI"))
                }
            } else if backendRaw == TranslationBackend.builtIn.rawValue {
                Section { BuiltInModelSettingsView() } header: {
                    SettingsSectionHeader(symbol: "cpu", color: .green, title: L10n.text("Built-in translation", "内置翻译"), subtitle: L10n.text("Runs privately on this Mac", "在本机运行，保护隐私"))
                }
            } else {
                Section {
                    HStack {
                        LabeledContent(L10n.text("Service", "服务地址"), value: "\(OllamaConfig.host):\(OllamaConfig.port)")
                        Circle()
                            .fill(ollamaError == nil && !installedModels.isEmpty ? Color.green : Color.orange)
                            .frame(width: 8, height: 8)
                            .accessibilityLabel(ollamaError == nil ? L10n.text("Connected", "已连接") : L10n.text("Unavailable", "不可用"))
                    }

                    if isLoadingModels {
                        HStack(spacing: 8) {
                            ProgressView().controlSize(.small)
                            Text(L10n.text("Checking Ollama…", "正在检查 Ollama…")).foregroundStyle(.secondary)
                        }
                    } else if installedModels.isEmpty {
                        SettingsNote(
                            text: ollamaError ?? L10n.text("No generation models are installed. Install one with `ollama pull qwen2.5:7b`.", "尚未安装生成模型，请运行 `ollama pull qwen2.5:7b` 安装。"),
                            symbol: "exclamationmark.triangle.fill",
                            tint: .orange
                        )
                    } else {
                        Picker(L10n.text("Translation model", "翻译模型"), selection: $ollamaModel) {
                            ForEach(installedModels, id: \.self) { model in
                                Text(model == modelRecommendation?.model ? L10n.text("\(model) · Recommended", "\(model) · 推荐") : model)
                                    .tag(model)
                            }
                        }
                        .pickerStyle(.menu)
                        if let recommendation = modelRecommendation {
                            SettingsNote(
                                text: L10n.text("Recommended for this Mac: \(recommendation.model) (comfortable target up to about \(formatBillions(recommendation.maximumParameterBillions))B parameters).", "本机推荐：\(recommendation.model)（建议参数量不超过约 \(formatBillions(recommendation.maximumParameterBillions))B）。"),
                                symbol: "memorychip.fill",
                                tint: .blue
                            )
                        }
                    }

                    HStack {
                        SettingsNote(text: L10n.text("Embedding-only models are hidden because they cannot translate text.", "已隐藏仅用于嵌入的模型，因为它们无法翻译文本。"))
                        Spacer()
                        Button {
                            Task { await refreshModels() }
                        } label: {
                            Label(L10n.text("Refresh", "刷新"), systemImage: "arrow.clockwise")
                        }
                        .controlSize(.small)
                        .disabled(isLoadingModels)
                    }
                    SettingsNote(
                        text: L10n.text("Ollama processes selected text on this Mac. TypeTide does not send it to a TypeTide service.", "Ollama 在本机处理所选文字，TypeTide 不会将其发送到 TypeTide 服务。"),
                        symbol: "hand.raised.fill",
                        tint: .green
                    )
                } header: {
                    SettingsSectionHeader(symbol: "desktopcomputer", color: .green,
                                          title: "Ollama", subtitle: L10n.text("Local and private", "本地运行，保护隐私"))
                }
            }

            Section {
                HStack {
                    Button {
                        Task { await testBackend() }
                    } label: {
                        if isTestingBackend {
                            Label(L10n.text("Testing…", "正在测试…"), systemImage: "hourglass")
                        } else {
                            Label(L10n.text("Test Connection", "测试连接"), systemImage: "stethoscope")
                        }
                    }
                    .disabled(isTestingBackend)
                    Spacer()
                    if let result = healthResult {
                        StatusPill(text: result.isSuccess ? L10n.text("Ready", "已就绪") : L10n.text("Needs attention", "需要处理"),
                                   style: result.isSuccess ? .success : .warning)
                    }
                }
                if let result = healthResult {
                    SettingsNote(
                        text: healthDescription(result),
                        symbol: result.isSuccess ? "bolt.fill" : "wrench.and.screwdriver.fill",
                        tint: result.isSuccess ? .green : .orange
                    )
                }
            } header: {
                SettingsSectionHeader(symbol: "stethoscope", color: .blue,
                                      title: L10n.text("Connection Test", "连接测试"), subtitle: L10n.text("Uses fixed synthetic text, never your clipboard", "使用固定测试文本，不读取剪贴板"))
            }
        }
        .settingsPage(L10n.text("Backend", "后端"))
        .task(id: backendRaw) {
            healthResult = nil
            if backendRaw == TranslationBackend.ollama.rawValue {
                await refreshModels()
            }
        }
    }

    @MainActor
    private func testBackend() async {
        isTestingBackend = true
        defer { isTestingBackend = false }
        healthResult = await BackendHealthChecker.check()
    }

    private func healthDescription(_ result: BackendHealthResult) -> String {
        guard result.isSuccess else { return result.message }
        let first = result.firstTokenMilliseconds.map { L10n.text("first token \($0) ms, ", "首个词元 \($0) 毫秒，") } ?? ""
        return L10n.text("\(result.message) \(first)total \(result.totalMilliseconds) ms.", "\(result.message) \(first)总耗时 \(result.totalMilliseconds) 毫秒。")
    }

    private func formatBillions(_ value: Double) -> String {
        String(Int(value))
    }

    @MainActor
    private func refreshModels() async {
        isLoadingModels = true
        ollamaError = nil
        defer { isLoadingModels = false }

        let allModels = await OllamaModelResolver.installedModels()
        installedModels = allModels.filter { model in
            let name = model.lowercased()
            return !name.contains("embed") && !name.contains("bge") && !name.contains("minilm")
        }

        guard !installedModels.isEmpty else {
            ollamaError = allModels.isEmpty
                ? L10n.text("Ollama is not responding. Start Ollama, then refresh.", "Ollama 没有响应，请启动 Ollama 后刷新。")
                : L10n.text("Only embedding models are installed. Install a generation model to translate.", "目前仅安装了嵌入模型，请安装生成模型以进行翻译。")
            return
        }

        if !installedModels.contains(ollamaModel), let first = installedModels.first {
            ollamaModel = first
        }
    }
}
