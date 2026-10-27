#include "SettingsWindow.h"
#include "Settings.h"
#include "Localization.h"
#include "TestSupport.h"
#include "Util.h"
#include "Translator.h"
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
}
