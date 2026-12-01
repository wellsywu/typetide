//
//  TranslationPopupView.swift
//  TypeTide
//
//  划词翻译 / 名词解释弹窗内容（流式展示；两种模式共用同一窗口）。
//

import SwiftUI
import AppKit
import Combine

@MainActor
final class TranslationPopupModel: ObservableObject {
    enum TidePhase: Equatable {
        case waiting
        case flowing
        case settling
        case complete
        case failed
    }

    enum Mode: Equatable {
        case translation
        case explanation
    }

    @Published var original: String
    /// 显示中的正文（去掉模型首行音标、按需分段）：Copy / 朗读 / 空结果判断用
    @Published private(set) var translation: String = ""
    /// 显示在正文上方的音标（词典优先，其次模型首行）
    @Published private(set) var phonetic: String?
    /// 原地替换用：去掉音标行、不额外分段，保持原选区结构
    private(set) var replaceText = ""
    private var rawTranslation = ""
    private var dictPhonetic: String?
    private var modelPhonetic: String?
    private var parsesPhoneticLine = false
    private var paragraphizes = false
    private var finished = false
    @Published var isLoading: Bool = true
    /// 解释前联网搜索中（等待区显示"正在联网搜索"）
    @Published var isSearching = false
    /// 解释模式标题里的联网状态（nil = 不显示）
    @Published var webStatus: String?
    @Published var errorText: String?
    @Published private(set) var tidePhase: TidePhase = .waiting
    /// 当前目标语言（弹窗顶部可改选，触发 onRetarget 重新翻译）
    @Published var targetLanguage: Language
    /// 正在朗读弹窗译文（Listen ⇄ Stop）
    @Published var isSpeaking = false
    /// 按钮上方的一行提示（例如没有可用音色）
    @Published var notice: String?
    /// 弹窗模式：翻译 / 名词解释（正文缓冲区共用 translation）
    @Published var mode: Mode = .translation

    /// 复制译文
    var onCopy: (() -> Void)?
    /// 替换原文（读模式可选；为 nil 时不显示）
    var onReplace: (() -> Void)?
    /// 用户在弹窗里改选目标语言时回调（按新目标重新翻译）
    var onRetarget: ((Language) -> Void)?
    /// 翻译失败后重试当前请求
    var onRetry: (() -> Void)?
    /// 朗读 / 停止朗读译文（为 nil 时不显示）
    var onSpeak: (() -> Void)?
    /// 弹窗关闭时取消仍在进行的请求
    var onDismiss: (() -> Void)?
    /// 翻译模式点 Explain（解释原文；为 nil 时不显示）
    var onExplain: (() -> Void)?
    /// 解释模式点 Translation（回到译文；为 nil 时不显示）
    var onShowTranslation: (() -> Void)?

    init(original: String, target: Language) {
        self.original = original
        self.targetLanguage = target
    }

    /// 阅读选项（新弹窗默认关闭；切换翻译/解释时重设）。
    /// phonetic = 词典音标；parsePhoneticLine = 模型首行是 /IPA/；paragraphize = 长段分段兜底
    func setReadingOptions(phonetic: String?, parsePhoneticLine: Bool, paragraphize: Bool) {
        dictPhonetic = phonetic
        parsesPhoneticLine = parsePhoneticLine
        paragraphizes = paragraphize
        refreshDisplay()
    }

    private func refreshDisplay() {
        var body = rawTranslation
        if parsesPhoneticLine {
            let split = ReadText.splitPhoneticLine(rawTranslation, finished: finished)
            if split.pending {
                body = ""  // 首行可能是还没写完的音标：先不显示
            } else {
                if !split.phonetic.isEmpty { modelPhonetic = split.phonetic }
                body = split.body
            }
        }
        replaceText = body
        let display = paragraphizes ? ReadText.paragraphize(body, streaming: !finished) : body
        if translation != display { translation = display }
        let shown = dictPhonetic ?? modelPhonetic
        if phonetic != shown { phonetic = shown }
    }

    func resetTranslation() {
        rawTranslation = ""
        modelPhonetic = nil
        finished = false
        refreshDisplay()
        isLoading = true
        isSearching = false
        errorText = nil
        notice = nil
        tidePhase = .waiting
    }

    func appendTranslation(_ delta: String) {
        guard !delta.isEmpty else { return }
        rawTranslation += delta
        refreshDisplay()
        isLoading = false
        tidePhase = .flowing
    }

