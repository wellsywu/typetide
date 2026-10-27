import SwiftUI
import AppKit

/// 菜单栏视图：开关、快捷键提示、设置入口。
struct MenuBarView: View {
    @StateObject private var updateChecker = UpdateChecker.shared
    @AppStorage(AppSettings.Keys.enabled) private var isEnabled = true

    var body: some View {
        if updateChecker.hasNewVersion {
            Button {
                updateChecker.openReleasesPage()
            } label: {
                Label(L10n.text("New update available", "有可用更新"), systemImage: "arrow.down.circle.fill")
            }
            Divider()
        }

        Toggle(isOn: $isEnabled) {
            Text(isEnabled ? L10n.text("TypeTide is On", "TypeTide 已启用") : L10n.text("TypeTide is Off", "TypeTide 已停用"))
        }
        .onChange(of: isEnabled) { _, _ in
            TriggerController.shared.applyEnabledState()
        }

        Divider()

        Text("\(AppSettings.readShortcutAction.displayName):  \(AppSettings.readShortcut?.displayString ?? L10n.text("Not set", "未设置"))")
        Text("\(AppSettings.rewriteShortcutAction.displayName):  \(AppSettings.rewriteShortcut?.displayString ?? L10n.text("Not set", "未设置"))")
        Text(L10n.text("Read selection aloud:  \(AppSettings.speakShortcut?.displayString ?? "Not set")", "朗读选中文字：\(AppSettings.speakShortcut?.displayString ?? "未设置")"))
        Text(L10n.text("Explain selection:  \(AppSettings.explainShortcut?.displayString ?? "Not set")", "解释选中文字：\(AppSettings.explainShortcut?.displayString ?? "未设置")"))

        Divider()

        // 不用 SettingsLink：accessory App 的菜单栏场景里它可能不激活 App，
        // 设置窗口开在其他 App 后面或根本不出现（#3）。
        Button {
            SettingsOpener.open()
        } label: {
            Label(L10n.text("Settings…", "设置…"), systemImage: "gearshape")
        }
        .keyboardShortcut(",", modifiers: .command)

        Button(role: .destructive) {
            NSApp.terminate(nil)
        } label: {
            Label(L10n.text("Quit TypeTide", "退出 TypeTide"), systemImage: "power")
        }
        .keyboardShortcut("q", modifiers: .command)
    }
}
