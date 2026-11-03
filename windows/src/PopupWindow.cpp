#include "PopupWindow.h"
#include "Localization.h"
#include "BrandMark.h"
#include "Clipboard.h"
#include "Hooks.h"
#include "PopupPlacement.h"
#include "Settings.h"
#include "SettingsWindow.h"
#include "Util.h"
#include "UITheme.h"
#include <dwmapi.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>

namespace {

constexpr wchar_t kClassName[] = L"TypeTidePopup";
constexpr UINT_PTR kCopiedTimer = 1;
constexpr UINT_PTR kTideTimer = 2;
constexpr UINT_PTR kLayoutTimer = PopupWindow::kLayoutTimerId;
constexpr UINT kLayoutDelayMs = 50;
constexpr UINT kDragMouse = WM_APP + 101;
constexpr int kResizeGrip = 6;  // 边缘缩放感应宽度（逻辑像素）

bool systemPrefersDark() {
    DWORD v = 1, size = sizeof(v);
    RegGetValueW(HKEY_CURRENT_USER,
                 L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &size);
    return v == 0;
}

} // namespace

PopupWindow& PopupWindow::shared() {
    static PopupWindow p;
    return p;
}

LRESULT CALLBACK PopupWindow::wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    PopupWindow* self = (PopupWindow*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        auto* cs = (CREATESTRUCTW*)lp;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    return self->handle(msg, wp, lp);
}

void PopupWindow::show(const std::wstring& original, Language target, RECT anchor, bool showReplace) {
    // 仅手动关闭模式：已有弹窗就复用，只换内容，位置与尺寸不变
    keepOpen_ = Settings::shared().popupDismiss == PopupDismiss::Manual;
    const bool reuse = keepOpen_ && hwnd_;
    if (reuse) {
        // 与关闭时一样通知 App（取消旧请求、停止朗读）；先取出再调用，App 随后会重设回调
        auto closed = std::move(onClosed);
        onClosed = nullptr;
        if (closed) closed();
        flushLayout();
        endDrag();
        endResize();
    } else {
        close();
    }

    original_ = original;
    translation_.clear();
    error_.clear();
    retryLabel_.clear();
    loading_ = true;
    copiedFlash_ = false;
    finished_ = false;
    speaking_ = false;
    notice_.clear();
    tidePhase_ = TidePhase::Waiting;
    tideTick_ = settleTicks_ = 0;
    BOOL clientAnimations = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &clientAnimations, 0);
    animationsEnabled_ = clientAnimations == TRUE;
    scrollY_ = 0;
    followTail_ = true;
    layoutPending_ = false;
    target_ = target;
    showReplace_ = showReplace;
    mode_ = PopupMode::Translation;
    hover_ = Region::None;
    dark_ = systemPrefersDark();
    highContrast_ = ui::highContrastEnabled();
    if (reuse) {
        layoutAndResize();
        SetTimer(hwnd_, kTideTimer, animationsEnabled_ ? 33 : 160, nullptr);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    framed_ = false;
    streamHeight_ = 0;
    anchor_ = anchor;
    dragging_ = false;
    userMoved_ = false;
    heightPinned_ = false;

    static bool registered = [] {
        WNDCLASSW wc{};
        wc.lpfnWndProc = wndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kClassName;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        RegisterClassW(&wc);
        return true;
    }();
    (void)registered;

    hwnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                            kClassName, L"TypeTide", WS_POPUP,
                            0, 0, 10, 10, nullptr, nullptr, GetModuleHandleW(nullptr), this);
    util::Log("popup show hwnd=%p", (void*)hwnd_);
    if (!hwnd_) return;

    dpi_ = GetDpiForWindow(hwnd_);
    updateFonts();

    // Win11 圆角
    DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_ROUND;
    DwmSetWindowAttribute(hwnd_, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    BOOL darkAttr = dark_;
    DwmSetWindowAttribute(hwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkAttr, sizeof(darkAttr));

    layoutAndResize();
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    // Match macOS: full motion gets the particle tide; reduced-motion mode
    // still gets a low-motion activity indicator instead of static text.
    SetTimer(hwnd_, kTideTimer, animationsEnabled_ ? 33 : 160, nullptr);
    installDismissMonitors();
}

void PopupWindow::close() {
    if (!hwnd_) return;
    KillTimer(hwnd_, kTideTimer);
    removeDismissMonitors();
    endResize();        // 正在缩放时也要把尺寸存下来
    dragging_ = false;  // DestroyWindow 会自动释放 capture
    HWND h = hwnd_;
    hwnd_ = nullptr;
    DestroyWindow(h);
    if (onClosed) onClosed();
}

void PopupWindow::appendDelta(const std::wstring& delta) {
    if (!hwnd_) return;
    translation_ += delta;
    loading_ = false;
    tidePhase_ = TidePhase::Flowing;
    // 逐 token 重排会让窗口不停抖动：合并到定时器里统一处理
    if (!layoutPending_) {
        layoutPending_ = true;
        SetTimer(hwnd_, kLayoutTimer, kLayoutDelayMs, nullptr);
    }
}

void PopupWindow::flushLayout() {
    if (!layoutPending_) return;
    layoutPending_ = false;
    if (hwnd_) KillTimer(hwnd_, kLayoutTimer);
}

