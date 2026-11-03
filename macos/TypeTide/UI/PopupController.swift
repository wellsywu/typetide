//
//  PopupController.swift
//  TypeTide
//
//  管理单个翻译弹窗 NSPanel：定位、显示、尺寸（设置的宽高，拖边缘写回设置）、关闭方式。
//

import AppKit
import SwiftUI

@MainActor
final class PopupController {
    static let shared = PopupController()
    private init() {}

    private var panel: NSPanel?
    private var hostingView: NSHostingView<TranslationPopupView>?
    private(set) var currentModel: TranslationPopupModel?
    private var layout = PopupLayout()
    private var resizedSize: CGSize?
    private var resizedEdges: PopupResizeEdges = []
    private var clickMonitor: Any?
    private var keyMonitor: Any?
    private var globalKeyMonitor: Any?

    private let estimatedHeight: CGFloat = 176
    /// 标题栏 + 按钮行等非正文部分的大致高度，用于把"最大高度"换算成正文上限
    private static let chromeHeight: CGFloat = 150

    /// 在锚点附近显示弹窗，返回可写入流式结果的 model。
    /// 仅手动关闭模式下若弹窗还开着，复用它：只换内容，位置与尺寸不变。
    @discardableResult
    func show(original: String, target: Language, anchor: NSRect, onReplace: (() -> Void)?,
              dismissOnInteraction: Bool = true) -> TranslationPopupModel {
        let keepOpen = dismissOnInteraction && AppSettings.popupDismiss == .manual

        let model = TranslationPopupModel(original: original, target: target)
        model.onReplace = onReplace
        model.onCopy = { [weak model] in
            guard let model else { return }
            NSPasteboard.general.clearContents()
            NSPasteboard.general.setString(model.translation, forType: .string)
        }

        if keepOpen, panel != nil, let hostingView {
            // 与关闭时一样通知旧请求结束（取消流、停止朗读）
            let dismiss = currentModel?.onDismiss
            currentModel = model
            dismiss?()
            hostingView.rootView = TranslationPopupView(model: model, layout: layout)
            return model
        }

        close()
        layout = Self.currentLayout()
        let size = CGSize(width: layout.width, height: estimatedHeight)
        let panel = NSPanel(contentRect: computeFrame(anchor: anchor, size: size),
                            styleMask: [.borderless, .nonactivatingPanel],
                            backing: .buffered, defer: false)
        panel.level = .floating
        panel.isOpaque = false
        panel.backgroundColor = .clear
        panel.hasShadow = false
        panel.isMovableByWindowBackground = false
        panel.hidesOnDeactivate = false
        panel.collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary]
        let hosting = NSHostingView(rootView: TranslationPopupView(model: model, layout: layout))
        // 自动尺寸：面板跟随内容；手动尺寸：面板大小由我们决定，内容铺满
        hosting.sizingOptions = .standardBounds
        panel.contentView = hosting
        panel.orderFrontRegardless()

