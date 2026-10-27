import SwiftUI

/// Shared recovery instructions for onboarding and Settings. Authorization remains
/// an explicit action in macOS; revealing the bundle avoids granting an old copy.
struct AccessibilityHelpView: View {
    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            SettingsNote(text: L10n.text("1. In the macOS prompt, choose Open System Settings.\n2. Enable TypeTide under Privacy & Security → Accessibility (called Device Control and Data Access on some macOS versions).\n3. Return here; permission status refreshes automatically.", "1. 在 macOS 提示中选择“打开系统设置”。\n2. 在“隐私与安全性 → 辅助功能”中启用 TypeTide（部分 macOS 版本称为“设备控制和数据访问”）。\n3. 返回此处，权限状态会自动刷新。"))
            HStack {
                Button(L10n.text("Open System Settings", "打开系统设置")) { AccessibilityPermission.openSystemSettings() }
                Button(L10n.text("Show Current App", "显示当前应用")) { AccessibilityPermission.revealCurrentApp() }
            }.controlSize(.small)
            DisclosureGroup(L10n.text("TypeTide is missing or permission still fails", "列表中没有 TypeTide，或授权仍然失败")) {
                VStack(alignment: .leading, spacing: 6) {
                    Text(L10n.text("Click Show Current App, then drag the revealed TypeTide.app into the permission list, or use + to select it. Enable its switch.", "点击“显示当前应用”，将显示的 TypeTide.app 拖入权限列表，或点击 + 选择它，然后打开开关。"))
                    Text(L10n.text("If a previous copy already appears, remove that TypeTide entry with − and add this running copy again. Quit and reopen TypeTide if macOS requests it.", "如果列表中已有旧副本，请用 − 移除该条目，再添加当前运行的副本。如果 macOS 提示，请退出并重新打开 TypeTide。"))
                    Text(L10n.text("Current app: \(Bundle.main.bundleURL.path)", "当前应用：\(Bundle.main.bundleURL.path)"))
                        .textSelection(.enabled)
                        .fixedSize(horizontal: false, vertical: true)
                }.font(.caption).foregroundStyle(.secondary)
            }.font(.caption)
        }
    }
}
