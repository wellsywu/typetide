//
//  ShortcutsSettingsView.swift
//  TypeTide
//
//  快捷键设置：读·划词翻译 / 写·输入改写 / 解释 / 朗读。
//

import SwiftUI
import AppKit

struct ShortcutsSettingsView: View {
    @State private var readShortcut = AppSettings.readShortcut
    @State private var rewriteShortcut = AppSettings.rewriteShortcut
    @State private var speakShortcut = AppSettings.speakShortcut
    @State private var explainShortcut = AppSettings.explainShortcut
    @State private var readStatus = TriggerController.shared.readShortcutStatus
    @State private var rewriteStatus = TriggerController.shared.rewriteShortcutStatus
    @State private var speakStatus = TriggerController.shared.speakShortcutStatus
    @State private var explainStatus = TriggerController.shared.explainShortcutStatus
    @State private var validationMessage: String?
    @State private var readAction = AppSettings.readShortcutAction
    @State private var rewriteAction = AppSettings.rewriteShortcutAction

    private enum Slot { case read, rewrite, speak, explain }

    var body: some View {
        Form {
            Section {
                ShortcutRecorderRow(icon: "text.magnifyingglass", color: .blue,
                                    title: L10n.text("Translate selection", "翻译选中文字"), shortcut: $readShortcut,
                                    status: readStatus) { new in
                    apply(new, to: .read)
                }
                Picker(L10n.text("Translate shortcut action", "翻译快捷键操作"), selection: $readAction) {
                    ForEach(ShortcutAction.allCases) { action in
                        Text(action.displayName).tag(action)
                    }
                }
                .onChange(of: readAction) { _, value in AppSettings.readShortcutAction = value }
                ShortcutRecorderRow(icon: "arrow.left.arrow.right", color: .green,
                                    title: L10n.text("Rewrite & replace", "改写并替换"), shortcut: $rewriteShortcut,
                                    status: rewriteStatus) { new in
                    apply(new, to: .rewrite)
                }
                Picker(L10n.text("Rewrite shortcut action", "改写快捷键操作"), selection: $rewriteAction) {
                    ForEach(ShortcutAction.allCases) { action in
                        Text(action.displayName).tag(action)
                    }
                }
                .onChange(of: rewriteAction) { _, value in AppSettings.rewriteShortcutAction = value }
                ShortcutRecorderRow(icon: "speaker.wave.2.fill", color: .orange,
                                    title: L10n.text("Read selection aloud", "朗读选中文字"), shortcut: $speakShortcut,
                                    status: speakStatus) { new in
                    apply(new, to: .speak)
                }
                SettingsNote(text: L10n.text("Reads the selected text with a system voice. Press the shortcut again to stop.", "使用系统语音朗读所选文字，再按一次快捷键停止。"))
                ShortcutRecorderRow(icon: "book.fill", color: .orange,
                                    title: L10n.text("Explain selection", "解释选中文字"), shortcut: $explainShortcut,
                                    status: explainStatus) { new in
                    apply(new, to: .explain)
                }
                SettingsNote(text: L10n.text("Explains the selected term in your native language with the model chosen in Explain settings.", "使用“解释”中选择的模型，以母语解释所选词语。"))
                if let validationMessage {
                    SettingsNote(text: validationMessage, symbol: "exclamationmark.triangle.fill", tint: .orange)
                }
                HStack {
                    Button(L10n.text("Restore Defaults", "恢复默认设置")) { restoreDefaults() }
                    Spacer()
                    Button {
                        verifyRegistration()
                    } label: {
                        Label(L10n.text("Verify Shortcuts", "验证快捷键"), systemImage: "checkmark.circle")
                    }
                }
            } header: {
                SettingsSectionHeader(symbol: "keyboard.fill", color: .pink,
                                      title: L10n.text("Shortcuts", "快捷键"), subtitle: L10n.text("Global · work in any app", "全局快捷键 · 适用于任何应用"))
            }
        }
        .settingsPage(L10n.text("Shortcuts", "快捷键"))
        .onAppear { verifyRegistration() }
    }

    private func apply(_ shortcut: KeyboardShortcutPreference?, to slot: Slot) {
        let others: [KeyboardShortcutPreference?]
        switch slot {
        case .read: others = [rewriteShortcut, speakShortcut, explainShortcut]
        case .rewrite: others = [readShortcut, speakShortcut, explainShortcut]
        case .speak: others = [readShortcut, rewriteShortcut, explainShortcut]
        case .explain: others = [readShortcut, rewriteShortcut, speakShortcut]
        }
        guard shortcut == nil || !others.contains(shortcut) else {
            validationMessage = L10n.text("Translate, rewrite, explain and read aloud must use different shortcuts. The previous shortcut was kept.", "翻译、改写、解释和朗读必须使用不同的快捷键，已保留原快捷键。")
            switch slot {
            case .read: readShortcut = AppSettings.readShortcut
            case .rewrite: rewriteShortcut = AppSettings.rewriteShortcut
            case .speak: speakShortcut = AppSettings.speakShortcut
            case .explain: explainShortcut = AppSettings.explainShortcut
            }
            return
        }
        validationMessage = shortcut.flatMap(riskyShortcutMessage)
        switch slot {
        case .read:
            readShortcut = shortcut
            AppSettings.readShortcut = shortcut
        case .rewrite:
            rewriteShortcut = shortcut
            AppSettings.rewriteShortcut = shortcut
        case .speak:
            speakShortcut = shortcut
            AppSettings.speakShortcut = shortcut
        case .explain:
            explainShortcut = shortcut
            AppSettings.explainShortcut = shortcut
        }
        verifyRegistration()
    }