        self.panel = panel
        hostingView = hosting
        currentModel = model
        if dismissOnInteraction { installDismissMonitors(clickOutside: !keepOpen) }
        return model
    }

    func close() {
        endResize()
        removeMonitors()
        let dismiss = currentModel?.onDismiss
        panel?.orderOut(nil)
        panel = nil
        hostingView = nil
        currentModel = nil
        dismiss?()
    }

    var isVisible: Bool { panel != nil }

    // MARK: 尺寸

    /// 由设置得出的布局：宽 = 设置值（nil 用默认宽度）；正文随内容长到高度上限（nil 只受屏幕限制）
    static func currentLayout() -> PopupLayout {
        AppSettings.migrateLegacyPopupSize()
        let visible = NSScreen.main?.visibleFrame ?? NSRect(x: 0, y: 0, width: 1440, height: 900)
        var layout = PopupLayout()
        let width = AppSettings.popupMaxWidth ?? TypeTideTheme.Control.popupWidth
        layout.width = min(max(width, PopupSizeLimits.minWidth), visible.width - 16)
        let height = min(AppSettings.popupMaxHeight ?? visible.height, visible.height - 16)
        layout.bodyMaxHeight = max(80, height - chromeHeight)
        return layout
    }

    /// 拖边缘缩放（PopupResizeHandle 调用）。顶边固定；拖左边时右边固定。
    func resize(edges: PopupResizeEdges, from start: NSRect, by delta: CGVector) {
        guard let panel, let hostingView, let model = currentModel else { return }
        if !layout.fillsWindow {
            // 第一次拖动：停止跟随内容，改为铺满面板
            layout.fillsWindow = true
            hostingView.sizingOptions = []
            hostingView.rootView = TranslationPopupView(model: model, layout: layout)
        }
        var width = start.width, height = start.height
        if edges.contains(.right) { width += delta.dx }
        if edges.contains(.left) { width -= delta.dx }
        if edges.contains(.bottom) { height -= delta.dy }  // 屏幕坐标 y 向上：往下拖 dy 为负
        let visible = panel.screen?.visibleFrame ?? start
        let size = PopupSizeLimits.clamp(CGSize(width: width, height: height),
                                         maxWidth: PopupSizeLimits.limitMax,
                                         maxHeight: PopupSizeLimits.limitMax,
                                         visible: visible, margin: 8)
        let x = edges.contains(.left) ? start.maxX - size.width : start.minX
        panel.setFrame(NSRect(x: x, y: start.maxY - size.height, width: size.width, height: size.height),
                       display: true)
        resizedSize = size
        resizedEdges.formUnion(edges)
    }

    /// 松手时把拖到的那一维写回宽高设置（只拖宽度时高度上限不变），之后的弹窗沿用
    func endResize() {
        guard let size = resizedSize else { return }
        resizedSize = nil
        if !resizedEdges.isDisjoint(with: [.left, .right]) { AppSettings.popupMaxWidth = size.width }
        if resizedEdges.contains(.bottom) { AppSettings.popupMaxHeight = size.height }
        resizedEdges = []
    }

    private func computeFrame(anchor: NSRect, size: CGSize) -> NSRect {
        let screen = NSScreen.screens.first { $0.frame.contains(NSPoint(x: anchor.midX, y: anchor.midY)) }
            ?? NSScreen.main ?? NSScreen.screens.first
        let visible = screen?.visibleFrame ?? NSRect(x: 0, y: 0, width: 1440, height: 900)
        let width = min(size.width, visible.width - 16)
        let height = min(size.height, visible.height - 16)

        var x = anchor.origin.x
        // 默认在文字下方
        var y = anchor.origin.y - height - 8
        // 下方放不下 → 放上方
        if y < visible.minY + 8 {
            y = anchor.origin.y + anchor.height + 8
        }
        x = max(visible.minX + 8, min(x, visible.maxX - width - 8))
        y = max(visible.minY + 8, min(y, visible.maxY - height - 8))
        return NSRect(x: x, y: y, width: width, height: height)
    }

    // MARK: 关闭方式

    /// clickOutside：点外部或 Esc 关闭；仅手动：只有 ✕ 或 Esc。
    /// 面板不会成为键盘焦点，常驻时另加全局 Esc 监视（只观察，不吞按键）。
    private func installDismissMonitors(clickOutside: Bool) {
        if clickOutside {
            clickMonitor = NSEvent.addGlobalMonitorForEvents(matching: [.leftMouseDown, .rightMouseDown]) { [weak self] _ in
                Task { @MainActor in self?.close() }
            }
        } else {
            globalKeyMonitor = NSEvent.addGlobalMonitorForEvents(matching: [.keyDown]) { [weak self] event in
                guard event.keyCode == 53 else { return }  // Escape
                Task { @MainActor in self?.close() }
            }
        }
        keyMonitor = NSEvent.addLocalMonitorForEvents(matching: [.keyDown]) { [weak self] event in
            if event.keyCode == 53 { // Escape
                Task { @MainActor in self?.close() }
                return nil
            }
            return event
        }
    }

    private func removeMonitors() {
        if let clickMonitor { NSEvent.removeMonitor(clickMonitor) }
        if let keyMonitor { NSEvent.removeMonitor(keyMonitor) }
        if let globalKeyMonitor { NSEvent.removeMonitor(globalKeyMonitor) }
        clickMonitor = nil
        keyMonitor = nil
        globalKeyMonitor = nil
    }
}