    func finishTranslation() {
        finished = true
        refreshDisplay()  // 完成后：未闭合的音标行、末尾小段按最终文本处理
        isLoading = false
        tidePhase = translation.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty
            ? .failed : .settling
    }

    func finishTide() {
        if tidePhase == .settling { tidePhase = .complete }
    }

    func failTranslation(_ message: String) {
        isLoading = false
        errorText = message
        tidePhase = .failed
    }
}

/// 弹窗尺寸模式：定宽、正文随内容长到上限；本弹窗被拖过边缘后改为铺满面板，正文在框内滚动
struct PopupLayout: Equatable {
    var width: CGFloat = TypeTideTheme.Control.popupWidth
    var bodyMaxHeight: CGFloat = 260
    var fillsWindow = false
}

/// 用同一个 frame 修饰两种模式：避免 if/else 切换时重建子视图（拖动中的缩放条会丢事件）
private struct PopupFrame: ViewModifier {
    let layout: PopupLayout

    func body(content: Content) -> some View {
        content.frame(minWidth: layout.fillsWindow ? nil : layout.width,
                      maxWidth: layout.fillsWindow ? .infinity : layout.width,
                      maxHeight: layout.fillsWindow ? .infinity : nil,
                      alignment: .top)
    }
}

struct TranslationPopupView: View {
    @ObservedObject var model: TranslationPopupModel
    var layout = PopupLayout()
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    @State private var copied = false

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            header
            Divider()
            content
        }
        .modifier(PopupFrame(layout: layout))
        .background(Color(nsColor: .windowBackgroundColor))
        .clipShape(.rect(cornerRadius: TypeTideTheme.Radius.popup))
        .overlay(
            RoundedRectangle(cornerRadius: TypeTideTheme.Radius.popup)
                .stroke(Color.primary.opacity(0.12), lineWidth: 1)
        )
        .overlay(PopupResizeOverlay())
        .shadow(color: .black.opacity(0.18), radius: 16, x: 0, y: 6)
    }

    private var header: some View {
        HStack(spacing: 6) {
            Image(nsImage: BrandIcon.templateImage)
                .resizable()
                .scaledToFit()
                .frame(width: 14, height: 14)
                .foregroundStyle(TypeTideTheme.accent)
            // 解释模式标题带联网状态：TypeTide · 解释 · 已联网 / 未联网 / 联网未配置
            Text(model.mode == .explanation
                 ? L10n.text("TypeTide · Explain", "TypeTide · 解释") + (model.webStatus.map { " · " + $0 } ?? "")
                 : "TypeTide")
                .font(.system(size: 12, weight: .semibold))
                .foregroundStyle(.secondary)
                .lineLimit(1)
                .truncationMode(.tail)
            Spacer()
            targetMenu
            Button {
                PopupController.shared.close()
            } label: {
                Image(systemName: "xmark")
                    .font(.system(size: 10, weight: .medium))
                    .foregroundStyle(.secondary)
                    .frame(width: TypeTideTheme.Control.minimumHitSize,
                           height: TypeTideTheme.Control.minimumHitSize)
            }
            .buttonStyle(.plain)
            .help(L10n.text("Close", "关闭"))
            .accessibilityLabel(L10n.text("Close translation", "关闭翻译弹窗"))
        }
        .padding(.horizontal, 14)
        .padding(.vertical, 9)
        .background(PopupDragHandle())
    }

    /// 目标语言下拉：即时把当前译文重定向到任意语言（含第三种语言）
    private var targetMenu: some View {
        Menu {
            ForEach(Language.allCases) { lang in
                Button {
                    guard lang != model.targetLanguage else { return }
                    model.onRetarget?(lang)
                } label: {
                    if lang == model.targetLanguage {
                        Label(lang.displayName, systemImage: "checkmark")
                    } else {
                        Text(lang.displayName)
                    }
                }
            }
        } label: {
            HStack(spacing: 3) {
                Image(systemName: "globe")
                    .font(.system(size: 10))
                Text(model.targetLanguage.shortName)
                    .font(.system(size: 11, weight: .medium))
            }
            .foregroundStyle(.secondary)
            .padding(.horizontal, TypeTideTheme.Spacing.xSmall)
            .frame(minHeight: TypeTideTheme.Control.compactHeight)
            .background(.quaternary.opacity(0.55), in: .rect(cornerRadius: TypeTideTheme.Radius.control))
        }
        .menuStyle(.borderlessButton)
        .menuIndicator(.hidden)
        .fixedSize()
    }

    /// 译文完整后才允许朗读（流式输出中途不读半句）
    private var canSpeak: Bool {
        model.tidePhase == .settling || model.tidePhase == .complete
    }

    /// 解释模式且可回到译文（从翻译弹窗点 Explain 进入）
    private var showsBackToTranslation: Bool {
        model.mode == .explanation && model.onShowTranslation != nil
    }

    private var backToTranslationButton: some View {
        Button {
            model.onShowTranslation?()
        } label: {
            Label(L10n.text("Translation", "译文"), systemImage: "character.bubble")
                .font(.system(size: 12))
        }
        .buttonStyle(.bordered)
        .controlSize(.small)
        .accessibilityHint(L10n.text("Shows the translation again", "重新显示译文"))
    }

    @ViewBuilder
    private var content: some View {
        VStack(alignment: .leading, spacing: 10) {
            if let err = model.errorText {
                VStack(alignment: .leading, spacing: 10) {
                    Label(err, systemImage: "exclamationmark.triangle.fill")
                        .font(.system(size: 12))
                        .foregroundStyle(TypeTideTheme.warning)
                        .fixedSize(horizontal: false, vertical: true)
                    if model.onRetry != nil || showsBackToTranslation {
                        HStack {
                            Spacer()
                            if showsBackToTranslation {
                                backToTranslationButton
                            }
                            if model.onRetry != nil {
                                Button {
                                    model.onRetry?()
                                } label: {
                                    Label(L10n.text("Retry", "重试"), systemImage: "arrow.clockwise")
                                        .font(.system(size: 12))
                                }
                                .buttonStyle(.borderedProminent)
                                .controlSize(.small)
                            }
                        }
                    }
                }
            } else {
                ScrollView {
                    TideTranslationText(model: model, reduceMotion: reduceMotion)
                        .frame(maxWidth: .infinity, alignment: .leading)
                }
                .frame(maxHeight: layout.fillsWindow ? .infinity : layout.bodyMaxHeight)
            }

            if let notice = model.notice, model.errorText == nil {
                Label(notice, systemImage: "speaker.slash.fill")
                    .font(.system(size: 11))
                    .foregroundStyle(TypeTideTheme.warning)
                    .fixedSize(horizontal: false, vertical: true)
            }

            if !model.translation.isEmpty && model.errorText == nil {
                HStack(spacing: 10) {
                    Spacer()
                    if model.mode == .translation, model.onExplain != nil, canSpeak {
                        Button {
                            model.onExplain?()
                        } label: {
                            Label(L10n.text("Explain", "解释"), systemImage: "book")
                                .font(.system(size: 12))
                        }
                        .buttonStyle(.bordered)
                        .controlSize(.small)
                        .accessibilityHint(L10n.text("Explains the original text with the explanation model", "使用解释模型说明原文含义"))
                    }
                    if showsBackToTranslation {
                        backToTranslationButton
                    }
                    if model.onSpeak != nil && canSpeak {
                        Button {
                            model.onSpeak?()
                        } label: {
                            Label(model.isSpeaking ? L10n.text("Stop", "停止") : L10n.text("Listen", "朗读"),
                                  systemImage: model.isSpeaking ? "stop.fill" : "speaker.wave.2")
                                .font(.system(size: 12))
                        }
                        .buttonStyle(.bordered)
                        .controlSize(.small)
                        .accessibilityHint(L10n.text("Reads the translation aloud with a system voice", "使用系统语音朗读译文"))
                    }
                    Button {
                        model.onCopy?()
                        copied = true
                        Task { @MainActor in
                            try? await Task.sleep(for: .seconds(1.2))
                            copied = false
                        }
                    } label: {
                        Label(copied ? L10n.text("Copied", "已复制") : L10n.text("Copy", "复制"),
                              systemImage: copied ? "checkmark" : "doc.on.doc")
                            .font(.system(size: 12))
                    }
                    .buttonStyle(.bordered)
                    .controlSize(.small)
                    .accessibilityHint(L10n.text("Copies the complete translation to the clipboard", "将完整译文复制到剪贴板"))

                    if model.onReplace != nil {
                        Button {
                            model.onReplace?()
                        } label: {
                            Label(L10n.text("Replace", "替换"), systemImage: "arrow.left.arrow.right")
                                .font(.system(size: 12))
                        }
                        .buttonStyle(.borderedProminent)
                        .controlSize(.small)
                    }
                }
            }
        }
        .padding(.horizontal, 14)
        .padding(.vertical, 12)
        .frame(maxWidth: .infinity, alignment: .leading)
    }
}

