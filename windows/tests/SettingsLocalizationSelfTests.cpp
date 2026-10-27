#include "SettingsWindow.h"
#include "Settings.h"
#include "Localization.h"
#include "TestSupport.h"
#include "Util.h"
#include "Translator.h"
#include <cstdlib>
#include <string>

namespace {

std::wstring WindowText(HWND window) {
    const int length = GetWindowTextLengthW(window);
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    text.resize(GetWindowTextW(window, text.data(), length + 1));
    return text;
}

HWND OwnSettingsWindow() {
    HWND window = nullptr;
    while ((window = FindWindowExW(nullptr, window, L"TypeTideSettings", nullptr))) {
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        if (process == GetCurrentProcessId()) return window;
    }
    return nullptr;
}

// Dispatch deferred language refreshes and worker replies only for this window.
// The loop is bounded so a failing refresh cannot hang the self-test process.
void PumpSettingsMessages(HWND window) {
    MSG message{};
    for (int count = 0; count < 256 && PeekMessageW(&message, window, 0, 0, PM_REMOVE); ++count) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

HWND FindLanguageCombo(HWND window) {
    HWND combo = nullptr;
    while ((combo = FindWindowExW(window, combo, L"COMBOBOX", nullptr))) {
        if (SendMessageW(combo, CB_FINDSTRINGEXACT, static_cast<WPARAM>(-1),
                         reinterpret_cast<LPARAM>(L"简体中文")) != CB_ERR &&
            SendMessageW(combo, CB_FINDSTRINGEXACT, static_cast<WPARAM>(-1),
                         reinterpret_cast<LPARAM>(L"English")) != CB_ERR)
            return combo;
    }
    return nullptr;
}

bool SelectInterfaceLanguage(HWND window, const wchar_t* label) {
    const HWND combo = FindLanguageCombo(window);
    if (!combo) return false;
    const LRESULT index = SendMessageW(combo, CB_FINDSTRINGEXACT, static_cast<WPARAM>(-1),
                                      reinterpret_cast<LPARAM>(label));
    if (index == CB_ERR) return false;
    SendMessageW(combo, CB_SETCURSEL, index, 0);
    SendMessageW(window, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(combo), CBN_SELCHANGE),
                 reinterpret_cast<LPARAM>(combo));
    PumpSettingsMessages(window);
    return true;
}

HWND FindNavigation(HWND window, const wchar_t* label) {
    HWND list = nullptr;
    while ((list = FindWindowExW(window, list, L"LISTBOX", nullptr)))
        if (SendMessageW(list, LB_FINDSTRINGEXACT, static_cast<WPARAM>(-1),
                         reinterpret_cast<LPARAM>(label)) != LB_ERR)
            return list;
    return nullptr;
}

struct RestoreTestState {
    Settings settings = Settings::shared();
    i18n::Language language = i18n::activeLanguage.load();
    std::wstring environment;
    HWND window = nullptr;

    RestoreTestState() {
        const DWORD length = GetEnvironmentVariableW(L"TYPETIDE_DATA_DIR", nullptr, 0);
        if (length) {
            environment.resize(length);
            environment.resize(GetEnvironmentVariableW(L"TYPETIDE_DATA_DIR", environment.data(), length));
        }
    }

    ~RestoreTestState() {
        if (window && IsWindow(window)) {
            PumpSettingsMessages(window);
            SendMessageW(window, WM_CLOSE, 0, 0);
        }
        Settings::shared() = settings;
        i18n::activeLanguage.store(language);
        SetEnvironmentVariableW(L"TYPETIDE_DATA_DIR", environment.empty() ? nullptr : environment.c_str());
    }
};

int Luminance(DWORD bgra) {
    return (int)(((bgra >> 16) & 0xFF) * 3 + ((bgra >> 8) & 0xFF) * 6 + (bgra & 0xFF)) / 10;
}

// 让设置窗口把第一个导航项画进内存位图，确认图标与导航背景有足够对比度
// （暗色模式下图标曾是黑色，几乎看不见）。
void CheckNavigationIconContrast(HWND window) {
    using selftest::Check;
    HWND navigation = nullptr;
    while ((navigation = FindWindowExW(window, navigation, L"LISTBOX", nullptr)))
        if (GetWindowLongPtrW(navigation, GWL_STYLE) & LBS_OWNERDRAWFIXED) break;
    Check(navigation != nullptr, "navigation list found");
    if (!navigation) return;
    const int dpi = (int)GetDpiForWindow(window);
    const int width = MulDiv(200, dpi, 96), height = MulDiv(44, dpi, 96);
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB};
    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HDC dc = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    HGDIOBJ old = SelectObject(dc, bmp);
    DRAWITEMSTRUCT item{};
    item.CtlType = ODT_LISTBOX;
    item.CtlID = (UINT)GetDlgCtrlID(navigation);
    item.itemID = 0;
    item.itemAction = ODA_DRAWENTIRE;
    item.hwndItem = navigation;
    item.hDC = dc;
    item.rcItem = {0, 0, width, height};
    SendMessageW(window, WM_DRAWITEM, item.CtlID, reinterpret_cast<LPARAM>(&item));
    GdiFlush();
    const auto* px = static_cast<const DWORD*>(bits);
    const int background = Luminance(px[MulDiv(8, dpi, 96)]);
    int contrasting = 0;
    for (int y = MulDiv(13, dpi, 96); y < MulDiv(29, dpi, 96); ++y)
        for (int x = MulDiv(16, dpi, 96); x < MulDiv(32, dpi, 96); ++x)
            if (std::abs(Luminance(px[y * width + x]) - background) > 80) ++contrasting;
    Check(contrasting > 10, "navigation icon contrasts with its background", std::to_string(contrasting));
    SelectObject(dc, old);
    DeleteObject(bmp);
    DeleteDC(dc);
}

} // namespace

