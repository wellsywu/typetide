import SwiftUI

struct BuiltInModelSettingsView: View {
    @ObservedObject private var model = BuiltInModelManager.shared

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            LabeledContent(L10n.text("Model", "模型"), value: BuiltInModel.name)
            if !BuiltInModel.supported {
                SettingsNote(text: L10n.text("Requires Apple Silicon (M1 or later). Select Ollama or OpenAI-compatible on this Mac.", "需要 Apple Silicon（M1 或更新芯片）。请在本机选择 Ollama 或兼容 OpenAI 的后端。"), tint: .orange)
            } else if model.installed {
                Label(L10n.text("Ready for offline translation", "已就绪，可离线翻译"), systemImage: "checkmark.circle.fill")
                    .foregroundStyle(.green)
            } else if model.isDownloading {
                ProgressView(value: model.progress)
                if !model.transferDetail.isEmpty { Text(model.transferDetail).font(.caption).monospacedDigit() }
                HStack {
                    Text("\(model.status) \(Int(model.progress * 100))%")
                        .font(.caption).foregroundStyle(.secondary)
                    Spacer()
                    Button(L10n.text("Pause", "暂停")) { model.cancel() }
                }
            } else {
                Button(model.status.isEmpty ? L10n.text("Download Model · 2.22 GB", "下载模型 · 2.22 GB") : L10n.text("Resume Download", "继续下载")) { model.download() }
                    .buttonStyle(.borderedProminent)
                if !model.status.isEmpty { Text(model.status).font(.caption).foregroundStyle(.secondary) }
            }
            if let error = model.error { SettingsNote(text: error, tint: .orange) }
            if !model.installed { SettingsNote(text: L10n.text("Source: Hugging Face. Downloads use two connections and save completed 16 MB segments. Pause or quit safely; allow about 4.5 GB of free disk space during installation.", "来源：Hugging Face。下载使用两个连接，并保存已完成的 16 MB 分段。可安全暂停或退出，安装期间请预留约 4.5 GB 磁盘空间。")) }
            SettingsNote(text: L10n.text("No Ollama or account required. The first download comes from Hugging Face; selected text stays on this Mac. Afterwards, translation works without internet.", "无需 Ollama 或账号。首次从 Hugging Face 下载模型后即可离线翻译，所选文字始终留在本机。"), symbol: "hand.raised.fill", tint: .green)
            SettingsNote(text: L10n.text("Supports Faithful translation, including Replace. For Formal, Casual or Polished writing styles, choose Ollama or an API backend. Model memory is released after two idle minutes.", "支持忠实翻译和替换。正式、轻松或润色风格请选择 Ollama 或 API 后端。闲置两分钟后会释放模型内存。"))
            HStack {
                Link(L10n.text("Model details", "模型详情"), destination: URL(string: "https://huggingface.co/\(BuiltInModel.repository)")!)
                Link(L10n.text("Gemma terms", "Gemma 条款"), destination: URL(string: "https://ai.google.dev/gemma/terms")!)
            }.font(.caption)
        }
    }
}
