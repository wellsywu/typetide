#include "SettingsWindow.h"
#include "Localization.h"
#include "PopupWindow.h"
#include "PopupPlacement.h"
#include "App.h"
#include "BuiltInModel.h"
#include "LaunchAtLogin.h"
#include "LocalDiagnostics.h"
#include "OllamaModels.h"
#include "resource.h"
#include "Settings.h"
#include "Speech.h"
#include "ThemedButton.h"
#include "Translator.h"
#include "UpdateChecker.h"
#include "Util.h"
#include "UITheme.h"
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <uxtheme.h>
#include <string>
#include <atomic>
#include <cmath>
#include <memory>
#include <map>
#include <optional>
#include <thread>
#include <vector>

namespace {

constexpr wchar_t kClassName[] = L"TypeTideSettings";
// 工作线程取回 Ollama 模型列表：lParam = std::vector<std::wstring>*（接收方释放）
constexpr UINT kMsgOllamaModels = WM_APP + 100;
constexpr UINT kMsgUpdateResult = WM_APP + 101;
constexpr UINT kMsgBackendHealth = WM_APP + 102;
constexpr UINT kMsgBuiltInProgress = WM_APP + 103;
constexpr UINT kMsgRefreshLanguage = WM_APP + 104;

struct BuiltInProgress {
    double fraction = 0;
    std::wstring status;
    bool done = false;
};

/// 左侧导航页（顺序即导航顺序；图标、标题、控件都按它索引）
enum Page : int {
    kPageGeneral, kPageBackend, kPageExplain, kPageLanguage, kPageShortcuts,
    kPageBehavior, kPageSkipApps, kPageDiagnostics, kPageAbout, kPageCount
};

enum CtrlId : int {
    kTab = 1000,
    // General
    kEnable, kLogin, kVersionLabel, kCheckUpdate, kFirstRunHint, kUiLanguageLabel, kUiLanguage,
    // Backend
    kBackendBuiltIn, kBuiltInDownload, kBuiltInStatus, kBackendOllama, kBackendOpenAI,
    kOllamaModelLabel, kOllamaModel, kOllamaRefresh, kOllamaHint,
    kOaiProviderLabel, kOaiProvider,
    kOaiUrlLabel, kOaiUrl, kOaiKeyLabel, kOaiKey, kOaiModelLabel, kOaiModel, kOaiHint, kPrivacyHint,
    kBackendTest, kBackendStatus,
    // Explain
    kExplainFollow, kExplainFollowHint, kExplainOllama, kExplainOllamaModelLabel, kExplainOllamaModel,
    kExplainOpenAI, kExplainOaiUrlLabel, kExplainOaiUrl, kExplainOaiKeyLabel, kExplainOaiKey,
    kExplainOaiModelLabel, kExplainOaiModel, kExplainOaiHint,
    kExplainDetailLabel, kExplainDetail, kExplainDetailHint,
    // Language
    kNativeLabel, kNative, kForeignLabel, kForeign,
    kReadDirLabel, kReadDir, kRewriteDirLabel, kRewriteDir, kLangWarn,
    // Shortcuts
    kHkReadLabel, kHkRead, kReadWin, kHkReadClear,
    kHkRewriteLabel, kHkRewrite, kRewriteWin, kHkRewriteClear,
    kHkSpeakLabel, kHkSpeak, kSpeakWin, kHkSpeakClear,
    kHkExplainLabel, kHkExplain, kExplainWin, kHkExplainClear,
    kReadActionLabel, kReadAction, kRewriteActionLabel, kRewriteAction,
    kHkRestoreDefaults, kHkVerify, kHkNote,
    // Behavior
    kTriggerLabel, kTrigger, kPreview,
    kReadStyleLabel, kReadStyle, kRewriteStyleLabel, kRewriteStyle,
    kSpeechRateLabel, kSpeechRate, kNativeVoiceLabel, kNativeVoice, kNativeVoicePreview,
    kForeignVoiceLabel, kForeignVoice, kForeignVoicePreview, kAutoSpeak, kSpeechHint,
    kPopupDismissLabel, kPopupDismiss, kPopupSizeLabel, kPopupMaxWidth, kPopupTimes, kPopupMaxHeight,
    kPopupHint, kPopupDismissHint, kPopupUnit,
    // Skip apps
    kSkipEdit, kSkipAdd, kSkipList, kSkipRemove, kSkipHint,
    // Diagnostics
    kDiagPrivacy, kDiagExport, kDiagClear, kDiagPath,
    // About
    kAboutTitle, kAboutDesc, kAboutLinks,
    // Page headings (must remain contiguous)
    kPageTitle0, kPageTitle1, kPageTitle2, kPageTitle3,
    kPageTitle4, kPageTitle5, kPageTitle6, kPageTitle7, kPageTitle8,
};

struct State {
    HWND hwnd = nullptr;
    HWND appWindow = nullptr;
    HFONT font = nullptr, fontBold = nullptr, fontTitle = nullptr;
    HIMAGELIST tabImages = nullptr;
    UINT dpi = 96;
    std::vector<std::vector<HWND>> pages;  // 每个 tab 页的控件
    bool loading = false;                  // 初始化填充时不触发保存
    bool saveWarningShown = false;
    bool backendReady = false;
    std::optional<translator::HealthCheckResult> backendResult;
    bool shortcutsReady = false;
    bool dark = false;
    bool highContrast = false;
    std::shared_ptr<std::atomic<bool>> modelDownloadCancel;
    int clientWidth = 0;
    int clientHeight = 0;
    std::vector<std::wstring> nativeVoiceIds, foreignVoiceIds;  // 音色下拉框各项对应的 id（0 = 自动）
};

State g;
WNDPROC gHotkeyWndProc = nullptr;

HWND ctrl(int id);

int px(int v) { return MulDiv(v, (int)g.dpi, 96); }

COLORREF pageBg() { return ui::palette(g.dark, g.highContrast).background; }
COLORREF navBg() { return g.dark ? RGB(0x19, 0x19, 0x1B) : RGB(0xF0, 0xEF, 0xF5); }
COLORREF textColor() { return ui::palette(g.dark, g.highContrast).text; }
COLORREF secondaryColor() { return ui::palette(g.dark, g.highContrast).secondary; }
HBRUSH pageBrush() { static HBRUSH light = CreateSolidBrush(RGB(0xF3, 0xF3, 0xF3)); static HBRUSH dark = CreateSolidBrush(RGB(0x20, 0x20, 0x22)); return g.dark ? dark : light; }
HBRUSH navBrush() { static HBRUSH light = CreateSolidBrush(RGB(0xF0, 0xEF, 0xF5)); static HBRUSH dark = CreateSolidBrush(RGB(0x19, 0x19, 0x1B)); return g.dark ? dark : light; }
HBRUSH editBrush() { static HBRUSH light = CreateSolidBrush(RGB(0xFF, 0xFF, 0xFF)); static HBRUSH dark = CreateSolidBrush(RGB(0x2B, 0x2B, 0x2E)); return g.dark ? dark : light; }

LRESULT CALLBACK hotkeyWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (g.dark && msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        FillRect(dc, &rc, editBrush());
        HBRUSH border = CreateSolidBrush(GetFocus() == hwnd ? ui::Accent : RGB(0x58, 0x58, 0x5E));
        FrameRect(dc, &rc, border);
        DeleteObject(border);
        const WORD encoded = (WORD)SendMessageW(hwnd, HKM_GETHOTKEY, 0, 0);
        Hotkey hotkey{};
        hotkey.vk = LOBYTE(encoded);
        hotkey.modifiers = 0;
        const BYTE flags = HIBYTE(encoded);
        if (flags & HOTKEYF_CONTROL) hotkey.modifiers |= MOD_CONTROL;
        if (flags & HOTKEYF_SHIFT) hotkey.modifiers |= MOD_SHIFT;
        if (flags & HOTKEYF_ALT) hotkey.modifiers |= MOD_ALT;
        const std::wstring value = hotkey.vk ? hotkey.displayString() : i18n::Text(L"None", L"无");
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, textColor());
        HFONT oldFont = (HFONT)SelectObject(dc, g.font);
        RECT textRect = rc;
        textRect.left += px(5);
        DrawTextW(dc, value.c_str(), -1, &textRect,
                  DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(dc, oldFont);
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (g.dark && msg == WM_ERASEBKGND) return 1;
    return CallWindowProcW(gHotkeyWndProc, hwnd, msg, wp, lp);
}

bool systemUsesDarkMode() {
    DWORD light = 1, size = sizeof(light);
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                      0, KEY_QUERY_VALUE, &key) == ERROR_SUCCESS) {
        RegQueryValueExW(key, L"AppsUseLightTheme", nullptr, nullptr, (BYTE*)&light, &size);
        RegCloseKey(key);
    }
    return light == 0;
}

void enableCommonControlDarkMode() {
    // Common controls do not opt into their dark renderers merely from the
    // DWM title-bar attribute.  This process-level opt-in must happen before
    // the controls are created (supported on Windows 10 1809 and newer).
    using SetPreferredAppModeFn = int (WINAPI*)(int);
    if (HMODULE ux = GetModuleHandleW(L"uxtheme.dll")) {
        auto setMode = reinterpret_cast<SetPreferredAppModeFn>(
            GetProcAddress(ux, MAKEINTRESOURCEA(135)));
        if (setMode) setMode(1); // PreferredAppMode::AllowDark
    }
}