void RunSettingsLocalizationSelfTests() {
    using selftest::Check;
    printf("[settings interface localization]\n");
    RestoreTestState restore;
    const auto isolated = util::AppDataDir() + L"\\selftest-settings-localization";
    SetEnvironmentVariableW(L"TYPETIDE_DATA_DIR", isolated.c_str());
    auto& settings = Settings::shared();
    settings = Settings{};
    settings.enabled = false;
    settings.uiLanguage = "en";
    settings.nativeLanguage = Language::French;
    settings.foreignLanguage = Language::Spanish;
    // Opening settings enumerates Ollama models. An invalid URL fails locally,
    // before any network request, and BuiltIn prevents model preloading.
    settings.ollamaHost.clear();
    settings.backend = TranslationBackend::BuiltIn;
    Check(settings.save(), "isolated UI test settings saved");
    i18n::SetLanguage("en");

    SettingsWindow::open(nullptr);
    const HWND window = restore.window = OwnSettingsWindow();
    Check(window != nullptr, "settings UI opens in current process");
    if (!window) return;
    PumpSettingsMessages(window);
    Check(WindowText(window) == L"TypeTide Settings", "initial settings title is English");

    HWND navigation = FindNavigation(window, L"Excluded apps");
    Check(navigation != nullptr, "English navigation labels available");
    if (!navigation) return;
    const LRESULT excludedPage = SendMessageW(navigation, LB_FINDSTRINGEXACT,
                                              static_cast<WPARAM>(-1),
                                              reinterpret_cast<LPARAM>(L"Excluded apps"));
    SendMessageW(navigation, LB_SETCURSEL, excludedPage, 0);
    SendMessageW(window, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(navigation), LBN_SELCHANGE),
                 reinterpret_cast<LPARAM>(navigation));
    HWND pendingEdit = nullptr;
    while ((pendingEdit = FindWindowExW(window, pendingEdit, L"EDIT", nullptr)))
        // Self-tests may be launched with SW_HIDE; inspect the page's child
        // visibility rather than inheriting the hidden top-level state.
        if (GetWindowLongPtrW(pendingEdit, GWL_STYLE) & WS_VISIBLE) break;
    Check(pendingEdit != nullptr, "excluded-app pending edit is available");
    if (!pendingEdit) return;
    const int pendingEditId = GetDlgCtrlID(pendingEdit);
    const wchar_t* draft = L"pending-app-草稿.exe";
    SetWindowTextW(pendingEdit, draft);

    // Exercise the same owned-result message used by the async health check,
    // without sending text to a provider or depending on a network service.
    SendMessageW(window, WM_APP + 102, 0, reinterpret_cast<LPARAM>(
        new translator::HealthCheckResult{true, L"Connected and translated successfully.", 12, 34}));

    const struct { const wchar_t* label; const char* code; const wchar_t* title; const wchar_t* page; } cases[] = {
        {L"简体中文", "zh-CN", L"TypeTide 设置", L"排除应用"},
        {L"English", "en", L"TypeTide Settings", L"Excluded apps"},
    };
    for (const auto& test : cases) {
        Check(SelectInterfaceLanguage(window, test.label), "interface selector accepts native language label");
        Check(OwnSettingsWindow() == window, "language refresh preserves settings window");
        Check(WindowText(window) == test.title, "settings title follows selected interface language");
        const std::wstring status = std::wstring(i18n::Text(
            L"Connected and translated successfully.  First token 12 ms · Total 34 ms",
            L"连接成功，翻译测试通过。  首个词元 12 ms · 总耗时 34 ms"));
        Check(FindWindowExW(window, nullptr, L"STATIC", status.c_str()) != nullptr,
              "completed backend status follows UI language and preserves timings");
        navigation = FindNavigation(window, test.page);
        Check(navigation != nullptr, "navigation labels follow selected interface language");
        Check(navigation && SendMessageW(navigation, LB_GETCURSEL, 0, 0) == excludedPage,
              "language refresh preserves current settings page");
        pendingEdit = GetDlgItem(window, pendingEditId);
        Check(pendingEdit && WindowText(pendingEdit) == draft,
              "language refresh preserves unsaved edit text");
        Check(settings.skipApps.empty(), "pending excluded app is not silently committed");
        Settings loaded;
        loaded.load();
        Check(settings.uiLanguage == test.code && loaded.uiLanguage == test.code,
              "interface selection is saved immediately");
        Check(settings.nativeLanguage == Language::French && settings.foreignLanguage == Language::Spanish &&
              loaded.nativeLanguage == Language::French && loaded.foreignLanguage == Language::Spanish,
              "interface selection leaves translation language pair unchanged");
    }
    const wchar_t* providerError = L"Provider error: diagnostic-code-123";
    SendMessageW(window, WM_APP + 102, 0, reinterpret_cast<LPARAM>(
        new translator::HealthCheckResult{false, providerError, -1, 0}));
    Check(SelectInterfaceLanguage(window, L"简体中文"), "switch UI after backend failure");
    Check(FindWindowExW(window, nullptr, L"STATIC", providerError) != nullptr,
          "language switch preserves provider failure details");
    CheckNavigationIconContrast(window);
}