private struct TideTranslationText: View {
    @ObservedObject var model: TranslationPopupModel
    let reduceMotion: Bool

    static func paragraphs(_ text: String) -> [String] {
        text.components(separatedBy: "\n\n")
            .map { $0.trimmingCharacters(in: .newlines) }
            .filter { !$0.isEmpty }
    }

    private var isMoving: Bool {
        switch model.tidePhase {
        case .waiting, .flowing, .settling: true
        case .complete, .failed: false
        }
    }

    var body: some View {
        ZStack(alignment: .leading) {
            VStack(alignment: .leading, spacing: 7) {
                if let phonetic = model.phonetic {
                    Text(phonetic)
                        .foregroundStyle(.secondary)
                        .textSelection(.enabled)
                }
                if model.translation.isEmpty {
                    Text(model.original)
                        .foregroundStyle(.secondary.opacity(0.48))
                    if model.isSearching {
                        Label(L10n.text("Searching the web", "正在联网搜索"), systemImage: "globe")
                            .font(.system(size: 12))
                            .foregroundStyle(.secondary)
                    }
                } else {
                    // 按空行拆段，段间留白（与 Windows 半行段距一致）
                    ForEach(Array(Self.paragraphs(model.translation).enumerated()), id: \.offset) { _, paragraph in
                        Text(paragraph)
                            .foregroundStyle(.primary)
                            .textSelection(.enabled)
                    }
                    .transition(.opacity)
                }
            }
            .font(.system(size: 14))
            .fixedSize(horizontal: false, vertical: true)

            if isMoving {
                if reduceMotion {
                    HStack {
                        Spacer()
                        ProgressView().controlSize(.small)
                    }
                } else {
                    TideParticleWave(phase: model.tidePhase)
                        .allowsHitTesting(false)
                        .accessibilityHidden(true)
                }
            }
        }
        .frame(minHeight: 24)
        .accessibilityElement(children: .combine)
        .accessibilityLabel(model.translation.isEmpty
            ? (model.isSearching ? L10n.text("Searching the web", "正在联网搜索")
               : model.mode == .explanation ? L10n.text("Explaining", "正在解释") : L10n.text("Translating", "正在翻译"))
            : (model.mode == .explanation ? L10n.text("Explanation", "解释") : L10n.text("Translation", "译文")))
        .accessibilityValue(model.translation.isEmpty ? model.original : model.translation)
        .animation(reduceMotion ? .easeOut(duration: 0.16) : .easeInOut(duration: 0.28),
                   value: model.translation.isEmpty)
    }
}