void applyTheme(HWND hwnd) {
    if (!hwnd) return;
    BOOL dark = g.dark;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    SetWindowTheme(hwnd, g.dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    EnumChildWindows(hwnd, [](HWND child, LPARAM darkParam) -> BOOL {
        const bool darkMode = darkParam != 0;
        wchar_t cls[32]{};
        GetClassNameW(child, cls, (int)std::size(cls));
        const bool isHotkey = _wcsicmp(cls, HOTKEY_CLASSW) == 0;
        const bool needsCfd = _wcsicmp(cls, L"ComboBox") == 0 ||
                              _wcsicmp(cls, L"Edit") == 0;
        // The legacy hotkey control has no dark themed renderer.  Disable its
        // theme so WM_CTLCOLOREDIT can supply our dark background and text.
        if (darkMode && isHotkey)
            SetWindowTheme(child, L"", L"");
        else
            SetWindowTheme(child, darkMode ? (needsCfd ? L"DarkMode_CFD" : L"DarkMode_Explorer")
                                           : L"Explorer", nullptr);
        return TRUE;
    }, (LPARAM)g.dark);
    RedrawWindow(hwnd, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

void updateFirstRunCompletion() {
    Settings& s = Settings::shared();
    if (!s.hasCompletedFirstLaunch && g.backendReady && g.shortcutsReady) {
        s.hasCompletedFirstLaunch = true;
        s.save();
    }
    if (ctrl(kFirstRunHint)) {
        SetWindowTextW(ctrl(kFirstRunHint), s.hasCompletedFirstLaunch
            ? i18n::Text(L"Setup checks complete. TypeTide is ready.", L"设置检查完成，TypeTide 已就绪。")
            : i18n::Text(L"First run: test the backend and verify both shortcuts before relying on TypeTide.", L"首次使用：请先测试后端并验证快捷键。"));
    }
}

HWND ctrl(int id) { return GetDlgItem(g.hwnd, id); }

// 导航图标按当前主题的文字色绘制（32 位带透明度），暗色模式下不再是黑色
HIMAGELIST createTabImages(COLORREF color) {
    const int size = px(16);
    HIMAGELIST images = ImageList_Create(size, size, ILC_COLOR32, kPageCount, 0);
    HDC dc = CreateCompatibleDC(nullptr);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    DWORD* pixels = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS,
                                      reinterpret_cast<void**>(&pixels), nullptr, 0);
    HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
    HBRUSH maskBrush = CreateSolidBrush(RGB(255, 0, 255));
    HPEN pen = CreatePen(PS_SOLID, std::max(1, px(1)), color);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    auto p = [](int value) { return px(value); };
    for (int icon = 0; icon < kPageCount; ++icon) {
        RECT rc{0, 0, size, size};
        FillRect(dc, &rc, maskBrush);
        switch (icon) {
        case kPageGeneral: // General: gear
            Ellipse(dc, p(4), p(4), p(12), p(12));
            Ellipse(dc, p(7), p(7), p(9), p(9));
            MoveToEx(dc, p(8), p(1), nullptr); LineTo(dc, p(8), p(4));
            MoveToEx(dc, p(8), p(12), nullptr); LineTo(dc, p(8), p(15));
            MoveToEx(dc, p(1), p(8), nullptr); LineTo(dc, p(4), p(8));
            MoveToEx(dc, p(12), p(8), nullptr); LineTo(dc, p(15), p(8));
            break;
        case kPageBackend: // Backend: server stack
            Rectangle(dc, p(2), p(2), p(14), p(7));
            Rectangle(dc, p(2), p(9), p(14), p(14));
            Ellipse(dc, p(4), p(4), p(6), p(6));
            Ellipse(dc, p(4), p(11), p(6), p(13));
            break;
        case kPageExplain: // Explain: open book
            Rectangle(dc, p(1), p(3), p(8), p(13));
            Rectangle(dc, p(8), p(3), p(15), p(13));
            MoveToEx(dc, p(3), p(6), nullptr); LineTo(dc, p(6), p(6));
            MoveToEx(dc, p(10), p(6), nullptr); LineTo(dc, p(13), p(6));
            break;
        case kPageLanguage: // Language: globe
            Ellipse(dc, p(2), p(2), p(14), p(14));
            MoveToEx(dc, p(2), p(8), nullptr); LineTo(dc, p(14), p(8));
            Ellipse(dc, p(5), p(2), p(11), p(14));
            break;
        case kPageShortcuts: // Shortcuts: keyboard
            Rectangle(dc, p(1), p(3), p(15), p(13));
            for (int x = 4; x <= 12; x += 4) {
                MoveToEx(dc, p(x), p(5), nullptr); LineTo(dc, p(x + 1), p(5));
                MoveToEx(dc, p(x), p(8), nullptr); LineTo(dc, p(x + 1), p(8));
            }
            MoveToEx(dc, p(4), p(11), nullptr); LineTo(dc, p(12), p(11));
            break;
        case kPageBehavior: // Behavior: sliders
            MoveToEx(dc, p(2), p(4), nullptr); LineTo(dc, p(14), p(4));
            MoveToEx(dc, p(2), p(8), nullptr); LineTo(dc, p(14), p(8));
            MoveToEx(dc, p(2), p(12), nullptr); LineTo(dc, p(14), p(12));
            Ellipse(dc, p(5), p(2), p(8), p(6));
            Ellipse(dc, p(10), p(6), p(13), p(10));
            Ellipse(dc, p(3), p(10), p(6), p(14));
            break;
        case kPageSkipApps: // Skip apps: stacked windows
            Rectangle(dc, p(2), p(4), p(12), p(13));
            MoveToEx(dc, p(5), p(2), nullptr); LineTo(dc, p(14), p(2));
            LineTo(dc, p(14), p(11));
            break;
        case kPageDiagnostics: // Diagnostics: pulse
            MoveToEx(dc, p(1), p(8), nullptr); LineTo(dc, p(4), p(8));
            LineTo(dc, p(6), p(3)); LineTo(dc, p(9), p(13));
            LineTo(dc, p(11), p(8)); LineTo(dc, p(15), p(8));
            break;
        case kPageAbout: // About: info
            Ellipse(dc, p(2), p(2), p(14), p(14));
            Ellipse(dc, p(7), p(4), p(9), p(6));
            MoveToEx(dc, p(8), p(7), nullptr); LineTo(dc, p(8), p(12));
            break;
        }
        // 品红底 → 全透明；笔画 → 不透明（GDI 不写 alpha，需手动补上）
        GdiFlush();
        for (int i = 0; i < size * size; ++i)
            pixels[i] = (pixels[i] & 0x00FFFFFF) == 0x00FF00FF ? 0 : (pixels[i] | 0xFF000000);
        SelectObject(dc, oldBitmap);
        ImageList_Add(images, bitmap, nullptr);
        SelectObject(dc, bitmap);
    }
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBitmap);
    DeleteObject(pen);
    DeleteObject(maskBrush);
    DeleteObject(bitmap);
    DeleteDC(dc);
    return images;
}

void applyToApp() {
    if (g.appWindow) {
        // 直接调用（同线程）重装配热键 / 划词触发
        App::shared().applyEnabledState();
    }
}

// ---------- 控件创建辅助 ----------

HWND make(const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h,
          int id, DWORD exStyle = 0) {
    HWND c = CreateWindowExW(exStyle, cls, text, WS_CHILD | style, px(x), px(y), px(w), px(h),
                             g.hwnd, (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
    if (_wcsicmp(cls, HOTKEY_CLASSW) == 0) {
        WNDPROC original = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(c, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(hotkeyWndProc)));
        if (!gHotkeyWndProc) gHotkeyWndProc = original;
    }
    SendMessageW(c, WM_SETFONT, (WPARAM)g.font, TRUE);
    return c;
}

HWND makeLabel(const wchar_t* text, int x, int y, int w, int id, bool bold = false) {
    HWND c = make(L"STATIC", text, SS_LEFT, x, y, w, 18, id);
    if (bold) SendMessageW(c, WM_SETFONT, (WPARAM)g.fontBold, TRUE);
    return c;
}

void fillLanguageCombo(HWND combo, Language selected) {
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    for (Language l : lang::All) {
        int idx = (int)SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)lang::DisplayName(l));
        if (l == selected) SendMessageW(combo, CB_SETCURSEL, idx, 0);
    }
}

Language comboLanguage(HWND combo) {
    int idx = (int)SendMessageW(combo, CB_GETCURSEL, 0, 0);
    if (idx < 0 || idx >= (int)std::size(lang::All)) return Language::English;
    return lang::All[idx];
}

void fillDirectionCombo(HWND combo, TranslationDirection selected) {
    const Settings& s = Settings::shared();
    std::wstring native = lang::ShortName(s.nativeLanguage);
    std::wstring foreign = lang::ShortName(s.foreignLanguage);
    std::wstring items[] = {
        i18n::Text(L"Auto · bidirectional", L"自动 · 双向翻译"),
        native + L" → " + foreign,
        foreign + L" → " + native,
    };
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    for (auto& it : items) SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)it.c_str());
    SendMessageW(combo, CB_SETCURSEL, (int)selected, 0);
}

void fillStyleCombo(HWND combo, RewriteStyle selected) {
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    const RewriteStyle all[] = {RewriteStyle::Faithful, RewriteStyle::Formal,
                                RewriteStyle::Casual, RewriteStyle::Polished};
    for (RewriteStyle st : all) {
        int idx = (int)SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)lang::StyleDisplayName(st));
        if (st == selected) SendMessageW(combo, CB_SETCURSEL, idx, 0);
    }
}

RewriteStyle comboStyle(HWND combo) {
    const RewriteStyle all[] = {RewriteStyle::Faithful, RewriteStyle::Formal,
                                RewriteStyle::Casual, RewriteStyle::Polished};
    int idx = (int)SendMessageW(combo, CB_GETCURSEL, 0, 0);
    return (idx >= 0 && idx < 4) ? all[idx] : RewriteStyle::Faithful;
}

void fillShortcutActionCombo(HWND combo, ShortcutAction selected) {
    const wchar_t* names[] = {
        i18n::Text(L"Smart translate · popup", L"智能翻译 · 弹窗"), i18n::Text(L"Translate to native language · popup", L"翻译为母语 · 弹窗"),
        i18n::Text(L"Translate to foreign language · popup", L"翻译为外语 · 弹窗"), i18n::Text(L"Smart translate · replace", L"智能翻译 · 替换"),
        i18n::Text(L"Translate to native language · replace", L"翻译为母语 · 替换"), i18n::Text(L"Translate to foreign language · replace", L"翻译为外语 · 替换"),
    };
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    for (const auto* name : names) SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)name);
    SendMessageW(combo, CB_SETCURSEL, (int)selected, 0);
}

std::wstring editText(HWND edit) {
    int n = GetWindowTextLengthW(edit);
    std::wstring s(n, 0);
    if (n) GetWindowTextW(edit, s.data(), n + 1);
    return s;
}

// HOTKEY 控件 ⇄ RegisterHotKey 修饰键转换
WORD hotkeyToControl(const Hotkey& hk) {
    BYTE flags = 0;
    if (hk.modifiers & MOD_SHIFT) flags |= HOTKEYF_SHIFT;
    if (hk.modifiers & MOD_CONTROL) flags |= HOTKEYF_CONTROL;
    if (hk.modifiers & MOD_ALT) flags |= HOTKEYF_ALT;
    return MAKEWORD(hk.vk, flags);
}

Hotkey hotkeyFromControl(WORD w) {
    Hotkey hk;
    hk.vk = LOBYTE(w);
    BYTE flags = HIBYTE(w);
    hk.modifiers = 0;
    if (flags & HOTKEYF_SHIFT) hk.modifiers |= MOD_SHIFT;
    if (flags & HOTKEYF_CONTROL) hk.modifiers |= MOD_CONTROL;
    if (flags & HOTKEYF_ALT) hk.modifiers |= MOD_ALT;
    return hk;
}

/// 快捷键行：HOTKEY 控件 / Win 复选框 / Clear 按钮 ⇄ Settings 字段
struct ShortcutRow {
    int hotkey, win, clear;
    Hotkey Settings::*field;
};
constexpr ShortcutRow kShortcutRows[] = {
    {kHkRead, kReadWin, kHkReadClear, &Settings::readShortcut},
    {kHkRewrite, kRewriteWin, kHkRewriteClear, &Settings::rewriteShortcut},
    {kHkSpeak, kSpeakWin, kHkSpeakClear, &Settings::speakShortcut},
    {kHkExplain, kExplainWin, kHkExplainClear, &Settings::explainShortcut},
};

void updateShortcutControls() {
    const Settings& s = Settings::shared();
    for (const auto& row : kShortcutRows) {
        EnableWindow(ctrl(row.win), (s.*row.field).isConfigured());
        EnableWindow(ctrl(row.clear), (s.*row.field).isConfigured());
    }
}

/// hk 是否与本行以外的已配置快捷键重复
bool duplicatesOtherShortcut(const Settings& s, const ShortcutRow& row, const Hotkey& hk) {
    for (const auto& other : kShortcutRows)
        if (other.hotkey != row.hotkey && (s.*other.field).isConfigured() && s.*other.field == hk)
            return true;
    return false;
}

enum class RowResult { NotMine, Ignored, Changed };

RowResult handleShortcutRow(int id, int code) {
    Settings& s = Settings::shared();
    auto warnDuplicate = [] {
        MessageBoxW(g.hwnd, i18n::Text(L"Translate, rewrite, explain and read aloud must use different shortcuts.", L"翻译、改写、解释和朗读必须使用不同的快捷键。"),
                    i18n::Text(L"TypeTide — duplicate shortcut", L"TypeTide — 快捷键重复"), MB_OK | MB_ICONWARNING);
    };
    for (const auto& row : kShortcutRows) {
        Hotkey& current = s.*row.field;
        if (id == row.hotkey) {
            if (code != EN_CHANGE) return RowResult::Ignored;
            Hotkey hk = hotkeyFromControl((WORD)SendMessageW(ctrl(row.hotkey), HKM_GETHOTKEY, 0, 0));
            if (hk.vk == 0) {
                current = {0, 0};
                CheckDlgButton(g.hwnd, row.win, BST_UNCHECKED);
                return RowResult::Changed;
            }
            if (IsDlgButtonChecked(g.hwnd, row.win) == BST_CHECKED) hk.modifiers |= MOD_WIN;
            if (duplicatesOtherShortcut(s, row, hk)) {
                warnDuplicate();
                SendMessageW(ctrl(row.hotkey), HKM_SETHOTKEY, hotkeyToControl(current), 0);
                return RowResult::Ignored;
            }
            current = hk;
            return RowResult::Changed;
        }
        if (id == row.win) {
            if (!current.isConfigured()) {
                CheckDlgButton(g.hwnd, row.win, BST_UNCHECKED);
                return RowResult::Ignored;
            }
            Hotkey hk = current;
            if (IsDlgButtonChecked(g.hwnd, row.win) == BST_CHECKED) hk.modifiers |= MOD_WIN;
            else hk.modifiers &= ~MOD_WIN;
            if (duplicatesOtherShortcut(s, row, hk)) {
                warnDuplicate();
                CheckDlgButton(g.hwnd, row.win, current.modifiers & MOD_WIN ? BST_CHECKED : BST_UNCHECKED);
                return RowResult::Ignored;
            }
            current = hk;
            return RowResult::Changed;
        }
        if (id == row.clear) {
            current = {0, 0};
            SendMessageW(ctrl(row.hotkey), HKM_SETHOTKEY, 0, 0);
            CheckDlgButton(g.hwnd, row.win, BST_UNCHECKED);
            return RowResult::Changed;
        }
    }
    return RowResult::NotMine;
}

// ---------- 朗读设置 ----------

