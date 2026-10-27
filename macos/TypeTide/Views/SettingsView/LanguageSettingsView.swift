//
//  LanguageSettingsView.swift
//  TypeTide
//
//  Created by eevv on 10/10/25.
//


import SwiftUI

struct LanguageSettingsView: View {
    @State private var selectedLanguage = LanguageConfig.sourceLanguage
    @State private var selectedTargetLanguage = LanguageConfig.targetLanguage
    @State private var readDirection = AppSettings.readDirection
    @State private var rewriteDirection = AppSettings.rewriteDirection

    var body: some View {
        Form {
            Section {
                Picker(L10n.text("Native language", "母语"), selection: $selectedLanguage) {
                    ForEach(Language.allCases) { language in
                        Text(language.displayName)
                            .tag(language)
                    }
                }
                .pickerStyle(.menu)
                .onChange(of: selectedLanguage) { _, newLanguage in
                    LanguageConfig.sourceLanguage = newLanguage
                }

                Picker(L10n.text("Foreign language", "外语"), selection: $selectedTargetLanguage) {
                    ForEach(Language.allCases) { language in
                        Text(language.displayName)
                            .tag(language)
                    }
                }
                .pickerStyle(.menu)
                .onChange(of: selectedTargetLanguage) { _, newLanguage in
                    LanguageConfig.targetLanguage = newLanguage
                }

                if selectedLanguage == selectedTargetLanguage {
                    HStack(alignment: .top, spacing: 10) {
                        IconBadge(symbol: "exclamationmark.triangle.fill", color: .red, size: 20)
                        VStack(alignment: .leading, spacing: 2) {
                            Text(L10n.text("Same language selected", "选择了相同语言"))
                                .font(.callout.weight(.semibold))
                                .foregroundColor(.red)
                            Text(L10n.text("Native and foreign are both \(selectedLanguage.shortName). Translation won't do anything useful.", "母语和外语均为\(selectedLanguage.shortName)，请选择不同语言。"))
                                .font(.caption)
                                .foregroundColor(.secondary)
                                .fixedSize(horizontal: false, vertical: true)
                        }
                    }
                    .padding(10)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .background(Color.red.opacity(0.1))
                    .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
                } else {
                    SettingsNote(text: L10n.text("TypeTide translates between \(selectedLanguage.shortName) and \(selectedTargetLanguage.shortName). Make sure your AI model supports both.", "TypeTide 在\(selectedLanguage.shortName)和\(selectedTargetLanguage.shortName)之间互译，请确保模型支持这两种语言。"))
                }
            } header: {
                SettingsSectionHeader(symbol: "globe", color: .green,
                                      title: L10n.text("Languages", "翻译语言"), subtitle: L10n.text("Your native + foreign pair", "母语和外语组合"))
            }

            Section {
                Picker(L10n.text("⌥D Read (popup)", "⌥D 阅读（弹窗）"), selection: $readDirection) {
                    ForEach(TranslationDirection.allCases) { dir in
                        Text(dir.label(native: selectedLanguage, foreign: selectedTargetLanguage))
                            .tag(dir)
                    }
                }
                .pickerStyle(.menu)
                .onChange(of: readDirection) { _, newValue in
                    AppSettings.readDirection = newValue
                }

                Picker(L10n.text("⌥R Rewrite (replace in place)", "⌥R 改写（原位替换）"), selection: $rewriteDirection) {
                    ForEach(TranslationDirection.allCases) { dir in
                        Text(dir.label(native: selectedLanguage, foreign: selectedTargetLanguage))
                            .tag(dir)
                    }
                }
                .pickerStyle(.menu)
                .onChange(of: rewriteDirection) { _, newValue in
                    AppSettings.rewriteDirection = newValue
                }

                SettingsNote(text: L10n.text("Auto detects the selected text's language and translates to the other one. Choose a fixed direction if you only ever translate one way, or if mixed-language text gets mis-detected.", "自动模式会检测所选文本的语言并翻译为另一种语言。仅需单向翻译或混合语言检测不准时，可选择固定方向。"))
            } header: {
                SettingsSectionHeader(symbol: "arrow.left.arrow.right.circle.fill", color: .orange,
                                      title: L10n.text("Translation Direction", "翻译方向"), subtitle: L10n.text("Per shortcut · auto or fixed", "各快捷键独立设置 · 自动或固定"))
            }

        }
        .settingsPage(L10n.text("Language", "翻译语言"))
    }
}
