#include "ThemedButton.h"
#include <uxtheme.h>
#include <vssym32.h>
#include <string>

namespace themedbutton {

bool IsCheckOrRadio(HWND button) {
    wchar_t cls[16]{};
    GetClassNameW(button, cls, (int)std::size(cls));
    if (_wcsicmp(cls, L"Button") != 0) return false;
    switch (GetWindowLongW(button, GWL_STYLE) & BS_TYPEMASK) {
    case BS_CHECKBOX: case BS_AUTOCHECKBOX: case BS_3STATE: case BS_AUTO3STATE:
    case BS_RADIOBUTTON: case BS_AUTORADIOBUTTON:
        return true;
    default:
        return false;
    }
}

std::optional<LRESULT> CustomDraw(const NMCUSTOMDRAW& cd, COLORREF text, COLORREF disabledText,
                                  HBRUSH background) {
    const HWND button = cd.hdr.hwndFrom;
    if (!IsCheckOrRadio(button)) return std::nullopt;
    if (cd.dwDrawStage != CDDS_PREPAINT) return CDRF_DODEFAULT;

    const LONG type = GetWindowLongW(button, GWL_STYLE) & BS_TYPEMASK;
    const bool radio = type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON;
    const LRESULT check = SendMessageW(button, BM_GETCHECK, 0, 0);
    const bool disabled = (cd.uItemState & CDIS_DISABLED) || !IsWindowEnabled(button);
    const bool pressed = (cd.uItemState & CDIS_SELECTED) != 0;
    const bool hot = (cd.uItemState & CDIS_HOT) != 0;
    const bool cues = (cd.uItemState & CDIS_SHOWKEYBOARDCUES) != 0;
    const int dpi = (int)GetDpiForWindow(button);
    const HDC dc = cd.hdc;
    RECT rc = cd.rc;
    FillRect(dc, &rc, background);

    // 主题状态编号：未选中 1..4、选中 5..8、半选 9..12（normal/hot/pressed/disabled）
    const int offset = disabled ? 3 : pressed ? 2 : hot ? 1 : 0;
    const int base = check == BST_CHECKED ? 5 : (check == BST_INDETERMINATE && !radio) ? 9 : 1;
    const int part = radio ? BP_RADIOBUTTON : BP_CHECKBOX;
    SIZE glyph{MulDiv(13, dpi, 96), MulDiv(13, dpi, 96)};
    const HTHEME theme = GetWindowTheme(button);
    if (theme) GetThemePartSize(theme, dc, part, base + offset, nullptr, TS_DRAW, &glyph);
    RECT glyphRect{rc.left, rc.top + (rc.bottom - rc.top - glyph.cy) / 2, rc.left + glyph.cx, 0};
    glyphRect.bottom = glyphRect.top + glyph.cy;
    if (theme) {
        DrawThemeBackground(theme, dc, part, base + offset, &glyphRect, nullptr);
    } else {
        UINT state = (radio ? DFCS_BUTTONRADIO : DFCS_BUTTONCHECK) |
                     (check == BST_CHECKED ? DFCS_CHECKED : 0) | (disabled ? DFCS_INACTIVE : 0) |
                     (pressed ? DFCS_PUSHED : 0);
        DrawFrameControl(dc, &glyphRect, DFC_BUTTON, state);
    }

    const int length = GetWindowTextLengthW(button);
    std::wstring label(static_cast<size_t>(length) + 1, L'\0');
    label.resize(GetWindowTextW(button, label.data(), length + 1));
    RECT textRect{glyphRect.right + MulDiv(4, dpi, 96), rc.top, rc.right, rc.bottom};
    const HFONT font = (HFONT)SendMessageW(button, WM_GETFONT, 0, 0);
    const HGDIOBJ oldFont = font ? SelectObject(dc, font) : nullptr;
    const UINT flags = DT_SINGLELINE | DT_VCENTER | (cues ? 0 : DT_HIDEPREFIX);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, disabled ? disabledText : text);
    DrawTextW(dc, label.c_str(), -1, &textRect, flags);
    if ((cd.uItemState & CDIS_FOCUS) && cues) {
        RECT focus = textRect;
        DrawTextW(dc, label.c_str(), -1, &focus, flags | DT_CALCRECT);
        const int height = focus.bottom - focus.top;
        focus.top = textRect.top + (textRect.bottom - textRect.top - height) / 2;
        focus.bottom = focus.top + height;
        InflateRect(&focus, 1, 1);
        DrawFocusRect(dc, &focus);
    }
    if (oldFont) SelectObject(dc, oldFont);
    return CDRF_SKIPDEFAULT;
}

} // namespace themedbutton