    private func verifyRegistration() {
        TriggerController.shared.applyEnabledState()
        readStatus = TriggerController.shared.readShortcutStatus
        rewriteStatus = TriggerController.shared.rewriteShortcutStatus
        speakStatus = TriggerController.shared.speakShortcutStatus
        explainStatus = TriggerController.shared.explainShortcutStatus
        if readShortcut == nil && rewriteShortcut == nil && speakShortcut == nil && explainShortcut == nil {
            validationMessage = L10n.text("Set at least one shortcut so TypeTide can be triggered from the keyboard.", "请至少设置一个快捷键，以便通过键盘触发 TypeTide。")
        } else if !TriggerController.shared.shortcutsReady {
            validationMessage = L10n.text("One or more shortcuts could not be registered. Choose a different combination.", "一个或多个快捷键注册失败，请选择其他组合。")
        } else if validationMessage?.contains("could not be registered") == true
                    || validationMessage?.contains("at least one shortcut") == true {
            validationMessage = nil
        }
    }

    private func restoreDefaults() {
        readShortcut = AppSettings.defaultReadShortcut
        rewriteShortcut = AppSettings.defaultRewriteShortcut
        speakShortcut = AppSettings.defaultSpeakShortcut
        explainShortcut = AppSettings.defaultExplainShortcut
        AppSettings.readShortcut = readShortcut
        AppSettings.rewriteShortcut = rewriteShortcut
        AppSettings.speakShortcut = speakShortcut
        AppSettings.explainShortcut = explainShortcut
        validationMessage = nil
        verifyRegistration()
    }

    private func riskyShortcutMessage(_ shortcut: KeyboardShortcutPreference) -> String? {
        let commandOnly = shortcut.modifiers == [.command]
        let key = KeyCodeMapper.string(for: shortcut.keyCode)
        if commandOnly, ["C", "V", "X", "A", "Z", "Q", "W"].contains(key ?? "") {
            return L10n.text("This combination is commonly used by macOS and may interfere with normal editing.", "此组合是 macOS 常用快捷键，可能影响正常编辑。")
        }
        return nil
    }
}

private struct ShortcutRecorderRow: View {
    let icon: String
    var color: Color = .blue
    let title: String
    @Binding var shortcut: KeyboardShortcutPreference?
    let status: ShortcutRegistrationStatus
    let onChange: (KeyboardShortcutPreference?) -> Void

    @State private var isRecording = false
    @State private var monitor: Any?

    var body: some View {
        HStack {
            SettingsLabel(symbol: icon, color: color, title: title)
            Spacer()
            Button {
                isRecording ? stop() : start()
            } label: {
                Group {
                    if isRecording {
                        Text(L10n.text("Press keys…", "请按快捷键…")).foregroundStyle(.secondary)
                    } else {
                        Text(shortcut?.displayString ?? L10n.text("Not set", "未设置"))
                            .font(.system(.body, design: .monospaced))
                            .foregroundStyle(shortcut == nil ? Color.gray : Color.primary)
                    }
                }
                .frame(minWidth: 90)
            }
            .buttonStyle(.bordered)
            .accessibilityLabel(shortcut == nil ? L10n.text("Set \(title) shortcut", "设置\(title)快捷键") : L10n.text("Change \(title) shortcut", "更改\(title)快捷键"))
            if shortcut != nil {
                Button {
                    clear()
                } label: {
                    Image(systemName: "xmark.circle.fill")
                }
                .buttonStyle(.plain)
                .foregroundStyle(.secondary)
                .help(L10n.text("Clear shortcut", "清除快捷键"))
                .accessibilityLabel(L10n.text("Clear \(title) shortcut", "清除\(title)快捷键"))
            }
            Image(systemName: statusIcon)
                .foregroundStyle(statusColor)
                .help(status.message)
                .accessibilityLabel(status.message)
        }
        .onDisappear { stop() }
    }

    private func start() {
        isRecording = true
        monitor = NSEvent.addLocalMonitorForEvents(matching: [.keyDown]) { event in
            if event.keyCode == 53 { // Escape cancels recording.
                stop()
                return nil
            }
            if event.keyCode == 51 || event.keyCode == 117 { // Delete / Forward Delete clears.
                clear()
                return nil
            }
            let mods = event.modifierFlags.toShortcutModifiers()
            if !mods.isEmpty {
                let s = KeyboardShortcutPreference(keyCode: Int(event.keyCode), modifiers: mods)
                shortcut = s
                onChange(s)
                stop()
                return nil
            }
            return event
        }
    }

    private func stop() {
        isRecording = false
        if let monitor { NSEvent.removeMonitor(monitor) }
        monitor = nil
    }

    private func clear() {
        shortcut = nil
        onChange(nil)
        stop()
    }

    private var statusIcon: String {
        switch status {
        case .registered: return "checkmark.circle.fill"
        case .notConfigured: return "minus.circle.fill"
        case .inactive, .duplicate, .unavailable: return "exclamationmark.triangle.fill"
        }
    }

    private var statusColor: Color {
        switch status {
        case .registered: return .green
        case .notConfigured: return .gray
        case .inactive, .duplicate, .unavailable: return .orange
        }
    }
}

private extension NSEvent.ModifierFlags {
    func toShortcutModifiers() -> KeyboardShortcutPreference.ModifierFlags {
        var flags = KeyboardShortcutPreference.ModifierFlags()
        if contains(.command) { flags.insert(.command) }
        if contains(.option) { flags.insert(.option) }
        if contains(.control) { flags.insert(.control) }
        if contains(.shift) { flags.insert(.shift) }
        return flags
    }
}
