#include "SettingsWindow.h"
#include "Localization.h"
#include "HandoffLaunch.h"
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
#include <shobjidl.h>
#include <wrl/client.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <uxtheme.h>
#include <string>
#include <algorithm>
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
// 工作线程枚举好的系统音色：lParam = std::vector<speech::Voice>*（接收方释放）
constexpr UINT kMsgVoices = WM_APP + 105;
// 工作线程检测好的转交目标：lParam = HandoffDetection*（接收方释放）
constexpr UINT kMsgHandoffDetection = WM_APP + 106;

/// 转交目标检测（协议注册查询走 COM，CLI 要逐个扫 PATH 目录；PATH 里有网络路径时可能卡几秒）
struct HandoffDetection {
    bool desktop = false;
    bool chatGpt = false;
    std::wstring claudeCli, codexCli;  // 空 = 没找到
};

struct BuiltInProgress {
    double fraction = 0;
    std::wstring status;
    bool done = false;
};

/// 左侧导航页（顺序即导航顺序；图标、标题、控件都按它索引）
enum Page : int {
    kPageGeneral, kPageBackend, kPageExplain, kPageSpeech, kPageSelection, kPagePopup,
    kPageLanguage, kPageShortcuts, kPageSkipApps, kPageDiagnostics, kPageAbout, kPageCount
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
    kExplainSearchLabel, kExplainSearch, kExplainSearchGetKey, kExplainSearchKeyLabel, kExplainSearchKey, kExplainSearchHint,
    kHandoffHint, kHandoffClaudeDesktop, kHandoffDesktopStatus, kHandoffChatGpt, kHandoffChatGptStatus,
    kHandoffClaudeCode, kHandoffClaudeCodePath,
    kHandoffCodex, kHandoffCodexPath, kHandoffWorkDirLabel, kHandoffWorkDir, kHandoffWorkDirBrowse, kHandoffWorkDirCurrent,
    // 内置目标各自的工作目录（ChatGPT / Claude Code / Codex），每组：标签、输入框、浏览
    kHandoffChatGptDirLabel, kHandoffChatGptDir, kHandoffChatGptDirBrowse,
    kHandoffClaudeCodeDirLabel, kHandoffClaudeCodeDir, kHandoffClaudeCodeDirBrowse,
    kHandoffCodexDirLabel, kHandoffCodexDir, kHandoffCodexDirBrowse, kHandoffDirsHint,
    // 自定义目标：「目标」下拉选择正在编辑的目标（＋ 新建 / 删除）
    kHandoffSlotLabel, kHandoffSlot, kHandoffSlotDelete, kHandoffEmptyHint,
    kHandoffNameLabel, kHandoffName, kHandoffKindLabel, kHandoffKind,
    kHandoffUrlLabel, kHandoffUrl, kHandoffPreset,
    // 链接：转交提示词（参数名 + 全文 / 简报）、工作空间（参数名 + 目录）、其他参数行
    kHandoffPromptLabel, kHandoffPromptName, kHandoffPromptFormLabel, kHandoffPromptForm,
    kHandoffWorkspaceLabel, kHandoffWorkspaceName, kHandoffWorkspaceDir, kHandoffWorkspaceBrowse,
    kHandoffExtraLabel,
    kHandoffParamRows, kHandoffParamRowsLast = kHandoffParamRows + 4 * 4 - 1,  // 4 行 ×（参数名、=、值、✕）
    kHandoffParamAdd, kHandoffLinkPreview,
    kHandoffProgramLabel, kHandoffProgram, kHandoffProgramBrowse, kHandoffAutoSend,
    kHandoffAppsHint,
    // Language
    kNativeLabel, kNative, kForeignLabel, kForeign,
    kReadDirLabel, kReadDir, kRewriteDirLabel, kRewriteDir, kLangWarn,
    // Shortcuts
    kHkReadLabel, kHkRead, kReadWin, kHkReadClear,
    kHkRewriteLabel, kHkRewrite, kRewriteWin, kHkRewriteClear,
    kHkSpeakLabel, kHkSpeak, kSpeakWin, kHkSpeakClear,
    kHkExplainLabel, kHkExplain, kExplainWin, kHkExplainClear,
    kReadActionLabel, kReadAction, kRewriteActionLabel, kRewriteAction,
    kHkRestoreDefaults, kHkVerify, kHkNote, kHkStatus,
    // Selection / Translation style / Speech / Popup
    kTriggerLabel, kTrigger, kTriggerHint, kPreview,
    kReadStyleLabel, kReadStyle, kRewriteStyleLabel, kRewriteStyle,
    kSpeechRateLabel, kSpeechRate, kLeadSilenceLabel, kLeadSilence, kNativeVoiceLabel, kNativeVoice, kNativeVoicePreview,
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
    kPageTitle0, kPageTitleLast = kPageTitle0 + kPageCount - 1,
};

struct State {
    HWND hwnd = nullptr;
    HWND appWindow = nullptr;
    HFONT font = nullptr, fontBold = nullptr, fontTitle = nullptr, fontSmall = nullptr;
    std::vector<int> hintIds;  // 说明文字（小一号次要色）的控件 id
    std::vector<int> dimmedLabels;  // 置灰的标签（见 dimLabel）
    HIMAGELIST tabImages = nullptr;
    UINT dpi = 96;
    std::vector<std::vector<HWND>> pages;  // 每个 tab 页的控件
    bool loading = false;                  // 初始化填充时不触发保存
    int handoffSlot = 0;                   // 解释页正在编辑的自定义转交目标（-1 = 没有目标）
    int handoffParamRows = 1;              // 正在显示的参数行数
    std::vector<std::pair<int, int>> handoffTailOffsets;  // 参数行下方控件：id → 相对最后一行之后的偏移（px）
    bool saveWarningShown = false;
    bool backendReady = false;
    std::optional<translator::HealthCheckResult> backendResult;
    bool shortcutsReady = false;
    bool dark = false;
    bool highContrast = false;
    std::shared_ptr<std::atomic<bool>> modelDownloadCancel;
    int clientWidth = 0;
    int clientHeight = 0;
    // 页面垂直滚动（内容高于窗口时可用滚轮滚动，不显示滚动条；切页回到顶部）
    int currentPage = 0;
    int scrollY = 0;
    std::vector<std::wstring> nativeVoiceIds, foreignVoiceIds;  // 音色下拉框各项对应的 id（0 = 自动）
    bool voicesPending = false;  // 后台正在枚举音色
    // 关闭只隐藏窗口；隐藏时记下设置的保存次数，再次打开时变了（托盘开关、弹窗拖边、
    // 自动换 Ollama 模型等别处保存过）就按设置重建控件
    unsigned hiddenRevision = 0;
    // 跨打开保留：再次打开先显示上次的结果，后台检测完再更新；首次打开显示"正在检测"
    std::optional<HandoffDetection> handoffDetection;
};

State g;
/// 设置窗口的基准客户区尺寸（逻辑像素）：页面按它排版，窗口变大时控件再伸展
constexpr int kBaseClientWidth = 820, kBaseClientHeight = 680;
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

/// 暂停重绘（WM_SETREDRAW FALSE）。只对可见窗口做：DefWindowProc 靠清掉 / 加回 WS_VISIBLE 实现它，
/// 对隐藏窗口发 TRUE 会把它标成可见却没真正显示，之后 ShowWindow 不再走显示流程，导航等控件一直白着
bool pauseRedraw() {
    if (!IsWindowVisible(g.hwnd)) return false;
    SendMessageW(g.hwnd, WM_SETREDRAW, FALSE, 0);
    return true;
}

void resumeRedraw(bool paused) {
    if (paused) SendMessageW(g.hwnd, WM_SETREDRAW, TRUE, 0);
}

/// 显示窗口时先隐身（DWMWA_CLOAK），主窗口和全部子控件同步画完再现身：
/// 否则 WS_CLIPCHILDREN 下还没画的子控件区域会先露出白块
void showPainted(int showCmd) {
    BOOL cloak = TRUE;
    const bool cloaked = SUCCEEDED(DwmSetWindowAttribute(g.hwnd, DWMWA_CLOAK, &cloak, sizeof(cloak)));
    ShowWindow(g.hwnd, showCmd);
    RedrawWindow(g.hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
    if (cloaked) {
        cloak = FALSE;
        DwmSetWindowAttribute(g.hwnd, DWMWA_CLOAK, &cloak, sizeof(cloak));
    }
}

/// 标签置灰：禁用的 STATIC 在暗色下会画成浮雕字，所以保持启用，改用次要色（WM_CTLCOLORSTATIC）
void dimLabel(int id, bool dim) {
    auto& ids = g.dimmedLabels;
    const auto it = std::find(ids.begin(), ids.end(), id);
    if (dim == (it != ids.end())) return;
    if (dim) ids.push_back(id);
    else ids.erase(it);
    InvalidateRect(ctrl(id), nullptr, TRUE);
}

bool isDimmedLabel(int id) { return std::find(g.dimmedLabels.begin(), g.dimmedLabels.end(), id) != g.dimmedLabels.end(); }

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
        case kPageSpeech: { // Speech: speaker with sound waves
            const POINT cone[] = {{p(2), p(6)}, {p(5), p(6)}, {p(9), p(2)}, {p(9), p(14)}, {p(5), p(10)}, {p(2), p(10)}};
            Polygon(dc, cone, (int)std::size(cone));
            Arc(dc, p(8), p(5), p(13), p(11), p(11), p(5), p(11), p(11));
            Arc(dc, p(8), p(2), p(16), p(14), p(13), p(2), p(13), p(14));
            break;
        }
        case kPageSelection: // Selection: text cursor over a selected line
            MoveToEx(dc, p(8), p(2), nullptr); LineTo(dc, p(8), p(14));
            MoveToEx(dc, p(6), p(2), nullptr); LineTo(dc, p(11), p(2));
            MoveToEx(dc, p(6), p(14), nullptr); LineTo(dc, p(11), p(14));
            Rectangle(dc, p(1), p(6), p(15), p(10));
            break;
        case kPagePopup: { // Popup: speech bubble
            RoundRect(dc, p(1), p(2), p(15), p(11), p(4), p(4));
            const POINT tail[] = {{p(4), p(11)}, {p(4), p(14)}, {p(8), p(11)}};
            Polyline(dc, tail, (int)std::size(tail));
            MoveToEx(dc, p(4), p(6), nullptr); LineTo(dc, p(12), p(6));
            break;
        }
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

bool pageScrollable();

LRESULT CALLBACK comboWheelProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if (msg == WM_MOUSEWHEEL && pageScrollable() && !SendMessageW(hwnd, CB_GETDROPPEDSTATE, 0, 0))
        return SendMessageW(GetParent(hwnd), msg, wp, lp);
    return DefSubclassProc(hwnd, msg, wp, lp);
}

/// 单行输入框：文字垂直居中，边框自己画。
/// 带 WS_BORDER 的输入框会把边框画在客户区里、文字贴着顶部，所以这类输入框创建时去掉 WS_BORDER：
/// WM_NCCALCSIZE 留出 1px 边框，再把多出的高度平分到上下（都算非客户区，点在上面也算点进输入框），
/// WM_NCPAINT 用输入框背景刷填底、沿窗口边画 1px 边框（同快捷键框：常态灰、焦点强调色）
LRESULT CALLBACK editCenterProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    switch (msg) {
    case WM_NCCALCSIZE: {
        const LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
        RECT* rc = wp ? &reinterpret_cast<NCCALCSIZE_PARAMS*>(lp)->rgrc[0] : reinterpret_cast<RECT*>(lp);
        HDC dc = GetDC(hwnd);
        HFONT font = (HFONT)SendMessageW(hwnd, WM_GETFONT, 0, 0);
        HGDIOBJ old = font ? SelectObject(dc, font) : nullptr;
        TEXTMETRICW tm{};
        GetTextMetricsW(dc, &tm);
        if (old) SelectObject(dc, old);
        ReleaseDC(hwnd, dc);
        InflateRect(rc, -1, -1);  // 边框
        const int extra = (int)(rc->bottom - rc->top) - (int)tm.tmHeight;
        if (extra >= 2) {
            rc->top += extra / 2;
            rc->bottom -= extra - extra / 2;
        }
        return result;
    }
    case WM_NCPAINT: {
        RECT window{}, client{};
        GetWindowRect(hwnd, &window);
        GetClientRect(hwnd, &client);
        MapWindowPoints(hwnd, nullptr, reinterpret_cast<POINT*>(&client), 2);
        OffsetRect(&client, -window.left, -window.top);
        const RECT frame{0, 0, window.right - window.left, window.bottom - window.top};
        const bool enabled = IsWindowEnabled(hwnd);
        const bool focused = GetFocus() == hwnd;
        const bool readOnly = !enabled || (GetWindowLongW(hwnd, GWL_STYLE) & ES_READONLY);
        HDC dc = GetWindowDC(hwnd);
        ExcludeClipRect(dc, client.left, client.top, client.right, client.bottom);
        HBRUSH brush = (HBRUSH)SendMessageW(GetParent(hwnd), readOnly ? WM_CTLCOLORSTATIC : WM_CTLCOLOREDIT,
                                            (WPARAM)dc, (LPARAM)hwnd);
        FillRect(dc, &frame, brush ? brush : GetSysColorBrush(readOnly ? COLOR_BTNFACE : COLOR_WINDOW));
        COLORREF line;
        if (g.highContrast)
            line = GetSysColor(focused ? COLOR_HIGHLIGHT : enabled ? COLOR_WINDOWTEXT : COLOR_GRAYTEXT);
        else
            line = !enabled ? (g.dark ? RGB(0x3A, 0x3A, 0x3E) : RGB(0xD6, 0xD6, 0xDA))
                 : focused ? ui::Accent
                 : (g.dark ? RGB(0x64, 0x64, 0x64) : RGB(0x8A, 0x8A, 0x8E));
        HBRUSH border = CreateSolidBrush(line);
        FrameRect(dc, &frame, border);
        DeleteObject(border);
        ReleaseDC(hwnd, dc);
        return 0;
    }
    case WM_NCHITTEST: {
        const LRESULT hit = DefSubclassProc(hwnd, msg, wp, lp);
        return hit == HTBORDER || hit == HTNOWHERE ? HTCLIENT : hit;
    }
    case WM_SETFONT: {
        const LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
        // 没有边框时左右边距是 0：留一点空，与组合框文字对齐；字体变了要重算上下留白
        SendMessageW(hwnd, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(px(4), px(4)));
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        return result;
    }
    case WM_ENABLE:
    case EM_SETREADONLY:
    case WM_SETFOCUS:
    case WM_KILLFOCUS: {
        const LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
        RedrawWindow(hwnd, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE);  // 边框颜色 / 底色跟着变
        return result;
    }
    default:
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
}

