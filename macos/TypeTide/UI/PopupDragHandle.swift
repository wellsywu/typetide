//
//  PopupDragHandle.swift
//  TypeTide
//
//  弹窗标题栏拖动区：在空白处按下即拖动整个无边框面板（不激活面板，不抢焦点）。
//

import SwiftUI
import AppKit

struct PopupDragHandle: NSViewRepresentable {
    func makeNSView(context: Context) -> DragView { DragView() }
    func updateNSView(_ nsView: DragView, context: Context) {}

    final class DragView: NSView {
        override var mouseDownCanMoveWindow: Bool { true }
        override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }
        override func mouseDown(with event: NSEvent) { window?.performDrag(with: event) }
        override func resetCursorRects() { addCursorRect(bounds, cursor: .openHand) }
    }
}