void fillVoiceCombo(int comboId, Language language, std::vector<std::wstring>& ids) {
    HWND combo = ctrl(comboId);
    const Settings& s = Settings::shared();
    const auto voices = speech::Service::shared().voices(language);
    auto it = s.speechVoices.find(lang::Code(language));
    const std::wstring chosen = it != s.speechVoices.end() ? it->second : L"";
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    SendMessageW(combo, CB_ADDSTRING, 0,
                 (LPARAM)(voices.empty() ? i18n::Text(L"No voice installed for this language", L"未安装此语言的语音") : i18n::Text(L"Automatic", L"自动")));
    ids.assign(1, L"");
    int selected = 0;
    for (const auto& v : voices) {
        std::wstring label = v.name + L" (" + v.locale + L")";
        SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)label.c_str());
        if (v.id == chosen) selected = (int)ids.size();
        ids.push_back(v.id);
    }
    SendMessageW(combo, CB_SETCURSEL, selected, 0);
}

/// 弹窗宽高输入框：0 显示为空（自动 / 不限）
void showPopupSize(const Settings& s) {
    auto show = [](HWND edit, int v) { SetWindowTextW(edit, v > 0 ? std::to_wstring(v).c_str() : L""); };
    show(ctrl(kPopupMaxWidth), s.popupMaxWidth);
    show(ctrl(kPopupMaxHeight), s.popupMaxHeight);
}

void fillVoiceCombos() {
    const Settings& s = Settings::shared();
    fillVoiceCombo(kNativeVoice, s.nativeLanguage, g.nativeVoiceIds);
    fillVoiceCombo(kForeignVoice, s.foreignLanguage, g.foreignVoiceIds);
}

void storeVoiceChoice(int comboId, Language language, const std::vector<std::wstring>& ids) {
    Settings& s = Settings::shared();
    const int idx = (int)SendMessageW(ctrl(comboId), CB_GETCURSEL, 0, 0);
    const std::wstring id = idx > 0 && idx < (int)ids.size() ? ids[idx] : L"";
    if (id.empty()) s.speechVoices.erase(lang::Code(language));
    else s.speechVoices[lang::Code(language)] = id;
}

void previewVoice(Language language) {
    std::wstring error;
    if (!speech::Service::shared().speak(speech::SampleText(language), language,
                                         speech::Source::Preview, &error))
        MessageBoxW(g.hwnd, error.c_str(), i18n::Text(L"TypeTide — read aloud", L"TypeTide — 朗读"), MB_OK | MB_ICONINFORMATION);
}

// ---------- 页构建 ----------

void updateBackendEnabled() {
    const Settings& s = Settings::shared();
    bool ollama = s.backend == TranslationBackend::Ollama;
    bool cloud = s.backend == TranslationBackend::OpenAI;
    EnableWindow(ctrl(kOllamaModel), ollama);
    EnableWindow(ctrl(kOllamaRefresh), ollama);
    EnableWindow(ctrl(kOaiProvider), cloud);
    EnableWindow(ctrl(kOaiUrl), cloud);
    EnableWindow(ctrl(kOaiKey), cloud);
    EnableWindow(ctrl(kOaiModel), cloud);
}

/// 解释页：按解释后端启用输入框；翻译后端是内置模型时"跟随"会失败，提示改选
void updateExplainControls() {
    const Settings& s = Settings::shared();
    const bool ollama = s.explainBackend == ExplainBackend::Ollama;
    const bool cloud = s.explainBackend == ExplainBackend::OpenAI;
    EnableWindow(ctrl(kExplainOllamaModel), ollama);
    EnableWindow(ctrl(kExplainOaiUrl), cloud);
    EnableWindow(ctrl(kExplainOaiKey), cloud);
    EnableWindow(ctrl(kExplainOaiModel), cloud);
    SetWindowTextW(ctrl(kExplainFollowHint), s.backend == TranslationBackend::BuiltIn
        ? i18n::Text(L"⚠ The built-in model can only translate — choose Ollama or an API below to explain terms.", L"⚠ 内置模型仅支持翻译。解释词语请在下方选择 Ollama 或 API。")
        : i18n::Text(L"Uses the translation backend and model.", L"使用翻译的后端和模型。"));
}

void updateBuiltInStatus() {
    if (!g.hwnd || !ctrl(kBuiltInDownload)) return;
    const bool downloading = g.modelDownloadCancel != nullptr;
    SetWindowTextW(ctrl(kBuiltInDownload), downloading ? i18n::Text(L"Cancel download", L"取消下载") :
                   builtin::Installed() ? i18n::Text(L"Model ready", L"模型已就绪") : i18n::Text(L"Download model · 2.49 GB", L"下载模型 · 2.49 GB"));
    EnableWindow(ctrl(kBuiltInDownload), downloading || !builtin::Installed());
    if (!downloading)
        SetWindowTextW(ctrl(kBuiltInStatus), builtin::Installed()
            ? i18n::Text(L"Ready for private offline translation · Faithful only", L"可离线翻译，保护隐私 · 仅支持忠实风格")
            : i18n::Text(L"One-time download from Hugging Face; selected text stays on this PC.", L"从 Hugging Face 下载一次即可使用，所选文本留在本机。"));
}

int cloudProviderIndex(const std::string& baseUrl) {
    if (baseUrl.find("api.openai.com") != std::string::npos) return 0;
    if (baseUrl.find("openrouter.ai") != std::string::npos) return 1;
    if (baseUrl.find("api.deepseek.com") != std::string::npos) return 2;
    return 3;
}

void applyCloudProviderPreset(int index) {
    Settings& s = Settings::shared();
    switch (index) {
    case 0:
        s.openAIBaseURL = "https://api.openai.com/v1";
        s.openAIModel = "gpt-5-mini";
        break;
    case 1:
        s.openAIBaseURL = "https://openrouter.ai/api/v1";
        s.openAIModel = "openai/gpt-5-mini";
        break;
    case 2:
        s.openAIBaseURL = "https://api.deepseek.com";
        s.openAIModel = "deepseek-v4-flash";
        break;
    default:
        return;
    }
    SetWindowTextW(ctrl(kOaiUrl), util::Widen(s.openAIBaseURL).c_str());
    SetWindowTextW(ctrl(kOaiModel), util::Widen(s.openAIModel).c_str());
}

/// 后台拉取已装模型列表，回主线程填充下拉框（Settings 快照在主线程拍好）
void fetchOllamaModelsAsync() {
    ollamamodels::FetchInstalledAsync(g.hwnd, kMsgOllamaModels);
}

void updateLangWarn() {
    const Settings& s = Settings::shared();
    SetWindowTextW(ctrl(kLangWarn),
                   s.nativeLanguage == s.foreignLanguage
                       ? i18n::Text(L"⚠ Native and foreign are the same language — translation won't do anything useful.", L"⚠ 母语和外语相同，请选择不同语言。")
                       : i18n::Text(L"TypeTide translates between your native and foreign language. Auto direction detects the text and translates the other way.", L"TypeTide 在母语和外语之间互译，自动方向会检测文本语言。"));
}

