//
//  PopupPlacement.h — 弹窗定位纯函数（便于自检）。
//
#pragma once
#include <windows.h>
#include <algorithm>

namespace popupplacement {

/// 把左上角 (x,y)、尺寸 width×height 的窗口夹进工作区 wa（四周留 margin），返回新左上角。
/// 窗口比工作区还大时贴左/上边。
inline POINT ClampToWorkArea(int x, int y, int width, int height, const RECT& wa, int margin) {
    const int cx = std::max((int)wa.left + margin, std::min(x, (int)wa.right - width - margin));
    const int cy = std::max((int)wa.top + margin, std::min(y, (int)wa.bottom - height - margin));
    return POINT{cx, cy};
}

/// 选区高度超过工作区 1/3 时（上下都放不下弹窗），改用夹进选区的鼠标位置作锚点。
inline RECT EffectiveAnchor(const RECT& anchor, POINT cursor, const RECT& wa, int lineHeight) {
    if ((anchor.bottom - anchor.top) * 3 <= wa.bottom - wa.top) return anchor;
    const int x = std::clamp((int)cursor.x, (int)anchor.left, std::max((int)anchor.left, (int)anchor.right - 1));
    const int y = std::clamp((int)cursor.y, (int)anchor.top, std::max((int)anchor.top, (int)anchor.bottom - 1));
    return RECT{x, y - lineHeight / 2, x + 1, y + lineHeight / 2};
}

/// 弹窗打开时一次性决定的位置：(x, y) 是此后固定不动的左上角，
/// maxHeight 是向下最多能长到的高度。
struct Frame {
    int x = 0;
    int y = 0;
    int maxHeight = 0;
    bool above = false;
};

/// 下方放得下 reserveHeight 就放下方；否则上方放得下就放上方并预留该高度；
/// 都放不下时放空间更大的一侧；那一侧也不足 minHeight 时压在工作区内。
inline Frame ChooseFrame(const RECT& anchor, int width, int reserveHeight, int minHeight,
                         const RECT& wa, int gap) {
    Frame f;
    f.x = std::max((int)wa.left + gap, std::min((int)anchor.left, (int)wa.right - width - gap));
    const int belowTop = anchor.bottom + gap;
    const int below = (int)wa.bottom - gap - belowTop;
    const int above = (int)anchor.top - gap - ((int)wa.top + gap);
    if (reserveHeight <= below || (below >= above && below >= minHeight)) {
        f.y = belowTop;
        f.maxHeight = below;
    } else if (above >= minHeight) {
        f.above = true;
        f.maxHeight = std::min(reserveHeight, above);
        f.y = anchor.top - gap - f.maxHeight;
    } else {
        f.y = std::max((int)wa.top + gap, std::min(belowTop, (int)wa.bottom - gap - minHeight));
        f.maxHeight = (int)wa.bottom - gap - f.y;
    }
    return f;
}

} // namespace popupplacement
