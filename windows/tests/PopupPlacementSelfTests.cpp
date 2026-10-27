#include "SelfTests.h"
#include "PopupPlacement.h"
#include "PopupWindow.h"
#include "TestSupport.h"

using selftest::Check;

namespace {

HWND OwnPopupWindow() {
    HWND window = nullptr;
    while ((window = FindWindowExW(nullptr, window, L"TypeTidePopup", nullptr))) {
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        if (process == GetCurrentProcessId()) return window;
    }
    return nullptr;
}

std::string RectText(const RECT& r) {
    return "(" + std::to_string(r.left) + "," + std::to_string(r.top) + "," + std::to_string(r.right) + "," +
           std::to_string(r.bottom) + ")";
}

// 直接触发合并重排定时器。不泵消息：泵消息会让全局"点外部关闭"钩子
// 处理本机真实的鼠标点击，把测试弹窗关掉。
void FlushLayout(HWND window) {
    SendMessageW(window, WM_TIMER, PopupWindow::kLayoutTimerId, 0);
}

void RunPlacementRuleSelfTests() {
    const RECT wa{0, 0, 1920, 1040};
    const RECT line{400, 300, 600, 320};
    const RECT same = popupplacement::EffectiveAnchor(line, POINT{10, 10}, wa, 20);
    Check(EqualRect(&line, &same) != FALSE, "short selection keeps its own anchor");
    const RECT tall{400, 100, 900, 900};
    const RECT pointer = popupplacement::EffectiveAnchor(tall, POINT{650, 500}, wa, 20);
    Check(pointer.left == 650 && pointer.top == 490 && pointer.bottom == 510,
          "tall selection anchors to the pointer");
    const RECT clamped = popupplacement::EffectiveAnchor(tall, POINT{50, 1000}, wa, 20);
    Check(clamped.left == 400 && clamped.top == 899 - 10, "pointer outside a tall selection is clamped into it");

    auto below = popupplacement::ChooseFrame(line, 420, 300, 120, wa, 8);
    Check(!below.above && below.y == 328 && below.maxHeight == 1040 - 8 - 328,
          "room below opens below the selection");
    const RECT low{400, 900, 600, 920};
    auto above = popupplacement::ChooseFrame(low, 420, 300, 120, wa, 8);
    Check(above.above && above.maxHeight == 300 && above.y == 900 - 8 - 300,
          "no room below opens above with the reserved height");
    auto shortAbove = popupplacement::ChooseFrame(RECT{400, 200, 600, 220}, 420, 900, 120,
                                                  RECT{0, 0, 1920, 1040}, 8);
    Check(!shortAbove.above && shortAbove.maxHeight == 1040 - 8 - 228,
          "neither side fits: the roomier side wins");
    auto cramped = popupplacement::ChooseFrame(RECT{0, 20, 200, 280}, 420, 400, 200,
                                               RECT{0, 0, 1920, 300}, 8);
    Check(cramped.y >= 8 && cramped.y + cramped.maxHeight <= 300 - 8 && cramped.maxHeight >= 200,
          "no side fits the minimum: popup stays inside the work area");
    Check(below.x == 400 && popupplacement::ChooseFrame(RECT{1800, 300, 1900, 320}, 420, 300, 120, wa, 8).x == 1920 - 8 - 420,
          "frame x is clamped to the work area");
}

void RunStreamingStabilitySelfTests() {
    printf("[popup streaming stability]\n");
    RunPlacementRuleSelfTests();

    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    // 选区贴近屏幕底部：弹窗应放在上方，并在整个流式过程中保持不动
    const RECT anchor{wa.left + 100, wa.bottom - 60, wa.left + 300, wa.bottom - 40};
    auto& popup = PopupWindow::shared();
    std::wstring original;
    for (int i = 0; i < 12; ++i) original += L"Selected source sentence number " + std::to_wstring(i) + L". ";
    popup.show(original, Language::Chinese, anchor, true);
    HWND window = OwnPopupWindow();
    Check(window != nullptr, "stability popup created");
    if (!window) return;
    const int dpi = (int)GetDpiForWindow(window);
    RECT first{};
    GetWindowRect(window, &first);
    Check(first.bottom <= anchor.top, "popup opens above a selection at the screen bottom");

    bool topFixed = true, staysAbove = true;
    int maxHeight = 0;
    RECT moved = first;
    for (int i = 0; i < 40; ++i) {
        popup.appendDelta(L"流式输出的一段较长的译文内容，用来撑高弹窗并验证顶边固定不动。");
        if (i % 4 == 3) FlushLayout(window);
        RECT now{};
        GetWindowRect(window, &now);
        if (topFixed && (now.top != first.top || now.left != first.left)) moved = now;
        topFixed = topFixed && now.top == first.top && now.left == first.left;
        staysAbove = staysAbove && now.bottom <= anchor.top;
        maxHeight = std::max(maxHeight, (int)(now.bottom - now.top));
    }
    Check(topFixed, "top edge stays fixed while streaming",
          RectText(first) + " -> " + RectText(moved));
    Check(staysAbove, "popup never covers or flips past the selection");
    Check(maxHeight <= MulDiv(320 + 200, dpi, 96), "body height is capped and scrolls",
          std::to_string(maxHeight));
    popup.finishTranslation();
    RECT done{};
    GetWindowRect(window, &done);
    Check(done.top == first.top && done.left == first.left, "finishing keeps the popup in place",
          RectText(first) + " -> " + RectText(done));
    popup.close();

    // 选区在上方：放下方，流式增长只向下
    const RECT high{wa.left + 100, wa.top + 40, wa.left + 300, wa.top + 60};
    popup.show(L"short", Language::Chinese, high, false);
    window = OwnPopupWindow();
    if (!window) return;
    GetWindowRect(window, &first);
    popup.appendDelta(L"短");
    FlushLayout(window);
    RECT shortRect{};
    GetWindowRect(window, &shortRect);
    for (int i = 0; i < 12; ++i) popup.appendDelta(L"这是一段会让弹窗变高的译文。");
    FlushLayout(window);
    RECT grown{};
    GetWindowRect(window, &grown);
    Check(first.top >= high.bottom && grown.top == first.top && grown.bottom >= shortRect.bottom,
          "popup below the selection grows downward only");
    Check(shortRect.bottom - shortRect.top >= first.bottom - first.top,
          "height never shrinks while streaming");
    popup.close();
}

} // namespace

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

    RunStreamingStabilitySelfTests();
}
