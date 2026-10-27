import Foundation
import Combine

@MainActor
final class BuiltInModelManager: ObservableObject {
    static let shared = BuiltInModelManager()
    @Published private(set) var installed = BuiltInModel.isInstalled()
    @Published private(set) var isDownloading = false
    @Published private(set) var progress = 0.0
    @Published private(set) var status = ""
    @Published private(set) var error: String?
    private var operation = UUID()
    private var sample: (Date, Double)?
    @Published private(set) var transferDetail = ""
    private var downloadTask: Task<Void, Never>?

    private init() {
        guard !installed else { return }
        let staging = BuiltInModel.directory.appendingPathExtension("download")
        let saved = BuiltInModel.files.reduce(Int64(0)) {
            $0 + ResumableModelDownload.retainedBytes(file: $1, target: staging.appendingPathComponent($1.name))
        }
        if saved > 0 {
            progress = Double(saved) / Double(BuiltInModel.totalBytes)
            status = L10n.text("Saved download found. Resume to finish installation.", "发现已保存的下载，继续下载即可完成安装。")
        }
    }

    func download() {
        guard !isDownloading, !installed, BuiltInModel.supported else { return }
        let operation = UUID()
        self.operation = operation
        isDownloading = true
        error = nil
        sample = nil
        transferDetail = ""
        status = L10n.text("Preparing download…", "正在准备下载…")
        downloadTask = Task {
            do {
                try await Self.install { fraction, message in
                    Task { @MainActor in
                        guard self.isDownloading, self.operation == operation else { return }
                        let now = Date()
                        if let (time, previous) = self.sample, now.timeIntervalSince(time) >= 1 {
                            let rate = max(0, fraction - previous) * Double(BuiltInModel.totalBytes) / now.timeIntervalSince(time)
                            self.transferDetail = ByteCountFormatter.string(fromByteCount: Int64(fraction * Double(BuiltInModel.totalBytes)), countStyle: .decimal) + " / 2.22 GB · " + ByteCountFormatter.string(fromByteCount: Int64(rate), countStyle: .decimal) + "/s"
                            if rate > 0, fraction < 1,
                               message.hasPrefix("Downloading") || message.hasPrefix("正在下载") {
                                let seconds = Int((1 - fraction) * Double(BuiltInModel.totalBytes) / rate)
                                self.transferDetail += seconds < 60 ? L10n.text(" · < 1 min remaining", " · 剩余不足 1 分钟") : L10n.text(" · ~\(max(1, seconds / 60)) min remaining", " · 约剩余 \(max(1, seconds / 60)) 分钟")
                            }
                            self.sample = (now, fraction)
                        } else if self.sample == nil { self.sample = (now, fraction) }
                        self.progress = fraction
                        self.status = message
                    }
                }
                installed = BuiltInModel.isInstalled()
                status = L10n.text("Ready for offline translation", "已就绪，可离线翻译")
            } catch {
                if Task.isCancelled {
                    status = L10n.text("Download paused. Saved segments will resume, even after restarting TypeTide.", "下载已暂停。已保存的分段可在重启 TypeTide 后继续下载。")
                } else {
                    self.error = error.localizedDescription
                    status = L10n.text("Download failed", "下载失败")
                }
            }
            isDownloading = false
            downloadTask = nil
        }
    }

    func cancel() { downloadTask?.cancel() }

    /// All network access is confined to explicit model installation, never inference.
    @concurrent
    nonisolated static func install(
        at destination: URL = BuiltInModel.directory,
        progress: @escaping @Sendable (Double, String) -> Void
    ) async throws {
        try Task.checkCancellation()
        let fm = FileManager.default
        let staging = destination.appendingPathExtension("download")
        try fm.createDirectory(at: staging, withIntermediateDirectories: true)
        let config = URLSessionConfiguration.ephemeral
        config.timeoutIntervalForRequest = 45
        config.timeoutIntervalForResource = 15 * 60
        config.httpMaximumConnectionsPerHost = 2
        let session = URLSession(configuration: config)
        defer { session.invalidateAndCancel() }
        var retained = BuiltInModel.files.map { ResumableModelDownload.retainedBytes(file: $0, target: staging.appendingPathComponent($0.name)) }
        let required = BuiltInModel.totalBytes - retained.reduce(0, +) + (BuiltInModel.files.map(\.size).max() ?? 0)
        if let available = try? staging.resourceValues(forKeys: [.volumeAvailableCapacityForImportantUsageKey]).volumeAvailableCapacityForImportantUsage,
           available < required {
            let space = ByteCountFormatter.string(fromByteCount: required, countStyle: .decimal)
            throw TranslationError.notConfigured(L10n.backgroundText("Not enough disk space. Free about \(space) to download and verify the model. Saved progress is kept.", "磁盘空间不足。请释放约 \(space) 空间以下载并校验模型。已保留下载进度。"))
        }
        progress(Double(retained.reduce(0, +)) / Double(BuiltInModel.totalBytes), L10n.backgroundText("Checking saved download…", "正在检查已保存的下载…"))
        for (index, file) in BuiltInModel.files.enumerated() {
            try Task.checkCancellation()
            let target = staging.appendingPathComponent(file.name)
            if (try? BuiltInModel.validate(target, file: file)) == nil {
                try Task.checkCancellation()
                retained[index] = 0
                let otherBytes = retained.reduce(0, +)
                try await ResumableModelDownload.fetch(file: file, target: target, session: session) { written, message in
                    progress(Double(otherBytes + written) / Double(BuiltInModel.totalBytes), message)
                }
            }
            retained[index] = file.size
            progress(Double(retained.reduce(0, +)) / Double(BuiltInModel.totalBytes), L10n.backgroundText("Verified \(file.name)", "已校验 \(file.name)"))
        }
        try Task.checkCancellation()
        try Data(BuiltInModel.revision.utf8).write(to: staging.appendingPathComponent("complete"), options: .atomic)
        // Publish only a complete, verified installation.
        if fm.fileExists(atPath: destination.path) { try fm.removeItem(at: destination) }
        try fm.moveItem(at: staging, to: destination)
    }
}
