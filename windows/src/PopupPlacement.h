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

} // namespace popupplacement