HWND make(const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h,
          int id, DWORD exStyle = 0) {
    // 带边框的单行输入框改由 editCenterProc 画边框（见上）
    const bool framedEdit = _wcsicmp(cls, L"EDIT") == 0 && (style & WS_BORDER) && !(style & ES_MULTILINE);
    if (framedEdit) style &= ~WS_BORDER;
    HWND c = CreateWindowExW(exStyle, cls, text, WS_CHILD | style, px(x), px(y), px(w), px(h),
                             g.hwnd, (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
    if (framedEdit) SetWindowSubclass(c, editCenterProc, 2, 0);
    if (_wcsicmp(cls, HOTKEY_CLASSW) == 0) {
        WNDPROC original = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(c, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(hotkeyWndProc)));
        if (!gHotkeyWndProc) gHotkeyWndProc = original;
    }
    SendMessageW(c, WM_SETFONT, (WPARAM)g.font, TRUE);
    if (_wcsicmp(cls, L"COMBOBOX") == 0) {
        SetWindowSubclass(c, comboWheelProc, 1, 0);
        // 选择区高度 = 26 − 上下边框，与输入框、按钮同高
        SendMessageW(c, CB_SETITEMHEIGHT, (WPARAM)-1, px(26) - 6);
    }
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

// 阅读翻译多一个"易读"；改写（原地替换）不提供——分段会改变原文结构
const std::vector<RewriteStyle>& styleChoices(bool read) {
    static const std::vector<RewriteStyle> readStyles = {RewriteStyle::Readable, RewriteStyle::Faithful,
                                                         RewriteStyle::Formal, RewriteStyle::Casual,
                                                         RewriteStyle::Polished};
    static const std::vector<RewriteStyle> writeStyles = {RewriteStyle::Faithful, RewriteStyle::Formal,
                                                          RewriteStyle::Casual, RewriteStyle::Polished};
    return read ? readStyles : writeStyles;
}

void fillStyleCombo(HWND combo, RewriteStyle selected, bool read) {
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    for (RewriteStyle st : styleChoices(read)) {
        int idx = (int)SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)lang::StyleDisplayName(st));
        if (st == selected) SendMessageW(combo, CB_SETCURSEL, idx, 0);
    }
}

RewriteStyle comboStyle(HWND combo, bool read) {
    const auto& all = styleChoices(read);
    int idx = (int)SendMessageW(combo, CB_GETCURSEL, 0, 0);
    return (idx >= 0 && idx < (int)all.size()) ? all[idx] : RewriteStyle::Faithful;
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

/// 后台枚举系统音色（SAPI 枚举要加载语音运行时、逐个读注册表，放在主线程会卡住设置窗口）
void enumerateVoicesAsync() {
    if (!g.hwnd) return;
    g.voicesPending = true;
    const HWND target = g.hwnd;
    std::thread([target] {
        const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        auto* voices = new std::vector<speech::Voice>(speech::EnumerateSystemVoices());
        if (SUCCEEDED(co)) CoUninitialize();
        if (!PostMessageW(target, kMsgVoices, 0, (LPARAM)voices)) delete voices;
    }).detach();
}

void fillVoiceCombo(int comboId, Language language, std::vector<std::wstring>& ids) {
    HWND combo = ctrl(comboId);
    const Settings& s = Settings::shared();
    if (!speech::Service::shared().hasVoices()) {
        // 还没有缓存：先占位，枚举完成后（kMsgVoices）重新填充
        if (!g.voicesPending) enumerateVoicesAsync();
        SendMessageW(combo, CB_RESETCONTENT, 0, 0);
        SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)i18n::Text(L"Loading voices…", L"正在读取语音…"));
        SendMessageW(combo, CB_SETCURSEL, 0, 0);
        ids.assign(1, L"");
        return;
    }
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
    if (!speech::Service::shared().hasVoices()) return;  // 占位项不是选择，别清掉已选音色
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

    // 联网搜索：Key 输入框显示当前所选服务的 Key
    const bool search = s.explainWebSearch != websearch::Provider::Off;
    const std::string& key = s.explainWebSearch == websearch::Provider::Tavily ? s.tavilyApiKey : s.bochaApiKey;
    EnableWindow(ctrl(kExplainSearchKey), search);
    // 获取 Key 的官网链接跟随所选服务；关闭时清空文字（不隐藏，切换页面会重新显示）
    SetWindowTextW(ctrl(kExplainSearchGetKey),
        s.explainWebSearch == websearch::Provider::Tavily
            ? i18n::Text(L"<a href=\"https://app.tavily.com/home\">Get a Tavily API key ↗</a>",
                         L"<a href=\"https://app.tavily.com/home\">获取 Tavily API 密钥 ↗</a>")
        : s.explainWebSearch == websearch::Provider::Bocha
            ? i18n::Text(L"<a href=\"https://open.bochaai.com/\">Get a Bocha API key ↗</a>",
                         L"<a href=\"https://open.bochaai.com/\">获取博查 API 密钥 ↗</a>")
            : L"");
    SetWindowTextW(ctrl(kExplainSearchKey), search ? util::Widen(key).c_str() : L"");
    SetWindowTextW(ctrl(kExplainSearchHint), !search
        ? i18n::Text(L"Explanations use only the model's own knowledge, which may be out of date.",
                     L"解释只依赖模型自身知识，可能不是最新的。")
        : i18n::Text(L"Before each explanation, the selected text is sent to this search service; the results and the text then go to the explanation model.",
                     L"每次解释前，选中的文本会发送给该搜索服务，搜索结果与原文再交给解释模型。"));
}

/// 内置目标的目录行 ⇄ Settings 字段
struct BuiltInDirRow {
    const wchar_t* name;
    int label, edit, browse;
    std::wstring Settings::*dir;
    bool Settings::*enabled;
};
const BuiltInDirRow kBuiltInDirRows[] = {
    {L"ChatGPT", kHandoffChatGptDirLabel, kHandoffChatGptDir, kHandoffChatGptDirBrowse,
     &Settings::handoffChatGptDir, &Settings::handoffChatGpt},
    {L"Claude Code", kHandoffClaudeCodeDirLabel, kHandoffClaudeCodeDir, kHandoffClaudeCodeDirBrowse,
     &Settings::claudeCodeDir, &Settings::handoffClaudeCode},
    {L"Codex", kHandoffCodexDirLabel, kHandoffCodexDir, kHandoffCodexDirBrowse,
     &Settings::codexDir, &Settings::handoffCodex},
};

/// 输入框里的目录：去掉首尾空白和成对的引号（从资源管理器「复制路径」会带引号）
std::wstring folderFromEdit(int id) {
    std::wstring value = util::Trim(editText(ctrl(id)));
    if (value.size() >= 2 && value.front() == L'"' && value.back() == L'"') value = value.substr(1, value.size() - 2);
    return value.substr(0, 1024);
}

/// 内置目标路径 / 目录输入框对应的设置字段
std::wstring& handoffFolderField(Settings& s, int id) {
    switch (id) {
    case kHandoffClaudeCodePath: return s.claudeCodePath;
    case kHandoffCodexPath: return s.codexPath;
    case kHandoffChatGptDir: return s.handoffChatGptDir;
    case kHandoffClaudeCodeDir: return s.claudeCodeDir;
    case kHandoffCodexDir: return s.codexDir;
    default: return s.handoffWorkDir;
    }
}

/// 后台检测转交目标，结果经 kMsgHandoffDetection 回到主线程
void detectHandoffTargetsAsync() {
    if (!g.hwnd) return;
    const HWND target = g.hwnd;
    std::thread([target] {
        const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        auto* result = new HandoffDetection{handofflaunch::ClaudeDesktopInstalled(), handofflaunch::ChatGptInstalled(),
                                            handofflaunch::ResolveCli(L"claude", L""),
                                            handofflaunch::ResolveCli(L"codex", L"")};
        if (SUCCEEDED(co)) CoUninitialize();
        if (!PostMessageW(target, kMsgHandoffDetection, 0, (LPARAM)result)) delete result;
    }).detach();
}

void updateHandoffControls() {
    const Settings& s = Settings::shared();
    // 检测结果来自后台（见 detectHandoffTargetsAsync），这里只用缓存，编辑时不再重复扫描
    const std::optional<HandoffDetection>& detected = g.handoffDetection;
    const wchar_t* checking = i18n::Text(L"Checking…", L"正在检测…");
    SetWindowTextW(ctrl(kHandoffDesktopStatus), !detected ? checking
        : detected->desktop ? i18n::Text(L"Detected", L"已检测到")
                            : i18n::Text(L"Not detected (claude:// link not registered)", L"未检测到（claude:// 链接未注册）"));
    SetWindowTextW(ctrl(kHandoffChatGptStatus), !detected ? checking
        : detected->chatGpt ? i18n::Text(L"Detected · opens a new chat in its folder", L"已检测到 · 在下面的目录中新建对话")
                            : i18n::Text(L"Not detected (codex:// link not registered)", L"未检测到（codex:// 链接未注册）"));
    auto cue = [&](int id, const std::wstring* found, const wchar_t* file) {
        const std::wstring text = !found ? std::wstring(checking)
            : found->empty()
            ? std::wstring(i18n::Text(L"Not found — enter the path to ", L"未检测到，请填写 ")) + file + i18n::Text(L"", L" 的路径")
            : std::wstring(i18n::Text(L"Auto: ", L"自动：")) + *found;
        SendMessageW(ctrl(id), EM_SETCUEBANNER, TRUE, (LPARAM)text.c_str());
    };
    cue(kHandoffClaudeCodePath, detected ? &detected->claudeCli : nullptr, L"claude.exe");
    cue(kHandoffCodexPath, detected ? &detected->codexCli : nullptr, L"codex.exe / codex.cmd");
    EnableWindow(ctrl(kHandoffClaudeCodePath), s.handoffClaudeCode);
    EnableWindow(ctrl(kHandoffCodexPath), s.handoffCodex);
    // 默认工作目录：留空时用 ~/.typetide；填了但不存在的目录转交时自动创建（只显示，转交时才创建）
    SendMessageW(ctrl(kHandoffWorkDir), EM_SETCUEBANNER, TRUE, (LPARAM)i18n::Text(L"Empty = ~/.typetide", L"留空 = ~/.typetide"));
    const std::wstring fallback = handofflaunch::WorkDir(L"", s.handoffWorkDir, false);
    const bool defaultMissing = !s.handoffWorkDir.empty() && !handofflaunch::DirExists(s.handoffWorkDir);
    const bool defaultCreatable = defaultMissing && handofflaunch::CanCreateDir(s.handoffWorkDir);
    SetWindowTextW(ctrl(kHandoffWorkDirCurrent),
                   (std::wstring(i18n::Text(L"Used by targets without their own folder · ",
                                            L"未单独设置目录的目标都用这里 · ")) +
                    (defaultCreatable ? std::wstring(i18n::Text(L"The folder will be created at hand-off",
                                                                L"目录不存在，转交时自动创建"))
                     : defaultMissing ? i18n::Text(L"Can't create the folder; using ", L"目录无法创建，将使用 ") + fallback
                                      : i18n::Text(L"Current: ", L"当前：") + fallback)).c_str());

    // 各目标的目录：提示文字显示留空时实际用的目录；目标没勾选时置灰
    const std::wstring dirCue = std::wstring(i18n::Text(L"Empty = default: ", L"留空 = 默认：")) + fallback;
    std::wstring missing, uncreatable;  // 填了但不存在的目标：转交时创建 / 建不了
    auto add = [](std::wstring& list, const wchar_t* name) {
        list += (list.empty() ? L"" : i18n::Text(L", ", L"、")) + std::wstring(name);
    };
    for (const auto& row : kBuiltInDirRows) {
        const bool on = s.*row.enabled;
        EnableWindow(ctrl(row.edit), on);
        EnableWindow(ctrl(row.browse), on);
        dimLabel(row.label, !on);
        SendMessageW(ctrl(row.edit), EM_SETCUEBANNER, TRUE, (LPARAM)dirCue.c_str());
        const std::wstring& dir = s.*row.dir;
        if (!on || dir.empty() || handofflaunch::DirExists(dir)) continue;
        add(handofflaunch::CanCreateDir(dir) ? missing : uncreatable, row.name);
    }
    std::wstring dirsHint;
    if (!uncreatable.empty())
        dirsHint = std::wstring(i18n::Text(L"⚠ Can't create the folder for ", L"⚠ ")) + uncreatable +
                   i18n::Text(L"; using ", L" 的目录无法创建，将使用 ") + fallback;
    else if (!missing.empty())
        dirsHint = std::wstring(i18n::Text(L"The folder for ", L"")) + missing +
                   i18n::Text(L" doesn't exist yet; it is created at hand-off.", L" 的目录不存在，转交时自动创建。");
    else
        dirsHint = i18n::Text(L"ChatGPT opens the chat in its folder; Claude Code and Codex start there. Claude Desktop and custom programs don't use a folder.",
                              L"ChatGPT 在目录中新建对话，Claude Code / Codex 在目录中启动。Claude Desktop 和自定义程序不用目录。");
    SetWindowTextW(ctrl(kHandoffDirsHint), dirsHint.c_str());
    InvalidateRect(ctrl(kHandoffDirsHint), nullptr, TRUE);  // ⚠ 与普通提示颜色不同
    // 工作空间目录框较窄：只写"默认工作目录"，实际目录在预览里显示
    SendMessageW(ctrl(kHandoffWorkspaceDir), EM_SETCUEBANNER, TRUE,
                 (LPARAM)i18n::Text(L"Empty = default folder", L"留空 = 默认工作目录"));
}

// ---------- 自定义转交目标编辑区 ----------

constexpr int kHandoffParamParts = 4;  // 其他参数每行：参数名、=、值、✕
constexpr int kHandoffMaxRows = (int)kMaxHandoffExtraParams;
constexpr int kHandoffRowHeight = 34;  // 同 layout::kRow
enum ParamPart { kPartName, kPartEq, kPartValue, kPartRemove };
static_assert(kHandoffParamRowsLast - kHandoffParamRows + 1 == kHandoffMaxRows * kHandoffParamParts,
              "CtrlId reserves one id block per extra parameter row");
int paramId(int row, int part) { return kHandoffParamRows + row * kHandoffParamParts + part; }
bool isHandoffParamId(int id) {
    return id >= kHandoffParamRows && id < kHandoffParamRows + kHandoffMaxRows * kHandoffParamParts;
}

/// 有目标时才显示（名称行）
constexpr int kHandoffTargetControls[] = {kHandoffNameLabel, kHandoffName, kHandoffKindLabel, kHandoffKind};
constexpr int kHandoffLinkControls[] = {kHandoffUrlLabel, kHandoffUrl, kHandoffPreset,
                                        kHandoffPromptLabel, kHandoffPromptName, kHandoffPromptFormLabel, kHandoffPromptForm,
                                        kHandoffWorkspaceLabel, kHandoffWorkspaceName, kHandoffWorkspaceDir,
                                        kHandoffWorkspaceBrowse, kHandoffExtraLabel, kHandoffParamAdd,
                                        kHandoffLinkPreview};