void buildPages() {
    const Settings& s = Settings::shared();
    g.pages.assign(kPageCount, {});
    const int x = 222, w = 560;
    int y;
    const wchar_t* pageTitles[] = {
        i18n::Text(L"General", L"常规"), i18n::Text(L"Translation backend", L"翻译后端"), i18n::Text(L"Explain terms", L"词语解释"), i18n::Text(L"Languages", L"翻译语言"), i18n::Text(L"Keyboard shortcuts", L"键盘快捷键"),
        i18n::Text(L"Behavior", L"行为"), i18n::Text(L"Excluded apps", L"排除应用"), i18n::Text(L"Diagnostics", L"诊断"), i18n::Text(L"About TypeTide", L"关于 TypeTide")
    };
    for (int page = 0; page < kPageCount; ++page) {
        HWND title = makeLabel(pageTitles[page], x, 26, w, kPageTitle0 + page);
        SendMessageW(title, WM_SETFONT, (WPARAM)g.fontTitle, TRUE);
        SetWindowPos(title, nullptr, px(x), px(26), px(w), px(36), SWP_NOZORDER);
        g.pages[page].push_back(title);
    }

    // --- General ---
    y = 82;
    {
    std::vector<HWND> controls = {
        makeLabel(i18n::Text(L"APP STATUS", L"应用状态"), x, y, w, -1, true),
        make(L"BUTTON", i18n::Text(L"Enable TypeTide", L"启用 TypeTide"), WS_TABSTOP | BS_AUTOCHECKBOX, x, y + 26, 180, 22, kEnable),
        makeLabel(i18n::Text(L"STARTUP", L"启动"), x, y + 62, w, -1, true),
        make(L"BUTTON", i18n::Text(L"Launch at login", L"登录时启动"), WS_TABSTOP | BS_AUTOCHECKBOX, x, y + 88, 180, 22, kLogin),
        makeLabel(i18n::Text(L"Interface language:", L"界面语言："), x, y + 139, 145, kUiLanguageLabel),
        make(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, x + 150, y + 135, 230, 160, kUiLanguage),
        makeLabel(i18n::Text(L"UPDATES", L"更新"), x, y + 194, w, -1, true),
        makeLabel((std::wstring(i18n::Text(L"Version ", L"版本 ")) + util::Widen(TYPETIDE_VERSION_STRING)).c_str(), x, y + 222, 200, kVersionLabel),
        make(L"BUTTON", i18n::Text(L"Check for updates", L"检查更新"), WS_TABSTOP | BS_PUSHBUTTON, x, y + 250, 150, 32, kCheckUpdate),
        makeLabel(L"", x, y + 302, w, kFirstRunHint),
    };
    g.pages[kPageGeneral].insert(g.pages[kPageGeneral].end(), controls.begin(), controls.end());
    }
    CheckDlgButton(g.hwnd, kEnable, s.enabled ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g.hwnd, kLogin, launchatlogin::IsEnabled() ? BST_CHECKED : BST_UNCHECKED);
    for (const wchar_t* label : {L"跟随系统 / System", L"English", L"简体中文"})
        SendMessageW(ctrl(kUiLanguage), CB_ADDSTRING, 0, (LPARAM)label);
    SendMessageW(ctrl(kUiLanguage), CB_SETCURSEL,
                 s.uiLanguage == "en" ? 1 : s.uiLanguage == "zh-CN" ? 2 : 0, 0);
    updateFirstRunCompletion();

    // --- Backend ---
    y = 82;
    {
    std::vector<HWND> controls = {
        makeLabel(i18n::Text(L"PROVIDER", L"服务提供方"), x, y, w, -1, true),
        make(L"BUTTON", i18n::Text(L"Built-in (Offline) — TranslateGemma 4B", L"内置（离线）— TranslateGemma 4B"), WS_TABSTOP | WS_GROUP | BS_AUTORADIOBUTTON,
             x, y + 26, 350, 22, kBackendBuiltIn),
        make(L"BUTTON", i18n::Text(L"Download model · 2.49 GB", L"下载模型 · 2.49 GB"), WS_TABSTOP | BS_PUSHBUTTON,
             x + 20, y + 52, 225, 30, kBuiltInDownload),
        makeLabel(i18n::Text(L"One-time download from Hugging Face; selected text stays on this PC.", L"从 Hugging Face 下载一次即可使用，所选文本留在本机。"),
                  x + 20, y + 87, w - 20, kBuiltInStatus),
        make(L"BUTTON", i18n::Text(L"Local (Ollama) — private, offline", L"本地（Ollama）— 私密、离线"), WS_TABSTOP | BS_AUTORADIOBUTTON,
             x, y + 120, 300, 22, kBackendOllama),
        makeLabel(i18n::Text(L"Ollama model", L"Ollama 模型"), x + 20, y + 150, 90, kOllamaModelLabel),
        // 可编辑下拉框：列出已装模型，也允许手输
        make(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWN | WS_VSCROLL, x + 120, y + 146, 250, 240, kOllamaModel),
        make(L"BUTTON", i18n::Text(L"Refresh", L"刷新"), WS_TABSTOP | BS_PUSHBUTTON, x + 380, y + 145, 80, 32, kOllamaRefresh),
        makeLabel(i18n::Text(L"Ollama at http://127.0.0.1:11434 — run `ollama serve` and pull a model first.", L"Ollama 地址：http://127.0.0.1:11434，请先运行 `ollama serve` 并下载模型。"),
                  x + 20, y + 179, w - 20, kOllamaHint),
        make(L"BUTTON", i18n::Text(L"OpenAI-compatible API", L"兼容 OpenAI 的 API"), WS_TABSTOP | BS_AUTORADIOBUTTON,
             x, y + 209, 260, 22, kBackendOpenAI),
        makeLabel(i18n::Text(L"Provider", L"服务商"), x + 20, y + 238, 90, kOaiProviderLabel),
        make(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, x + 120, y + 234, 250, 180, kOaiProvider),
        makeLabel(i18n::Text(L"Base URL", L"接口地址"), x + 20, y + 272, 90, kOaiUrlLabel),
        make(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, x + 120, y + 268, 400, 30, kOaiUrl),
        makeLabel(i18n::Text(L"API key", L"API 密钥"), x + 20, y + 306, 90, kOaiKeyLabel),
        make(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL | ES_PASSWORD, x + 120, y + 302, 400, 30, kOaiKey),
        makeLabel(i18n::Text(L"API model", L"API 模型"), x + 20, y + 340, 90, kOaiModelLabel),
        make(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, x + 120, y + 336, 280, 30, kOaiModel),
        makeLabel(i18n::Text(L"API key is stored securely in Windows Credential Manager.", L"API 密钥安全保存在 Windows 凭据管理器中。"),
                  x + 20, y + 371, w - 20, kOaiHint),
        makeLabel(i18n::Text(L"Privacy: triggered selections are sent to the configured cloud endpoint. Use a local backend or exclude sensitive apps for private text.", L"隐私：触发翻译时，选中文本会发送至所配置的云端接口。私密文本请使用本地后端或排除敏感应用。"),
                  x + 20, y + 391, w - 20, kPrivacyHint),
        make(L"BUTTON", i18n::Text(L"Test connection", L"测试连接"), WS_TABSTOP | BS_PUSHBUTTON,
             x + 20, y + 422, 130, 30, kBackendTest),
        makeLabel(i18n::Text(L"Uses fixed synthetic text, never your clipboard.", L"使用固定测试文本，不读取剪贴板。"),
                  x + 165, y + 428, w - 165, kBackendStatus),
    };
    g.pages[kPageBackend].insert(g.pages[kPageBackend].end(), controls.begin(), controls.end());
    }
    CheckDlgButton(g.hwnd, s.backend == TranslationBackend::BuiltIn ? kBackendBuiltIn
                        : s.backend == TranslationBackend::Ollama ? kBackendOllama : kBackendOpenAI, BST_CHECKED);
    SetWindowTextW(ctrl(kOllamaModel), util::Widen(s.ollamaModel).c_str());
    SetWindowTextW(ctrl(kOaiUrl), util::Widen(s.openAIBaseURL).c_str());
    SetWindowTextW(ctrl(kOaiKey), util::Widen(s.openAIKey).c_str());
    SetWindowTextW(ctrl(kOaiModel), util::Widen(s.openAIModel).c_str());
    {
        HWND provider = ctrl(kOaiProvider);
        const wchar_t* providers[] = {L"OpenAI", L"OpenRouter", L"DeepSeek", i18n::Text(L"Custom endpoint", L"自定义接口")};
        for (auto* name : providers) SendMessageW(provider, CB_ADDSTRING, 0, (LPARAM)name);
        SendMessageW(provider, CB_SETCURSEL, cloudProviderIndex(s.openAIBaseURL), 0);
    }
    updateBackendEnabled();
    updateBuiltInStatus();
    SetWindowPos(ctrl(kPrivacyHint), nullptr,
                 px(x + 20), px(y + 391), px(w - 20), px(35), SWP_NOZORDER);

    // --- Explain ---
    y = 82;
    {
    std::vector<HWND> controls = {
        makeLabel(i18n::Text(L"EXPLANATION MODEL", L"解释模型"), x, y, w, -1, true),
        make(L"BUTTON", i18n::Text(L"Same as translation", L"与翻译相同"), WS_TABSTOP | WS_GROUP | BS_AUTORADIOBUTTON,
             x, y + 26, 300, 22, kExplainFollow),
        makeLabel(L"", x + 20, y + 50, w - 20, kExplainFollowHint),
        make(L"BUTTON", i18n::Text(L"Local (Ollama)", L"本地（Ollama）"), WS_TABSTOP | BS_AUTORADIOBUTTON, x, y + 92, 300, 22, kExplainOllama),
        makeLabel(i18n::Text(L"Ollama model", L"Ollama 模型"), x + 20, y + 122, 90, kExplainOllamaModelLabel),
        make(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, x + 120, y + 118, 250, 30, kExplainOllamaModel),
        make(L"BUTTON", i18n::Text(L"OpenAI-compatible API", L"兼容 OpenAI 的 API"), WS_TABSTOP | BS_AUTORADIOBUTTON, x, y + 158, 300, 22, kExplainOpenAI),
        makeLabel(i18n::Text(L"Base URL", L"接口地址"), x + 20, y + 188, 90, kExplainOaiUrlLabel),
        make(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, x + 120, y + 184, 400, 30, kExplainOaiUrl),
        makeLabel(i18n::Text(L"API key", L"API 密钥"), x + 20, y + 222, 90, kExplainOaiKeyLabel),
        make(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL | ES_PASSWORD, x + 120, y + 218, 400, 30, kExplainOaiKey),
        makeLabel(i18n::Text(L"API model", L"API 模型"), x + 20, y + 256, 90, kExplainOaiModelLabel),
        make(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, x + 120, y + 252, 280, 30, kExplainOaiModel),
        makeLabel(i18n::Text(L"Empty fields reuse the translation settings. The translation API key is reused only when the base URL is the same. Explained text is sent to this endpoint.", L"留空时沿用翻译设置，仅在接口地址相同时复用翻译 API 密钥。待解释文本将发送至此接口。"),
                  x + 20, y + 288, w - 20, kExplainOaiHint),
        makeLabel(i18n::Text(L"DETAIL", L"详细程度"), x, y + 338, w, -1, true),
        makeLabel(i18n::Text(L"Explanation detail:", L"解释详细程度："), x, y + 367, 130, kExplainDetailLabel),
        make(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, x + 150, y + 364, 230, 200, kExplainDetail),
        makeLabel(i18n::Text(L"Concise: definition, meaning in context, one example. Detailed: adds word origin, related terms and more examples.", L"简洁：定义、上下文含义和一个例子。详细：补充词源、相关词语及更多例子。"),
                  x, y + 400, w, kExplainDetailHint),
    };
    g.pages[kPageExplain].insert(g.pages[kPageExplain].end(), controls.begin(), controls.end());
    }
    CheckDlgButton(g.hwnd, s.explainBackend == ExplainBackend::Ollama ? kExplainOllama
                        : s.explainBackend == ExplainBackend::OpenAI ? kExplainOpenAI : kExplainFollow, BST_CHECKED);
    SetWindowTextW(ctrl(kExplainOllamaModel), util::Widen(s.explainOllamaModel).c_str());
    SetWindowTextW(ctrl(kExplainOaiUrl), util::Widen(s.explainOpenAIBaseURL).c_str());
    SetWindowTextW(ctrl(kExplainOaiKey), util::Widen(s.explainOpenAIKey).c_str());
    SetWindowTextW(ctrl(kExplainOaiModel), util::Widen(s.explainOpenAIModel).c_str());
    SendMessageW(ctrl(kExplainOllamaModel), EM_SETCUEBANNER, TRUE, (LPARAM)i18n::Text(L"Empty = translation model", L"留空则沿用翻译模型"));
    SendMessageW(ctrl(kExplainOaiUrl), EM_SETCUEBANNER, TRUE, (LPARAM)i18n::Text(L"Empty = translation base URL", L"留空则沿用翻译接口地址"));
    SendMessageW(ctrl(kExplainOaiModel), EM_SETCUEBANNER, TRUE, (LPARAM)i18n::Text(L"Empty = translation model", L"留空则沿用翻译模型"));
    {
        HWND detail = ctrl(kExplainDetail);
        SendMessageW(detail, CB_ADDSTRING, 0, (LPARAM)i18n::Text(L"Concise", L"简洁"));
        SendMessageW(detail, CB_ADDSTRING, 0, (LPARAM)i18n::Text(L"Detailed", L"详细"));
        SendMessageW(detail, CB_SETCURSEL, s.explainDetail == ExplainDetail::Detailed ? 1 : 0, 0);
    }
    updateExplainControls();
    // 提示文字两行高（内置模型警告也可能折行）
    SetWindowPos(ctrl(kExplainFollowHint), nullptr, px(x + 20), px(y + 50), px(w - 20), px(36), SWP_NOZORDER);
    SetWindowPos(ctrl(kExplainOaiHint), nullptr, px(x + 20), px(y + 288), px(w - 20), px(40), SWP_NOZORDER);
    SetWindowPos(ctrl(kExplainDetailHint), nullptr, px(x), px(y + 400), px(w), px(40), SWP_NOZORDER);

    // --- Language ---
    y = 82;
    {
    std::vector<HWND> controls = {
        makeLabel(i18n::Text(L"Native language:", L"母语："), x, y + 3, 120, kNativeLabel),
        make(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, x + 140, y, 240, 300, kNative),
        makeLabel(i18n::Text(L"Foreign language:", L"外语："), x, y + 37, 120, kForeignLabel),
        make(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, x + 140, y + 34, 240, 300, kForeign),
        makeLabel(i18n::Text(L"Read direction:", L"阅读翻译方向："), x, y + 85, 120, kReadDirLabel),
        make(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, x + 140, y + 82, 240, 200, kReadDir),
        makeLabel(i18n::Text(L"Rewrite direction:", L"改写翻译方向："), x, y + 119, 120, kRewriteDirLabel),
        make(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, x + 140, y + 116, 240, 200, kRewriteDir),
        makeLabel(L"", x, y + 156, w, kLangWarn),
    };
    g.pages[kPageLanguage].insert(g.pages[kPageLanguage].end(), controls.begin(), controls.end());
    }
    fillLanguageCombo(ctrl(kNative), s.nativeLanguage);
    fillLanguageCombo(ctrl(kForeign), s.foreignLanguage);
    fillDirectionCombo(ctrl(kReadDir), s.readDirection);
    fillDirectionCombo(ctrl(kRewriteDir), s.rewriteDirection);
    updateLangWarn();
    // 警告区两行高
    SetWindowPos(ctrl(kLangWarn), nullptr, px(x), px(y + 156), px(w), px(40), SWP_NOZORDER);

    // --- Shortcuts ---
    y = 82;
    {
    std::vector<HWND> controls = {
        makeLabel(i18n::Text(L"Translate selection (read):", L"翻译选中文本（阅读）："), x, y + 4, 180, kHkReadLabel),
        make(HOTKEY_CLASSW, L"", WS_TABSTOP, x + 195, y, 155, 24, kHkRead),
        make(L"BUTTON", i18n::Text(L"Win key", L"Win 键"), WS_TABSTOP | BS_AUTOCHECKBOX, x + 365, y + 1, 80, 22, kReadWin),
        make(L"BUTTON", i18n::Text(L"Clear", L"清除"), WS_TABSTOP | BS_PUSHBUTTON, x + 455, y, 64, 24, kHkReadClear),
        makeLabel(i18n::Text(L"Rewrite && replace (write):", L"改写并替换（写作）："), x, y + 38, 180, kHkRewriteLabel),
        make(HOTKEY_CLASSW, L"", WS_TABSTOP, x + 195, y + 34, 155, 24, kHkRewrite),
        make(L"BUTTON", i18n::Text(L"Win key", L"Win 键"), WS_TABSTOP | BS_AUTOCHECKBOX, x + 365, y + 35, 80, 22, kRewriteWin),
        make(L"BUTTON", i18n::Text(L"Clear", L"清除"), WS_TABSTOP | BS_PUSHBUTTON, x + 455, y + 34, 64, 24, kHkRewriteClear),
        makeLabel(i18n::Text(L"Read selection aloud:", L"朗读选中文本："), x, y + 72, 180, kHkSpeakLabel),
        make(HOTKEY_CLASSW, L"", WS_TABSTOP, x + 195, y + 68, 155, 24, kHkSpeak),
        make(L"BUTTON", i18n::Text(L"Win key", L"Win 键"), WS_TABSTOP | BS_AUTOCHECKBOX, x + 365, y + 69, 80, 22, kSpeakWin),
        make(L"BUTTON", i18n::Text(L"Clear", L"清除"), WS_TABSTOP | BS_PUSHBUTTON, x + 455, y + 68, 64, 24, kHkSpeakClear),
        makeLabel(i18n::Text(L"Explain term:", L"解释词语："), x, y + 106, 180, kHkExplainLabel),
        make(HOTKEY_CLASSW, L"", WS_TABSTOP, x + 195, y + 102, 155, 24, kHkExplain),
        make(L"BUTTON", i18n::Text(L"Win key", L"Win 键"), WS_TABSTOP | BS_AUTOCHECKBOX, x + 365, y + 103, 80, 22, kExplainWin),
        make(L"BUTTON", i18n::Text(L"Clear", L"清除"), WS_TABSTOP | BS_PUSHBUTTON, x + 455, y + 102, 64, 24, kHkExplainClear),
        makeLabel(i18n::Text(L"Translate action:", L"翻译操作："), x, y + 144, 180, kReadActionLabel),
        make(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, x + 195, y + 140, 300, 220, kReadAction),
        makeLabel(i18n::Text(L"Rewrite action:", L"改写操作："), x, y + 178, 180, kRewriteActionLabel),
        make(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, x + 195, y + 174, 300, 220, kRewriteAction),
        make(L"BUTTON", i18n::Text(L"Restore defaults", L"恢复默认"), WS_TABSTOP | BS_PUSHBUTTON, x, y + 218, 120, 28, kHkRestoreDefaults),
        make(L"BUTTON", i18n::Text(L"Verify shortcuts", L"验证快捷键"), WS_TABSTOP | BS_PUSHBUTTON, x + 130, y + 218, 120, 28, kHkVerify),
        makeLabel(i18n::Text(L"Changes apply immediately. Keep at least one shortcut; configured shortcuts must be different. Press the read-aloud shortcut again to stop.", L"更改立即生效。请至少保留一个快捷键，各快捷键不能重复。再次按下朗读快捷键可停止。"),
                  x, y + 258, w, kHkNote),
    };
    g.pages[kPageShortcuts].insert(g.pages[kPageShortcuts].end(), controls.begin(), controls.end());
    }
    SendMessageW(ctrl(kHkRead), HKM_SETHOTKEY, hotkeyToControl(s.readShortcut), 0);
    SendMessageW(ctrl(kHkRewrite), HKM_SETHOTKEY, hotkeyToControl(s.rewriteShortcut), 0);
    SendMessageW(ctrl(kHkSpeak), HKM_SETHOTKEY, hotkeyToControl(s.speakShortcut), 0);
    SendMessageW(ctrl(kHkExplain), HKM_SETHOTKEY, hotkeyToControl(s.explainShortcut), 0);
    CheckDlgButton(g.hwnd, kReadWin, s.readShortcut.modifiers & MOD_WIN ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g.hwnd, kRewriteWin, s.rewriteShortcut.modifiers & MOD_WIN ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g.hwnd, kSpeakWin, s.speakShortcut.modifiers & MOD_WIN ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g.hwnd, kExplainWin, s.explainShortcut.modifiers & MOD_WIN ? BST_CHECKED : BST_UNCHECKED);
    updateShortcutControls();
    SetWindowPos(ctrl(kHkNote), nullptr, px(x), px(y + 258), px(w), px(40), SWP_NOZORDER);
    fillShortcutActionCombo(ctrl(kReadAction), s.readShortcutAction);
    fillShortcutActionCombo(ctrl(kRewriteAction), s.rewriteShortcutAction);

    // --- Behavior ---
    y = 82;
    {
    std::vector<HWND> controls = {
        makeLabel(i18n::Text(L"On text selection:", L"选中文本时："), x, y + 3, 130, kTriggerLabel),
        make(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, x + 150, y, 230, 200, kTrigger),
        make(L"BUTTON", i18n::Text(L"Preview before replacing (rewrite)", L"替换前预览（改写）"), WS_TABSTOP | BS_AUTOCHECKBOX,
             x, y + 44, w, 22, kPreview),
        makeLabel(i18n::Text(L"Read style:", L"阅读翻译风格："), x, y + 87, 130, kReadStyleLabel),
        make(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, x + 150, y + 84, 230, 200, kReadStyle),
        makeLabel(i18n::Text(L"Rewrite style:", L"改写风格："), x, y + 121, 130, kRewriteStyleLabel),
        make(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, x + 150, y + 118, 230, 200, kRewriteStyle),
        makeLabel(i18n::Text(L"READ ALOUD", L"朗读"), x, y + 170, w, -1, true),
        makeLabel(i18n::Text(L"Speed:", L"语速："), x, y + 199, 130, kSpeechRateLabel),
        make(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, x + 150, y + 196, 120, 200, kSpeechRate),
        makeLabel(i18n::Text(L"Native voice:", L"母语音色："), x, y + 233, 130, kNativeVoiceLabel),
        make(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, x + 150, y + 230, 300, 240, kNativeVoice),
        make(L"BUTTON", i18n::Text(L"Preview", L"试听"), WS_TABSTOP | BS_PUSHBUTTON, x + 460, y + 229, 80, 26, kNativeVoicePreview),
        makeLabel(i18n::Text(L"Foreign voice:", L"外语音色："), x, y + 267, 130, kForeignVoiceLabel),
        make(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, x + 150, y + 264, 300, 240, kForeignVoice),
        make(L"BUTTON", i18n::Text(L"Preview", L"试听"), WS_TABSTOP | BS_PUSHBUTTON, x + 460, y + 263, 80, 26, kForeignVoicePreview),
        make(L"BUTTON", i18n::Text(L"Read the translation aloud when it finishes", L"翻译完成后自动朗读"), WS_TABSTOP | BS_AUTOCHECKBOX,
             x, y + 304, w, 22, kAutoSpeak),
        makeLabel(i18n::Text(L"Uses Windows voices offline — text never leaves this PC. Add voices in Windows Settings → Time & language → Speech.", L"使用 Windows 离线语音，文本不会离开本机。可在 Windows 设置 → 时间和语言 → 语音中添加语音。"),
                  x, y + 334, w, kSpeechHint),
        makeLabel(i18n::Text(L"POPUP", L"弹窗"), x, y + 386, w, -1, true),
        // 同一行控件按 24px 输入框对齐：下拉框/标签 +3，按钮高 26 上移 1
        makeLabel(i18n::Text(L"Close popup:", L"关闭弹窗："), x, y + 413, 140, kPopupDismissLabel),
        make(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, x + 150, y + 410, 250, 120, kPopupDismiss),
        makeLabel(i18n::Text(L"Keep open: the next translation reuses the open popup.", L"常驻时，新的翻译会复用当前弹窗。"),
                  x + 150, y + 440, w - 150, kPopupDismissHint),
        makeLabel(i18n::Text(L"Size:", L"尺寸："), x, y + 471, 140, kPopupSizeLabel),
        make(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_NUMBER | ES_CENTER, x + 150, y + 468, 60, 24, kPopupMaxWidth),
        make(L"STATIC", L"×", SS_CENTER, x + 210, y + 471, 20, 18, kPopupTimes),
        make(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_NUMBER | ES_CENTER, x + 230, y + 468, 60, 24, kPopupMaxHeight),
        makeLabel(i18n::Text(L"px", L"像素"), x + 298, y + 471, 40, kPopupUnit),
        makeLabel(i18n::Text(L"Width is fixed; height grows with the text up to the limit, then scrolls. Leave empty for automatic: 1/3 of the screen wide, no height limit. Dragging the popup's edges updates these values.",
                             L"宽度固定；高度随内容增长，到上限后滚动。留空为自动：宽度取屏幕 1/3，高度不限。拖动弹窗边缘会同步更新这两个值。"),
                  x + 150, y + 500, w - 150, kPopupHint),
    };
    g.pages[kPageBehavior].insert(g.pages[kPageBehavior].end(), controls.begin(), controls.end());
    }
    {
        HWND trig = ctrl(kTrigger);
        const wchar_t* items[] = {i18n::Text(L"Off (shortcut only)", L"关闭（仅快捷键）"), i18n::Text(L"Show floating icon", L"显示悬浮图标"), i18n::Text(L"Auto-translate", L"自动翻译")};
        for (auto* it : items) SendMessageW(trig, CB_ADDSTRING, 0, (LPARAM)it);
        SendMessageW(trig, CB_SETCURSEL, (int)s.selectionTrigger, 0);
    }
    CheckDlgButton(g.hwnd, kPreview, s.rewritePreview ? BST_CHECKED : BST_UNCHECKED);
    fillStyleCombo(ctrl(kReadStyle), s.readStyle);
    fillStyleCombo(ctrl(kRewriteStyle), s.rewriteStyle);
    {
        HWND rate = ctrl(kSpeechRate);
        int selected = 2;
        for (size_t i = 0; i < std::size(speech::kRates); ++i) {
            wchar_t label[16];
            swprintf_s(label, L"%gx", speech::kRates[i]);
            SendMessageW(rate, CB_ADDSTRING, 0, (LPARAM)label);
            if (std::abs(speech::kRates[i] - s.speechRate) < 0.01) selected = (int)i;
        }
        SendMessageW(rate, CB_SETCURSEL, selected, 0);
    }
    speech::Service::shared().refreshVoices();  // 用户可能刚装了新语音
    fillVoiceCombos();
    CheckDlgButton(g.hwnd, kAutoSpeak, s.autoSpeakTranslation ? BST_CHECKED : BST_UNCHECKED);
    SetWindowPos(ctrl(kSpeechHint), nullptr, px(x), px(y + 334), px(w), px(40), SWP_NOZORDER);
    for (const wchar_t* item : {i18n::Text(L"Click outside or press Esc", L"点击外部或按 Esc"),
                                i18n::Text(L"Only ✕ or Esc (keep open)", L"仅 ✕ 或 Esc（常驻）")})
        SendMessageW(ctrl(kPopupDismiss), CB_ADDSTRING, 0, (LPARAM)item);
    SendMessageW(ctrl(kPopupDismiss), CB_SETCURSEL, s.popupDismiss == PopupDismiss::Manual ? 1 : 0, 0);
    SendMessageW(ctrl(kPopupMaxWidth), EM_SETCUEBANNER, TRUE, (LPARAM)i18n::Text(L"Auto", L"自动"));
    SendMessageW(ctrl(kPopupMaxHeight), EM_SETCUEBANNER, TRUE, (LPARAM)i18n::Text(L"No limit", L"不限"));
    showPopupSize(s);
    SetWindowPos(ctrl(kPopupHint), nullptr, px(x + 150), px(y + 500), px(w - 150), px(54), SWP_NOZORDER);

    // --- Skip Apps ---
    y = 82;
    {
    std::vector<HWND> controls = {
        make(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, x, y, 280, 24, kSkipEdit),
        make(L"BUTTON", i18n::Text(L"Add", L"添加"), WS_TABSTOP | BS_PUSHBUTTON, x + 290, y - 1, 70, 26, kSkipAdd),
        make(L"LISTBOX", L"", WS_TABSTOP | WS_BORDER | WS_VSCROLL | LBS_NOTIFY, x, y + 34, 360, 240, kSkipList),
        make(L"BUTTON", i18n::Text(L"Remove", L"移除"), WS_TABSTOP | BS_PUSHBUTTON, x + 370, y + 34, 80, 26, kSkipRemove),
        makeLabel(i18n::Text(L"TypeTide stays inactive in these apps (executable name, e.g. notepad.exe or code.exe).", L"TypeTide 在这些应用中不生效（可执行文件名，例如 notepad.exe 或 code.exe）。"),
                  x, y + 284, w, kSkipHint),
    };
    g.pages[kPageSkipApps].insert(g.pages[kPageSkipApps].end(), controls.begin(), controls.end());
    }
    for (auto& app : s.skipApps)
        SendMessageW(ctrl(kSkipList), LB_ADDSTRING, 0, (LPARAM)app.c_str());

    // --- Diagnostics ---
    y = 82;
    {
    std::vector<HWND> controls = {
        makeLabel(i18n::Text(L"Stored only on this PC. Never includes selected text, translations, clipboard contents, app names, URLs, or credentials.", L"仅保存在本机，不包含选中文本、译文、剪贴板内容、应用名称、网址或凭据。"),
                  x, y, w, kDiagPrivacy),
        makeLabel(i18n::Text(L"Report file:", L"报告文件："), x, y + 52, 90, -1),
        makeLabel(diagnostics::Path().c_str(), x + 90, y + 52, w - 90, kDiagPath),
        make(L"BUTTON", i18n::Text(L"Export report…", L"导出报告…"), WS_TABSTOP | BS_PUSHBUTTON, x, y + 92, 130, 30, kDiagExport),
        make(L"BUTTON", i18n::Text(L"Clear diagnostics", L"清除诊断数据"), WS_TABSTOP | BS_PUSHBUTTON, x + 142, y + 92, 130, 30, kDiagClear),
    };
    g.pages[kPageDiagnostics].insert(g.pages[kPageDiagnostics].end(), controls.begin(), controls.end());
    }
    SetWindowPos(ctrl(kDiagPrivacy), nullptr, px(x), px(y), px(w), px(40), SWP_NOZORDER);

    // --- About ---
    y = 82;
    {
    std::vector<HWND> controls = {
        makeLabel(L"TypeTide " TYPETIDE_VERSION_STRING, x, y, 300, kAboutTitle, true),
        makeLabel(i18n::Text(L"System-wide AI translation && inline rewrite for Windows.\nPrivate local models or secure OpenAI-compatible cloud APIs.", L"Windows 全局 AI 翻译与原位改写。\n支持私密本地模型和兼容 OpenAI 的安全云端 API。"),
                  x, y + 28, w, kAboutDesc),
        make(L"SysLink",
             i18n::Text(L"<a href=\"https://github.com/everettjf/typetide\">GitHub</a>   ·   <a href=\"https://xnu.app/TypeTide/\">Website</a>   ·   <a href=\"https://discord.gg/eGzEaP6TzR\">Discord</a>",
                        L"<a href=\"https://github.com/everettjf/typetide\">GitHub</a>   ·   <a href=\"https://xnu.app/TypeTide/\">官方网站</a>   ·   <a href=\"https://discord.gg/eGzEaP6TzR\">Discord</a>"),
             WS_TABSTOP, x, y + 84, w, 22, kAboutLinks),
    };
    g.pages[kPageAbout].insert(g.pages[kPageAbout].end(), controls.begin(), controls.end());
    }
    // 描述区两行高
    SetWindowPos(ctrl(kAboutDesc), nullptr, px(x), px(y + 28), px(w), px(40), SWP_NOZORDER);
}

