#include "SelfTests.h"
#include "PopupPlacement.h"
#include "PopupWindow.h"
#include "Settings.h"
#include "TestSupport.h"
#include "Util.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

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

// 弹窗测试改写尺寸设置并会落盘：隔离数据目录，结束后恢复设置与环境变量
struct PopupTestState {
    Settings settings = Settings::shared();
    std::wstring environment;
    bool hadEnvironment = false;

    PopupTestState() {
        wchar_t buffer[MAX_PATH]{};
        hadEnvironment = GetEnvironmentVariableW(L"TYPETIDE_DATA_DIR", buffer, MAX_PATH) != 0;
        environment = buffer;
        SetEnvironmentVariableW(L"TYPETIDE_DATA_DIR", (util::AppDataDir() + L"\\selftest-popup").c_str());
        Settings& s = Settings::shared();
        s.popupDismiss = PopupDismiss::ClickOutside;
        s.popupMaxWidth = popupplacement::kDefaultMaxWidth;
        s.popupMaxHeight = popupplacement::kDefaultMaxHeight;
    }
    ~PopupTestState() {
        PopupWindow::shared().close();
        Settings::shared() = settings;
        SetEnvironmentVariableW(L"TYPETIDE_DATA_DIR", hadEnvironment ? environment.c_str() : nullptr);
    }
};

void RunSizeRuleSelfTests() {
    const RECT wa{0, 0, 1920, 1040};
    SIZE s = popupplacement::ClampSize(600, 400, 360, 200, 520, 440, wa, 8);
    Check(s.cx == 520 && s.cy == 400, "size is capped by the configured maximum");
    s = popupplacement::ClampSize(100, 50, 360, 200, 520, 440, wa, 8);
    Check(s.cx == 360 && s.cy == 200, "size never drops below the minimum");
    s = popupplacement::ClampSize(1100, 900, 360, 200, 1200, 1200, RECT{0, 0, 1000, 700}, 8);
    Check(s.cx == 1000 - 16 && s.cy == 700 - 16, "size is capped by the work area");
    s = popupplacement::ClampSize(400, 300, 500, 200, 450, 440, wa, 8);
    Check(s.cx == 500, "minimum wins over a smaller maximum");
    Check(popupplacement::SanitizeSize(0, 360) == 0 && popupplacement::SanitizeSize(-5, 360) == 0,
          "size setting: 0 or negative means automatic");
    Check(popupplacement::SanitizeSize(100, 360) == 360 && popupplacement::SanitizeSize(5000, 360) == 5000 &&
          popupplacement::SanitizeSize(99999, 360) == popupplacement::kLimitMax,
          "size setting: raised to the minimum, large values allowed");
}

void RunPopupSettingsSelfTests() {
    Settings& s = Settings::shared();
    s.popupDismiss = PopupDismiss::Manual;
    s.popupMaxWidth = 800;
    s.popupMaxHeight = 0;
    Check(s.save(), "popup settings saved");
    Settings loaded;
    loaded.load();
    Check(loaded.popupDismiss == PopupDismiss::Manual && loaded.popupMaxWidth == 800 && loaded.popupMaxHeight == 0,
          "popup settings round-trip (0 = automatic)");
    s.popupMaxWidth = 100;
    s.save();
    loaded.load();
    Check(loaded.popupMaxWidth == popupplacement::kMinWidth, "too-small popup width is raised on load");

    // 旧版单独保存的拖动尺寸并入宽高设置
    const std::wstring path = util::AppDataDir() + L"\\settings.json";
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") == 0 && f) {
        fputs("{\"popupMaxWidth\":520,\"popupMaxHeight\":440,\"popupWidth\":640,\"popupHeight\":380}", f);
        fclose(f);
    }
    loaded.load();
    Check(loaded.popupMaxWidth == 640 && loaded.popupMaxHeight == 380,
          "legacy dragged size migrates into the size setting");
    s.popupDismiss = PopupDismiss::ClickOutside;
    s.popupMaxWidth = popupplacement::kDefaultMaxWidth;
    s.popupMaxHeight = popupplacement::kDefaultMaxHeight;
}

