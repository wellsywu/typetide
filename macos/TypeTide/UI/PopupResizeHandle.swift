//
//  PopupResizeHandle.swift
//  TypeTide
//
//  弹窗边缘缩放：左、右、下三条透明感应条（上边是标题栏拖动区）。
//  拖动时由 PopupController 改面板尺寸并记住，不激活面板、不抢焦点。
//

import SwiftUI
import AppKit

struct PopupResizeEdges: OptionSet {
    let rawValue: Int
    static let left = PopupResizeEdges(rawValue: 1)
    static let right = PopupResizeEdges(rawValue: 2)
    static let bottom = PopupResizeEdges(rawValue: 4)
}

/// 叠在弹窗上的三条缩放感应条；中间区域不拦截点击
struct PopupResizeOverlay: View {
    private let grip: CGFloat = 5

    var body: some View {
        ZStack {
            HStack(spacing: 0) {
                PopupResizeHandle(edges: .left).frame(width: grip)
                Spacer(minLength: 0)
                PopupResizeHandle(edges: .right).frame(width: grip)
            }
            VStack(spacing: 0) {
                Spacer(minLength: 0)
                PopupResizeHandle(edges: .bottom).frame(height: grip)
            }
        }
    }
}

struct PopupResizeHandle: NSViewRepresentable {
    let edges: PopupResizeEdges

    func makeNSView(context: Context) -> ResizeView {
        let view = ResizeView()
        view.edges = edges
        return view
    }

    func updateNSView(_ nsView: ResizeView, context: Context) { nsView.edges = edges }

    final class ResizeView: NSView {
        var edges: PopupResizeEdges = []
        private var startFrame: NSRect = .zero
        private var startMouse: NSPoint = .zero

        override var mouseDownCanMoveWindow: Bool { false }
        override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }
        override func resetCursorRects() {
            addCursorRect(bounds, cursor: edges.contains(.bottom) ? .resizeUpDown : .resizeLeftRight)
        }
        override func mouseDown(with event: NSEvent) {
            startFrame = window?.frame ?? .zero
            startMouse = NSEvent.mouseLocation
        }
        override func mouseDragged(with event: NSEvent) {
            let now = NSEvent.mouseLocation
            PopupController.shared.resize(edges: edges, from: startFrame,
                                          by: CGVector(dx: now.x - startMouse.x, dy: now.y - startMouse.y))
        }
        override func mouseUp(with event: NSEvent) { PopupController.shared.endResize() }
    }
}