void PopupWindow::finishTranslation() {
    if (!hwnd_ || translation_.empty()) return;
    loading_ = false;
    finished_ = true;
    flushLayout();
    streamHeight_ = 0;  // 完成后按实际内容收一次（顶边不动）
    layoutAndResize();  // Listen 按钮此时出现
    if (animationsEnabled_) {
        tidePhase_ = TidePhase::Settling;
        settleTicks_ = 0;
        SetTimer(hwnd_, kTideTimer, 33, nullptr);
    } else {
        tidePhase_ = TidePhase::Complete;
        KillTimer(hwnd_, kTideTimer);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void PopupWindow::setError(const std::wstring& error) {
    if (!hwnd_) return;
    error_ = error;
    loading_ = false;
    tidePhase_ = TidePhase::Failed;
    KillTimer(hwnd_, kTideTimer);
    flushLayout();
    streamHeight_ = 0;
    layoutAndResize();
    InvalidateRect(hwnd_, nullptr, TRUE);
}

void PopupWindow::setTarget(Language target) {
    target_ = target;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, TRUE);
}

void PopupWindow::resetForRetranslate() {
    if (!hwnd_) return;
    translation_.clear();
    error_.clear();
    notice_.clear();
    loading_ = true;
    finished_ = false;
    tidePhase_ = TidePhase::Waiting;
    tideTick_ = settleTicks_ = 0;
    scrollY_ = 0;
    followTail_ = true;
    flushLayout();
    SetTimer(hwnd_, kTideTimer, animationsEnabled_ ? 33 : 160, nullptr);
    layoutAndResize();
    InvalidateRect(hwnd_, nullptr, TRUE);
}

void PopupWindow::setSpeaking(bool speaking) {
    if (speaking_ == speaking) return;
    speaking_ = speaking;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void PopupWindow::setNotice(const std::wstring& notice) {
    if (notice_ == notice) return;
    notice_ = notice;
    if (!hwnd_) return;
    layoutAndResize();
    InvalidateRect(hwnd_, nullptr, TRUE);
}

bool PopupWindow::showListen() const {
    return static_cast<bool>(onSpeak) && finished_ && !translation_.empty() && error_.empty();
}

void PopupWindow::setMode(PopupMode mode) {
    mode_ = mode;
    if (!hwnd_) return;
    layoutAndResize();
    InvalidateRect(hwnd_, nullptr, TRUE);
}

bool PopupWindow::showSwitch() const {
    // 解释失败（如跟随内置模型）时仍可回到译文，与 macOS 一致
    if (mode_ == PopupMode::Explanation && !error_.empty()) return static_cast<bool>(onShowTranslation);
    if (!finished_ || translation_.empty() || !error_.empty()) return false;
    return mode_ == PopupMode::Translation ? static_cast<bool>(onExplain)
                                           : static_cast<bool>(onShowTranslation);
}

void PopupWindow::updateFonts() {
    if (fontHeader_) DeleteObject(fontHeader_);
    if (fontBody_) DeleteObject(fontBody_);
    if (fontSmall_) DeleteObject(fontSmall_);
    auto make = [&](int pt, int weight) {
        return CreateFontW(-MulDiv(pt, (int)dpi_, 72), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    };
    fontHeader_ = make(9, FW_SEMIBOLD);
    fontBody_ = make(11, FW_NORMAL);
    fontSmall_ = make(9, FW_NORMAL);
}

void PopupWindow::layoutAndResize() {
    if (!hwnd_) return;
    const int s100 = (int)dpi_;
    auto px = [&](int v) { return MulDiv(v, s100, 96); };

    HMONITOR sizeMon = userMoved_ ? MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST)
                                 : MonitorFromRect(&anchor_, MONITOR_DEFAULTTONEAREST);
    MONITORINFO sizeInfo{sizeof(sizeInfo)};
    GetMonitorInfoW(sizeMon, &sizeInfo);
    const int workWidth = sizeInfo.rcWork.right - sizeInfo.rcWork.left;
    const int workHeight = sizeInfo.rcWork.bottom - sizeInfo.rcWork.top;
    const int padX = px(ui::spacing::Large);
    const int gap = px(8);
    // 宽：设置值，0 = 屏幕 1/3；高：随内容长到设置值，0 = 不限（主线程读设置）。都不超出工作区
    const Settings& settings = Settings::shared();
    const int areaW = workWidth - gap * 2, areaH = workHeight - gap * 2;
    const int setW = popupplacement::SanitizeSize(settings.popupMaxWidth, popupplacement::kMinWidth);
    const int setH = popupplacement::SanitizeSize(settings.popupMaxHeight, popupplacement::kMinHeight);
    const int maxH = setH ? std::min(px(setH), areaH) : areaH;
    // 本弹窗拖过下边缘：高度固定为拖出的值，不再随内容收缩
    const bool pinHeight = heightPinned_ && setH;
    // 按钮行（Explain + Listen + Copy + Replace）在最窄弹窗里也要放得下；
    // 按可能出现的全部按钮预留，按钮出现、模式切换时宽度都不变
    const int buttonRowW = padX * 2 + px(70) + px(84 + 10) * 2 + px(96 + 10);
    minWidth_ = std::max(px(popupplacement::kMinWidth), buttonRowW);
    width_ = setW ? px(setW) : std::max(workWidth / 3, px(popupplacement::kMinWidth));
    width_ = std::max(minWidth_, std::min(width_, areaW));
    const int width = width_;
    const int headerH = px(36);
    const int padY = px(ui::spacing::Medium);
    const int contentW = width - padX * 2;

    // 正文高度
    HDC dc = GetDC(hwnd_);
    HFONT old = (HFONT)SelectObject(dc, fontBody_);
    std::wstring bodyText = !error_.empty() ? error_
                          : (translation_.empty() && loading_) ? original_
                          : translation_;
    RECT rc{0, 0, contentW, 0};
    DrawTextW(dc, bodyText.c_str(), -1, &rc, DT_WORDBREAK | DT_CALCRECT);
    noticeHeight_ = 0;
    if (!notice_.empty() && error_.empty()) {
        SelectObject(dc, fontSmall_);
        RECT nr{0, 0, contentW, 0};
        DrawTextW(dc, notice_.c_str(), -1, &nr, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
        noticeHeight_ = nr.bottom;
    }
    SelectObject(dc, old);
    ReleaseDC(hwnd_, dc);
    textHeight_ = rc.bottom > px(20) ? rc.bottom : px(20);

    bool hasButtons = (!translation_.empty() && error_.empty()) ||
                      (!error_.empty() && static_cast<bool>(onRetry));
    const int btnH = px(32);
    const int btnGap = px(ui::spacing::Medium);

    // 按钮行始终预留，完成时按钮出现不再改变高度
    const int chrome = headerH + 1 + padY + (noticeHeight_ ? btnGap + noticeHeight_ : 0) +
                       btnGap + btnH + padY;
    const int minHeight = chrome + px(20);
    minHeight_ = std::max(px(popupplacement::kMinHeight), minHeight);
    // 随内容长到上限；拖过下边缘则用拖出的高度（内容在框内滚动）
    const int desired = pinHeight
        ? std::max(minHeight_, maxH)
        : std::max(minHeight, std::min(chrome + textHeight_, maxH));

    // 定位：打开时一次性决定左上角（之后顶边不动，只向下长）；拖动过则以当前位置为准
    if (!framed_ && !userMoved_) {
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(MonitorFromRect(&anchor_, MONITOR_DEFAULTTONEAREST), &mi);
        POINT cursor{};
        GetCursorPos(&cursor);
        anchor_ = popupplacement::EffectiveAnchor(anchor_, cursor, mi.rcWork, px(20));
        const popupplacement::Frame f =
            popupplacement::ChooseFrame(anchor_, width, desired, minHeight, mi.rcWork, gap);
        frameOrigin_ = {f.x, f.y};
        frameMaxHeight_ = f.maxHeight;
        framed_ = true;
    }
    int x = frameOrigin_.x, y = frameOrigin_.y, limit = frameMaxHeight_;
    MONITORINFO movedInfo{sizeof(movedInfo)};
    if (userMoved_) {
        RECT wr{};
        GetWindowRect(hwnd_, &wr);
        GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &movedInfo);
        x = wr.left;
        y = wr.top;
        limit = (int)movedInfo.rcWork.bottom - gap - y;
    }

    // 流式期间只增不减（避免先缩后涨）；超出可用高度后正文在弹窗内滚动
    int height = desired;
    if (!pinHeight && !finished_ && error_.empty()) height = std::max(height, streamHeight_);
    height = std::min(height, std::max(limit, minHeight));
    streamHeight_ = height;
    if (userMoved_) {
        // 只夹回当前显示器工作区
        POINT p = popupplacement::ClampToWorkArea(x, y, width, height, movedInfo.rcWork, gap);
        x = p.x;
        y = p.y;
    }

    viewportHeight_ = std::max(px(20), height - chrome);
    const int maxScroll = std::max(0, textHeight_ - viewportHeight_);
    scrollY_ = followTail_ && !translation_.empty() ? maxScroll : std::clamp(scrollY_, 0, maxScroll);

    // 命中区域
    const int chipH = px(20);
    rcClose_ = {width - padX - px(32), (headerH - px(32)) / 2,
                width - padX, (headerH + px(32)) / 2};
    int langW = px(86);
    rcLang_ = {rcClose_.left - px(10) - langW, (headerH - chipH) / 2, rcClose_.left - px(10), (headerH + chipH) / 2};

    int btnY = height - padY - btnH;
    int replaceW = replaceVisible() ? px(84) : 0;
    int copyW = px(70);
    int listenW = px(84);
    rcListen_ = {};
    rcSwitch_ = {};
    if (!error_.empty() && onRetry) {
        rcCopy_ = rcReplace_ = RECT{};
        // 按钮宽度随文字（例如"以管理员身份重启"比"重试"长）
        int retryW = px(76);
        if (HDC mdc = GetDC(hwnd_)) {
            HFONT prev = (HFONT)SelectObject(mdc, fontSmall_);
            SIZE sz{};
            const wchar_t* label = retryText();
            if (GetTextExtentPoint32W(mdc, label, (int)wcslen(label), &sz))
                retryW = std::min(std::max(retryW, (int)sz.cx + px(28)), width - padX * 2);
            SelectObject(mdc, prev);
            ReleaseDC(hwnd_, mdc);
        }
        rcRetry_ = {width - padX - retryW, btnY, width - padX, btnY + btnH};
        if (showSwitch())
            rcSwitch_ = {rcRetry_.left - px(10) - px(96), btnY, rcRetry_.left - px(10), btnY + btnH};
    } else if (hasButtons) {
        rcRetry_ = {};
        int right = width - padX;
        if (replaceVisible()) {
            rcReplace_ = {right - replaceW, btnY, right, btnY + btnH};
            right = rcReplace_.left - px(10);
        } else {
            rcReplace_ = {};
        }
        rcCopy_ = {right - copyW, btnY, right, btnY + btnH};
        if (showListen())
            rcListen_ = {rcCopy_.left - px(10) - listenW, btnY, rcCopy_.left - px(10), btnY + btnH};
        const int switchW = px(96);
        const LONG switchRight = showListen() ? rcListen_.left - px(10) : rcCopy_.left - px(10);
        if (showSwitch())
            rcSwitch_ = {switchRight - switchW, btnY, switchRight, btnY + btnH};
    } else {
        rcCopy_ = rcReplace_ = rcRetry_ = RECT{};
    }

    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE);
}

void PopupWindow::paint(HDC dc) {
    RECT client{};
    GetClientRect(hwnd_, &client);
    const ui::Palette th = ui::palette(dark_, highContrast_);
    auto px = [&](int v) { return MulDiv(v, (int)dpi_, 96); };

    // 背景 + 边框
    HBRUSH bg = CreateSolidBrush(th.surface);
    FillRect(dc, &client, bg);
    DeleteObject(bg);
    HBRUSH border = CreateSolidBrush(th.divider);
    FrameRect(dc, &client, border);
    DeleteObject(border);

    SetBkMode(dc, TRANSPARENT);
    const int headerH = px(36);
    const int padX = px(ui::spacing::Large);
    const int padY = px(ui::spacing::Medium);

    // ---- 头部 ----
    SelectObject(dc, fontHeader_);
    RECT rcMark{padX, px(8), padX + px(18), px(26)};
    brand::DrawMark(dc, rcMark, ui::Accent);
    SetTextColor(dc, th.secondary);
    RECT rcBrand{rcMark.right + px(4), 0, client.right, headerH};
    DrawTextW(dc, mode_ == PopupMode::Explanation ? i18n::Text(L"TypeTide · Explain", L"TypeTide · 解释") : L"TypeTide", -1, &rcBrand,
              DT_SINGLELINE | DT_VCENTER);

    // 目标语言 chip
    {
        HBRUSH chipBg = CreateSolidBrush(hover_ == Region::Lang ? th.button : th.surface);
        HPEN chipPen = CreatePen(PS_SOLID, 1, hover_ == Region::Lang ? th.buttonBorder : th.surface);
        HGDIOBJ oldBrush = SelectObject(dc, chipBg);
        HGDIOBJ oldPen = SelectObject(dc, chipPen);
        RoundRect(dc, rcLang_.left, rcLang_.top, rcLang_.right, rcLang_.bottom, px(8), px(8));
        SelectObject(dc, oldPen);
        SelectObject(dc, oldBrush);
        DeleteObject(chipPen);
        DeleteObject(chipBg);
        SelectObject(dc, fontSmall_);
        SetTextColor(dc, th.secondary);
        std::wstring label = L"🌐 " + lang::ShortName(target_) + L" ▾";
        DrawTextW(dc, label.c_str(), -1, (RECT*)&rcLang_,
                  DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
    }

    // 关闭按钮
    SelectObject(dc, fontSmall_);
    SetTextColor(dc, hover_ == Region::Close ? th.text : th.secondary);
    DrawTextW(dc, L"✕", -1, (RECT*)&rcClose_, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);

    // 分隔线
    RECT divider{0, headerH, client.right, headerH + 1};
    HBRUSH divBrush = CreateSolidBrush(th.divider);
    FillRect(dc, &divider, divBrush);
    DeleteObject(divBrush);

    // ---- 正文 ----
    SelectObject(dc, fontBody_);
    int textBottom = headerH + 1 + padY + viewportHeight_;
    RECT clipText{padX, headerH + 1 + padY, client.right - padX, textBottom};
    int saved = SaveDC(dc);
    IntersectClipRect(dc, clipText.left, clipText.top, clipText.right, clipText.bottom);
    RECT rcText{padX, headerH + 1 + padY - scrollY_, client.right - padX,
                headerH + 1 + padY - scrollY_ + textHeight_};
    if (!error_.empty()) {
        SetTextColor(dc, th.warning);
        std::wstring msg = L"⚠ " + error_;
        DrawTextW(dc, msg.c_str(), -1, &rcText, DT_WORDBREAK | DT_NOPREFIX);
    } else if (translation_.empty() && loading_) {
        SetTextColor(dc, th.secondary);
        DrawTextW(dc, original_.c_str(), -1, &rcText,
                  DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
    } else {
        SetTextColor(dc, th.text);
        DrawTextW(dc, translation_.c_str(), -1, &rcText,
                  DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
    }
    RestoreDC(dc, saved);

    if (noticeHeight_) {
        SelectObject(dc, fontSmall_);
        SetTextColor(dc, th.warning);
        RECT rcNotice{padX, textBottom + px(ui::spacing::Medium), client.right - padX,
                      textBottom + px(ui::spacing::Medium) + noticeHeight_};
        DrawTextW(dc, notice_.c_str(), -1, &rcNotice, DT_WORDBREAK | DT_NOPREFIX);
    }

    // 点阵潮汐：等待/流式输出时循环，完成时快速扫过一次后停下。
    const bool activityActive = tidePhase_ == TidePhase::Waiting ||
        tidePhase_ == TidePhase::Flowing || tidePhase_ == TidePhase::Settling;
    const bool tideActive = animationsEnabled_ && activityActive;
    if (tideActive && clipText.right > clipText.left) {
        saved = SaveDC(dc);
        IntersectClipRect(dc, clipText.left, clipText.top, clipText.right, clipText.bottom);
        const int span = std::max(1, static_cast<int>(clipText.right - clipText.left) + px(90));
        const unsigned speed = tidePhase_ == TidePhase::Settling ? 11u : 4u;
        const int frontier = clipText.left - px(22) + (int)((tideTick_ * speed) % (unsigned)span);
        HPEN oldPen = (HPEN)SelectObject(dc, GetStockObject(NULL_PEN));
        for (int i = 0; i < 32; ++i) {
            const int row = i % 7;
            const int trail = i / 7;
            const int x = frontier - px(trail * 13) - px((row % 2) * 4);
            const double wave = std::sin((double)tideTick_ * 0.14 + i * 0.72) * px(5);
            const int y = clipText.top + row * std::max(1, static_cast<int>(clipText.bottom - clipText.top - px(5)) / 6)
                          + (int)wave;
            const int radius = px(1 + ((i * 7) % 3));
            COLORREF color = highContrast_ ? th.text : (i % 3 == 0)
                ? (dark_ ? RGB(0x39, 0xD9, 0xE8) : RGB(0x00, 0x9E, 0xC4))
                : (dark_ ? RGB(0x98, 0x83, 0xFF) : RGB(0x6B, 0x4B, 0xE8));
            HBRUSH dot = CreateSolidBrush(color);
            HBRUSH old = (HBRUSH)SelectObject(dc, dot);
            Ellipse(dc, x - radius, y - radius, x + radius + 1, y + radius + 1);
            SelectObject(dc, old);
            DeleteObject(dot);
        }
        SelectObject(dc, oldPen);
        RestoreDC(dc, saved);
    } else if (!animationsEnabled_ && activityActive) {
        // Reduced-motion fallback. Windows can disable client-area animation
        // for accessibility, remote sessions, or the global Animation effects
        // switch. Keep the content stable, but show a gently stepping three-dot
        // activity indicator like macOS's reduced-motion ProgressView.
        SelectObject(dc, fontSmall_);
        SetTextColor(dc, th.secondary);
        RECT progress{clipText.left, clipText.bottom - px(18), clipText.right, clipText.bottom};
        if (translation_.empty()) {
            progress.right -= px(34);
            DrawTextW(dc, mode_ == PopupMode::Explanation ? i18n::Text(L"Explaining", L"正在解释") : i18n::Text(L"Translating", L"正在翻译"), -1, &progress,
                      DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        }
        const int activeDot = static_cast<int>((tideTick_ / 2) % 3);
        const int dotY = progress.top + (progress.bottom - progress.top) / 2;
        const int firstX = clipText.right - px(25);
        HPEN oldPen = (HPEN)SelectObject(dc, GetStockObject(NULL_PEN));
        for (int i = 0; i < 3; ++i) {
            const COLORREF color = i == activeDot ? ui::Accent : th.buttonBorder;
            HBRUSH dot = CreateSolidBrush(color);
            HBRUSH old = (HBRUSH)SelectObject(dc, dot);
            const int radius = px(i == activeDot ? 3 : 2);
            const int x = firstX + px(i * 9);
            Ellipse(dc, x - radius, dotY - radius, x + radius + 1, dotY + radius + 1);
            SelectObject(dc, old);
            DeleteObject(dot);
        }
        SelectObject(dc, oldPen);
    }
    if (textHeight_ > viewportHeight_) {
        const int trackTop = headerH + 1 + padY;
        const int trackH = viewportHeight_;
        const int thumbH = std::max(px(24), trackH * viewportHeight_ / textHeight_);
        const int maxScroll = textHeight_ - viewportHeight_;
        const int thumbY = trackTop + (trackH - thumbH) * scrollY_ / std::max(1, maxScroll);
        RECT thumb{client.right - px(5), thumbY, client.right - px(2), thumbY + thumbH};
        HBRUSH sb = CreateSolidBrush(th.buttonBorder);
        FillRect(dc, &thumb, sb);
        DeleteObject(sb);
    }

    // ---- 按钮 ----
    auto drawButton = [&](const RECT& r, const wchar_t* label, bool prominent, bool hovered) {
        if (r.right <= r.left) return;
        COLORREF fill = prominent ? (highContrast_ ? GetSysColor(COLOR_HIGHLIGHT) : ui::Accent) : th.button;
        if (hovered) {
            // 悬停微调亮度
            int rr = GetRValue(fill), gg = GetGValue(fill), bb = GetBValue(fill);
            int up = prominent ? 20 : 10;
            fill = RGB(std::min(255, rr + up), std::min(255, gg + up), std::min(255, bb + up));
        }
        HBRUSH b = CreateSolidBrush(fill);
        HPEN pen = CreatePen(PS_SOLID, 1, prominent ? fill : th.buttonBorder);
        HGDIOBJ oldBrush = SelectObject(dc, b);
        HGDIOBJ oldPen = SelectObject(dc, pen);
        RoundRect(dc, r.left, r.top, r.right, r.bottom, px(ui::radius::Control), px(ui::radius::Control));
        SelectObject(dc, oldPen);
        SelectObject(dc, oldBrush);
        DeleteObject(pen);
        DeleteObject(b);
        SelectObject(dc, fontSmall_);
        SetTextColor(dc, prominent ? ui::AccentText : th.text);
        DrawTextW(dc, label, -1, (RECT*)&r, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    };
    if (showSwitch())
        drawButton(rcSwitch_, mode_ == PopupMode::Translation ? i18n::Text(L"📖 Explain", L"📖 解释") : i18n::Text(L"Translation", L"译文"),
                   false, hover_ == Region::Switch);
    if (!translation_.empty() && error_.empty()) {
        if (showListen())
            drawButton(rcListen_, speaking_ ? i18n::Text(L"■ Stop", L"■ 停止") : i18n::Text(L"🔊 Listen", L"🔊 朗读"), false, hover_ == Region::Listen);
        drawButton(rcCopy_, copiedFlash_ ? i18n::Text(L"Copied ✓", L"已复制 ✓") : i18n::Text(L"Copy", L"复制"), false, hover_ == Region::Copy);
        if (replaceVisible()) drawButton(rcReplace_, i18n::Text(L"Replace", L"替换"), true, hover_ == Region::Replace);
    }
    if (!error_.empty() && onRetry)
        drawButton(rcRetry_, retryText(), true, hover_ == Region::Retry);
}

const wchar_t* PopupWindow::retryText() const {
    return retryLabel_.empty() ? i18n::Text(L"Retry", L"重试") : retryLabel_.c_str();
}

PopupWindow::Region PopupWindow::hitTest(POINT pt) const {
    if (PtInRect(&rcClose_, pt)) return Region::Close;
    if (PtInRect(&rcLang_, pt)) return Region::Lang;
    if (rcListen_.right > rcListen_.left && PtInRect(&rcListen_, pt)) return Region::Listen;
    if (rcCopy_.right > rcCopy_.left && PtInRect(&rcCopy_, pt)) return Region::Copy;
    if (replaceVisible() && rcReplace_.right > rcReplace_.left && PtInRect(&rcReplace_, pt)) return Region::Replace;
    if (rcRetry_.right > rcRetry_.left && PtInRect(&rcRetry_, pt)) return Region::Retry;
    if (rcSwitch_.right > rcSwitch_.left && PtInRect(&rcSwitch_, pt)) return Region::Switch;
    return Region::None;
}

bool PopupWindow::inDragArea(POINT pt) const {
    const int headerH = MulDiv(36, (int)dpi_, 96);
    return pt.x >= 0 && pt.x < width_ && pt.y >= 0 && pt.y < headerH && hitTest(pt) == Region::None &&
           edgeAt(pt) == kEdgeNone;
}

void PopupWindow::moveDrag(POINT screenPoint) {
    if (!dragging_ || !hwnd_) return;
    const int dx = screenPoint.x - dragStartCursor_.x;
    const int dy = screenPoint.y - dragStartCursor_.y;
    if (!dx && !dy) return;
    // SetWindowPos can synchronously deliver WM_DPICHANGED: preserve position first.
    userMoved_ = true;
    SetWindowPos(hwnd_, nullptr, dragStartWindow_.x + dx, dragStartWindow_.y + dy,
                 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void PopupWindow::endDrag() {
    dragging_ = false;
    if (hwnd_ && GetCapture() == hwnd_) ReleaseCapture();
}

unsigned PopupWindow::edgeAt(POINT pt) const {
    if (!hwnd_) return kEdgeNone;
    RECT client{};
    GetClientRect(hwnd_, &client);
    const int grip = MulDiv(kResizeGrip, (int)dpi_, 96);
    if (!PtInRect(&client, pt)) return kEdgeNone;
    unsigned edge = kEdgeNone;
    if (pt.x < grip) edge |= kEdgeLeft;
    else if (pt.x >= client.right - grip) edge |= kEdgeRight;
    if (pt.y >= client.bottom - grip) edge |= kEdgeBottom;
    return edge;
}

void PopupWindow::moveResize(POINT screenPoint) {
    if (resizeEdge_ == kEdgeNone || !hwnd_) return;
    const int dx = screenPoint.x - dragStartCursor_.x;
    const int dy = screenPoint.y - dragStartCursor_.y;
    const RECT& r = resizeStartRect_;
    int w = r.right - r.left, h = r.bottom - r.top;
    if (resizeEdge_ & kEdgeRight) w += dx;
    if (resizeEdge_ & kEdgeLeft) w -= dx;
    if (resizeEdge_ & kEdgeBottom) h += dy;

    auto px = [&](int v) { return MulDiv(v, (int)dpi_, 96); };
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &mi);
    Settings& s = Settings::shared();
    const SIZE size = popupplacement::ClampSize(w, h, minWidth_, minHeight_, px(popupplacement::kLimitMax),
                                                px(popupplacement::kLimitMax), mi.rcWork, px(8));
    // 拖左边时右边不动
    const int x = (resizeEdge_ & kEdgeLeft) ? r.right - size.cx : r.left;
    // 拖到哪一维就改写哪一维的设置（只拖宽度时高度上限保持不变）
    if (resizeEdge_ & (kEdgeLeft | kEdgeRight)) s.popupMaxWidth = MulDiv(size.cx, 96, (int)dpi_);
    if (resizeEdge_ & kEdgeBottom) {
        s.popupMaxHeight = MulDiv(size.cy, 96, (int)dpi_);
        heightPinned_ = true;
    }
    userMoved_ = true;  // 位置也交给用户：之后布局保持当前位置
    SetWindowPos(hwnd_, nullptr, x, r.top, size.cx, size.cy, SWP_NOZORDER | SWP_NOACTIVATE);
    layoutAndResize();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void PopupWindow::endResize() {
    if (resizeEdge_ == kEdgeNone) return;
    resizeEdge_ = kEdgeNone;
    if (hwnd_ && GetCapture() == hwnd_) ReleaseCapture();
    Settings::shared().save();  // 松手才落盘
    SettingsWindow::refreshPopupSize();
}

void PopupWindow::showLangMenu() {
    HMENU menu = CreatePopupMenu();
    for (size_t i = 0; i < std::size(lang::All); ++i) {
        UINT flags = MF_STRING;
        if (lang::All[i] == target_) flags |= MF_CHECKED;
        AppendMenuW(menu, flags, 100 + i, lang::DisplayName(lang::All[i]));
    }
    RECT wr{};
    GetWindowRect(hwnd_, &wr);
    POINT at{wr.left + rcLang_.left, wr.top + rcLang_.bottom};

    // TrackPopupMenu 需要前台窗口才能正常关闭；记录并恢复原前台，
    // 保证 Replace 仍粘贴回目标应用。
    HWND prevFg = GetForegroundWindow();
    menuOpen_ = true;
    // 菜单打开期间让出 Esc，只关菜单
    const bool hadEscHotkey = escHotkey_;
    unregisterEscHotkey();
    SetForegroundWindow(hwnd_);
    UINT cmd = (UINT)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN | TPM_TOPALIGN,
                                    at.x, at.y, 0, hwnd_, nullptr);
    menuOpen_ = false;
    if (hadEscHotkey) registerEscHotkey();
    DestroyMenu(menu);
    if (prevFg && prevFg != hwnd_) SetForegroundWindow(prevFg);

    if (cmd >= 100 && cmd < 100 + std::size(lang::All)) {
        Language chosen = lang::All[cmd - 100];
        if (chosen != target_ && onRetarget) onRetarget(chosen);
    }
}

void PopupWindow::installDismissMonitors() {
    mouseHookId_ = hooks::AddMouse([this](WPARAM event, POINT pt) {
        // A NOACTIVATE popup cannot rely on foreground mouse capture outside its
        // bounds. Forward global drag events; keep window work out of the hook.
        if (hwnd_ && (dragging_ || resizeEdge_ != kEdgeNone) &&
            (event == WM_MOUSEMOVE || event == WM_LBUTTONUP)) {
            PostMessageW(hwnd_, kDragMouse, event, MAKELPARAM(pt.x, pt.y));
            return;
        }
        if (event != WM_LBUTTONDOWN && event != WM_RBUTTONDOWN) return;
        if (!hwnd_ || menuOpen_ || keepOpen_) return;  // 仅手动关闭：点外部不关
        RECT wr{};
        GetWindowRect(hwnd_, &wr);
        if (!PtInRect(&wr, pt)) close();
    });
    registerEscHotkey();
}

void PopupWindow::registerEscHotkey() {
    if (!escHotkey_ && hwnd_)
        escHotkey_ = RegisterHotKey(hwnd_, kEscHotkeyId, MOD_NOREPEAT, VK_ESCAPE) != FALSE;
    if (escHotkey_ || keyHookId_) return;
    keyHookId_ = hooks::AddKey([this](DWORD vk) {
        if (vk == VK_ESCAPE && hwnd_ && !menuOpen_) {
            close();
            return true;
        }
        return false;
    });
}

void PopupWindow::removeDismissMonitors() {
    unregisterEscHotkey();
    if (mouseHookId_) hooks::RemoveMouse(mouseHookId_);
    if (keyHookId_) hooks::RemoveKey(keyHookId_);
    mouseHookId_ = keyHookId_ = 0;
}

void PopupWindow::unregisterEscHotkey() {
    if (escHotkey_ && hwnd_) UnregisterHotKey(hwnd_, kEscHotkeyId);
    escHotkey_ = false;
}

LRESULT PopupWindow::handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd_, &ps);
        // 双缓冲防闪烁
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HBITMAP oldBmp = (HBITMAP)SelectObject(mem, bmp);
        paint(mem);
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, oldBmp);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(hwnd_, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEMOVE: {
        if (dragging_ || resizeEdge_ != kEdgeNone) {
            POINT c{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ClientToScreen(hwnd_, &c);
            if (dragging_) moveDrag(c);
            else moveResize(c);
            return 0;
        }
        if (!trackingMouse_) {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
            TrackMouseEvent(&tme);
            trackingMouse_ = true;
        }
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        Region r = hitTest(pt);
        if (r != hover_) {
            hover_ = r;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        trackingMouse_ = false;
        if (hover_ != Region::None) {
            hover_ = Region::None;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONDOWN: {
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};        if (const unsigned edge = edgeAt(pt)) {
            GetWindowRect(hwnd_, &resizeStartRect_);
            dragStartCursor_ = pt;
            ClientToScreen(hwnd_, &dragStartCursor_);
            resizeEdge_ = edge;
            SetCapture(hwnd_);
            return 0;
        }
        switch (hitTest(pt)) {
        case Region::Close:
            close();
            return 0;
        case Region::Lang:
            showLangMenu();
            return 0;
        case Region::Copy:
            if (!translation_.empty()) {
                clipboard::SetText(translation_);
                copiedFlash_ = true;
                InvalidateRect(hwnd_, nullptr, FALSE);
                SetTimer(hwnd_, kCopiedTimer, 1200, nullptr);
            }
            return 0;
        case Region::Listen:
            if (onSpeak) onSpeak();
            return 0;
        case Region::Replace:
            if (onReplace) onReplace();
            return 0;
        case Region::Retry:
            // 先拷贝再调用：回调里可能重设 onRetry（弹窗复用 / 错误提示）
            if (auto retry = onRetry) retry();
            return 0;
        case Region::Switch: {
            // 先拷贝再调用：回调内部会重设 onExplain / onShowTranslation，
            // 直接调用成员 std::function 会在执行中析构自身（use-after-free）。
            auto callback = mode_ == PopupMode::Translation ? onExplain : onShowTranslation;
            if (callback) callback();
            return 0;
        }
        default:
            if (inDragArea(pt)) {
                RECT wr{};
                GetWindowRect(hwnd_, &wr);
                dragStartCursor_ = pt;
                ClientToScreen(hwnd_, &dragStartCursor_);
                dragStartWindow_ = {wr.left, wr.top};
                dragging_ = true;
                SetCapture(hwnd_);
            }
            return 0;
        }
    }
    case WM_LBUTTONUP:
        if (dragging_) endDrag();
        endResize();
        return 0;
    case kDragMouse:
        if (dragging_) {
            moveDrag({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
            if (wp == WM_LBUTTONUP) endDrag();
        } else if (resizeEdge_ != kEdgeNone) {
            moveResize({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
            if (wp == WM_LBUTTONUP) endResize();
        }
        return 0;
    case WM_CANCELMODE:
        endDrag();
        endResize();
        return 0;
    case WM_CAPTURECHANGED:
        dragging_ = false;
        endResize();
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd_, &pt);
            const unsigned edge = resizeEdge_ != kEdgeNone ? resizeEdge_ : edgeAt(pt);
            const bool horizontal = (edge & (kEdgeLeft | kEdgeRight)) != 0;
            LPCWSTR cursor = edge == kEdgeBottom ? IDC_SIZENS
                           : horizontal && (edge & kEdgeBottom) ? ((edge & kEdgeLeft) ? IDC_SIZENESW : IDC_SIZENWSE)
                           : horizontal ? IDC_SIZEWE
                           : dragging_ || inDragArea(pt) ? IDC_SIZEALL
                           : hitTest(pt) != Region::None ? IDC_HAND : IDC_ARROW;
            SetCursor(LoadCursorW(nullptr, cursor));
            return TRUE;
        }
        break;
    case WM_TIMER:
        if (wp == kCopiedTimer) {
            KillTimer(hwnd_, kCopiedTimer);
            copiedFlash_ = false;
            if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        } else if (wp == kLayoutTimer) {
            flushLayout();
            layoutAndResize();
            InvalidateRect(hwnd_, nullptr, FALSE);
        } else if (wp == kTideTimer) {
            ++tideTick_;
            if (tidePhase_ == TidePhase::Settling && ++settleTicks_ >= 15) {
                tidePhase_ = TidePhase::Complete;
                KillTimer(hwnd_, kTideTimer);
            }
            if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (textHeight_ > viewportHeight_) {
            int step = MulDiv(36, (int)dpi_, 96);
            scrollY_ = std::clamp(scrollY_ - GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA * step,
                                  0, textHeight_ - viewportHeight_);
            followTail_ = scrollY_ >= textHeight_ - viewportHeight_;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return 0;
    case WM_GETTEXT: {
        // 供测试读取当前译文
        size_t n = std::min(translation_.size(), wp > 0 ? (size_t)wp - 1 : (size_t)0);
        if (wp > 0 && lp) {
            memcpy((wchar_t*)lp, translation_.c_str(), n * sizeof(wchar_t));
            ((wchar_t*)lp)[n] = 0;
        }
        return (LRESULT)n;
    }
    case WM_GETTEXTLENGTH:
        return (LRESULT)translation_.size();
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_HOTKEY:
        if (wp == kEscHotkeyId && !menuOpen_) close();
        return 0;
    case WM_DPICHANGED:
        dpi_ = HIWORD(wp);
        updateFonts();
        layoutAndResize();
        InvalidateRect(hwnd_, nullptr, TRUE);
        return 0;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}
