//
//  SkipAppsSettingsView.swift
//  TypeTide
//
//  Created by eevv on 10/10/25.
//


import SwiftUI

struct SkipAppsSettingsView: View {
    @AppStorage(AppSettings.Keys.skipApps) private var appSkipListString = ""
    @State private var newAppName = ""

    var appSkipList: [String] {
        get {
            appSkipListString.split(separator: ",")
                .map { String($0).trimmingCharacters(in: .whitespaces) }
                .filter { !$0.isEmpty }
        }
        set {
            appSkipListString = newValue.joined(separator: ",")
        }
    }

    var body: some View {
        Form {
            Section {
                HStack {
                    TextField(L10n.text("App name, for example Terminal or Xcode", "应用名称，例如 Terminal 或 Xcode"), text: $newAppName)
                        .textFieldStyle(.roundedBorder)
                        .onSubmit(addApp)

                    Button(action: addApp) {
                        Label(L10n.text("Add", "添加"), systemImage: "plus")
                    }
                    .disabled(newAppName.trimmingCharacters(in: .whitespaces).isEmpty)
                    .buttonStyle(.borderedProminent)
                }
                SettingsNote(text: L10n.text("Use the application name shown in the menu bar. TypeTide will ignore selections in matching apps.", "使用菜单栏显示的应用名称，TypeTide 将忽略匹配应用中的选区。"))
            } header: {
                SettingsSectionHeader(symbol: "plus.app.fill", color: .red,
                                      title: L10n.text("Add an app", "添加应用"), subtitle: L10n.text("Disable TypeTide in sensitive or incompatible apps", "在敏感或不兼容的应用中禁用 TypeTide"))
            }

            Section {
                if appSkipList.isEmpty {
                    SettingsEmptyState(
                        title: L10n.text("Monitoring all apps", "监控所有应用"),
                        message: L10n.text("No exclusions are configured. TypeTide is active wherever selection capture is supported.", "尚未配置排除项，TypeTide 会在支持选区捕获的应用中工作。"),
                        symbol: "checkmark.shield.fill",
                        tint: TypeTideTheme.success
                    )
                } else {
                    ForEach(appSkipList, id: \.self) { app in
                        HStack {
                            Label(app, systemImage: "app.fill")
                            Spacer()
                            Button(role: .destructive, action: { removeApp(app) }) {
                                Label(L10n.text("Remove", "移除"), systemImage: "trash")
                                    .labelStyle(.iconOnly)
                            }
                            .buttonStyle(.plain)
                            .help(L10n.text("Remove \(app)", "移除 \(app)"))
                        }
                    }
                }
            } header: {
                SettingsSectionHeader(symbol: "nosign", color: .red,
                                      title: L10n.text("Excluded apps", "排除应用"), subtitle: L10n.text("\(appSkipList.count) configured", "已配置 \(appSkipList.count) 个应用"))
            }
        }
        .settingsPage(L10n.text("Skip Apps", "排除应用"))
    }

    private func addApp() {
        let trimmed = newAppName.trimmingCharacters(in: .whitespaces)
        guard !trimmed.isEmpty, !appSkipList.contains(trimmed) else { return }

        var current = appSkipList
        current.append(trimmed)
        appSkipListString = current.joined(separator: ",")
        newAppName = ""
    }

    private func removeApp(_ app: String) {
        var current = appSkipList
        current.removeAll { $0 == app }
        appSkipListString = current.joined(separator: ",")
    }
}