/// 其他参数行下方、随行数上下移动的控件
constexpr int kHandoffParamTail[] = {kHandoffParamAdd, kHandoffLinkPreview};
constexpr int kHandoffAppControls[] = {kHandoffProgramLabel, kHandoffProgram, kHandoffProgramBrowse, kHandoffAutoSend,
                                       kHandoffAppsHint};

void updateScrollRange();

/// 正在编辑的目标；没有目标时为空
HandoffApp* editedHandoffApp() {
    auto& apps = Settings::shared().handoffApps;
    return g.handoffSlot >= 0 && g.handoffSlot < (int)apps.size() ? &apps[(size_t)g.handoffSlot] : nullptr;
}

std::wstring handoffTargetTitle(const HandoffApp& app) {
    return app.name.empty() ? std::wstring(i18n::Text(L"(unnamed)", L"（未命名）")) : app.name;
}

/// 「目标」下拉：已有目标 + 「＋ 新建目标…」（未达上限时）
void fillHandoffSlotCombo() {
    HWND combo = ctrl(kHandoffSlot);
    const auto& apps = Settings::shared().handoffApps;
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    for (const auto& app : apps) SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)handoffTargetTitle(app).c_str());
    if (apps.size() < kMaxHandoffApps)
        SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)i18n::Text(L"+ New target…", L"＋ 新建目标…"));
    SendMessageW(combo, CB_SETCURSEL, (WPARAM)g.handoffSlot, 0);  // -1：不选，显示提示文字
}

/// 改名后只替换下拉里这一项（不清空列表，避免正在展开的下拉被重置）
void refreshHandoffSlotTitle() {
    const HandoffApp* app = editedHandoffApp();
    if (!app) return;
    HWND combo = ctrl(kHandoffSlot);
    SendMessageW(combo, CB_DELETESTRING, (WPARAM)g.handoffSlot, 0);
    SendMessageW(combo, CB_INSERTSTRING, (WPARAM)g.handoffSlot, (LPARAM)handoffTargetTitle(*app).c_str());
    SendMessageW(combo, CB_SETCURSEL, (WPARAM)g.handoffSlot, 0);
}

int controlTop(HWND control) {
    RECT r{};
    GetWindowRect(control, &r);
    MapWindowPoints(nullptr, g.hwnd, reinterpret_cast<POINT*>(&r), 2);
    return r.top;
}