/// 宽 = 设置值（0 = 工作区 1/3）；高随内容长到设置值（0 = 不限）
void RunSizeSettingSelfTests() {
    Settings& s = Settings::shared();
    auto& popup = PopupWindow::shared();
    const RECT anchor{200, 120, 300, 140};
    auto openSize = [&](const std::wstring& text) {
        popup.show(L"size", Language::English, anchor, false);
        popup.appendDelta(text);
        popup.finishTranslation();
        RECT r{};
        if (HWND w = OwnPopupWindow()) GetWindowRect(w, &r);
        popup.close();
        return r;
    };
    std::wstring longText;
    for (int i = 0; i < 80; ++i) longText += L"A long translated line that wraps and keeps the popup growing. ";
    popup.show(L"probe", Language::English, anchor, false);
    HWND probe = OwnPopupWindow();
    const int dpi = probe ? (int)GetDpiForWindow(probe) : 96;
    popup.close();
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST), &mi);
    const int workW = mi.rcWork.right - mi.rcWork.left;

    s.popupMaxWidth = 700;
    s.popupMaxHeight = 300;
    RECT r = openSize(L"Short");
    Check(r.right - r.left == MulDiv(700, dpi, 96), "set width is used as the popup width", RectText(r));
    Check(r.bottom - r.top < MulDiv(300, dpi, 96), "short text stays below the height limit", RectText(r));
    r = openSize(longText);
    Check(r.bottom - r.top == MulDiv(300, dpi, 96), "long text stops at the set height", RectText(r));

    s.popupMaxWidth = 0;
    s.popupMaxHeight = 0;
    r = openSize(longText);
    Check(r.right - r.left == std::max(workW / 3, MulDiv(popupplacement::kMinWidth, dpi, 96)),
          "empty width is 1/3 of the work area", RectText(r));
    Check(r.bottom - r.top > MulDiv(popupplacement::kDefaultMaxHeight, dpi, 96),
          "empty height has no limit besides the screen", RectText(r));

    s.popupMaxWidth = popupplacement::kDefaultMaxWidth;
    s.popupMaxHeight = popupplacement::kDefaultMaxHeight;
}

