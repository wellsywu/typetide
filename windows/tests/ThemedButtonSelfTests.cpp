#include "SelfTests.h"
#include "ThemedButton.h"
#include "TestSupport.h"
#include <uxtheme.h>
#include <cstdio>

using selftest::Check;

namespace {

struct Render {
    std::optional<LRESULT> result;
    int brightTextPixels = 0;  // 文字区域里亮度 > 180 的像素
    int glyphPixels = 0;       // 勾选框区域里非背景色的像素
};

// 用白字黑底在内存位图里画一个按钮，统计文字与勾选框是否真的画出来
Render RenderButton(DWORD style, bool enabled) {
    Render r;
    HWND parent = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 240, 40, nullptr, nullptr,
                                  GetModuleHandleW(nullptr), nullptr);
    HWND button = CreateWindowExW(0, L"BUTTON", L"Same as translation", WS_CHILD | style,
                                  0, 0, 220, 24, parent, (HMENU)7, GetModuleHandleW(nullptr), nullptr);
    if (!parent || !button) return r;
    SetWindowTheme(button, L"DarkMode_Explorer", nullptr);
    SendMessageW(button, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), FALSE);
    SendMessageW(button, BM_SETCHECK, BST_CHECKED, 0);
    EnableWindow(button, enabled);

    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), 220, -24, 1, 32, BI_RGB};
    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HDC dc = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    HGDIOBJ oldBmp = SelectObject(dc, bmp);
    HBRUSH black = (HBRUSH)GetStockObject(BLACK_BRUSH);

    NMCUSTOMDRAW cd{};
    cd.hdr = {button, 7, (UINT)NM_CUSTOMDRAW};
    cd.dwDrawStage = CDDS_PREPAINT;
    cd.hdc = dc;
    cd.rc = {0, 0, 220, 24};
    r.result = themedbutton::CustomDraw(cd, RGB(0xF2, 0xF2, 0xF2), RGB(0x9A, 0x9A, 0x9F), black);
    GdiFlush();

    const auto* px = static_cast<const DWORD*>(bits);
    const int dpi = (int)GetDpiForWindow(button);
    const int glyphRight = MulDiv(18, dpi, 96);
    for (int y = 0; y < 24; ++y) {
        for (int x = 0; x < 220; ++x) {
            const DWORD c = px[y * 220 + x];
            const int lum = (int)(((c >> 16) & 0xFF) * 3 + ((c >> 8) & 0xFF) * 6 + (c & 0xFF)) / 10;
            if (x < glyphRight && (c & 0xFFFFFF) != 0) ++r.glyphPixels;
            if (x >= glyphRight + 2 && lum > 180) ++r.brightTextPixels;
        }
    }
    SelectObject(dc, oldBmp);
    DeleteObject(bmp);
    DeleteDC(dc);
    DestroyWindow(parent);
    return r;
}

} // namespace

void RunThemedButtonSelfTests() {
    printf("[dark check buttons]\n");
    const Render check = RenderButton(BS_AUTOCHECKBOX, true);
    Check(check.result == CDRF_SKIPDEFAULT, "check box is custom drawn");
    Check(check.brightTextPixels > 20, "check box label uses the light text colour",
          std::to_string(check.brightTextPixels));
    Check(check.glyphPixels > 10, "check box glyph is drawn", std::to_string(check.glyphPixels));

    const Render radio = RenderButton(BS_AUTORADIOBUTTON, true);
    Check(radio.result == CDRF_SKIPDEFAULT && radio.brightTextPixels > 20,
          "radio button label uses the light text colour", std::to_string(radio.brightTextPixels));

    const Render disabled = RenderButton(BS_AUTORADIOBUTTON, false);
    Check(disabled.result == CDRF_SKIPDEFAULT && disabled.brightTextPixels == 0,
          "disabled label uses the secondary colour", std::to_string(disabled.brightTextPixels));

    const Render push = RenderButton(BS_PUSHBUTTON, true);
    Check(!push.result.has_value(), "push buttons keep their default drawing");
}
