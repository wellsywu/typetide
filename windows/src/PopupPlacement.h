//
//  PopupPlacement.h — 弹窗定位纯函数（便于自检）。
//
#pragma once
#include <windows.h>
#include <algorithm>

namespace popupplacement {

// 弹窗尺寸设置的取值范围（逻辑像素，与 macOS 一致）
constexpr int kMinWidth = 360;
constexpr int kMinHeight = 200;
constexpr int kLimitMax = 1200;
constexpr int kDefaultMaxWidth = 520;
constexpr int kDefaultMaxHeight = 440;

/// 设置里的最大宽/高：越界回落默认值
inline int SanitizeMaxWidth(int v) { return v >= kMinWidth && v <= kLimitMax ? v : kDefaultMaxWidth; }
inline int SanitizeMaxHeight(int v) { return v >= kMinHeight && v <= kLimitMax ? v : kDefaultMaxHeight; }

/// 记住的手动尺寸：0 = 自动；其余夹进 [最小, 上限]
inline int SanitizeManualSize(int v, int minimum) { return v <= 0 ? 0 : std::clamp(v, minimum, kLimitMax); }

/// 把 width×height 夹进 [minW, maxW]×[minH, maxH]，再夹进工作区（四周留 margin）。
/// 下限优先于上限（上限小于下限时取下限）。
inline SIZE ClampSize(int width, int height, int minW, int minH, int maxW, int maxH,
                      const RECT& wa, int margin) {
    const int areaW = (int)(wa.right - wa.left) - margin * 2;
    const int areaH = (int)(wa.bottom - wa.top) - margin * 2;
    const int hiW = std::max(minW, std::min(maxW, areaW));
    const int hiH = std::max(minH, std::min(maxH, areaH));
    return SIZE{std::clamp(width, minW, hiW), std::clamp(height, minH, hiH)};
}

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
