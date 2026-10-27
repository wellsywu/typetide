//
//  ThemedButton.h — 暗色模式下复选框/单选框的文字自绘。
//  DarkMode_Explorer 主题画这两类控件的文字时不理会 WM_CTLCOLORBTN，
//  文字几乎是黑色；圆圈/方框仍交给主题画，只接管文字颜色。
//
#pragma once
#include <windows.h>
#include <commctrl.h>
#include <optional>

namespace themedbutton {

/// 复选框或单选框（这两类按钮的主题文字不受 WM_CTLCOLORBTN 控制）。
bool IsCheckOrRadio(HWND button);

/// 处理按钮的 NM_CUSTOMDRAW。不是复选框/单选框时返回 nullopt，交给默认绘制。
std::optional<LRESULT> CustomDraw(const NMCUSTOMDRAW& cd, COLORREF text, COLORREF disabledText,
                                  HBRUSH background);

} // namespace themedbutton