private struct TideParticleWave: View {
    let phase: TranslationPopupModel.TidePhase

    var body: some View {
        TimelineView(.animation(minimumInterval: 1.0 / 30.0)) { context in
            Canvas { graphics, size in
                guard size.width > 0, size.height > 0 else { return }
                let seconds = context.date.timeIntervalSinceReferenceDate
                let speed = phase == .settling ? 1.8 : 0.78
                let progress = (seconds * speed).truncatingRemainder(dividingBy: 1.0)
                let frontier = CGFloat(progress) * (size.width + 70) - 24

                for index in 0..<32 {
                    let row = index % 7
                    let trail = index / 7
                    let x = frontier - CGFloat(trail * 13) - CGFloat(row % 2) * 4
                    let normalizedRow = CGFloat(row) / 6
                    let wave = sin(CGFloat(seconds * 4.2) + CGFloat(index) * 0.72) * 5
                    let y = normalizedRow * max(1, size.height - 6) + 3 + wave
                    guard x > -8, x < size.width + 8 else { continue }

                    let radius = CGFloat(1.2 + Double((index * 7) % 5) * 0.27)
                    let fade = max(0.15, 0.78 - Double(trail) * 0.13)
                    let color = index.isMultiple(of: 3)
                        ? Color.cyan.opacity(fade)
                        : TypeTideTheme.accent.opacity(fade)
                    graphics.fill(
                        Path(ellipseIn: CGRect(x: x - radius, y: y - radius,
                                              width: radius * 2, height: radius * 2)),
                        with: .color(color)
                    )
                }
            }
        }
        .mask(
            LinearGradient(colors: [.clear, .white, .white, .clear],
                           startPoint: .leading, endPoint: .trailing)
        )
    }
}
