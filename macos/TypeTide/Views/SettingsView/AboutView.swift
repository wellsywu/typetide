//
//  AboutView.swift
//  TypeTide
//
//  Created by eevv on 10/10/25.
//


import SwiftUI
import AppKit
import Ollama

struct AboutView: View {
    @StateObject private var updateChecker = UpdateChecker.shared
    @State private var showUpdateAlert = false

    // 动态获取应用版本信息
    private var appVersion: String {
        let version = Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String ?? L10n.text("Unknown", "未知")
        let build = Bundle.main.infoDictionary?["CFBundleVersion"] as? String ?? L10n.text("Unknown", "未知")
        return L10n.text("Version \(version) (\(build))", "版本 \(version)（\(build)）")
    }

    var body: some View {
        VStack(spacing: TypeTideTheme.Spacing.large) {
            Spacer()

            // App Icon
            Image(nsImage: NSApp.applicationIconImage)
                .resizable()
                .scaledToFit()
                .frame(width: 88, height: 88)

            // App Name and Version
            VStack(spacing: 8) {
                Text("TypeTide")
                    .font(.title.weight(.bold))

                Text(appVersion)
                    .font(.callout)
                    .foregroundStyle(.secondary)

                // 新版本提示
                if updateChecker.hasNewVersion, let release = updateChecker.latestRelease {
                    HStack(spacing: 6) {
                        Image(systemName: "arrow.up.circle.fill")
                            .foregroundStyle(TypeTideTheme.success)
                        Text(L10n.text("New version \(release.tagName) available", "发现新版本 \(release.tagName)"))
                            .font(.callout)
                            .foregroundStyle(TypeTideTheme.success)
                    }
                    .padding(.top, 4)
                }
            }

            // Description
            VStack(spacing: 12) {
                Text(L10n.text("Intelligent Translation Assistant", "智能翻译助手"))
                    .font(.headline)
                    .foregroundStyle(.primary)

                Text(L10n.text("Select text to translate, or rewrite your own writing in place — in any app, powered by AI models", "在任何应用中，使用 AI 模型翻译选中文字，或原位改写自己的文字"))
                    .font(.body)
                    .foregroundStyle(.secondary)
                    .multilineTextAlignment(.center)
            }
            .padding(.horizontal, 40)

            Link("Discord", destination: URL(string: "https://discord.gg/eGzEaP6TzR")!)

            // 检查更新按钮
            VStack(spacing: 12) {
                Button(action: {
                    updateChecker.checkForUpdates(silent: false)
                    showUpdateAlert = true
                }) {
                    HStack {
                        if updateChecker.isChecking {
                            ProgressView()
                                .scaleEffect(0.8)
                                .frame(width: 16, height: 16)
                        } else {
                            Image(systemName: "arrow.triangle.2.circlepath")
                        }
                        Text(updateChecker.isChecking ? L10n.text("Checking...", "正在检查…") : L10n.text("Check for Updates", "检查更新"))
                    }
                    .frame(width: 180)
                }
                .buttonStyle(.bordered)
                .disabled(updateChecker.isChecking)

                // 如果有新版本，显示下载按钮
                if updateChecker.hasNewVersion {
                    Button(action: {
                        updateChecker.openReleasesPage()
                    }) {
                        HStack {
                            Image(systemName: "arrow.down.circle.fill")
                            Text(L10n.text("Download New Version", "下载新版本"))
                        }
                        .frame(width: 180)
                    }
                    .buttonStyle(.borderedProminent)
                }
                
//                Button {
//                    fatalError("Break the world")
//                } label: {
//                    Label("Break the world", systemImage: "figure.run")
//                }

            }

            Spacer()
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .tint(TypeTideTheme.accent)
        .navigationTitle(L10n.text("About", "关于"))
        .alert(L10n.text("Update Check", "检查更新"), isPresented: $showUpdateAlert, presenting: updateChecker) { checker in
            if checker.hasNewVersion {
                Button(L10n.text("Download", "下载")) {
                    checker.openReleasesPage()
                }
                Button(L10n.text("Later", "稍后"), role: .cancel) {}
            } else {
                Button(L10n.text("OK", "好"), role: .cancel) {}
            }
        } message: { checker in
            if checker.hasNewVersion, let release = checker.latestRelease {
                Text(L10n.text("New version \(release.tagName) is available!\n\nClick Download to open GitHub Releases page.", "发现新版本 \(release.tagName)！\n\n点击“下载”打开 GitHub 发布页面。"))
            } else if let error = checker.errorMessage {
                Text(L10n.text("Failed to check for updates:\n\(error)", "检查更新失败：\n\(error)"))
            } else {
                Text(L10n.text("You're using the latest version!", "当前已是最新版本！"))
            }
        }
    }
}