/// 其他参数按行数排布：下方的「添加参数」和预览紧跟最后一行（0 行时「添加参数」与「其他参数：」同一行）
void layoutHandoffParams() {
    HWND first = ctrl(paramId(0, kPartName));
    if (!first || g.handoffTailOffsets.empty()) return;
    const int tailTop = controlTop(first) + g.handoffParamRows * px(kHandoffRowHeight);
    for (const auto& [id, offset] : g.handoffTailOffsets) {
        HWND c = ctrl(id);
        RECT r{};
        GetWindowRect(c, &r);
        MapWindowPoints(nullptr, g.hwnd, reinterpret_cast<POINT*>(&r), 2);
        SetWindowPos(c, nullptr, r.left, tailTop + offset, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

/// 记下参数行下方各控件相对「最后一行之后」的位置（建页时全部行展开）
void captureHandoffTailOffsets() {
    g.handoffTailOffsets.clear();
    HWND first = ctrl(paramId(0, kPartName));
    if (!first) return;
    const int base = controlTop(first) + kHandoffMaxRows * px(kHandoffRowHeight);
    for (int id : kHandoffParamTail) g.handoffTailOffsets.push_back({id, controlTop(ctrl(id)) - base});
}

/// 按当前目标显示：没有目标 → 说明；链接 → 地址和参数；程序 → 路径（只在解释页可见时）
void applyHandoffVisibility() {
    if (g.currentPage != kPageExplain) return;
    const HandoffApp* app = editedHandoffApp();
    const bool link = app && app->kind == HandoffKind::Link;
    auto show = [](int id, bool on) { ShowWindow(ctrl(id), on ? SW_SHOW : SW_HIDE); };
    show(kHandoffEmptyHint, !app);
    for (int id : kHandoffTargetControls) show(id, app != nullptr);
    for (int id : kHandoffLinkControls) show(id, link);
    for (int row = 0; row < kHandoffMaxRows; ++row)
        for (int part = 0; part < kHandoffParamParts; ++part) show(paramId(row, part), link && row < g.handoffParamRows);
    for (int id : kHandoffAppControls) show(id, app && !link);
    EnableWindow(ctrl(kHandoffSlotDelete), app != nullptr);
    EnableWindow(ctrl(kHandoffParamAdd), g.handoffParamRows < kHandoffMaxRows);
}

void refreshHandoffLayout() {
    layoutHandoffParams();
    applyHandoffVisibility();
    if (g.currentPage == kPageExplain) updateScrollRange();
}

std::wstring trimmedEdit(int id) { return util::Trim(editText(ctrl(id))); }

/// 从控件读出链接字段（超长的截断；其他参数里参数名和值都空的行不算）
HandoffApp handoffLinkFromControls() {
    HandoffApp app;
    app.address = trimmedEdit(kHandoffUrl).substr(0, handoff::kMaxLinkAddressChars);
    app.promptParam = trimmedEdit(kHandoffPromptName).substr(0, handoff::kMaxLinkParamChars);
    app.workspaceParam = trimmedEdit(kHandoffWorkspaceName).substr(0, handoff::kMaxLinkParamChars);
    app.workspace = folderFromEdit(kHandoffWorkspaceDir);
    for (int row = 0; row < g.handoffParamRows; ++row) {
        handoff::LinkParam p{trimmedEdit(paramId(row, kPartName)).substr(0, handoff::kMaxLinkParamChars),
                             trimmedEdit(paramId(row, kPartValue)).substr(0, handoff::kMaxLinkValueChars)};
        if (!p.name.empty() || !p.value.empty()) app.extraParams.push_back(std::move(p));
    }
    return app;
}

/// 把链接字段写回当前目标（无效的也保存，方便继续改；菜单里会置灰）
void commitHandoffLink() {
    HandoffApp* app = editedHandoffApp();
    if (!app) return;
    HandoffApp fields = handoffLinkFromControls();
    app->address = std::move(fields.address);
    app->promptParam = std::move(fields.promptParam);
    app->workspaceParam = std::move(fields.workspaceParam);
    app->workspace = std::move(fields.workspace);
    app->extraParams = std::move(fields.extraParams);
}

const wchar_t* linkErrorText(handoff::LinkError error) {
    using handoff::LinkError;
    switch (error) {
    case LinkError::AddressTooLong: return i18n::Text(L"⚠ The link address is too long (1024 characters max).", L"⚠ 链接地址过长（最多 1024 个字符）。");
    case LinkError::AddressChars: return i18n::Text(L"⚠ The link address can't contain spaces, line breaks or #.", L"⚠ 链接地址不能含空格、换行或 #。");
    case LinkError::NoScheme: return i18n::Text(L"⚠ Start the address with the tool's link scheme, e.g. codex:// or https://.", L"⚠ 地址要以目标的链接协议开头，如 codex:// 或 https://。");
    case LinkError::BlockedScheme: return i18n::Text(L"⚠ This kind of link can run local files or scripts, so it isn't allowed.", L"⚠ 这类链接可以运行本地文件或脚本，不允许使用。");
    case LinkError::ParamName: return i18n::Text(L"⚠ Parameter names use letters, digits and - . _ ~ (64 max); every extra parameter needs one.", L"⚠ 参数名只能用字母、数字和 - . _ ~（最多 64 个）；其他参数也要填参数名。");
    case LinkError::DuplicateParam: return i18n::Text(L"⚠ Two parameters share a name, or a name is already in the address.", L"⚠ 参数名重复，或与地址里已有的参数重名。");
    case LinkError::ParamValue: return i18n::Text(L"⚠ Every extra parameter needs a value (256 characters max, no line breaks).", L"⚠ 其他参数要填写值（最多 256 个字符，不能换行）。");
    case LinkError::UnknownVar: return i18n::Text(L"⚠ {…} in a value is read as a variable; only {prompt} {text} {path} {lang} exist.", L"⚠ 值里的 {…} 会被当作变量，只能用 {prompt} {text} {path} {lang}。");
    case LinkError::TooManyParams: return i18n::Text(L"⚠ At most 6 parameters.", L"⚠ 参数最多 6 个。");
    default: return L"";
    }
}

/// 链接预览 / 校验提示：随输入实时更新（读控件，不读设置）
void updateHandoffPreview() {
    HWND preview = ctrl(kHandoffLinkPreview);
    if (!preview) return;
    const HandoffApp fields = handoffLinkFromControls();
    const handoff::LinkSpec spec = fields.linkSpec();
    const std::wstring fallback = handofflaunch::WorkDir(L"", Settings::shared().handoffWorkDir, false);
    std::wstring text;
    if (fields.address.empty()) {
        text = i18n::Text(L"Pick one from Presets ▾, or enter the tool's link address and the parameter name it reads the prompt from (e.g. prompt or q). Fill in Workspace only if the tool takes a folder.",
                          L"从「预设 ▾」选择常用目标，或填写链接地址和接收提示词的参数名（如 prompt、q）。对方支持目录参数时再填写工作空间。");
    } else if (fields.promptParam.empty()) {
        text = i18n::Text(L"⚠ Enter the parameter name the tool reads the prompt from (e.g. prompt or q).",
                          L"⚠ 请填写「转交提示词」的参数名（如 prompt、q），对方工具从这个参数读取内容。");
    } else if (const handoff::LinkError error = handoff::ValidateLink(spec); error != handoff::LinkError::None) {
        text = linkErrorText(error);
    } else {
        const std::wstring scheme = handoff::LinkScheme(spec.address);
        if (!handofflaunch::ProtocolRegistered(scheme))
            text = std::wstring(i18n::Text(L"⚠ No handler for ", L"⚠ 未检测到 ")) + scheme +
                   i18n::Text(L":// links (the app may not be installed)\n", L":// 链接的处理程序（应用可能未安装）\n");
        else if (trimmedEdit(kHandoffName).empty())
            text = i18n::Text(L"⚠ Add a name so it appears in the Hand off menu.\n", L"⚠ 填写名称后才会出现在「转交」菜单。\n");
        else if (!fields.workspace.empty() && fields.workspaceParam.empty())
            text = i18n::Text(L"⚠ No workspace parameter name, so the folder isn't sent.\n",
                              L"⚠ 没有填写工作空间的参数名，目录不会传过去。\n");
        else if (!fields.workspace.empty() && !handofflaunch::DirExists(fields.workspace))
            text = handofflaunch::CanCreateDir(fields.workspace)
                ? std::wstring(i18n::Text(L"The workspace folder doesn't exist yet; it is created at hand-off.\n",
                                          L"工作空间目录不存在，转交时自动创建。\n"))
                : std::wstring(i18n::Text(L"⚠ Can't create the workspace folder; using ", L"⚠ 工作空间目录无法创建，将使用 ")) +
                      fallback + L"\n";
        // 提示词等用占位名代替真实内容；目录显示实际会用的（真实值会百分号编码）
        handoff::LinkValues names;
        names[handoff::LinkVar::Prompt] = i18n::Text(L"<prompt>", L"‹转交内容›");
        names[handoff::LinkVar::Text] = i18n::Text(L"<text>", L"‹原文›");
        names[handoff::LinkVar::Dir] = handofflaunch::WorkDir(fields.workspace, Settings::shared().handoffWorkDir, false);
        names[handoff::LinkVar::Lang] = i18n::Text(L"<language>", L"‹语言›");
        text += i18n::Text(L"Preview: ", L"预览：") + handoff::BuildLink(spec, names, false);
    }
    SetWindowTextW(preview, text.c_str());
    InvalidateRect(preview, nullptr, TRUE);  // ⚠ 与普通提示颜色不同
}

/// 把正在编辑的目标填进编辑区（编号越界时夹回范围；没有目标时为 -1）
void loadHandoffEditor() {
    const auto& apps = Settings::shared().handoffApps;
    g.handoffSlot = std::min(g.handoffSlot, (int)apps.size() - 1);
    if (g.handoffSlot < 0 && !apps.empty()) g.handoffSlot = 0;
    const bool wasLoading = g.loading;
    g.loading = true;
    fillHandoffSlotCombo();
    static const HandoffApp kEmpty;
    const HandoffApp& app = editedHandoffApp() ? *editedHandoffApp() : kEmpty;
    SetWindowTextW(ctrl(kHandoffName), app.name.c_str());
    SendMessageW(ctrl(kHandoffKind), CB_SETCURSEL, app.kind == HandoffKind::App ? 1 : 0, 0);
    SetWindowTextW(ctrl(kHandoffUrl), app.address.c_str());
    SetWindowTextW(ctrl(kHandoffPromptName), app.promptParam.c_str());
    SendMessageW(ctrl(kHandoffPromptForm), CB_SETCURSEL, app.promptBrief ? 1 : 0, 0);
    SetWindowTextW(ctrl(kHandoffWorkspaceName), app.workspaceParam.c_str());
    SetWindowTextW(ctrl(kHandoffWorkspaceDir), app.workspace.c_str());
    const auto& params = app.extraParams;
    g.handoffParamRows = std::min((int)params.size(), kHandoffMaxRows);
    for (int row = 0; row < kHandoffMaxRows; ++row) {
        const bool has = row < (int)params.size();
        SetWindowTextW(ctrl(paramId(row, kPartName)), has ? params[(size_t)row].name.c_str() : L"");
        SetWindowTextW(ctrl(paramId(row, kPartValue)), has ? params[(size_t)row].value.c_str() : L"");
    }
    SetWindowTextW(ctrl(kHandoffProgram), app.path.c_str());
    CheckDlgButton(g.hwnd, kHandoffAutoSend, app.autoSend ? BST_CHECKED : BST_UNCHECKED);
    g.loading = wasLoading;
    refreshHandoffLayout();
    updateHandoffPreview();
}

/// 删除第 row 行其他参数：下面的行上移（可以删到 0 行）
void removeHandoffParamRow(int row) {
    const bool wasLoading = g.loading;
    g.loading = true;
    for (int r = row; r + 1 < g.handoffParamRows; ++r)
        for (int part : {kPartName, kPartValue})
            SetWindowTextW(ctrl(paramId(r, part)), editText(ctrl(paramId(r + 1, part))).c_str());
    const int last = g.handoffParamRows - 1;
    SetWindowTextW(ctrl(paramId(last, kPartName)), L"");
    SetWindowTextW(ctrl(paramId(last, kPartValue)), L"");
    g.loading = wasLoading;
    if (g.handoffParamRows > 0) --g.handoffParamRows;
    commitHandoffLink();
    refreshHandoffLayout();
    updateHandoffPreview();
    // 被点的 ✕ 可能已隐藏：焦点移到同一行（或上一行）的参数名，删光了就到「添加参数」
    SetFocus(g.handoffParamRows > 0 ? ctrl(paramId(std::min(row, g.handoffParamRows - 1), kPartName))
                                    : ctrl(kHandoffParamAdd));
}

/// 其他参数行的通知；返回 true 表示设置有变化要保存
bool handleHandoffParamRow(int id, int code) {
    const int row = (id - kHandoffParamRows) / kHandoffParamParts;
    switch ((id - kHandoffParamRows) % kHandoffParamParts) {
    case kPartName:
    case kPartValue:
        if (code == EN_CHANGE) updateHandoffPreview();
        if (code != EN_KILLFOCUS) return false;
        commitHandoffLink();
        return true;
    case kPartRemove:
        if (code != BN_CLICKED) return false;
        removeHandoffParamRow(row);
        return true;
    default:
        return false;
    }
}

struct HandoffPreset {
    const wchar_t* menuEn;
    const wchar_t* menuZh;
    const wchar_t* name;
    const wchar_t* address;
    const wchar_t* promptParam;
    const wchar_t* workspaceParam;  // 空 = 不传目录
};
constexpr HandoffPreset kHandoffPresets[] = {
    {L"ChatGPT (desktop) — prompt + workspace", L"ChatGPT（桌面）— 提示词 + 工作空间", L"ChatGPT",
     L"codex://threads/new", L"prompt", L"path"},
    {L"ChatGPT (web)", L"ChatGPT（网页）", L"ChatGPT Web", L"https://chatgpt.com/", L"q", L""},
    {L"Claude (web)", L"Claude（网页）", L"Claude Web", L"https://claude.ai/new", L"q", L""},
};

/// 「预设 ▾」：在按钮下方弹出菜单，选中后填好地址与参数（名称为空时一并填）
bool pickHandoffPreset() {
    HandoffApp* app = editedHandoffApp();
    if (!app) return false;
    HMENU menu = CreatePopupMenu();
    for (int i = 0; i < (int)std::size(kHandoffPresets); ++i)
        AppendMenuW(menu, MF_STRING, (UINT_PTR)(i + 1), i18n::Text(kHandoffPresets[i].menuEn, kHandoffPresets[i].menuZh));
    RECT r{};
    GetWindowRect(ctrl(kHandoffPreset), &r);
    const int choice = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_TOPALIGN | TPM_NONOTIFY,
                                           r.right, r.bottom, 0, g.hwnd, nullptr);
    DestroyMenu(menu);
    if (choice <= 0) return false;
    const HandoffPreset& preset = kHandoffPresets[choice - 1];
    app->kind = HandoffKind::Link;
    app->address = preset.address;
    app->promptParam = preset.promptParam;
    app->workspaceParam = preset.workspaceParam;
    app->extraParams.clear();
    app->promptBrief = false;
    if (app->name.empty()) app->name = preset.name;
    loadHandoffEditor();
    return true;
}

/// 选择 exe（GetOpenFileName）；取消返回空
std::wstring pickProgram(const std::wstring& current) {
    wchar_t file[MAX_PATH * 2]{};
    wcsncpy_s(file, current.c_str(), _TRUNCATE);
    OPENFILENAMEW ofn{sizeof(ofn)};
    ofn.hwndOwner = g.hwnd;
    ofn.lpstrFilter = L"Programs (*.exe)\0*.exe\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = (DWORD)std::size(file);
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    return GetOpenFileNameW(&ofn) ? std::wstring(file) : std::wstring();
}

/// 选择文件夹（IFileOpenDialog）；取消返回空
std::wstring pickFolder() {
    Microsoft::WRL::ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
        return {};
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    if (FAILED(dialog->Show(g.hwnd))) return {};
    Microsoft::WRL::ComPtr<IShellItem> item;
    PWSTR path = nullptr;
    std::wstring out;
    if (SUCCEEDED(dialog->GetResult(&item)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) out = path;
    CoTaskMemFree(path);
    return out;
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

// ---------- 页面布局 ----------
// 统一节奏：标签列 140 宽，控件从 x+150 开始；输入框 / 下拉框 / 热键框高 26，行距 34；
// 分区标题后 28 开始首行，分区之间多空 22；说明文字用小一号次要色，高度按文字实测。
namespace layout {
constexpr int kX = 222, kW = 560, kTop = 82;
constexpr int kField = kX + 150;  // 控件列
constexpr int kIndent = kX + 20;  // 单选项下的子项
constexpr int kCtlH = 26, kRow = 34, kHeaderGap = 28, kSectionGap = 22;
}

/// 导航与页标题共用的页名（导航 = 页标题）
const wchar_t* pageName(int page) {
    switch (page) {
    case kPageGeneral: return i18n::Text(L"General", L"常规");
    case kPageBackend: return i18n::Text(L"Translation", L"翻译");
    case kPageExplain: return i18n::Text(L"Explain", L"解释");
    case kPageSpeech: return i18n::Text(L"Read aloud", L"朗读");
    case kPageSelection: return i18n::Text(L"Selection", L"划词");
    case kPagePopup: return i18n::Text(L"Popup", L"弹窗");
    case kPageLanguage: return i18n::Text(L"Languages", L"语言");
    case kPageShortcuts: return i18n::Text(L"Shortcuts", L"快捷键");
    case kPageSkipApps: return i18n::Text(L"Excluded apps", L"排除应用");
    case kPageDiagnostics: return i18n::Text(L"Diagnostics", L"诊断");
    default: return i18n::Text(L"About", L"关于");
    }
}

bool isHint(int id) {
    return id > 0 && std::find(g.hintIds.begin(), g.hintIds.end(), id) != g.hintIds.end();
}

/// 把已有静态文字改成"说明"样式（小一号、次要色）
void markHint(HWND control) {
    SendMessageW(control, WM_SETFONT, (WPARAM)g.fontSmall, TRUE);
    g.hintIds.push_back(GetDlgCtrlID(control));
}

/// 按文字实测高度（物理像素），至少一行
int measureHint(const wchar_t* text, int width) {
    HDC dc = GetDC(g.hwnd);
    HGDIOBJ old = SelectObject(dc, g.fontSmall);
    RECT r{0, 0, px(width), 0};
    DrawTextW(dc, text, -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    TEXTMETRICW tm{};
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, old);
    ReleaseDC(g.hwnd, dc);
    return std::max((int)r.bottom, (int)tm.tmHeight);
}

struct PageBuilder {
    std::vector<HWND>& out;
    int y = layout::kTop;

    HWND add(HWND h) {
        out.push_back(h);
        return h;
    }
    void header(const wchar_t* text) {
        if (y > layout::kTop) y += layout::kSectionGap;
        add(makeLabel(text, layout::kX, y, layout::kW, -1, true));
        y += layout::kHeaderGap;
    }
    /// 行首标签（与 26 高控件垂直居中）
    HWND label(const wchar_t* text, int id, int x = layout::kX, int width = 140) {
        return add(makeLabel(text, x, y + 4, width, id));
    }
    HWND edit(int x, int width, int id, DWORD extra = 0) {
        return add(make(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL | extra, x, y, width, layout::kCtlH, id));
    }
    HWND combo(int x, int width, int id, DWORD extra = CBS_DROPDOWNLIST, int dropHeight = 220) {
        return add(make(L"COMBOBOX", L"", WS_TABSTOP | extra, x, y, width, dropHeight, id));
    }
    HWND button(const wchar_t* text, int x, int width, int id, int height = layout::kCtlH) {
        return add(make(L"BUTTON", text, WS_TABSTOP | BS_PUSHBUTTON, x, y, width, height, id));
    }
    HWND check(const wchar_t* text, int id, int x = layout::kX, int width = 400, DWORD kind = BS_AUTOCHECKBOX) {
        return add(make(L"BUTTON", text, WS_TABSTOP | kind, x, y + 2, width, 22, id));
    }
    void next(int dy = layout::kRow) { y += dy; }
    /// 说明文字：小一号次要色；高度按 sizing（为空则按 text）实测，之后行下移
    HWND hint(const wchar_t* text, int id, int x = layout::kX, const wchar_t* sizing = nullptr) {
        const int width = layout::kX + layout::kW - x;
        HWND h = add(make(L"STATIC", text, SS_LEFT | SS_NOPREFIX, x, y, width, 18, id));
        markHint(h);
        const int height = measureHint(sizing ? sizing : text, width);
        SetWindowPos(h, nullptr, px(x), px(y), px(width), height, SWP_NOZORDER | SWP_NOACTIVATE);
        y += MulDiv(height, 96, (int)g.dpi) + 10;
        return h;
    }
};

/// 「常规」页：控件布局 + 按设置填值
void buildGeneralPage(const Settings& s) {
    using namespace layout;
    {
        PageBuilder b{g.pages[kPageGeneral]};
        b.header(i18n::Text(L"App", L"应用"));
        b.check(i18n::Text(L"Enable TypeTide", L"启用 TypeTide"), kEnable);
        b.next();
        b.check(i18n::Text(L"Launch at login", L"登录时启动"), kLogin);
        b.next();
        b.header(i18n::Text(L"Interface", L"界面"));
        b.label(i18n::Text(L"Interface language:", L"界面语言："), kUiLanguageLabel);
        b.combo(kField, 230, kUiLanguage);
        b.next();
        b.header(i18n::Text(L"Updates", L"更新"));
        b.label((std::wstring(i18n::Text(L"Version ", L"版本 ")) + util::Widen(TYPETIDE_VERSION_STRING)).c_str(), kVersionLabel);
        b.button(i18n::Text(L"Check for updates", L"检查更新"), kField, 130, kCheckUpdate);
        b.next();
        b.hint(L"", kFirstRunHint, kX, i18n::Text(L"First run: test the backend and verify both shortcuts before relying on TypeTide.", L"首次使用：请先测试后端并验证快捷键。"));
    }
    CheckDlgButton(g.hwnd, kEnable, s.enabled ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g.hwnd, kLogin, launchatlogin::IsEnabled() ? BST_CHECKED : BST_UNCHECKED);
    for (const wchar_t* label : {L"跟随系统 / System", L"English", L"简体中文"})
        SendMessageW(ctrl(kUiLanguage), CB_ADDSTRING, 0, (LPARAM)label);
    SendMessageW(ctrl(kUiLanguage), CB_SETCURSEL,
                 s.uiLanguage == "en" ? 1 : s.uiLanguage == "zh-CN" ? 2 : 0, 0);
    updateFirstRunCompletion();
}

/// 「翻译」页：翻译模型（解释可沿用）+ 连接测试 + 翻译风格
void buildTranslationPage(const Settings& s) {
    using namespace layout;
    {
        PageBuilder b{g.pages[kPageBackend]};
        b.header(i18n::Text(L"Provider", L"服务提供方"));
        b.check(i18n::Text(L"Built-in (Offline) — TranslateGemma 4B", L"内置（离线）— TranslateGemma 4B"), kBackendBuiltIn,
                kX, 400, WS_GROUP | BS_AUTORADIOBUTTON);
        b.next();
        b.button(i18n::Text(L"Download model · 2.49 GB", L"下载模型 · 2.49 GB"), kIndent, 225, kBuiltInDownload, 30);
        b.next(38);
        b.hint(i18n::Text(L"One-time download from Hugging Face; selected text stays on this PC.", L"从 Hugging Face 下载一次即可使用，所选文本留在本机。"),
               kBuiltInStatus, kIndent);
        b.next(4);
        b.check(i18n::Text(L"Local (Ollama) — private, offline", L"本地（Ollama）— 私密、离线"), kBackendOllama, kX, 400, BS_AUTORADIOBUTTON);
        b.next();
        b.label(i18n::Text(L"Ollama model", L"Ollama 模型"), kOllamaModelLabel, kIndent, 120);
        // 可编辑下拉框：列出已装模型，也允许手输
        b.combo(kField, 250, kOllamaModel, CBS_DROPDOWN | WS_VSCROLL, 240);
        b.button(i18n::Text(L"Refresh", L"刷新"), kField + 260, 80, kOllamaRefresh);
        b.next();
        b.hint(i18n::Text(L"Ollama at http://127.0.0.1:11434 — run `ollama serve` and pull a model first.", L"Ollama 地址：http://127.0.0.1:11434，请先运行 `ollama serve` 并下载模型。"),
               kOllamaHint, kIndent);
        b.next(4);
        b.check(i18n::Text(L"OpenAI-compatible API", L"兼容 OpenAI 的 API"), kBackendOpenAI, kX, 400, BS_AUTORADIOBUTTON);
        b.next();
        b.label(i18n::Text(L"Provider", L"服务商"), kOaiProviderLabel, kIndent, 120);
        b.combo(kField, 250, kOaiProvider);
        b.next();
        b.label(i18n::Text(L"Base URL", L"接口地址"), kOaiUrlLabel, kIndent, 120);
        b.edit(kField, 370, kOaiUrl);
        b.next();
        b.label(i18n::Text(L"API key", L"API 密钥"), kOaiKeyLabel, kIndent, 120);
        b.edit(kField, 370, kOaiKey, ES_PASSWORD);
        b.next();
        b.label(i18n::Text(L"API model", L"API 模型"), kOaiModelLabel, kIndent, 120);
        b.edit(kField, 250, kOaiModel);
        b.next();
        b.hint(i18n::Text(L"API key is stored securely in Windows Credential Manager.", L"API 密钥安全保存在 Windows 凭据管理器中。"),
               kOaiHint, kIndent);
        b.hint(i18n::Text(L"Privacy: triggered selections are sent to the configured cloud endpoint. Use a local backend or exclude sensitive apps for private text.", L"隐私：触发翻译时，选中文本会发送至所配置的云端接口。私密文本请使用本地后端或排除敏感应用。"),
               kPrivacyHint, kIndent);
        b.header(i18n::Text(L"Connection", L"连接测试"));
        b.button(i18n::Text(L"Test connection", L"测试连接"), kX, 130, kBackendTest, 30);
        b.y += 6;
        b.hint(i18n::Text(L"Uses fixed synthetic text, never your clipboard.", L"使用固定测试文本，不读取剪贴板。"),
               kBackendStatus, kField, L"Connected and translated successfully.  First token 1234 ms · Total 5678 ms — provider error details may wrap");
        b.header(i18n::Text(L"Style", L"翻译风格"));
        b.label(i18n::Text(L"Read style:", L"阅读翻译风格："), kReadStyleLabel);
        b.combo(kField, 230, kReadStyle);
        b.next();
        b.label(i18n::Text(L"Rewrite style:", L"改写风格："), kRewriteStyleLabel);
        b.combo(kField, 230, kRewriteStyle);
        b.next();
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
    fillStyleCombo(ctrl(kReadStyle), s.readStyle, /*read=*/true);
    fillStyleCombo(ctrl(kRewriteStyle), s.rewriteStyle, /*read=*/false);
}

/// 「解释」页：控件布局 + 按设置填值
void buildExplainPage(const Settings& s) {
    using namespace layout;
    {
        PageBuilder b{g.pages[kPageExplain]};
        b.header(i18n::Text(L"Explanation model", L"解释模型"));
        b.check(i18n::Text(L"Same as translation", L"与翻译相同"), kExplainFollow, kX, 400, WS_GROUP | BS_AUTORADIOBUTTON);
        b.next();
        b.hint(L"", kExplainFollowHint, kIndent,
               i18n::Text(L"⚠ The built-in model can only translate — choose Ollama or an API below to explain terms.", L"⚠ 内置模型仅支持翻译。解释词语请在下方选择 Ollama 或 API。"));
        b.next(4);
        b.check(i18n::Text(L"Local (Ollama)", L"本地（Ollama）"), kExplainOllama, kX, 400, BS_AUTORADIOBUTTON);
        b.next();
        b.label(i18n::Text(L"Ollama model", L"Ollama 模型"), kExplainOllamaModelLabel, kIndent, 120);
        b.edit(kField, 250, kExplainOllamaModel);
        b.next();
        b.check(i18n::Text(L"OpenAI-compatible API", L"兼容 OpenAI 的 API"), kExplainOpenAI, kX, 400, BS_AUTORADIOBUTTON);
        b.next();
        b.label(i18n::Text(L"Base URL", L"接口地址"), kExplainOaiUrlLabel, kIndent, 120);
        b.edit(kField, 370, kExplainOaiUrl);
        b.next();
        b.label(i18n::Text(L"API key", L"API 密钥"), kExplainOaiKeyLabel, kIndent, 120);
        b.edit(kField, 370, kExplainOaiKey, ES_PASSWORD);
        b.next();
        b.label(i18n::Text(L"API model", L"API 模型"), kExplainOaiModelLabel, kIndent, 120);
        b.edit(kField, 250, kExplainOaiModel);
        b.next();
        b.hint(i18n::Text(L"Empty fields reuse the translation settings. The translation API key is reused only when the base URL is the same. Explained text is sent to this endpoint.", L"留空时沿用翻译设置，仅在接口地址相同时复用翻译 API 密钥。待解释文本将发送至此接口。"),
               kExplainOaiHint, kIndent);

        b.header(i18n::Text(L"Detail", L"详细程度"));
        b.label(i18n::Text(L"Explanation detail:", L"解释详细程度："), kExplainDetailLabel);
        b.combo(kField, 230, kExplainDetail);
        b.next();
        b.hint(i18n::Text(L"Concise: a term's meaning and background; for a passage, its key terms, what it means and its impact. Detailed: goes deeper — history, related concepts, short- and long-term impact.",
                          L"简洁：术语的含义与背景；段落的关键术语、内容解读与影响。详细：更深入——来历、相关概念、短期与长期影响。"),
               kExplainDetailHint);

        b.header(i18n::Text(L"Web search", L"联网搜索"));
        b.label(i18n::Text(L"Search service:", L"搜索服务："), kExplainSearchLabel);
        b.combo(kField, 230, kExplainSearch);
        b.add(make(L"SysLink", L"", WS_TABSTOP, kField + 245, b.y + 4, kX + kW - kField - 245, 22, kExplainSearchGetKey));
        b.next();
        b.label(i18n::Text(L"API key", L"API 密钥"), kExplainSearchKeyLabel);
        b.edit(kField, 370, kExplainSearchKey, ES_PASSWORD);
        b.next();
        b.hint(L"", kExplainSearchHint, kX,
               i18n::Text(L"Before each explanation, the selected text is sent to this search service; the results and the text then go to the explanation model.",
                          L"每次解释前，选中的文本会发送给该搜索服务，搜索结果与原文再交给解释模型。"));

        b.header(i18n::Text(L"Hand off to other tools", L"转交给其他工具"));
        b.hint(i18n::Text(L"Hand off ▾ in the explanation popup sends the text and explanation to another tool to keep digging. Links fill the tool's input box and you press Enter; Claude Code and Codex get a brief summarized by the explanation model. Cloud tools receive your content.",
                          L"解释弹窗的「转交 ▾」把原文和解释交给其他工具继续深聊。链接方式把内容填进对方输入框，由你按回车发送；Claude Code / Codex 收到的是解释模型整理的简报。交给云端工具即把内容发出本机。"),
               kHandoffHint);
        // 默认工作目录在前：先设默认，再按需给某个目标单独设
        b.label(i18n::Text(L"Default folder:", L"默认工作目录："), kHandoffWorkDirLabel);
        b.edit(kField, 290, kHandoffWorkDir);
        b.button(i18n::Text(L"Browse…", L"浏览…"), kField + 296, 74, kHandoffWorkDirBrowse);
        b.next();
        b.hint(L"", kHandoffWorkDirCurrent, kField,
               i18n::Text(L"Used by targets without their own folder · The folder doesn't exist; using C:\\Users\\username-placeholder\\.typetide",
                          L"未单独设置目录的目标都用这里 · 目录不存在，将使用 C:\\Users\\username-placeholder\\.typetide"));
        auto dirRow = [&](const BuiltInDirRow& row) {
            b.label(i18n::Text(L"Folder:", L"目录："), row.label, kIndent, kField - kIndent - 10);
            b.edit(kField, 290, row.edit);
            b.button(i18n::Text(L"Browse…", L"浏览…"), kField + 296, 74, row.browse);
            b.next();
        };
        b.check(L"Claude Desktop", kHandoffClaudeDesktop, kX, 140);
        markHint(b.label(L"", kHandoffDesktopStatus, kField, kX + kW - kField));
        b.next();
        b.check(L"ChatGPT", kHandoffChatGpt, kX, 140);
        markHint(b.label(L"", kHandoffChatGptStatus, kField, kX + kW - kField));
        b.next();
        dirRow(kBuiltInDirRows[0]);
        b.check(L"Claude Code", kHandoffClaudeCode, kX, 140);
        b.edit(kField, 370, kHandoffClaudeCodePath);
        b.next();
        dirRow(kBuiltInDirRows[1]);
        b.check(L"Codex", kHandoffCodex, kX, 140);
        b.edit(kField, 370, kHandoffCodexPath);
        b.next();
        dirRow(kBuiltInDirRows[2]);
        b.hint(L"", kHandoffDirsHint, kField,
               i18n::Text(L"ChatGPT opens the chat in its folder; Claude Code and Codex start there. Claude Desktop and custom programs don't use a folder.",
                          L"ChatGPT 在目录中新建对话，Claude Code / Codex 在目录中启动。Claude Desktop 和自定义程序不用目录。"));

        b.header(i18n::Text(L"Custom targets", L"自定义目标"));
        b.label(i18n::Text(L"Target:", L"目标："), kHandoffSlotLabel);
        b.combo(kField, 230, kHandoffSlot);
        b.button(i18n::Text(L"Delete", L"删除"), kField + 236, 64, kHandoffSlotDelete);
        b.next();
        // 名称行；没有目标时同一位置显示说明
        const int nameTop = b.y;
        b.label(i18n::Text(L"Name:", L"名称："), kHandoffNameLabel);
        b.edit(kField, 150, kHandoffName);
        b.label(i18n::Text(L"Type:", L"方式："), kHandoffKindLabel, kField + 162, 50);
        b.combo(kField + 214, 156, kHandoffKind);
        b.next();
        const int typeTop = b.y;
        b.y = nameTop + 4;
        b.hint(i18n::Text(L"No custom targets yet. Choose \"+ New target…\" under Target to add an agent that takes a link (such as ChatGPT on the web) or any desktop program.",
                          L"还没有自定义目标。在「目标」里选择「＋ 新建目标…」，可添加支持链接的 Agent（如 ChatGPT 网页版）或任意桌面程序。"),
               kHandoffEmptyHint, kField);
        // 链接与程序两组控件叠放在同一位置，按方式显示其中一组
        b.y = typeTop;
        b.label(i18n::Text(L"Link address:", L"链接地址："), kHandoffUrlLabel);
        b.edit(kField, 290, kHandoffUrl);
        b.button(i18n::Text(L"Presets ▾", L"预设 ▾"), kField + 296, 74, kHandoffPreset);
        b.next();
        // 转交提示词（必填）：参数名 + 内容形式
        b.label(i18n::Text(L"Prompt:", L"转交提示词："), kHandoffPromptLabel);
        b.edit(kField, 96, kHandoffPromptName);
        b.label(i18n::Text(L"Content:", L"内容："), kHandoffPromptFormLabel, kField + 108, 50);
        b.combo(kField + 160, 210, kHandoffPromptForm);
        b.next();
        // 工作空间（可选）：参数名 + 目录（留空 = 默认工作目录）
        b.label(i18n::Text(L"Workspace:", L"工作空间："), kHandoffWorkspaceLabel);
        b.edit(kField, 96, kHandoffWorkspaceName);
        b.edit(kField + 102, 188, kHandoffWorkspaceDir);
        b.button(i18n::Text(L"Browse…", L"浏览…"), kField + 296, 74, kHandoffWorkspaceBrowse);
        b.next();
        // 其他参数：参数名 = 值 ✕（预建 4 行，按行数显示，可以 0 行；下方控件随之移动）
        b.label(i18n::Text(L"Other parameters:", L"其他参数："), kHandoffExtraLabel);
        for (int row = 0; row < kHandoffMaxRows; ++row) {
            b.edit(kField, 96, paramId(row, kPartName));
            b.label(L"=", paramId(row, kPartEq), kField + 102, 12);
            b.edit(kField + 116, 220, paramId(row, kPartValue));
            b.button(L"✕", kField + 342, 28, paramId(row, kPartRemove));
            b.next();
        }
        b.button(i18n::Text(L"+ Add parameter", L"＋ 添加参数"), kField, 120, kHandoffParamAdd);
        b.next();
        {
            HWND preview = b.hint(L"", kHandoffLinkPreview, kField,
                                  i18n::Text(L"⚠ No handler for codex:// links (the app may not be installed)\nPreview: codex://threads/new?prompt=<prompt>&path=C:\\Users\\username-placeholder\\.typetide&mode=codex&q=<text>",
                                             L"⚠ 未检测到 codex:// 链接的处理程序（应用可能未安装）\n预览：codex://threads/new?prompt=‹转交内容›&path=C:\\Users\\username-placeholder\\.typetide&mode=codex&q=‹原文›"));
            // 长链接没有空格，按编辑框方式折行而不是截掉
            SetWindowLongPtrW(preview, GWL_STYLE, GetWindowLongPtrW(preview, GWL_STYLE) | SS_EDITCONTROL);
        }
        const int linkBottom = b.y;
        b.y = typeTop;
        b.label(i18n::Text(L"Program:", L"程序："), kHandoffProgramLabel);
        b.edit(kField, 290, kHandoffProgram);
        b.button(i18n::Text(L"Browse…", L"浏览…"), kField + 296, 74, kHandoffProgramBrowse);
        b.next();
        b.check(i18n::Text(L"Press Enter after pasting (auto-send)", L"粘贴后自动按 Enter 发送"), kHandoffAutoSend, kField, 360);
        b.next();
        b.hint(i18n::Text(L"TypeTide copies the content, brings the program to the front and pastes only if its input box has focus; otherwise press Ctrl+V yourself.",
                          L"复制内容后把程序切到前台，确认焦点在输入框才自动粘贴；否则请手动按 Ctrl+V。"),
               kHandoffAppsHint, kField);
        b.y = std::max(b.y, linkBottom);
        captureHandoffTailOffsets();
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
    {
        // 顺序与 websearch::Provider 一致：Off, Tavily, Bocha
        HWND search = ctrl(kExplainSearch);
        SendMessageW(search, CB_ADDSTRING, 0, (LPARAM)i18n::Text(L"Off", L"关闭"));
        SendMessageW(search, CB_ADDSTRING, 0, (LPARAM)L"Tavily");
        SendMessageW(search, CB_ADDSTRING, 0, (LPARAM)i18n::Text(L"Bocha", L"博查"));
        SendMessageW(search, CB_SETCURSEL, (WPARAM)s.explainWebSearch, 0);
    }
    updateExplainControls();
    CheckDlgButton(g.hwnd, kHandoffClaudeDesktop, s.handoffClaudeDesktop ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g.hwnd, kHandoffChatGpt, s.handoffChatGpt ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g.hwnd, kHandoffClaudeCode, s.handoffClaudeCode ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g.hwnd, kHandoffCodex, s.handoffCodex ? BST_CHECKED : BST_UNCHECKED);
    SetWindowTextW(ctrl(kHandoffClaudeCodePath), s.claudeCodePath.c_str());
    SetWindowTextW(ctrl(kHandoffCodexPath), s.codexPath.c_str());
    SetWindowTextW(ctrl(kHandoffWorkDir), s.handoffWorkDir.c_str());
    for (const auto& row : kBuiltInDirRows) SetWindowTextW(ctrl(row.edit), (s.*row.dir).c_str());
    {
        HWND kind = ctrl(kHandoffKind);  // 顺序与 HandoffKind 一致：Link, App
        SendMessageW(kind, CB_ADDSTRING, 0, (LPARAM)i18n::Text(L"Link (prefill)", L"链接（填入输入框）"));
        SendMessageW(kind, CB_ADDSTRING, 0, (LPARAM)i18n::Text(L"Program (paste)", L"程序（复制后粘贴）"));
        HWND form = ctrl(kHandoffPromptForm);
        SendMessageW(form, CB_ADDSTRING, 0, (LPARAM)i18n::Text(L"Full text", L"全文"));
        SendMessageW(form, CB_ADDSTRING, 0, (LPARAM)i18n::Text(L"Condensed brief", L"精简简报"));
        auto cue = [](int id, const wchar_t* text) { SendMessageW(ctrl(id), EM_SETCUEBANNER, TRUE, (LPARAM)text); };
        cue(kHandoffName, i18n::Text(L"Shown in the menu", L"菜单里显示的名字"));
        cue(kHandoffUrl, i18n::Text(L"e.g. codex://threads/new", L"如 codex://threads/new"));
        cue(kHandoffProgram, i18n::Text(L"Path to .exe", L"exe 路径"));
        SendMessageW(ctrl(kHandoffSlot), CB_SETCUEBANNER, 0, (LPARAM)i18n::Text(L"No custom targets", L"还没有自定义目标"));
        cue(kHandoffPromptName, i18n::Text(L"e.g. prompt", L"如 prompt"));
        cue(kHandoffWorkspaceName, i18n::Text(L"e.g. path", L"如 path"));
        for (int row = 0; row < kHandoffMaxRows; ++row) {
            cue(paramId(row, kPartName), i18n::Text(L"Name", L"参数名"));
            cue(paramId(row, kPartValue), i18n::Text(L"Value, sent as typed", L"值，按原样发送"));
        }
    }
    loadHandoffEditor();
    updateHandoffControls();
}

/// 「语言」页：控件布局 + 按设置填值
void buildLanguagePage(const Settings& s) {
    using namespace layout;
    {
        PageBuilder b{g.pages[kPageLanguage]};
        b.header(i18n::Text(L"Language pair", L"语言对"));
        b.label(i18n::Text(L"Native language:", L"母语："), kNativeLabel);
        b.combo(kField, 240, kNative, CBS_DROPDOWNLIST | WS_VSCROLL, 300);
        b.next();
        b.label(i18n::Text(L"Foreign language:", L"外语："), kForeignLabel);
        b.combo(kField, 240, kForeign, CBS_DROPDOWNLIST | WS_VSCROLL, 300);
        b.next();
        b.header(i18n::Text(L"Direction", L"翻译方向"));
        b.label(i18n::Text(L"Read direction:", L"阅读翻译方向："), kReadDirLabel);
        b.combo(kField, 240, kReadDir);
        b.next();
        b.label(i18n::Text(L"Rewrite direction:", L"改写翻译方向："), kRewriteDirLabel);
        b.combo(kField, 240, kRewriteDir);
        b.next();
        b.hint(L"", kLangWarn, kX,
               i18n::Text(L"TypeTide translates between your native and foreign language. Auto direction detects the text and translates the other way.", L"TypeTide 在母语和外语之间互译，自动方向会检测文本语言。"));
    }
    fillLanguageCombo(ctrl(kNative), s.nativeLanguage);
    fillLanguageCombo(ctrl(kForeign), s.foreignLanguage);
    fillDirectionCombo(ctrl(kReadDir), s.readDirection);
    fillDirectionCombo(ctrl(kRewriteDir), s.rewriteDirection);
    updateLangWarn();
}

/// 「快捷键」页：控件布局 + 按设置填值。标签较长，本页控件列从 x+195 开始
/// 快捷键页底部的注册状态：停用 / 冲突或被占用 / 就绪 / 未设置
std::wstring shortcutStatusText() {
    const App& app = App::shared();
    if (!Settings::shared().enabled)
        return i18n::Text(L"TypeTide is disabled. Enable it to register shortcuts.",
                          L"TypeTide 已停用。启用后才会注册快捷键。");
    if (!app.shortcutIssue().empty())
        return app.shortcutIssue() + i18n::Text(L"\nChoose another combination, then click Verify shortcuts to retry.",
                                                L"\n请换一个组合，然后点击「验证快捷键」重试。");
    if (app.shortcutsRegistered())
        return i18n::Text(L"Every configured shortcut is registered and ready.", L"所有已配置的快捷键均已注册，可以使用。");
    return i18n::Text(L"Set at least one shortcut to use TypeTide from the keyboard.",
                      L"请至少设置一个快捷键，才能用键盘触发 TypeTide。");
}

void buildShortcutsPage(const Settings& s) {
    using namespace layout;
    {
        PageBuilder b{g.pages[kPageShortcuts]};
        const int hk = kX + 195;
        b.header(i18n::Text(L"Keys", L"按键"));
        struct Row { const wchar_t* label; int labelId, hotkey, win, clear; };
        const Row rows[] = {
            {i18n::Text(L"Translate selection (read):", L"翻译选中文本（阅读）："), kHkReadLabel, kHkRead, kReadWin, kHkReadClear},
            {i18n::Text(L"Rewrite && replace (write):", L"改写并替换（写作）："), kHkRewriteLabel, kHkRewrite, kRewriteWin, kHkRewriteClear},
            {i18n::Text(L"Read selection aloud:", L"朗读选中文本："), kHkSpeakLabel, kHkSpeak, kSpeakWin, kHkSpeakClear},
            {i18n::Text(L"Explain term:", L"解释词语："), kHkExplainLabel, kHkExplain, kExplainWin, kHkExplainClear},
        };
        for (const auto& row : rows) {
            b.label(row.label, row.labelId, kX, 185);
            b.add(make(HOTKEY_CLASSW, L"", WS_TABSTOP, hk, b.y, 155, kCtlH, row.hotkey));
            b.check(i18n::Text(L"Win key", L"Win 键"), row.win, hk + 170, 80);
            b.button(i18n::Text(L"Clear", L"清除"), hk + 260, 64, row.clear);
            b.next();
        }
        b.header(i18n::Text(L"Actions", L"按键动作"));
        b.label(i18n::Text(L"Translate action:", L"翻译操作："), kReadActionLabel, kX, 185);
        b.combo(hk, 300, kReadAction);
        b.next();
        b.label(i18n::Text(L"Rewrite action:", L"改写操作："), kRewriteActionLabel, kX, 185);
        b.combo(hk, 300, kRewriteAction);
        b.next(40);
        b.button(i18n::Text(L"Restore defaults", L"恢复默认"), kX, 120, kHkRestoreDefaults, 30);
        b.button(i18n::Text(L"Verify shortcuts", L"验证快捷键"), kX + 130, 120, kHkVerify, 30);
        b.next(40);
        b.hint(i18n::Text(L"Changes apply immediately. Keep at least one shortcut; configured shortcuts must be different. Press the read-aloud shortcut again to stop.", L"更改立即生效。请至少保留一个快捷键，各快捷键不能重复。再次按下朗读快捷键可停止。"),
               kHkNote);
        // 快捷键注册结果（冲突 / 被占用 / 就绪）内联显示，不再弹对话框
        b.hint(shortcutStatusText().c_str(), kHkStatus, kX, L"1\n2\n3\n4\n5");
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
    fillShortcutActionCombo(ctrl(kReadAction), s.readShortcutAction);
    fillShortcutActionCombo(ctrl(kRewriteAction), s.rewriteShortcutAction);
}

/// 「划词」页：选中文本时的触发方式
void buildSelectionPage(const Settings& s) {
    using namespace layout;
    {
        PageBuilder b{g.pages[kPageSelection]};
        b.header(i18n::Text(L"Trigger", L"触发方式"));
        b.label(i18n::Text(L"On text selection:", L"选中文本时："), kTriggerLabel);
        b.combo(kField, 230, kTrigger);
        b.next();
        b.hint(i18n::Text(L"Floating icon: click the icon next to the selection to translate. Auto-translate: translates as soon as you select text. Shortcuts work in every mode.",
                          L"悬浮图标：选中后点旁边的图标翻译。自动翻译：选中即翻译。任何方式下快捷键都可用。"),
               kTriggerHint, kField);
    }
    {
        HWND trig = ctrl(kTrigger);
        const wchar_t* items[] = {i18n::Text(L"Off (shortcut only)", L"关闭（仅快捷键）"), i18n::Text(L"Show floating icon", L"显示悬浮图标"), i18n::Text(L"Auto-translate", L"自动翻译")};
        for (auto* it : items) SendMessageW(trig, CB_ADDSTRING, 0, (LPARAM)it);
        SendMessageW(trig, CB_SETCURSEL, (int)s.selectionTrigger, 0);
    }
}

/// 「朗读」页：语速、开头留白、音色、翻译后自动朗读
void buildSpeechPage(const Settings& s) {
    using namespace layout;
    {
        PageBuilder b{g.pages[kPageSpeech]};
        b.header(i18n::Text(L"Voice", L"语音"));
        b.label(i18n::Text(L"Speed:", L"语速："), kSpeechRateLabel);
        b.combo(kField, 120, kSpeechRate);
        // 朗读前静音：蓝牙耳机唤醒会吞掉开头（单词前半截读不出来）
        b.label(i18n::Text(L"Lead-in silence:", L"开头留白："), kLeadSilenceLabel, kField + 140, 100);
        b.combo(kField + 240, 130, kLeadSilence);
        b.next();
        b.label(i18n::Text(L"Native voice:", L"母语音色："), kNativeVoiceLabel);
        b.combo(kField, 290, kNativeVoice, CBS_DROPDOWNLIST | WS_VSCROLL, 240);
        b.button(i18n::Text(L"Preview", L"试听"), kField + 300, 70, kNativeVoicePreview);
        b.next();
        b.label(i18n::Text(L"Foreign voice:", L"外语音色："), kForeignVoiceLabel);
        b.combo(kField, 290, kForeignVoice, CBS_DROPDOWNLIST | WS_VSCROLL, 240);
        b.button(i18n::Text(L"Preview", L"试听"), kField + 300, 70, kForeignVoicePreview);
        b.next();
        b.check(i18n::Text(L"Read the translation aloud when it finishes", L"翻译完成后自动朗读"), kAutoSpeak, kX, kW);
        b.next();
        b.hint(i18n::Text(L"Uses Windows voices offline — text never leaves this PC. Add voices in Windows Settings → Time & language → Speech.", L"使用 Windows 离线语音，文本不会离开本机。可在 Windows 设置 → 时间和语言 → 语音中添加语音。"),
               kSpeechHint);
    }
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
    {
        HWND lead = ctrl(kLeadSilence);
        int selected = -1;
        for (size_t i = 0; i < std::size(speech::kLeadingSilenceChoices); ++i) {
            const int ms = speech::kLeadingSilenceChoices[i];
            wchar_t label[48];
            if (ms == 0) swprintf_s(label, L"%s", i18n::Text(L"Off", L"关闭"));
            else if (ms == speech::kDefaultLeadingSilenceMs)
                swprintf_s(label, i18n::Text(L"%d ms (default)", L"%d 毫秒（默认）"), ms);
            else swprintf_s(label, i18n::Text(L"%d ms", L"%d 毫秒"), ms);
            SendMessageW(lead, CB_ADDSTRING, 0, (LPARAM)label);
            if (ms == s.speechLeadingSilenceMs) selected = (int)i;
        }
        if (selected < 0) {  // settings.json 里手填的其他值：原样显示并保留
            wchar_t label[48];
            swprintf_s(label, i18n::Text(L"%d ms", L"%d 毫秒"), s.speechLeadingSilenceMs);
            selected = (int)SendMessageW(lead, CB_ADDSTRING, 0, (LPARAM)label);
        }
        SendMessageW(lead, CB_SETCURSEL, selected, 0);
    }
    fillVoiceCombos();  // 有缓存先用；打开窗口时已在后台重新枚举（用户可能刚装了新语音）
    CheckDlgButton(g.hwnd, kAutoSpeak, s.autoSpeakTranslation ? BST_CHECKED : BST_UNCHECKED);
}

/// 「弹窗」页：关闭方式、尺寸、改写替换前预览
void buildPopupPage(const Settings& s) {
    using namespace layout;
    {
        PageBuilder b{g.pages[kPagePopup]};
        b.header(i18n::Text(L"Window", L"窗口"));
        b.label(i18n::Text(L"Close popup:", L"关闭弹窗："), kPopupDismissLabel);
        b.combo(kField, 250, kPopupDismiss, CBS_DROPDOWNLIST, 120);
        b.next();
        b.hint(i18n::Text(L"Keep open: the next translation reuses the open popup.", L"常驻时，新的翻译会复用当前弹窗。"),
               kPopupDismissHint, kField);
        b.next(2);
        b.label(i18n::Text(L"Size:", L"尺寸："), kPopupSizeLabel);
        b.edit(kField, 60, kPopupMaxWidth, ES_NUMBER | ES_CENTER);
        b.add(make(L"STATIC", L"×", SS_CENTER, kField + 60, b.y + 4, 20, 18, kPopupTimes));
        b.edit(kField + 80, 60, kPopupMaxHeight, ES_NUMBER | ES_CENTER);
        b.label(i18n::Text(L"px", L"像素"), kPopupUnit, kField + 148, 40);
        b.next();
        b.hint(i18n::Text(L"Width is fixed; height grows with the text up to the limit, then scrolls. Leave empty for automatic: 1/3 of the screen wide, no height limit. Dragging the popup's edges updates these values.",
                          L"宽度固定；高度随内容增长，到上限后滚动。留空为自动：宽度取屏幕 1/3，高度不限。拖动弹窗边缘会同步更新这两个值。"),
               kPopupHint, kField);
        b.header(i18n::Text(L"Rewrite", L"改写"));
        b.check(i18n::Text(L"Preview before replacing (rewrite)", L"替换前预览（改写）"), kPreview, kX, kW);
        b.next();
    }
    for (const wchar_t* item : {i18n::Text(L"Click outside or press Esc", L"点击外部或按 Esc"),
                                i18n::Text(L"Only ✕ or Esc (keep open)", L"仅 ✕ 或 Esc（常驻）")})
        SendMessageW(ctrl(kPopupDismiss), CB_ADDSTRING, 0, (LPARAM)item);
    SendMessageW(ctrl(kPopupDismiss), CB_SETCURSEL, s.popupDismiss == PopupDismiss::Manual ? 1 : 0, 0);
    SendMessageW(ctrl(kPopupMaxWidth), EM_SETCUEBANNER, TRUE, (LPARAM)i18n::Text(L"Auto", L"自动"));
    SendMessageW(ctrl(kPopupMaxHeight), EM_SETCUEBANNER, TRUE, (LPARAM)i18n::Text(L"No limit", L"不限"));
    showPopupSize(s);
    CheckDlgButton(g.hwnd, kPreview, s.rewritePreview ? BST_CHECKED : BST_UNCHECKED);
}

/// 「排除应用」页：控件布局 + 按设置填值
void buildSkipAppsPage(const Settings& s) {
    using namespace layout;
    {
        PageBuilder b{g.pages[kPageSkipApps]};
        b.hint(i18n::Text(L"TypeTide stays inactive in these apps (executable name, e.g. notepad.exe or code.exe).", L"TypeTide 在这些应用中不生效（可执行文件名，例如 notepad.exe 或 code.exe）。"),
               kSkipHint);
        b.edit(kX, 280, kSkipEdit);
        b.button(i18n::Text(L"Add", L"添加"), kX + 290, 70, kSkipAdd);
        b.next();
        b.add(make(L"LISTBOX", L"", WS_TABSTOP | WS_BORDER | WS_VSCROLL | LBS_NOTIFY, kX, b.y, 360, 240, kSkipList));
        b.button(i18n::Text(L"Remove", L"移除"), kX + 370, 80, kSkipRemove);
    }
    for (auto& app : s.skipApps)
        SendMessageW(ctrl(kSkipList), LB_ADDSTRING, 0, (LPARAM)app.c_str());
}

/// 「诊断」页：控件布局 + 按设置填值
void buildDiagnosticsPage() {
    using namespace layout;
    {
        PageBuilder b{g.pages[kPageDiagnostics]};
        b.hint(i18n::Text(L"Stored only on this PC. Never includes selected text, translations, clipboard contents, app names, URLs, or credentials.", L"仅保存在本机，不包含选中文本、译文、剪贴板内容、应用名称、网址或凭据。"),
               kDiagPrivacy);
        b.label(i18n::Text(L"Report file:", L"报告文件："), -1);
        b.add(makeLabel(diagnostics::Path().c_str(), kField, b.y + 4, kW - 150, kDiagPath));
        b.next(40);
        b.button(i18n::Text(L"Export report…", L"导出报告…"), kX, 130, kDiagExport, 30);
        b.button(i18n::Text(L"Clear diagnostics", L"清除诊断数据"), kX + 142, 130, kDiagClear, 30);
    }
}

/// 「关于」页：控件布局 + 按设置填值
void buildAboutPage() {
    using namespace layout;
    {
        PageBuilder b{g.pages[kPageAbout]};
        b.add(makeLabel(L"TypeTide " TYPETIDE_VERSION_STRING L" (build " TYPETIDE_BUILD_STRING L")", kX, b.y, 300, kAboutTitle, true));
        b.next(28);
        b.hint(i18n::Text(L"System-wide AI translation & inline rewrite for Windows.\nPrivate local models or secure OpenAI-compatible cloud APIs.", L"Windows 全局 AI 翻译与原位改写。\n支持私密本地模型和兼容 OpenAI 的安全云端 API。"),
               kAboutDesc);
        b.next(6);
        b.add(make(L"SysLink",
                   i18n::Text(L"<a href=\"https://github.com/everettjf/typetide\">GitHub</a>   ·   <a href=\"https://atomsprout.com/typetide/\">Website</a>   ·   <a href=\"https://discord.gg/eGzEaP6TzR\">Discord</a>",
                              L"<a href=\"https://github.com/everettjf/typetide\">GitHub</a>   ·   <a href=\"https://atomsprout.com/typetide/\">官方网站</a>   ·   <a href=\"https://discord.gg/eGzEaP6TzR\">Discord</a>"),
                   WS_TABSTOP, kX, b.y, kW, 22, kAboutLinks));
    }
}

/// 建全部页面：页标题 + 各页控件（调用顺序与导航顺序一致）
void buildPages() {
    using namespace layout;
    const Settings& s = Settings::shared();
    g.pages.assign(kPageCount, {});
    g.hintIds.clear();
    for (int page = 0; page < kPageCount; ++page) {
        HWND title = makeLabel(pageName(page), kX, 26, kW, kPageTitle0 + page);
        SendMessageW(title, WM_SETFONT, (WPARAM)g.fontTitle, TRUE);
        SetWindowPos(title, nullptr, px(kX), px(26), px(kW), px(36), SWP_NOZORDER);
        g.pages[page].push_back(title);
    }

    buildGeneralPage(s);
    buildTranslationPage(s);
    buildExplainPage(s);
    buildSpeechPage(s);
    buildSelectionPage(s);
    buildPopupPage(s);
    buildLanguagePage(s);
    buildShortcutsPage(s);
    buildSkipAppsPage(s);
    buildDiagnosticsPage();
    buildAboutPage();
}

/// 当前页内容底边（未滚动时的客户区坐标）
int pageContentBottom() {
    int bottom = 0;
    if (g.currentPage < 0 || g.currentPage >= (int)g.pages.size()) return 0;
    for (HWND c : g.pages[g.currentPage]) {
        if (!(GetWindowLongW(c, GWL_STYLE) & WS_VISIBLE)) continue;  // 隐藏的那组控件不占位置
        RECT r{};
        GetWindowRect(c, &r);
        MapWindowPoints(nullptr, g.hwnd, reinterpret_cast<POINT*>(&r), 2);
        bottom = std::max(bottom, (int)r.bottom + g.scrollY);
    }
    return bottom + px(24);
}

/// 当前页内容高于窗口：可滚动（不显示滚动条）
bool pageScrollable() {
    if (!g.hwnd) return false;
    RECT client{};
    GetClientRect(g.hwnd, &client);
    return pageContentBottom() > client.bottom;
}

/// 当前页滚到 y（像素，自动夹在范围内）：移动本页控件。
/// 移动期间暂停重绘，之后整页一次性重绘（配合 WS_CLIPCHILDREN），避免滚动闪烁。
void scrollPageTo(int y) {
    RECT client{};
    GetClientRect(g.hwnd, &client);
    const int maxY = std::max(0, pageContentBottom() - (int)client.bottom);
    y = std::clamp(y, 0, maxY);
    const int delta = g.scrollY - y;
    if (delta == 0 || g.currentPage < 0 || g.currentPage >= (int)g.pages.size()) return;
    const auto& controls = g.pages[g.currentPage];
    const bool paused = pauseRedraw();
    HDWP batch = BeginDeferWindowPos((int)controls.size());
    for (HWND c : controls) {
        RECT r{};
        GetWindowRect(c, &r);
        MapWindowPoints(nullptr, g.hwnd, reinterpret_cast<POINT*>(&r), 2);
        if (batch)
            batch = DeferWindowPos(batch, c, nullptr, r.left, r.top + delta, 0, 0,
                                   SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW | SWP_NOCOPYBITS);
    }
    if (batch) EndDeferWindowPos(batch);
    g.scrollY = y;
    resumeRedraw(paused);
    RECT page{px(184), 0, client.right, client.bottom};
    RedrawWindow(g.hwnd, &page, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
}

/// 窗口尺寸或页面变化后把滚动位置夹回范围
void updateScrollRange() {
    if (!g.hwnd) return;
    scrollPageTo(g.scrollY);
}

/// 键盘焦点移到滚出视野的控件时，把它滚进来
void ensureVisible(HWND control) {
    if (!pageScrollable() || !control) return;
    RECT r{}, client{};
    GetWindowRect(control, &r);
    MapWindowPoints(nullptr, g.hwnd, reinterpret_cast<POINT*>(&r), 2);
    GetClientRect(g.hwnd, &client);
    if (r.top < px(12)) scrollPageTo(g.scrollY + r.top - px(12));
    else if (r.bottom > client.bottom - px(12)) scrollPageTo(g.scrollY + r.bottom - client.bottom + px(12));
}

void showPage(int index) {
    if (index != g.currentPage) scrollPageTo(0);  // 离开的页回到顶部
    g.currentPage = index;
    for (int p = 0; p < (int)g.pages.size(); ++p)
        for (HWND c : g.pages[p])
            ShowWindow(c, p == index ? SW_SHOW : SW_HIDE);
    applyHandoffVisibility();  // 解释页：链接 / 程序两组控件只显示一组
    updateScrollRange();
}

/// 页面控件随窗口伸展：贴右边的控件加宽 dx，排除应用列表加高 dy（fromWidth = 伸展前的客户区宽）
void stretchPageControls(int dx, int dy, int fromWidth) {
    for (const auto& page : g.pages) {
        for (HWND control : page) {
            RECT r{};
            GetWindowRect(control, &r);
            MapWindowPoints(nullptr, g.hwnd, reinterpret_cast<POINT*>(&r), 2);
            int controlWidth = r.right - r.left;
            int controlHeight = r.bottom - r.top;
            const int rightGap = fromWidth - r.right;
            const int id = GetDlgCtrlID(control);
            if (rightGap <= px(48) || (id >= kPageTitle0 && id <= kPageTitleLast))
                controlWidth = std::max(px(80), controlWidth + dx);
            if (id == kSkipList)
                controlHeight = std::max(px(120), controlHeight + dy);
            SetWindowPos(control, nullptr, r.left, r.top, controlWidth, controlHeight,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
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

    stretchPageControls(dx, dy, g.clientWidth);

    g.clientWidth = width;
    g.clientHeight = height;
    updateScrollRange();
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

/// 重建页面控件。顶层窗口保留：工作线程的回包都投递给它。
/// keepDrafts = 保留未保存的输入（界面语言切换）；false = 全部按 Settings 重填（隐藏期间设置在别处改过）
void rebuildPageControls(bool keepDrafts, int page) {
    g.loading = true;
    const bool paused = pauseRedraw();
    const int focusId = GetDlgCtrlID(GetFocus());
    const int skipSelection = (int)SendMessageW(ctrl(kSkipList), LB_GETCURSEL, 0, 0);
    const bool checkingUpdate = !IsWindowEnabled(ctrl(kCheckUpdate));
    const bool checkingBackend = !IsWindowEnabled(ctrl(kBackendTest));
    std::map<int, std::wstring> drafts;
    for (const auto& controls : g.pages) {
        for (HWND control : controls) {
            wchar_t cls[32]{};
            GetClassNameW(control, cls, (int)std::size(cls));
            const int id = GetDlgCtrlID(control);
            if (_wcsicmp(cls, L"EDIT") == 0 || id == kOllamaModel)
                drafts[id] = editText(control);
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
    g.scrollY = 0;  // 新建控件从顶部排起
    buildPages();
    // 新语言文字长短不同（说明文字按实测高度排版）：按基准尺寸重排后再随当前窗口伸展
    stretchPageControls(g.clientWidth - px(kBaseClientWidth), g.clientHeight - px(kBaseClientHeight), px(kBaseClientWidth));
    for (const auto& model : models)
        SendMessageW(ctrl(kOllamaModel), CB_ADDSTRING, 0, (LPARAM)model.c_str());
    if (keepDrafts)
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
    SendMessageW(ctrl(kTab), LB_RESETCONTENT, 0, 0);
    for (int i = 0; i < kPageCount; ++i) SendMessageW(ctrl(kTab), LB_ADDSTRING, 0, (LPARAM)pageName(i));
    SendMessageW(ctrl(kTab), LB_SETCURSEL, page, 0);
    SetWindowTextW(g.hwnd, i18n::Text(L"TypeTide Settings", L"TypeTide 设置"));
    showPage(page);
    applyTheme(g.hwnd);
    if (keepDrafts)
        if (HWND focus = ctrl(focusId); focus && IsWindowVisible(focus)) SetFocus(focus);
    g.loading = false;
    resumeRedraw(paused);
    RedrawWindow(g.hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    auto& popup = PopupWindow::shared();
    if (popup.isVisible()) popup.setMode(popup.mode());
}

void refreshInterfaceLanguage() {
    // Only rebuild page controls, retaining drafts, model choices, page and geometry.
    rebuildPageControls(/*keepDrafts=*/true, (int)SendMessageW(ctrl(kTab), LB_GETCURSEL, 0, 0));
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
                ULONGLONG lastProgressTick = 0;
                std::wstring lastProgressStatus;
                bool ok = builtin::Download(*cancel, [&](double fraction, const std::wstring& status) {
                    // Network reads can arrive thousands of times per second.
                    // Limit queued UI updates, but show each new phase immediately.
                    const ULONGLONG now = GetTickCount64();
                    if (status == lastProgressStatus && now - lastProgressTick < 200) return;
                    lastProgressTick = now;
                    lastProgressStatus = status;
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
    case kExplainSearch: {
        if (code != CBN_SELCHANGE) return;
        const LRESULT sel = SendMessageW(ctrl(kExplainSearch), CB_GETCURSEL, 0, 0);
        s.explainWebSearch = sel == 1 ? websearch::Provider::Tavily
                           : sel == 2 ? websearch::Provider::Bocha : websearch::Provider::Off;
        updateExplainControls();
        break;
    }
    case kHandoffClaudeDesktop:
        s.handoffClaudeDesktop = IsDlgButtonChecked(g.hwnd, kHandoffClaudeDesktop) == BST_CHECKED;
        break;
    case kHandoffChatGpt:
        s.handoffChatGpt = IsDlgButtonChecked(g.hwnd, kHandoffChatGpt) == BST_CHECKED;
        updateHandoffControls();
        break;
    case kHandoffSlot: {
        if (code != CBN_SELCHANGE) return;
        const LRESULT sel = SendMessageW(ctrl(kHandoffSlot), CB_GETCURSEL, 0, 0);
        auto& apps = s.handoffApps;
        if (sel < 0) return;
        if (sel >= (LRESULT)apps.size()) {  // ＋ 新建目标…
            if (apps.size() >= kMaxHandoffApps) return;
            apps.push_back({});
            g.handoffSlot = (int)apps.size() - 1;
            loadHandoffEditor();
            SetFocus(ctrl(kHandoffName));
            break;
        }
        g.handoffSlot = (int)sel;
        loadHandoffEditor();
        return;
    }
    case kHandoffSlotDelete: {
        const HandoffApp* app = editedHandoffApp();
        if (!app) return;
        if (!app->name.empty() || !app->path.empty() || !app->address.empty() || !app->promptParam.empty() ||
            !app->workspaceParam.empty() || !app->workspace.empty() || !app->extraParams.empty()) {
            const std::wstring question = std::wstring(i18n::Text(L"Delete the target \"", L"删除目标「")) +
                                          handoffTargetTitle(*app) + i18n::Text(L"\"?", L"」？");
            if (MessageBoxW(g.hwnd, question.c_str(), L"TypeTide", MB_OKCANCEL | MB_ICONQUESTION) != IDOK) return;
        }
        s.handoffApps.erase(s.handoffApps.begin() + g.handoffSlot);
        loadHandoffEditor();  // 编号夹回范围；删光后显示说明
        break;
    }
    case kHandoffName: {
        if (code == EN_CHANGE) {
            updateHandoffPreview();
            return;
        }
        HandoffApp* app = editedHandoffApp();
        if (code != EN_KILLFOCUS || !app) return;
        const std::wstring name = trimmedEdit(kHandoffName).substr(0, 40);
        if (name == app->name) return;
        app->name = name;
        refreshHandoffSlotTitle();
        break;
    }
    case kHandoffKind: {
        HandoffApp* app = editedHandoffApp();
        if (code != CBN_SELCHANGE || !app) return;
        app->kind = SendMessageW(ctrl(kHandoffKind), CB_GETCURSEL, 0, 0) == 1 ? HandoffKind::App : HandoffKind::Link;
        refreshHandoffLayout();
        updateHandoffPreview();
        break;
    }
    case kHandoffUrl:
    case kHandoffPromptName:
    case kHandoffWorkspaceName:
    case kHandoffWorkspaceDir:
        if (code == EN_CHANGE) {
            updateHandoffPreview();
            return;
        }
        if (code != EN_KILLFOCUS) return;
        commitHandoffLink();
        break;
    case kHandoffParamAdd:
        if (g.handoffParamRows >= kHandoffMaxRows) return;
        ++g.handoffParamRows;
        refreshHandoffLayout();
        SetFocus(ctrl(paramId(g.handoffParamRows - 1, kPartName)));
        return;  // 空行不写设置
    case kHandoffPromptForm: {
        HandoffApp* app = editedHandoffApp();
        if (code != CBN_SELCHANGE || !app) return;
        app->promptBrief = SendMessageW(ctrl(kHandoffPromptForm), CB_GETCURSEL, 0, 0) == 1;
        break;
    }
    case kHandoffPreset:
        if (!pickHandoffPreset()) return;
        break;
    case kHandoffProgram: {
        HandoffApp* app = editedHandoffApp();
        if (code != EN_KILLFOCUS || !app) return;
        std::wstring value = trimmedEdit(kHandoffProgram);
        if (value.size() >= 2 && value.front() == L'"' && value.back() == L'"') value = value.substr(1, value.size() - 2);
        app->path = value.substr(0, 1024);
        break;
    }
    case kHandoffProgramBrowse: {
        HandoffApp* app = editedHandoffApp();
        if (!app) return;
        const std::wstring path = pickProgram(app->path);
        if (path.empty()) return;
        app->path = path;
        if (app->name.empty()) {  // 没填名称：用文件名（去掉 .exe）
            std::wstring name = path.substr(path.find_last_of(L"\\/") + 1);
            if (name.size() > 4 && _wcsicmp(name.c_str() + name.size() - 4, L".exe") == 0) name.resize(name.size() - 4);
            app->name = name.substr(0, 40);
        }
        loadHandoffEditor();
        break;
    }
    case kHandoffAutoSend: {
        HandoffApp* app = editedHandoffApp();
        if (!app) return;
        app->autoSend = IsDlgButtonChecked(g.hwnd, kHandoffAutoSend) == BST_CHECKED;
        break;
    }
    case kHandoffClaudeCode:
        s.handoffClaudeCode = IsDlgButtonChecked(g.hwnd, kHandoffClaudeCode) == BST_CHECKED;
        updateHandoffControls();
        break;
    case kHandoffCodex:
        s.handoffCodex = IsDlgButtonChecked(g.hwnd, kHandoffCodex) == BST_CHECKED;
        updateHandoffControls();
        break;
    case kHandoffClaudeCodePath:
    case kHandoffCodexPath:
    case kHandoffWorkDir:
    case kHandoffChatGptDir:
    case kHandoffClaudeCodeDir:
    case kHandoffCodexDir: {
        if (code != EN_KILLFOCUS) return;
        handoffFolderField(s, id) = folderFromEdit(id);
        updateHandoffControls();
        updateHandoffPreview();  // 默认目录变了，链接目标的提示跟着变
        break;
    }
    case kHandoffWorkDirBrowse:
    case kHandoffChatGptDirBrowse:
    case kHandoffClaudeCodeDirBrowse:
    case kHandoffCodexDirBrowse: {
        const std::wstring folder = pickFolder();
        if (folder.empty()) return;
        const int edit = id - 1;  // 每组的浏览按钮紧跟输入框
        handoffFolderField(s, edit) = folder;
        SetWindowTextW(ctrl(edit), folder.c_str());
        updateHandoffControls();
        updateHandoffPreview();
        break;
    }
    case kHandoffWorkspaceBrowse: {
        HandoffApp* app = editedHandoffApp();
        if (!app) return;
        const std::wstring folder = pickFolder();
        if (folder.empty()) return;
        SetWindowTextW(ctrl(kHandoffWorkspaceDir), folder.c_str());
        commitHandoffLink();
        updateHandoffPreview();
        break;
    }
    case kExplainSearchKey: {
        if (code != EN_KILLFOCUS) return;
        const std::string key = util::Trim(util::Narrow(editText(ctrl(kExplainSearchKey))));
        if (s.explainWebSearch == websearch::Provider::Tavily) s.tavilyApiKey = key;
        else if (s.explainWebSearch == websearch::Provider::Bocha) s.bochaApiKey = key;
        else return;
        break;
    }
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
        s.readShortcut = kDefaultReadShortcut;
        s.rewriteShortcut = kDefaultRewriteShortcut;
        s.speakShortcut = kDefaultSpeakShortcut;
        s.explainShortcut = kDefaultExplainShortcut;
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
        SettingsWindow::refreshShortcutStatus();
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
        s.readStyle = comboStyle(ctrl(kReadStyle), /*read=*/true);
        break;
    case kRewriteStyle:
        if (code != CBN_SELCHANGE) return;
        s.rewriteStyle = comboStyle(ctrl(kRewriteStyle), /*read=*/false);
        break;
    case kSpeechRate: {
        if (code != CBN_SELCHANGE) return;
        const int idx = (int)SendMessageW(ctrl(kSpeechRate), CB_GETCURSEL, 0, 0);
        if (idx < 0 || idx >= (int)std::size(speech::kRates)) return;
        s.speechRate = speech::kRates[idx];
        break;
    }
    case kLeadSilence: {
        if (code != CBN_SELCHANGE) return;
        const int idx = (int)SendMessageW(ctrl(kLeadSilence), CB_GETCURSEL, 0, 0);
        if (idx < 0 || idx >= (int)std::size(speech::kLeadingSilenceChoices)) return;  // 自定义值不变
        s.speechLeadingSilenceMs = speech::kLeadingSilenceChoices[idx];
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
        if (isHandoffParamId(id)) {  // 自定义目标的参数行
            if (!handleHandoffParamRow(id, code)) return;
            break;
        }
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
        if (HIWORD(wp) == EN_SETFOCUS || HIWORD(wp) == CBN_SETFOCUS) ensureVisible((HWND)lp);
        onCommand(LOWORD(wp), HIWORD(wp));
        return 0;
    case WM_MOUSEWHEEL:
        if (pageScrollable()) {
            scrollPageTo(g.scrollY - GET_WHEEL_DELTA_WPARAM(wp) * px(60) / WHEEL_DELTA);
            return 0;
        }
        break;
    case kMsgRefreshLanguage:
        refreshInterfaceLanguage();
        return 0;
    case kMsgVoices: {
        auto* voices = reinterpret_cast<std::vector<speech::Voice>*>(lp);
        g.voicesPending = false;
        speech::Service::shared().setVoices(std::move(*voices));
        delete voices;
        fillVoiceCombos();  // CB_SETCURSEL 不发 CBN_SELCHANGE，不会触发保存
        return 0;
    }
    case kMsgHandoffDetection: {
        auto* detected = reinterpret_cast<HandoffDetection*>(lp);
        g.handoffDetection = std::move(*detected);
        delete detected;
        updateHandoffControls();
        return 0;
    }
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
            // WM_SETTEXT repaints a STATIC even when the text is unchanged.
            // Keep the label stable between visible percentage changes.
            if (editText(ctrl(kBuiltInStatus)) != status)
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
        if ((hdr->idFrom == kAboutLinks || hdr->idFrom == kExplainSearchGetKey) && (hdr->code == NM_CLICK || hdr->code == NM_RETURN)) {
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
        wchar_t first[2]{};
        GetWindowTextW((HWND)lp, first, 2);
        SetTextColor((HDC)wp, (isHint(id) && first[0] != L'\x26A0') || isDimmedLabel(id) ? secondaryColor() : textColor());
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
        // 隐藏而不销毁：控件、字体都留着，再次打开几乎瞬开（见 reopenHidden）
        if (HWND focus = GetFocus(); focus && IsChild(hwnd, focus)) SetFocus(hwnd);  // 输入框先失焦，按原规则落盘
        if (g.modelDownloadCancel) {  // 与原来关闭（销毁）时一样：取消正在进行的模型下载
            g.modelDownloadCancel->store(true);
            g.modelDownloadCancel.reset();
            updateBuiltInStatus();
        }
        ShowWindow(hwnd, SW_HIDE);
        g.hiddenRevision = Settings::revision();
        return 0;
    case WM_DESTROY:
        if (g.modelDownloadCancel) {
            g.modelDownloadCancel->store(true);
            g.modelDownloadCancel.reset();
        }
        if (g.font) { DeleteObject(g.font); g.font = nullptr; }
        if (g.fontBold) { DeleteObject(g.fontBold); g.fontBold = nullptr; }
        if (g.fontTitle) { DeleteObject(g.fontTitle); g.fontTitle = nullptr; }
        if (g.fontSmall) { DeleteObject(g.fontSmall); g.fontSmall = nullptr; }
        if (g.tabImages) { ImageList_Destroy(g.tabImages); g.tabImages = nullptr; }
        g.hwnd = nullptr;
        g.pages.clear();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/// 再次打开隐藏着的设置窗口：控件都在，只刷新可能变了的信息；慢的都走后台
void reopenHidden() {
    if (Settings::revision() != g.hiddenRevision) {
        rebuildPageControls(/*keepDrafts=*/false, 0);
    } else {
        g.loading = true;
        scrollPageTo(0);  // 与新开窗口一样回到首页顶部
        SendMessageW(ctrl(kTab), LB_SETCURSEL, 0, 0);
        showPage(0);
        // 窗口外也能改：任务管理器的启动项、手动删掉的模型文件
        CheckDlgButton(g.hwnd, kLogin, launchatlogin::IsEnabled() ? BST_CHECKED : BST_UNCHECKED);
        updateBuiltInStatus();
        g.loading = false;
    }
    if (!g.voicesPending) enumerateVoicesAsync();  // 用户可能刚装了新语音
    detectHandoffTargetsAsync();
    fetchOllamaModelsAsync();
}

} // namespace

namespace SettingsWindow {

void refreshPopupSize() {
    if (g.hwnd) showPopupSize(Settings::shared());
}

void openExplainPage(HWND appWindow) {
    open(appWindow);
    if (!g.hwnd) return;
    SendMessageW(ctrl(kTab), LB_SETCURSEL, kPageExplain, 0);
    showPage(kPageExplain);
}

bool testNavigationIconColors(bool dark, UINT dpi) {
    const bool previousDark = g.dark;
    const bool previousHighContrast = g.highContrast;
    const UINT previousDpi = g.dpi;
    g.dark = dark;
    g.highContrast = false;
    g.dpi = dpi;
    const COLORREF expected = textColor();
    HIMAGELIST images = createTabImages(expected);
    const int size = px(16);
    g.dark = previousDark;
    g.highContrast = previousHighContrast;
    g.dpi = previousDpi;
    if (!images) return false;
    HDC dc = CreateCompatibleDC(nullptr);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* pixels = nullptr;
    HBITMAP bitmap = dc ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0) : nullptr;
    if (!dc || !bitmap) {
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
        ImageList_Destroy(images);
        return false;
    }
    HGDIOBJ old = SelectObject(dc, bitmap);
    bool ok = ImageList_GetImageCount(images) == kPageCount;
    // 普通 / 选中两种底色、深浅两套主题都画一遍：只测品红底分不清"透明"和"漏出色块"
    const COLORREF backgrounds[] = {RGB(0x19, 0x19, 0x1B), RGB(0x3A, 0x31, 0x59),
                                   RGB(0xF0, 0xEF, 0xF5), RGB(0xE4, 0xDF, 0xFF)};
    for (COLORREF backgroundColor : backgrounds) {
        HBRUSH background = CreateSolidBrush(backgroundColor);
        for (int i = 0; i < kPageCount && ok; ++i) {
            RECT rc{0, 0, size, size};
            FillRect(dc, &rc, background);
            ok = ImageList_Draw(images, i, dc, 0, 0, ILD_TRANSPARENT) != FALSE;
            int strokes = 0;
            for (int y = 0; y < size; ++y) {
                for (int x = 0; x < size; ++x) {
                    const COLORREF color = GetPixel(dc, x, y);
                    if (color == backgroundColor) continue;
                    ++strokes;
                    if (color != expected) ok = false;
                }
            }
            if (!strokes || GetPixel(dc, 0, 0) != backgroundColor) ok = false;
        }
        DeleteObject(background);
    }
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
    ImageList_Destroy(images);
    return ok;
}

void refreshShortcutStatus() {
    if (!g.hwnd || !ctrl(kHkStatus)) return;
    g.shortcutsReady = App::shared().shortcutsRegistered();
    const std::wstring status = shortcutStatusText();
    if (editText(ctrl(kHkStatus)) != status) SetWindowTextW(ctrl(kHkStatus), status.c_str());
}

void open(HWND appWindow, bool showShortcuts) {
    if (g.hwnd) {
        if (appWindow) g.appWindow = appWindow;
        if (!IsWindowVisible(g.hwnd)) {
            reopenHidden();
            showPainted(SW_SHOWNORMAL);
        } else {
            ShowWindow(g.hwnd, SW_SHOWNORMAL);  // 已显示（可能最小化）：还原即可
        }
        refreshShortcutStatus();
        if (showShortcuts) {
            SendMessageW(ctrl(kTab), LB_SETCURSEL, kPageShortcuts, 0);
            showPage(kPageShortcuts);
        }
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
        wc.hbrBackground = nullptr;  // 背景只由 WM_ERASEBKGND 按主题画，漏画处不露白
        RegisterClassW(&wc);
        return true;
    }();
    (void)registered;

    g.dpi = GetDpiForSystem();
    int w = px(kBaseClientWidth), h = px(kBaseClientHeight);
    RECT wr{0, 0, w, h};
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);

    g.hwnd = CreateWindowExW(0, kClassName, i18n::Text(L"TypeTide Settings", L"TypeTide 设置"),
                             WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,  // 先隐藏：控件建完、主题套好再显示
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
    LOGFONTW smallFont = ncm.lfMessageFont;
    smallFont.lfHeight = MulDiv(smallFont.lfHeight, 11, 12);
    g.fontSmall = CreateFontIndirectW(&smallFont);

    g.loading = true;
    g.clientWidth = w;
    g.clientHeight = h;

    // 慢的检测放到后台，与下面的建页并行；结果以窗口消息回来再填
    enumerateVoicesAsync();
    detectHandoffTargetsAsync();

    // Windows 11-style left navigation.
    HWND tab = CreateWindowExW(0, L"LISTBOX", L"",
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | LBS_NOTIFY |
                                   LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT,
                               0, px(14), px(184), h - px(28), g.hwnd,
                               (HMENU)kTab, GetModuleHandleW(nullptr), nullptr);
    SendMessageW(tab, WM_SETFONT, (WPARAM)g.font, TRUE);
    SendMessageW(tab, LB_SETITEMHEIGHT, 0, px(42));
    g.tabImages = createTabImages(textColor());
    for (int i = 0; i < kPageCount; ++i) SendMessageW(tab, LB_ADDSTRING, 0, (LPARAM)pageName(i));
    SendMessageW(tab, LB_SETCURSEL, 0, 0);

    buildPages();
    g.currentPage = 0;
    g.scrollY = 0;
    applyTheme(g.hwnd);
    const int initialPage = showShortcuts ? kPageShortcuts : 0;
    SendMessageW(ctrl(kTab), LB_SETCURSEL, initialPage, 0);
    showPage(initialPage);
    g.loading = false;
    refreshShortcutStatus();

    // 异步填充 Ollama 模型下拉框
    fetchOllamaModelsAsync();

    // 与原来 WS_VISIBLE + CW_USEDEFAULT 的显示方式一致（系统用 SW_SHOW）
    showPainted(SW_SHOW);
    SetForegroundWindow(g.hwnd);
}

} // namespace SettingsWindow
