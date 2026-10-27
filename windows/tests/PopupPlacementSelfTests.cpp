#include "SelfTests.h"
#include "PopupPlacement.h"
#include "PopupWindow.h"
#include "TestSupport.h"

using selftest::Check;

void RunPopupPlacementSelfTests() {
    printf("[popup placement]\n");
    const RECT wa{0, 0, 1920, 1040};
    POINT kept = popupplacement::ClampToWorkArea(100, 200, 420, 300, wa, 8);
    Check(kept.x == 100 && kept.y == 200, "position inside work area is kept");
    POINT right = popupplacement::ClampToWorkArea(1800, 200, 420, 300, wa, 8);
    Check(right.x == 1920 - 420 - 8 && right.y == 200, "clamped to right edge");
    POINT bottom = popupplacement::ClampToWorkArea(100, 1000, 420, 300, wa, 8);
    Check(bottom.y == 1040 - 300 - 8, "clamped to bottom edge");
    POINT topLeft = popupplacement::ClampToWorkArea(-50, -50, 420, 300, wa, 8);
    Check(topLeft.x == 8 && topLeft.y == 8, "clamped to top-left");
    const RECT second{1920, 0, 3840, 1080};
    POINT other = popupplacement::ClampToWorkArea(2000, 100, 420, 300, second, 8);
    Check(other.x == 2000 && other.y == 100, "second monitor position is kept");

    auto& popup = PopupWindow::shared();
    HWND foreground = GetForegroundWindow();
    popup.show(L"drag test", Language::English, RECT{100, 100, 200, 120}, false);
    HWND window = nullptr;
    while ((window = FindWindowExW(nullptr, window, L"TypeTidePopup", nullptr))) {
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        if (process == GetCurrentProcessId()) break;
    }
    Check(window != nullptr, "drag test popup created");
    if (!window) return;
    RECT before{}, moved{}, updated{};
    GetWindowRect(window, &before);
    SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(20, 18));
    SendMessageW(window, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(100, 58));
    GetWindowRect(window, &moved);
    Check(moved.left == before.left + 80 && moved.top == before.top + 40,
          "header drag moves popup by pointer delta");
    SendMessageW(window, WM_LBUTTONUP, 0, MAKELPARAM(20, 18));
    popup.appendDelta(L"Translated text");
    popup.finishTranslation();
    GetWindowRect(window, &updated);
    Check(updated.left == moved.left && updated.top == moved.top,
          "streaming and completion preserve dragged position");
    SendMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(160, 80));
    GetWindowRect(window, &updated);
    Check(updated.left == moved.left && updated.top == moved.top,
          "mouse release stops dragging");
    SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(20, 50));
    SendMessageW(window, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(100, 80));
    GetWindowRect(window, &updated);
    Check(updated.left == moved.left && updated.top == moved.top,
          "body interaction does not start dragging");
    SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(20, 18));
    SendMessageW(window, WM_CANCELMODE, 0, 0);
    SendMessageW(window, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(100, 58));
    GetWindowRect(window, &updated);
    Check(updated.left == moved.left && updated.top == moved.top && GetCapture() != window,
          "cancel releases capture and stops dragging");
    Check(GetForegroundWindow() == foreground, "drag preserves foreground application");
    popup.close();
}