void RunResizeAndDismissSelfTests() {
    printf("[popup resize and close mode]\n");
    RunSizeRuleSelfTests();
    RunPopupSettingsSelfTests();
    RunSizeSettingSelfTests();

    Settings& s = Settings::shared();
    s.popupMaxWidth = 500;
    s.popupMaxHeight = 0;
    auto& popup = PopupWindow::shared();
    const RECT anchor{200, 200, 300, 220};
    popup.show(L"resize test", Language::English, anchor, false);
    HWND window = OwnPopupWindow();
    Check(window != nullptr, "resize popup created");
    if (!window) return;
    const int dpi = (int)GetDpiForWindow(window);

    RECT before{}, after{};
    GetWindowRect(window, &before);
    int width = before.right - before.left, height = before.bottom - before.top;
    SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(width - 2, 60));
    SendMessageW(window, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(width - 2 + 60, 60));
    SendMessageW(window, WM_LBUTTONUP, 0, MAKELPARAM(width - 2 + 60, 60));
    GetWindowRect(window, &after);
    // 尺寸以逻辑像素记忆，非 100% 缩放下换算回物理像素可能差 1
    auto within1 = [](LONG a, LONG b) { return std::abs(a - b) <= 1; };
    Check(after.left == before.left && within1(after.right - after.left, width + 60),
          "right edge drag widens the popup", RectText(before) + " -> " + RectText(after));
    Check(after.right - after.left == MulDiv(s.popupMaxWidth, dpi, 96) && s.popupMaxHeight == 0,
          "width drag writes only the width setting");

    before = after;
    width = before.right - before.left;
    SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 60));
    SendMessageW(window, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(2 - 40, 60));
    SendMessageW(window, WM_LBUTTONUP, 0, MAKELPARAM(2 - 40, 60));
    GetWindowRect(window, &after);
    Check(within1(after.right, before.right) && within1(after.right - after.left, width + 40),
          "left edge drag keeps the right edge fixed", RectText(before) + " -> " + RectText(after));

    before = after;
    height = before.bottom - before.top;
    SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(100, height - 2));
    // 自动高度可能低于手动下限（200），拖 100 保证结果在下限之上
    SendMessageW(window, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(100, height - 2 + 100));
    SendMessageW(window, WM_LBUTTONUP, 0, MAKELPARAM(100, height - 2 + 100));
    GetWindowRect(window, &after);
    Check(after.top == before.top && within1(after.bottom - after.top, height + 100),
          "bottom edge drag makes the popup taller", RectText(before) + " -> " + RectText(after));
    Settings saved;
    saved.load();
    Check(saved.popupMaxWidth == s.popupMaxWidth && saved.popupMaxHeight == s.popupMaxHeight &&
          saved.popupMaxHeight > 0, "dragged size is saved into the size setting when the drag ends");
    const LONG rememberedW = after.right - after.left, rememberedH = after.bottom - after.top;
    popup.appendDelta(L"Short");
    popup.finishTranslation();
    GetWindowRect(window, &after);
    Check(after.right - after.left == rememberedW && after.bottom - after.top == rememberedH,
          "dragged height does not shrink to the content in this popup");
    popup.close();

    popup.show(L"next", Language::English, anchor, false);
    window = OwnPopupWindow();
    if (!window) return;
    GetWindowRect(window, &after);
    Check(after.right - after.left == rememberedW && after.bottom - after.top < rememberedH,
          "next popup keeps the width and fits short content below the height limit", RectText(after));
    popup.close();

    // 仅手动关闭：新的翻译复用同一个窗口，位置不变，并通知旧请求结束
    s.popupMaxWidth = popupplacement::kDefaultMaxWidth;
    s.popupMaxHeight = popupplacement::kDefaultMaxHeight;
    s.popupDismiss = PopupDismiss::Manual;
    popup.show(L"first", Language::English, anchor, false);
    HWND first = OwnPopupWindow();
    RECT firstRect{};
    GetWindowRect(first, &firstRect);
    int closedCalls = 0;
    popup.onClosed = [&closedCalls] { ++closedCalls; };
    popup.show(L"second", Language::English, RECT{900, 600, 1000, 620}, false);
    HWND second = OwnPopupWindow();
    RECT secondRect{};
    GetWindowRect(second, &secondRect);
    Check(first && first == second && IsWindow(first), "manual close mode reuses the open popup");
    Check(secondRect.left == firstRect.left && secondRect.top == firstRect.top,
          "reused popup keeps its position", RectText(firstRect) + " -> " + RectText(secondRect));
    Check(closedCalls == 1, "previous request is told the popup moved on", std::to_string(closedCalls));
    popup.onClosed = nullptr;
    popup.close();
    Check(!IsWindow(first), "close button path still closes in manual mode");

    s.popupDismiss = PopupDismiss::ClickOutside;
    popup.show(L"first", Language::English, anchor, false);
    first = OwnPopupWindow();
    popup.show(L"second", Language::English, anchor, false);
    second = OwnPopupWindow();
    Check(first && second && !IsWindow(first), "click-outside mode recreates the popup for each translation");
    popup.close();

    // Esc 走系统热键：前台是管理员窗口时，低级键盘钩子收不到按键
    constexpr int kProbeId = 0xB000;
    auto escFree = [] {
        if (!RegisterHotKey(nullptr, kProbeId, MOD_NOREPEAT, VK_ESCAPE)) return false;
        UnregisterHotKey(nullptr, kProbeId);
        return true;
    };
    if (!escFree()) {
        printf("  skip Esc hotkey checks: another app has registered Esc\n");
        return;
    }
    for (PopupDismiss mode : {PopupDismiss::ClickOutside, PopupDismiss::Manual}) {
        const std::string name = mode == PopupDismiss::Manual ? "manual" : "click outside";
        s.popupDismiss = mode;
        popup.show(L"esc", Language::English, anchor, false);
        if (mode == PopupDismiss::Manual) popup.show(L"esc again", Language::English, anchor, false);
        window = OwnPopupWindow();
        Check(popup.escUsesHotkey() && !escFree(), "Esc is held as a system hotkey while the popup is open", name);
        SendMessageW(window, WM_HOTKEY, PopupWindow::kEscHotkeyId, MAKELPARAM(0, VK_ESCAPE));
        Check(!popup.isVisible() && !IsWindow(window), "Esc hotkey closes the popup", name);
        Check(escFree(), "Esc is released after the popup closes", name);
    }
    s.popupDismiss = PopupDismiss::ClickOutside;
    if (RegisterHotKey(nullptr, kProbeId, MOD_NOREPEAT, VK_ESCAPE)) {
        popup.show(L"esc taken", Language::English, anchor, false);
        Check(popup.isVisible() && !popup.escUsesHotkey(), "Esc falls back to the keyboard hook when another app holds it");
        popup.close();
        UnregisterHotKey(nullptr, kProbeId);
    }
}

} // namespace

void RunPopupPlacementSelfTests() {
    PopupTestState state;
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
    RunResizeAndDismissSelfTests();
}
