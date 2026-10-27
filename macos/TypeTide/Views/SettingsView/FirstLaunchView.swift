import SwiftUI

struct FirstLaunchView: View {
    let openSection: (PreferencesSection) -> Void
    let finish: () -> Void

    @AppStorage(AppSettings.Keys.backend) private var backendRaw = TranslationBackend.builtIn.rawValue
    @State private var hasPermission = AccessibilityPermission.isGranted
    @State private var backendResult: BackendHealthResult?
    @State private var isTestingBackend = false
    @State private var readStatus = TriggerController.shared.readShortcutStatus
    @State private var rewriteStatus = TriggerController.shared.rewriteShortcutStatus

    private var shortcutsReady: Bool { TriggerController.shared.shortcutsReady }
    private var backendReady: Bool { backendResult?.isSuccess == true }
    private var canFinish: Bool { hasPermission && backendReady && shortcutsReady }
    private var completedSteps: Int { [hasPermission, backendReady, shortcutsReady].filter { $0 }.count }

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 20) {
                VStack(alignment: .leading, spacing: 6) {
                    Image("BrandMark")
                        .resizable()
                        .scaledToFit()
                        .frame(width: 52, height: 52)
                        .accessibilityHidden(true)
                    Text(L10n.text("Welcome to TypeTide", "欢迎使用 TypeTide")).font(.largeTitle.bold())
                    Text(L10n.text("Complete these checks once so global translation works reliably in every app.", "完成以下检查，确保全局翻译能在各应用中可靠运行。"))
                        .font(.body)
                        .foregroundStyle(.secondary)
                }

                InterfaceLanguagePicker()

                HStack(spacing: 10) {
                    ProgressView(value: Double(completedSteps), total: 3)
                        .tint(TypeTideTheme.accent)
                    Text(L10n.text("\(completedSteps) of 3 complete", "已完成 \(completedSteps)/3 项"))
                        .font(.caption.monospacedDigit())
                        .foregroundStyle(.secondary)
                }

                setupRow(
                    step: 1,
                    title: L10n.text("Accessibility permission", "辅助功能权限"),
                    detail: hasPermission ? L10n.text("Granted", "已授权") : L10n.text("Required to read and replace text in other apps.", "读取和替换其他应用中的文字需要此权限。"),
                    ready: hasPermission,
                    action: {
                        if hasPermission { recheck() }
                        else { AccessibilityPermission.request() }
                    },
                    actionLabel: hasPermission ? L10n.text("Recheck", "重新检查") : L10n.text("Grant Permission", "授予权限")
                )

                if !hasPermission {
                    AccessibilityHelpView()
                }

                setupRow(
                    step: 2,
                    title: L10n.text("Translation backend", "翻译后端"),
                    detail: backendResult?.message ?? L10n.text("Download the built-in model below, or configure Ollama/API, then test with synthetic text.", "请在下方下载内置模型，或配置 Ollama/API，然后使用测试文本验证。"),
                    ready: backendReady,
                    action: { Task { await testBackend() } },
                    actionLabel: isTestingBackend ? L10n.text("Testing…", "正在测试…") : L10n.text("Test Connection", "测试连接")
                )
                .disabled(isTestingBackend)

                if backendRaw == TranslationBackend.builtIn.rawValue {
                    BuiltInModelSettingsView()
                }

                setupRow(
                    step: 3,
                    title: L10n.text("Global shortcuts", "全局快捷键"),
                    detail: shortcutsReady
                        ? shortcutSummary
                        : L10n.text("Set at least one shortcut; every shortcut you keep must be available and unique.", "请至少设置一个快捷键，已设置的快捷键必须可用且互不重复。"),
                    ready: shortcutsReady,
                    action: {
                        TriggerController.shared.applyEnabledState()
                        recheck()
                    },
                    actionLabel: L10n.text("Verify", "验证")
                )

                SettingsNote(
                    text: L10n.text("Diagnostics stay on this Mac and never include selected text, translations, clipboard contents, app names, endpoint URLs, or credentials.", "诊断数据仅保存在本机，不包含所选文字、译文、剪贴板内容、应用名称、接口地址或凭据。"),
                    symbol: "hand.raised.fill",
                    tint: .green
                )
            }
            .padding(28)
            .frame(maxWidth: 680, alignment: .leading)
        }
        .safeAreaInset(edge: .bottom, spacing: 0) {
            VStack(spacing: 0) {
                Divider()
                HStack(spacing: 12) {
                    Button(L10n.text("Configure Backend", "配置后端")) { openSection(.backend) }
                    Button(L10n.text("Edit Shortcuts", "编辑快捷键")) { openSection(.shortcuts) }
                    Spacer(minLength: 12)
                    Button(L10n.text("Finish Setup", "完成设置"), action: finish)
                        .buttonStyle(.borderedProminent)
                        .disabled(!canFinish)
                }
                .fixedSize(horizontal: false, vertical: true)
                .padding(.horizontal, 24)
                .padding(.vertical, 16)
            }
            .background(.bar)
        }
        .navigationTitle(L10n.text("First Run", "首次设置"))
        .task {
            // Poll only while the setup view is visible; never re-prompt while polling.
            while !Task.isCancelled {
                recheck()
                do { try await Task.sleep(for: .seconds(1)) }
                catch { return }
            }
        }
        .onReceive(NotificationCenter.default.publisher(for: NSApplication.didBecomeActiveNotification)) { _ in
            recheck()
        }
        .onChange(of: backendRaw) { _, _ in backendResult = nil }
    }

    private func setupRow(
        step: Int,
        title: String,
        detail: String,
        ready: Bool,
        action: @escaping () -> Void,
        actionLabel: String
    ) -> some View {
        HStack(alignment: .top, spacing: 14) {
            ZStack {
                Circle().fill(ready ? TypeTideTheme.success : TypeTideTheme.accentSoft)
                if ready {
                    Image(systemName: "checkmark").foregroundStyle(.white)
                } else {
                    Text("\(step)").font(.callout.bold()).foregroundStyle(TypeTideTheme.accent)
                }
            }
            .frame(width: 30, height: 30)
            .accessibilityHidden(true)
            VStack(alignment: .leading, spacing: 4) {
                Text(title).font(.headline)
                Text(detail).font(.callout).foregroundStyle(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
            }
            Spacer()
            Button(actionLabel, action: action)
                .fixedSize()
        }
        .padding(14)
        .background(.quaternary, in: .rect(cornerRadius: TypeTideTheme.Radius.card))
        .accessibilityElement(children: .contain)
    }

    private func recheck() {
        hasPermission = AccessibilityPermission.isGranted
        readStatus = TriggerController.shared.readShortcutStatus
        rewriteStatus = TriggerController.shared.rewriteShortcutStatus
    }

    private var shortcutSummary: String {
        let configured = [AppSettings.readShortcut, AppSettings.rewriteShortcut, AppSettings.speakShortcut,
                          AppSettings.explainShortcut]
            .compactMap { $0?.displayString }
        return configured.count == 1
            ? L10n.text("\(configured[0]) is registered. The other actions are disabled.", "已注册 \(configured[0])，其他操作已禁用。")
            : L10n.text("\(configured.joined(separator: " and ")) are registered.", "已注册 \(configured.joined(separator: "、"))。")
    }

    @MainActor
    private func testBackend() async {
        isTestingBackend = true
        defer { isTestingBackend = false }
        backendResult = await BackendHealthChecker.check()
    }
}
