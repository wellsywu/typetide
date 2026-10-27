//
//  GeneralSettingsView.swift
//  TypeTide
//

import SwiftUI

struct GeneralSettingsView: View {
    @AppStorage(AppSettings.Keys.enabled) private var isEnabled = true
    @State private var hasPermission = AccessibilityPermission.isGranted
    @State private var launchAtLogin = LaunchAtLogin.isEnabled

    var body: some View {
        Form {
            Section {
                InterfaceLanguagePicker()

                Toggle(isOn: $isEnabled) {
                    SettingsLabel(symbol: "power", color: .green, title: L10n.text("Enable TypeTide", "启用 TypeTide"))
                }
                .onChange(of: isEnabled) { _, _ in
                    TriggerController.shared.applyEnabledState()
                }

                Toggle(isOn: $launchAtLogin) {
                    SettingsLabel(symbol: "arrow.up.forward.app.fill", color: .indigo, title: L10n.text("Launch at login", "登录时启动"))
                }
                .onChange(of: launchAtLogin) { _, newValue in
                    if !LaunchAtLogin.set(newValue) {
                        // 失败时回滚到真实状态
                        launchAtLogin = LaunchAtLogin.isEnabled
                    }
                }

                HStack {
                    SettingsLabel(symbol: hasPermission ? "checkmark.shield.fill" : "exclamationmark.shield.fill",
                                  color: hasPermission ? .blue : .orange,
                                  title: L10n.text("Accessibility Permission", "辅助功能权限"))
                    Spacer()
                    if hasPermission {
                        Text(L10n.text("Granted", "已授权")).foregroundColor(.blue).fontWeight(.medium)
                    } else {
                        Button(L10n.text("Grant Permission", "授予权限")) { AccessibilityPermission.request() }
                            .buttonStyle(.borderedProminent)
                            .controlSize(.small)
                    }
                }

                if !hasPermission {
                    AccessibilityHelpView()
                }
            } header: {
                SettingsSectionHeader(symbol: "gearshape.fill", color: .blue,
                                      title: L10n.text("Status", "状态"), subtitle: L10n.text("Core toggles and permissions", "基本开关与权限"))
            }

            Section {
                SettingsLabel(symbol: "text.magnifyingglass", color: .blue,
                              title: AppSettings.readShortcut.map {
                                  L10n.text("Select text, then press \($0.displayString) to run its configured action.", "选中文字，然后按 \($0.displayString) 执行配置的操作。")
                              } ?? L10n.text("The selection shortcut is not set. Configure it in Shortcuts if needed.", "尚未设置选区快捷键，可在“快捷键”中配置。"))
                SettingsLabel(symbol: "arrow.left.arrow.right", color: .green,
                              title: AppSettings.rewriteShortcut.map {
                                  L10n.text("Type or select text, then press \($0.displayString) to run its configured action.", "输入或选中文字，然后按 \($0.displayString) 执行配置的操作。")
                              } ?? L10n.text("The rewrite shortcut is not set. Configure it in Shortcuts if needed.", "尚未设置改写快捷键，可在“快捷键”中配置。"))
                SettingsLabel(symbol: "speaker.wave.2.fill", color: .orange,
                              title: AppSettings.speakShortcut.map {
                                  L10n.text("Select text, then press \($0.displayString) to hear it read aloud; press again to stop.", "选中文字，然后按 \($0.displayString) 朗读；再按一次停止。")
                              } ?? L10n.text("The read-aloud shortcut is not set. Configure it in Shortcuts if needed.", "尚未设置朗读快捷键，可在“快捷键”中配置。"))
                SettingsLabel(symbol: "book.fill", color: .orange,
                              title: AppSettings.explainShortcut.map {
                                  L10n.text("Select a term, then press \($0.displayString) to explain it in your native language.", "选中词语，然后按 \($0.displayString) 使用母语解释。")
                              } ?? L10n.text("The explain shortcut is not set. Configure it in Shortcuts if needed.", "尚未设置解释快捷键，可在“快捷键”中配置。"))
            } header: {
                SettingsSectionHeader(symbol: "book.fill", color: .purple, title: L10n.text("How to use", "使用方法"))
            }
        }
        .settingsPage(L10n.text("General", "常规"))
        .task {
            while !Task.isCancelled {
                hasPermission = AccessibilityPermission.isGranted
                do { try await Task.sleep(for: .seconds(1)) }
                catch { return }
            }
        }
        .onReceive(NotificationCenter.default.publisher(for: NSApplication.didBecomeActiveNotification)) { _ in
            hasPermission = AccessibilityPermission.isGranted
        }
    }
}