void showPage(int index) {
    for (int p = 0; p < (int)g.pages.size(); ++p)
        for (HWND c : g.pages[p])
            ShowWindow(c, p == index ? SW_SHOW : SW_HIDE);
}

void layoutForClientSize(int width, int height) {
    if (!g.hwnd || width <= 0 || height <= 0) return;
    if (g.clientWidth == 0 || g.clientHeight == 0) {
        g.clientWidth = width;
        g.clientHeight = height;
        return;
    }

    const int dx = width - g.clientWidth;
    const int dy = height - g.clientHeight;
    if (dx == 0 && dy == 0) return;

    HWND nav = ctrl(kTab);
    if (nav) {
        RECT r{};
        GetWindowRect(nav, &r);
        MapWindowPoints(nullptr, g.hwnd, reinterpret_cast<POINT*>(&r), 2);
        const int navWidth = static_cast<int>(r.right - r.left);
        const int navHeight = std::max(px(300), static_cast<int>(r.bottom - r.top) + dy);
        SetWindowPos(nav, nullptr, r.left, r.top, navWidth, navHeight, SWP_NOZORDER);
    }

    for (const auto& page : g.pages) {
        for (HWND control : page) {
            RECT r{};
            GetWindowRect(control, &r);
            MapWindowPoints(nullptr, g.hwnd, reinterpret_cast<POINT*>(&r), 2);
            int controlWidth = r.right - r.left;
            int controlHeight = r.bottom - r.top;
            const int rightGap = g.clientWidth - r.right;
            const int id = GetDlgCtrlID(control);
            if (rightGap <= px(48) || (id >= kPageTitle0 && id <= kPageTitle8))
                controlWidth = std::max(px(80), controlWidth + dx);
            if (id == kSkipList)
                controlHeight = std::max(px(120), controlHeight + dy);
            SetWindowPos(control, nullptr, r.left, r.top, controlWidth, controlHeight,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }

    g.clientWidth = width;
    g.clientHeight = height;
    InvalidateRect(g.hwnd, nullptr, TRUE);
}

// ---------- 变更处理 ----------

void updateBackendResult() {
    if (!g.backendResult) return;
    const auto& result = *g.backendResult;
    std::wstring status = result.message;
    if (result.ok) {
        status = i18n::Text(L"Connected and translated successfully.", L"连接成功，翻译测试通过。");
        status += L"  ";
        if (result.firstTokenMs >= 0)
            status += i18n::Text(L"First token ", L"首个词元 ") + std::to_wstring(result.firstTokenMs) + L" ms · ";
        status += i18n::Text(L"Total ", L"总耗时 ") + std::to_wstring(result.totalMs) + L" ms";
    }
    SetWindowTextW(ctrl(kBackendStatus), status.c_str());
}

void refreshInterfaceLanguage() {
    // Keep the top-level HWND alive: async workers post owned payloads to it.
    // Only rebuild page controls, retaining drafts, model choices and geometry.
    g.loading = true;
    SendMessageW(g.hwnd, WM_SETREDRAW, FALSE, 0);
    const int page = (int)SendMessageW(ctrl(kTab), LB_GETCURSEL, 0, 0);
    const int focusId = GetDlgCtrlID(GetFocus());
    const int skipSelection = (int)SendMessageW(ctrl(kSkipList), LB_GETCURSEL, 0, 0);
    const bool checkingUpdate = !IsWindowEnabled(ctrl(kCheckUpdate));
    const bool checkingBackend = !IsWindowEnabled(ctrl(kBackendTest));
    std::map<int, std::wstring> drafts;
    std::vector<RECT> bounds;
    for (const auto& controls : g.pages) {
        for (HWND control : controls) {
            wchar_t cls[32]{};
            GetClassNameW(control, cls, (int)std::size(cls));
            const int id = GetDlgCtrlID(control);
            if (_wcsicmp(cls, L"EDIT") == 0 || id == kOllamaModel)
                drafts[id] = editText(control);
            RECT rect{};
            GetWindowRect(control, &rect);
            MapWindowPoints(nullptr, g.hwnd, reinterpret_cast<POINT*>(&rect), 2);
            bounds.push_back(rect);
        }
    }
    std::vector<std::wstring> models;
    const int count = (int)SendMessageW(ctrl(kOllamaModel), CB_GETCOUNT, 0, 0);
    for (int i = 0; i < count; ++i) {
        const int length = (int)SendMessageW(ctrl(kOllamaModel), CB_GETLBTEXTLEN, i, 0);
        if (length < 0) continue;
        std::wstring model(length + 1, L'\0');
        SendMessageW(ctrl(kOllamaModel), CB_GETLBTEXT, i, (LPARAM)model.data());
        model.resize(length);
        models.push_back(std::move(model));
    }
    const auto downloadStatus = editText(ctrl(kBuiltInStatus));
    for (const auto& controls : g.pages)
        for (HWND control : controls) DestroyWindow(control);
    buildPages();
    size_t index = 0;
    for (const auto& controls : g.pages) {
        for (HWND control : controls) {
            const auto& r = bounds[index++];
            SetWindowPos(control, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
    for (const auto& model : models)
        SendMessageW(ctrl(kOllamaModel), CB_ADDSTRING, 0, (LPARAM)model.c_str());
    for (const auto& [id, text] : drafts) SetWindowTextW(ctrl(id), text.c_str());
    SendMessageW(ctrl(kSkipList), LB_SETCURSEL, skipSelection, 0);
    if (checkingUpdate) {
        EnableWindow(ctrl(kCheckUpdate), FALSE);
        SetWindowTextW(ctrl(kCheckUpdate), i18n::Text(L"Checking…", L"正在检查…"));
    }
    if (checkingBackend) {
        EnableWindow(ctrl(kBackendTest), FALSE);
        SetWindowTextW(ctrl(kBackendTest), i18n::Text(L"Testing…", L"正在测试…"));
        SetWindowTextW(ctrl(kBackendStatus), i18n::Text(L"Connecting and translating synthetic text…", L"正在连接并翻译测试文本…"));
    } else {
        updateBackendResult();
    }
    if (g.modelDownloadCancel) SetWindowTextW(ctrl(kBuiltInStatus), downloadStatus.c_str());
    const wchar_t* names[] = {
        i18n::Text(L"General", L"常规"), i18n::Text(L"Translation", L"翻译"),
        i18n::Text(L"Explain", L"解释"), i18n::Text(L"Languages", L"翻译语言"),
        i18n::Text(L"Shortcuts", L"快捷键"), i18n::Text(L"Behavior", L"行为"),
        i18n::Text(L"Excluded apps", L"排除应用"), i18n::Text(L"Diagnostics", L"诊断"),
        i18n::Text(L"About", L"关于")
    };
    SendMessageW(ctrl(kTab), LB_RESETCONTENT, 0, 0);
    for (const auto* name : names) SendMessageW(ctrl(kTab), LB_ADDSTRING, 0, (LPARAM)name);
    SendMessageW(ctrl(kTab), LB_SETCURSEL, page, 0);
    SetWindowTextW(g.hwnd, i18n::Text(L"TypeTide Settings", L"TypeTide 设置"));
    showPage(page);
    applyTheme(g.hwnd);
    if (HWND focus = ctrl(focusId); focus && IsWindowVisible(focus)) SetFocus(focus);
    g.loading = false;
    SendMessageW(g.hwnd, WM_SETREDRAW, TRUE, 0);
    RedrawWindow(g.hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    auto& popup = PopupWindow::shared();
    if (popup.isVisible()) popup.setMode(popup.mode());
}

void onCommand(int id, int code) {
    if (g.loading) return;
    Settings& s = Settings::shared();
    bool save = true, reapply = false;

    switch (id) {
    case kUiLanguage: {
        if (code != CBN_SELCHANGE) return;
        const int selected = (int)SendMessageW(ctrl(kUiLanguage), CB_GETCURSEL, 0, 0);
        if (selected < 0 || selected > 2) return;
        s.uiLanguage = selected == 1 ? "en" : selected == 2 ? "zh-CN" : "system";
        i18n::SetLanguage(s.uiLanguage);
        // Finish the combo notification before replacing its child HWND.
        PostMessageW(g.hwnd, kMsgRefreshLanguage, 0, 0);
        break;
    }
    case kTab:
        if (code == LBN_SELCHANGE)
            showPage((int)SendMessageW(ctrl(kTab), LB_GETCURSEL, 0, 0));
        return;
    case kEnable:
        s.enabled = IsDlgButtonChecked(g.hwnd, kEnable) == BST_CHECKED;
        reapply = true;
        break;
    case kLogin:
        launchatlogin::SetEnabled(IsDlgButtonChecked(g.hwnd, kLogin) == BST_CHECKED);
        save = false;
        break;
    case kCheckUpdate:
        EnableWindow(ctrl(kCheckUpdate), FALSE);
        SetWindowTextW(ctrl(kCheckUpdate), i18n::Text(L"Checking…", L"正在检查…"));
        updatechecker::CheckNowInteractive(g.hwnd, kMsgUpdateResult);
        save = false;
        break;

    case kBackendBuiltIn:
    case kBackendOllama:
    case kBackendOpenAI:
        s.backend = id == kBackendBuiltIn ? TranslationBackend::BuiltIn
                  : id == kBackendOllama ? TranslationBackend::Ollama : TranslationBackend::OpenAI;
        updateBackendEnabled();
        updateExplainControls();
        break;
    case kBuiltInDownload:
        if (g.modelDownloadCancel) {
            g.modelDownloadCancel->store(true);
        } else if (!builtin::Installed()) {
            auto cancel = std::make_shared<std::atomic<bool>>(false);
            g.modelDownloadCancel = cancel;
            updateBuiltInStatus();
            HWND target = g.hwnd;
            std::thread([cancel, target] {
                std::wstring error;
                auto send = [target](double fraction, const std::wstring& status, bool done) {
                    auto* payload = new BuiltInProgress{fraction, status, done};
                    if (!PostMessageW(target, kMsgBuiltInProgress, 0, (LPARAM)payload)) delete payload;
                };
                bool ok = builtin::Download(*cancel, [&](double fraction, const std::wstring& status) {
                    send(fraction, status, false);
                }, &error);
                send(ok ? 1.0 : 0.0, ok ? i18n::Text(L"Model ready for offline translation", L"模型已就绪，可离线翻译") : error, true);
            }).detach();
        }
        save = false;
        break;
    case kOllamaModel:
        if (code == CBN_SELCHANGE) {
            int sel = (int)SendMessageW(ctrl(kOllamaModel), CB_GETCURSEL, 0, 0);
            if (sel < 0) return;
            int len = (int)SendMessageW(ctrl(kOllamaModel), CB_GETLBTEXTLEN, sel, 0);
            std::wstring m(len, 0);
            SendMessageW(ctrl(kOllamaModel), CB_GETLBTEXT, sel, (LPARAM)m.data());
            s.ollamaModel = util::Narrow(m);
        } else if (code == CBN_EDITCHANGE) {
            s.ollamaModel = util::Narrow(editText(ctrl(kOllamaModel)));
        } else {
            return;
        }
        break;
    case kOllamaRefresh:
        fetchOllamaModelsAsync();
        save = false;
        break;
    case kOaiProvider:
        if (code != CBN_SELCHANGE) return;
        applyCloudProviderPreset((int)SendMessageW(ctrl(kOaiProvider), CB_GETCURSEL, 0, 0));
        break;
    case kOaiUrl:
        if (code != EN_CHANGE) return;
        s.openAIBaseURL = util::Narrow(editText(ctrl(kOaiUrl)));
        break;
    case kOaiKey:
        if (code != EN_KILLFOCUS) return;
        s.openAIKey = util::Narrow(editText(ctrl(kOaiKey)));
        break;
    case kOaiModel:
        if (code != EN_CHANGE) return;
        s.openAIModel = util::Narrow(editText(ctrl(kOaiModel)));
        break;
    case kExplainFollow:
    case kExplainOllama:
    case kExplainOpenAI:
        s.explainBackend = id == kExplainFollow ? ExplainBackend::Follow
                         : id == kExplainOllama ? ExplainBackend::Ollama : ExplainBackend::OpenAI;
        updateExplainControls();
        break;
    case kExplainOllamaModel:
        if (code != EN_CHANGE) return;
        s.explainOllamaModel = util::Narrow(editText(ctrl(kExplainOllamaModel)));
        break;
    case kExplainOaiUrl:
        if (code != EN_CHANGE) return;
        s.explainOpenAIBaseURL = util::Narrow(editText(ctrl(kExplainOaiUrl)));
        break;
    case kExplainOaiKey:
        if (code != EN_KILLFOCUS) return;
        s.explainOpenAIKey = util::Narrow(editText(ctrl(kExplainOaiKey)));
        break;
    case kExplainOaiModel:
        if (code != EN_CHANGE) return;
        s.explainOpenAIModel = util::Narrow(editText(ctrl(kExplainOaiModel)));
        break;
    case kExplainDetail:
        if (code != CBN_SELCHANGE) return;
        s.explainDetail = SendMessageW(ctrl(kExplainDetail), CB_GETCURSEL, 0, 0) == 1
            ? ExplainDetail::Detailed : ExplainDetail::Concise;
        break;
    case kBackendTest:
        EnableWindow(ctrl(kBackendTest), FALSE);
        SetWindowTextW(ctrl(kBackendTest), i18n::Text(L"Testing…", L"正在测试…"));
        SetWindowTextW(ctrl(kBackendStatus), i18n::Text(L"Connecting and translating synthetic text…", L"正在连接并翻译测试文本…"));
        {
        HWND target = g.hwnd;
        translator::CheckHealthAsync([target](translator::HealthCheckResult result) {
            auto* payload = new translator::HealthCheckResult(std::move(result));
            if (!PostMessageW(target, kMsgBackendHealth, 0, (LPARAM)payload)) delete payload;
        });
        }
        save = false;
        break;

    case kNative:
        if (code != CBN_SELCHANGE) return;
        s.nativeLanguage = comboLanguage(ctrl(kNative));
        fillDirectionCombo(ctrl(kReadDir), s.readDirection);
        fillDirectionCombo(ctrl(kRewriteDir), s.rewriteDirection);
        fillVoiceCombos();
        updateLangWarn();
        break;
    case kForeign:
        if (code != CBN_SELCHANGE) return;
        s.foreignLanguage = comboLanguage(ctrl(kForeign));
        fillDirectionCombo(ctrl(kReadDir), s.readDirection);
        fillDirectionCombo(ctrl(kRewriteDir), s.rewriteDirection);
        fillVoiceCombos();
        updateLangWarn();
        break;
    case kReadDir:
        if (code != CBN_SELCHANGE) return;
        s.readDirection = (TranslationDirection)SendMessageW(ctrl(kReadDir), CB_GETCURSEL, 0, 0);
        break;
    case kRewriteDir:
        if (code != CBN_SELCHANGE) return;
        s.rewriteDirection = (TranslationDirection)SendMessageW(ctrl(kRewriteDir), CB_GETCURSEL, 0, 0);
        break;

    case kReadAction:
        if (code != CBN_SELCHANGE) return;
        s.readShortcutAction = (ShortcutAction)SendMessageW(ctrl(kReadAction), CB_GETCURSEL, 0, 0);
        break;
    case kRewriteAction:
        if (code != CBN_SELCHANGE) return;
        s.rewriteShortcutAction = (ShortcutAction)SendMessageW(ctrl(kRewriteAction), CB_GETCURSEL, 0, 0);
        break;
    case kHkRestoreDefaults:
        s.readShortcut = {MOD_ALT, 'D'};
        s.rewriteShortcut = {MOD_ALT, 'R'};
        s.speakShortcut = {MOD_ALT, 'S'};
        s.explainShortcut = {MOD_ALT, 'E'};
        s.readShortcutAction = ShortcutAction::SmartPopup;
        s.rewriteShortcutAction = ShortcutAction::SmartReplace;
        SendMessageW(ctrl(kHkRead), HKM_SETHOTKEY, hotkeyToControl(s.readShortcut), 0);
        SendMessageW(ctrl(kHkRewrite), HKM_SETHOTKEY, hotkeyToControl(s.rewriteShortcut), 0);
        SendMessageW(ctrl(kHkSpeak), HKM_SETHOTKEY, hotkeyToControl(s.speakShortcut), 0);
        SendMessageW(ctrl(kHkExplain), HKM_SETHOTKEY, hotkeyToControl(s.explainShortcut), 0);
        CheckDlgButton(g.hwnd, kReadWin, BST_UNCHECKED);
        CheckDlgButton(g.hwnd, kRewriteWin, BST_UNCHECKED);
        CheckDlgButton(g.hwnd, kSpeakWin, BST_UNCHECKED);
        CheckDlgButton(g.hwnd, kExplainWin, BST_UNCHECKED);
        fillShortcutActionCombo(ctrl(kReadAction), s.readShortcutAction);
        fillShortcutActionCombo(ctrl(kRewriteAction), s.rewriteShortcutAction);
        updateShortcutControls();
        reapply = true;
        break;
    case kHkVerify:
        applyToApp();
        g.shortcutsReady = App::shared().shortcutsRegistered();
        updateFirstRunCompletion();
        MessageBoxW(g.hwnd,
                    g.shortcutsReady ? i18n::Text(L"Every configured shortcut is registered and ready.", L"所有已配置的快捷键均已注册，可以使用。")
                                     : (!s.readShortcut.isConfigured() && !s.rewriteShortcut.isConfigured() &&
                                        !s.speakShortcut.isConfigured() && !s.explainShortcut.isConfigured()
                                        ? i18n::Text(L"Set at least one shortcut so TypeTide can be triggered from the keyboard.", L"请至少设置一个快捷键，以便通过键盘触发 TypeTide。")
                                        : i18n::Text(L"One or more shortcuts are unavailable. Choose a different combination.", L"部分快捷键不可用，请选择其他组合。")),
                    i18n::Text(L"TypeTide — shortcut verification", L"TypeTide — 快捷键验证"),
                    MB_OK | (g.shortcutsReady ? MB_ICONINFORMATION : MB_ICONWARNING));
        save = false;
        break;

    case kTrigger:
        if (code != CBN_SELCHANGE) return;
        s.selectionTrigger = (SelectionTrigger)SendMessageW(ctrl(kTrigger), CB_GETCURSEL, 0, 0);
        reapply = true;
        break;
    case kPreview:
        s.rewritePreview = IsDlgButtonChecked(g.hwnd, kPreview) == BST_CHECKED;
        break;
    case kReadStyle:
        if (code != CBN_SELCHANGE) return;
        s.readStyle = comboStyle(ctrl(kReadStyle));
        break;
    case kRewriteStyle:
        if (code != CBN_SELCHANGE) return;
        s.rewriteStyle = comboStyle(ctrl(kRewriteStyle));
        break;
    case kSpeechRate: {
        if (code != CBN_SELCHANGE) return;
        const int idx = (int)SendMessageW(ctrl(kSpeechRate), CB_GETCURSEL, 0, 0);
        if (idx < 0 || idx >= (int)std::size(speech::kRates)) return;
        s.speechRate = speech::kRates[idx];
        break;
    }
    case kNativeVoice:
        if (code != CBN_SELCHANGE) return;
        storeVoiceChoice(kNativeVoice, s.nativeLanguage, g.nativeVoiceIds);
        break;
    case kForeignVoice:
        if (code != CBN_SELCHANGE) return;
        storeVoiceChoice(kForeignVoice, s.foreignLanguage, g.foreignVoiceIds);
        break;
    case kNativeVoicePreview:
        previewVoice(s.nativeLanguage);
        save = false;
        break;
    case kForeignVoicePreview:
        previewVoice(s.foreignLanguage);
        save = false;
        break;
    case kAutoSpeak:
        s.autoSpeakTranslation = IsDlgButtonChecked(g.hwnd, kAutoSpeak) == BST_CHECKED;
        break;
    case kPopupDismiss:
        if (code != CBN_SELCHANGE) return;
        s.popupDismiss = SendMessageW(ctrl(kPopupDismiss), CB_GETCURSEL, 0, 0) == 1 ? PopupDismiss::Manual
                                                                                    : PopupDismiss::ClickOutside;
        break;
    case kPopupMaxWidth:
    case kPopupMaxHeight: {
        // 输入过程中的中间值（如 "5"）不能生效，离开输入框时再夹进范围并写回；留空 = 自动
        if (code != EN_KILLFOCUS) return;
        const bool isWidth = id == kPopupMaxWidth;
        int& field = isWidth ? s.popupMaxWidth : s.popupMaxHeight;
        field = popupplacement::SanitizeSize(_wtoi(editText(ctrl(id)).c_str()),
                                             isWidth ? popupplacement::kMinWidth : popupplacement::kMinHeight);
        showPopupSize(s);
        break;
    }

    case kSkipAdd: {
        std::wstring app = util::Trim(editText(ctrl(kSkipEdit)));
        if (app.empty()) { save = false; break; }
        for (auto& e : s.skipApps)
            if (util::ToLower(e) == util::ToLower(app)) { save = false; break; }
        if (!save) break;
        s.skipApps.push_back(app);
        SendMessageW(ctrl(kSkipList), LB_ADDSTRING, 0, (LPARAM)app.c_str());
        SetWindowTextW(ctrl(kSkipEdit), L"");
        break;
    }
    case kSkipRemove: {
        int sel = (int)SendMessageW(ctrl(kSkipList), LB_GETCURSEL, 0, 0);
        if (sel < 0 || sel >= (int)s.skipApps.size()) { save = false; break; }
        s.skipApps.erase(s.skipApps.begin() + sel);
        SendMessageW(ctrl(kSkipList), LB_DELETESTRING, sel, 0);
        break;
    }
    case kDiagExport: {
        wchar_t path[MAX_PATH] = L"TypeTide-Diagnostics.json";
        OPENFILENAMEW dialog{sizeof(dialog)};
        dialog.hwndOwner = g.hwnd;
        dialog.lpstrFilter = i18n::Text(L"JSON report\0*.json\0All files\0*.*\0", L"JSON 报告\0*.json\0所有文件\0*.*\0");
        dialog.lpstrFile = path;
        dialog.nMaxFile = MAX_PATH;
        dialog.lpstrDefExt = L"json";
        dialog.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
        if (GetSaveFileNameW(&dialog)) {
            if (!CopyFileW(diagnostics::Path().c_str(), path, FALSE))
                MessageBoxW(g.hwnd, i18n::Text(L"No diagnostics have been recorded yet.", L"尚未记录诊断数据。"),
                            i18n::Text(L"TypeTide — export", L"TypeTide — 导出"), MB_OK | MB_ICONINFORMATION);
        }
        save = false;
        break;
    }
    case kDiagClear:
        diagnostics::Clear();
        MessageBoxW(g.hwnd, i18n::Text(L"Local diagnostics were cleared.", L"本地诊断数据已清除。"), i18n::Text(L"TypeTide — diagnostics", L"TypeTide — 诊断"),
                    MB_OK | MB_ICONINFORMATION);
        save = false;
        break;

    default:
        // 快捷键行（HOTKEY / Win / Clear）
        if (handleShortcutRow(id, code) != RowResult::Changed) return;
        updateShortcutControls();
        reapply = true;
        break;
    }

    if (save) {
        if (s.save()) {
            g.saveWarningShown = false;
        } else if (!g.saveWarningShown) {
            g.saveWarningShown = true;
            MessageBoxW(g.hwnd,
                        i18n::Text(L"TypeTide couldn't save your settings. Your existing settings file was left unchanged.\n\nCheck that the settings folder is writable, then try again.", L"TypeTide 无法保存设置，原设置文件未更改。\n\n请确认设置文件夹可写后重试。"),
                        i18n::Text(L"TypeTide — settings not saved", L"TypeTide — 设置未保存"), MB_OK | MB_ICONWARNING);
        }
    }
    if (reapply) applyToApp();
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(lp);
        info->ptMinTrackSize = {px(760), px(680)};
        return 0;
    }
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED)
            layoutForClientSize(LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_COMMAND:
        onCommand(LOWORD(wp), HIWORD(wp));
        return 0;
    case kMsgRefreshLanguage:
        refreshInterfaceLanguage();
        return 0;
    case kMsgOllamaModels: {
        auto* models = (std::vector<std::wstring>*)lp;
        ollamamodels::ApplyResolvedModels(*models);
        HWND combo = ctrl(kOllamaModel);
        if (combo) {
            std::wstring current = util::Widen(Settings::shared().ollamaModel);
            SendMessageW(combo, CB_RESETCONTENT, 0, 0);
            for (auto& m : *models)
                SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)m.c_str());
            SetWindowTextW(combo, current.c_str());
        }
        ULONGLONG memoryKb = 0;
        double cap = 0;
        const uint64_t memoryBytes = GetPhysicallyInstalledSystemMemory(&memoryKb)
            ? (uint64_t)memoryKb * 1024 : 16ULL * 1024 * 1024 * 1024;
        const std::wstring recommended = ollamamodels::RecommendedForMemory(*models, memoryBytes, &cap);
        if (!recommended.empty()) {
            std::wstring hint = i18n::Text(L"Recommended for this PC: ", L"本机推荐：") + recommended +
                i18n::Text(L" (comfortable target up to about ", L"（建议参数量不超过约 ") + std::to_wstring((int)cap) +
                i18n::Text(L"B). Ollama runs locally.", L"B）。Ollama 在本地运行。");
            SetWindowTextW(ctrl(kOllamaHint), hint.c_str());
        }
        ollamamodels::PreloadAsync();
        delete models;
        return 0;
    }
    case kMsgUpdateResult:
        EnableWindow(ctrl(kCheckUpdate), TRUE);
        SetWindowTextW(ctrl(kCheckUpdate), i18n::Text(L"Check for updates", L"检查更新"));
        if (wp == 1) {
            if (MessageBoxW(hwnd, i18n::Text(L"A new TypeTide version is available. Open the download page?", L"发现 TypeTide 新版本，是否打开下载页面？"),
                            i18n::Text(L"TypeTide update", L"TypeTide 更新"), MB_YESNO | MB_ICONINFORMATION) == IDYES)
                updatechecker::OpenReleasesPage();
        } else if (wp == 0) {
            MessageBoxW(hwnd, i18n::Text(L"You're using the latest version.", L"当前已是最新版本。"), i18n::Text(L"TypeTide update", L"TypeTide 更新"),
                        MB_OK | MB_ICONINFORMATION);
        } else {
            MessageBoxW(hwnd,
                        i18n::Text(L"TypeTide couldn't check for updates. Check your internet connection and try again.", L"无法检查 TypeTide 更新，请检查网络连接后重试。"),
                        i18n::Text(L"TypeTide update", L"TypeTide 更新"), MB_OK | MB_ICONWARNING);
        }
        return 0;
    case kMsgBackendHealth: {
        auto* result = (translator::HealthCheckResult*)lp;
        EnableWindow(ctrl(kBackendTest), TRUE);
        SetWindowTextW(ctrl(kBackendTest), i18n::Text(L"Test connection", L"测试连接"));
        g.backendResult = *result;
        updateBackendResult();
        g.backendReady = result->ok;
        updateFirstRunCompletion();
        delete result;
        return 0;
    }
    case kMsgBuiltInProgress: {
        auto* progress = reinterpret_cast<BuiltInProgress*>(lp);
        if (progress->done) g.modelDownloadCancel.reset();
        if (g.hwnd && ctrl(kBuiltInStatus)) {
            std::wstring status = progress->status;
            if (!progress->done) status += L" " + std::to_wstring(int(progress->fraction * 100)) + L"%";
            SetWindowTextW(ctrl(kBuiltInStatus), status.c_str());
            if (progress->done) {
                updateBuiltInStatus();
                if (!builtin::Installed()) SetWindowTextW(ctrl(kBuiltInStatus), status.c_str());
            }
        }
        delete progress;
        return 0;
    }
    case WM_NOTIFY: {
        auto* hdr = (NMHDR*)lp;
        if (hdr->idFrom == kAboutLinks && (hdr->code == NM_CLICK || hdr->code == NM_RETURN)) {
            auto* link = (NMLINK*)lp;
            ShellExecuteW(nullptr, L"open", link->item.szUrl, nullptr, nullptr, SW_SHOWNORMAL);
            return 0;
        }
        // 暗色主题下复选框/单选框的文字是深色，自绘成页面文字色
        if (hdr->code == NM_CUSTOMDRAW && g.dark && !g.highContrast) {
            if (auto result = themedbutton::CustomDraw(*(NMCUSTOMDRAW*)lp, textColor(), secondaryColor(),
                                                       pageBrush()))
                return *result;
        }
        break;
    }
    case WM_DRAWITEM: {
        auto* item = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
        if (item->CtlID != kTab || item->itemID == (UINT)-1) break;
        const bool selected = (item->itemState & ODS_SELECTED) != 0;
        HBRUSH bg = CreateSolidBrush(selected ? (g.dark ? RGB(0x3A, 0x31, 0x59) : RGB(0xE4, 0xDF, 0xFF)) : navBg());
        FillRect(item->hDC, &item->rcItem, bg);
        DeleteObject(bg);
        if (selected) {
            RECT accent{item->rcItem.left, item->rcItem.top + px(7),
                        item->rcItem.left + px(3), item->rcItem.bottom - px(7)};
            HBRUSH ab = CreateSolidBrush(ui::Accent);
            FillRect(item->hDC, &accent, ab);
            DeleteObject(ab);
        }
        wchar_t text[64]{};
        SendMessageW(item->hwndItem, LB_GETTEXT, item->itemID, (LPARAM)text);
        SetBkMode(item->hDC, TRANSPARENT);
        SetTextColor(item->hDC, textColor());
        SelectObject(item->hDC, g.font);
        RECT tr = item->rcItem;
        if (g.tabImages && item->itemID < (UINT)kPageCount) {
            ImageList_Draw(g.tabImages, static_cast<int>(item->itemID), item->hDC,
                           item->rcItem.left + px(16), item->rcItem.top + px(13), ILD_TRANSPARENT);
        }
        tr.left += px(42);
        DrawTextW(item->hDC, text, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        return TRUE;
    }
    case WM_CTLCOLORSTATIC: {
        wchar_t cls[32]{};
        GetClassNameW((HWND)lp, cls, (int)std::size(cls));
        if (_wcsicmp(cls, L"Edit") == 0) {
            SetBkColor((HDC)wp, g.dark ? RGB(0x25, 0x25, 0x28) : RGB(0xEE, 0xEE, 0xF1));
            SetTextColor((HDC)wp, secondaryColor());
            return (LRESULT)pageBrush();
        }
        SetBkMode((HDC)wp, TRANSPARENT);
        const int id = GetDlgCtrlID((HWND)lp);
        SetTextColor((HDC)wp, id == kPopupHint || id == kPopupDismissHint ? secondaryColor() : textColor());
        return (LRESULT)pageBrush();
    }
    case WM_CTLCOLOREDIT: {
        SetBkColor((HDC)wp, g.dark ? RGB(0x2B, 0x2B, 0x2E) : RGB(0xFF, 0xFF, 0xFF));
        SetTextColor((HDC)wp, textColor());
        return (LRESULT)editBrush();
    }
    case WM_CTLCOLORBTN:
        SetBkMode((HDC)wp, TRANSPARENT);
        SetTextColor((HDC)wp, textColor());
        return (LRESULT)pageBrush();
    case WM_CTLCOLORLISTBOX:
        SetBkColor((HDC)wp, navBg());
        SetTextColor((HDC)wp, textColor());
        return (LRESULT)navBrush();
    case WM_ERASEBKGND: {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        FillRect((HDC)wp, &rc, pageBrush());
        RECT nav{0, 0, px(184), rc.bottom};
        FillRect((HDC)wp, &nav, navBrush());
        return 1;
    }
    case WM_SETTINGCHANGE:
        g.dark = systemUsesDarkMode();
        g.highContrast = ui::highContrastEnabled();
        if (g.tabImages) ImageList_Destroy(g.tabImages);
        g.tabImages = createTabImages(textColor());  // 图标颜色随主题切换
        applyTheme(hwnd);
        if (Settings::shared().uiLanguage == "system") {
            const auto previous = i18n::activeLanguage.load(std::memory_order_relaxed);
            i18n::SetLanguage("system");
            if (previous != i18n::activeLanguage.load(std::memory_order_relaxed))
                PostMessageW(hwnd, kMsgRefreshLanguage, 0, 0);
        }
        return 0;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (g.modelDownloadCancel) {
            g.modelDownloadCancel->store(true);
            g.modelDownloadCancel.reset();
        }
        if (g.font) { DeleteObject(g.font); g.font = nullptr; }
        if (g.fontBold) { DeleteObject(g.fontBold); g.fontBold = nullptr; }
        if (g.fontTitle) { DeleteObject(g.fontTitle); g.fontTitle = nullptr; }
        if (g.tabImages) { ImageList_Destroy(g.tabImages); g.tabImages = nullptr; }
        g.hwnd = nullptr;
        g.pages.clear();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

namespace SettingsWindow {

void refreshPopupSize() {
    if (g.hwnd) showPopupSize(Settings::shared());
}

void open(HWND appWindow) {
    if (g.hwnd) {
        ShowWindow(g.hwnd, SW_SHOWNORMAL);
        SetForegroundWindow(g.hwnd);
        return;
    }
    g.appWindow = appWindow;
    enableCommonControlDarkMode();

    static bool registered = [] {
        INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_TAB_CLASSES | ICC_HOTKEY_CLASS | ICC_LINK_CLASS |
                                                  ICC_STANDARD_CLASSES};
        InitCommonControlsEx(&icc);
        WNDCLASSW wc{};
        wc.lpfnWndProc = wndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kClassName;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(IDI_APPICON));
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        RegisterClassW(&wc);
        return true;
    }();
    (void)registered;

    g.dpi = GetDpiForSystem();
    int w = px(820), h = px(680);
    RECT wr{0, 0, w, h};
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);

    g.hwnd = CreateWindowExW(0, kClassName, i18n::Text(L"TypeTide Settings", L"TypeTide 设置"),
                             WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             CW_USEDEFAULT, CW_USEDEFAULT,
                             wr.right - wr.left, wr.bottom - wr.top,
                             nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!g.hwnd) return;
    g.dark = systemUsesDarkMode();
    g.highContrast = ui::highContrastEnabled();

    HICON smallIcon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APPICON),
                                        IMAGE_ICON, px(16), px(16), LR_DEFAULTCOLOR | LR_SHARED);
    SendMessageW(g.hwnd, WM_SETICON, ICON_BIG,
                 (LPARAM)LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APPICON)));
    SendMessageW(g.hwnd, WM_SETICON, ICON_SMALL, (LPARAM)smallIcon);

    // 字体
    NONCLIENTMETRICSW ncm{sizeof(ncm)};
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    g.font = CreateFontIndirectW(&ncm.lfMessageFont);
    LOGFONTW bold = ncm.lfMessageFont;
    bold.lfWeight = FW_SEMIBOLD;
    bold.lfHeight = MulDiv(bold.lfHeight, 5, 4);
    g.fontBold = CreateFontIndirectW(&bold);
    LOGFONTW title = ncm.lfMessageFont;
    title.lfWeight = FW_SEMIBOLD;
    title.lfHeight = -MulDiv(20, (int)g.dpi, 72);
    g.fontTitle = CreateFontIndirectW(&title);

    g.loading = true;
    g.clientWidth = w;
    g.clientHeight = h;

    // Windows 11-style left navigation.
    HWND tab = CreateWindowExW(0, L"LISTBOX", L"",
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | LBS_NOTIFY |
                                   LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT,
                               0, px(14), px(184), h - px(28), g.hwnd,
                               (HMENU)kTab, GetModuleHandleW(nullptr), nullptr);
    SendMessageW(tab, WM_SETFONT, (WPARAM)g.font, TRUE);
    SendMessageW(tab, LB_SETITEMHEIGHT, 0, px(42));
    g.tabImages = createTabImages(textColor());
    const wchar_t* names[] = {i18n::Text(L"General", L"常规"), i18n::Text(L"Translation", L"翻译"), i18n::Text(L"Explain", L"解释"), i18n::Text(L"Languages", L"翻译语言"), i18n::Text(L"Shortcuts", L"快捷键"),
                              i18n::Text(L"Behavior", L"行为"), i18n::Text(L"Excluded apps", L"排除应用"), i18n::Text(L"Diagnostics", L"诊断"), i18n::Text(L"About", L"关于")};
    for (int i = 0; i < kPageCount; ++i) {
        SendMessageW(tab, LB_ADDSTRING, 0, (LPARAM)names[i]);
    }
    SendMessageW(tab, LB_SETCURSEL, 0, 0);

    buildPages();
    applyTheme(g.hwnd);
    showPage(0);
    g.loading = false;

    // 异步填充 Ollama 模型下拉框
    fetchOllamaModelsAsync();

    SetForegroundWindow(g.hwnd);
}

} // namespace SettingsWindow
