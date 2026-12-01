#include "SettingsWindow.h"
#include "HandoffLaunch.h"
#include "Settings.h"
#include "Localization.h"
#include "TestSupport.h"
#include "Util.h"
#include "Translator.h"
#include <commctrl.h>
#include <dwmapi.h>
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

/// 解释页超出窗口高度：出现滚动条，转交分区（CLI 工作目录）滚到底后完整可见
void CheckExplainPageScroll(HWND window, const wchar_t* explainLabel, const wchar_t* workDirLabel) {
    using selftest::Check;
    HWND navigation = FindNavigation(window, explainLabel);
    Check(navigation != nullptr, "explain page navigation found");
    if (!navigation) return;
    const LRESULT page = SendMessageW(navigation, LB_FINDSTRINGEXACT, static_cast<WPARAM>(-1),
                                      reinterpret_cast<LPARAM>(explainLabel));
    SendMessageW(navigation, LB_SETCURSEL, page, 0);
    SendMessageW(window, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(navigation), LBN_SELCHANGE),
                 reinterpret_cast<LPARAM>(navigation));
    PumpSettingsMessages(window);

    HWND label = FindWindowExW(window, nullptr, L"STATIC", workDirLabel);
    HWND edit = label ? GetDlgItem(window, GetDlgCtrlID(label) + 1) : nullptr;
    Check(label && edit && IsWindowVisible(label) && IsWindowVisible(edit), "CLI folder row exists on the explain page");
    Check(FindWindowExW(window, nullptr, L"SCROLLBAR", nullptr) == nullptr, "settings pages show no scroll bar");
    if (!label || !edit) return;
    auto wheel = [&](int notches) {
        for (int i = 0; i < std::abs(notches); ++i)
            SendMessageW(window, WM_MOUSEWHEEL, MAKEWPARAM(0, notches < 0 ? -WHEEL_DELTA : WHEEL_DELTA), 0);
        PumpSettingsMessages(window);
    };

    auto inClient = [&](HWND control) {
        RECT r{}, client{};
        GetWindowRect(control, &r);
        MapWindowPoints(nullptr, window, reinterpret_cast<POINT*>(&r), 2);
        GetClientRect(window, &client);
        return r.top >= 0 && r.bottom <= client.bottom;
    };
    Check(!inClient(edit), "CLI folder row starts below the fold");
    wheel(-40);
    Check(inClient(label) && inClient(edit), "wheel scrolling brings the CLI folder row into view");
    wchar_t cue[256]{};
    SendMessageW(edit, EM_GETCUEBANNER, reinterpret_cast<WPARAM>(cue), (LPARAM)std::size(cue));
    Check(wcslen(cue) > 0, "CLI folder shows the default folder as a hint", util::Narrow(cue));
    wheel(40);
    Check(!inClient(edit), "scrolling back to the top restores the layout");
}

/// 导航顺序与各页内容：翻译风格在「翻译」、朗读 / 划词 / 弹窗各自一页（中文界面下检查）
void CheckPageLayout(HWND window) {
    using selftest::Check;
    HWND navigation = FindNavigation(window, L"朗读");
    Check(navigation != nullptr, "read-aloud page is in the navigation");
    if (!navigation) return;
    const wchar_t* order[] = {L"常规", L"翻译", L"解释", L"朗读", L"划词", L"弹窗",
                              L"语言", L"快捷键", L"排除应用", L"诊断", L"关于"};
    bool inOrder = SendMessageW(navigation, LB_GETCOUNT, 0, 0) == (LRESULT)std::size(order);
    for (int i = 0; inOrder && i < (int)std::size(order); ++i) {
        wchar_t text[64]{};
        SendMessageW(navigation, LB_GETTEXT, i, reinterpret_cast<LPARAM>(text));
        inOrder = std::wstring(text) == order[i];
    }
    Check(inOrder, "navigation order: General, Translation, Explain, Read aloud, Selection, Popup, …");

    // 选中某页后，该页的控件可见、其他页的控件隐藏
    auto shownOn = [&](const wchar_t* page, const wchar_t* cls, const wchar_t* text) {
        const LRESULT index = SendMessageW(navigation, LB_FINDSTRINGEXACT, static_cast<WPARAM>(-1),
                                           reinterpret_cast<LPARAM>(page));
        SendMessageW(navigation, LB_SETCURSEL, index, 0);
        SendMessageW(window, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(navigation), LBN_SELCHANGE),
                     reinterpret_cast<LPARAM>(navigation));
        HWND control = FindWindowExW(window, nullptr, cls, text);
        return control && (GetWindowLongPtrW(control, GWL_STYLE) & WS_VISIBLE) != 0;
    };
    Check(shownOn(L"翻译", L"STATIC", L"阅读翻译风格："), "translation style is on the Translation page");
    Check(shownOn(L"朗读", L"BUTTON", L"翻译完成后自动朗读") && shownOn(L"朗读", L"STATIC", L"语速："),
          "speech settings are on the Read aloud page");
    Check(shownOn(L"划词", L"STATIC", L"选中文本时："), "selection trigger is on the Selection page");
    Check(shownOn(L"弹窗", L"STATIC", L"关闭弹窗：") && shownOn(L"弹窗", L"BUTTON", L"替换前预览（改写）"),
          "popup close mode, size and rewrite preview are on the Popup page");
    Check(!shownOn(L"弹窗", L"BUTTON", L"翻译完成后自动朗读") && !shownOn(L"划词", L"STATIC", L"阅读翻译风格："),
          "moved controls are hidden on their old pages");
}

/// 关闭只隐藏：再次打开复用同一窗口、回到首页；隐藏期间别处保存的设置在重新打开时显示出来
void CheckHideOnClose(HWND window) {
    using selftest::Check;
    HWND navigation = nullptr;
    while ((navigation = FindWindowExW(window, navigation, L"LISTBOX", nullptr)))
        if (GetWindowLongPtrW(navigation, GWL_STYLE) & LBS_OWNERDRAWFIXED) break;
    Check(navigation != nullptr, "navigation list found for close / reopen");
    if (!navigation) return;
    SendMessageW(navigation, LB_SETCURSEL, 2, 0);
    SendMessageW(window, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(navigation), LBN_SELCHANGE),
                 reinterpret_cast<LPARAM>(navigation));

    SendMessageW(window, WM_CLOSE, 0, 0);
    Check(IsWindow(window) && !IsWindowVisible(window), "closing settings hides the window instead of destroying it");
    // 隐藏时滚动、重建控件都不能把窗口标成可见（WM_SETREDRAW TRUE 会加回 WS_VISIBLE）
    SendMessageW(window, WM_MOUSEWHEEL, MAKEWPARAM(0, -WHEEL_DELTA * 3), 0);
    Check(!IsWindowVisible(window), "scrolling a hidden settings page keeps the window hidden");
    SendMessageW(window, WM_APP + 104, 0, 0);  // kMsgRefreshLanguage：重建全部页面控件
    Check(!IsWindowVisible(window), "rebuilding controls of a hidden settings window keeps it hidden");
    SettingsWindow::open(nullptr);
    PumpSettingsMessages(window);
    Check(OwnSettingsWindow() == window && IsWindowVisible(window), "reopening reuses the hidden settings window");
    BOOL cloaked = TRUE;
    DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    Check(!cloaked, "reopened settings window is not left cloaked");
    Check(SendMessageW(navigation, LB_GETCURSEL, 0, 0) == 0, "reopened settings starts on the first page");

    // 隐藏期间在别处改设置并保存（如托盘的启用开关）：重新打开后控件跟着变
    SendMessageW(window, WM_CLOSE, 0, 0);
    Settings& settings = Settings::shared();
    settings.enabled = !settings.enabled;
    Check(settings.save(), "setting saved while settings window is hidden");
    SettingsWindow::open(nullptr);
    PumpSettingsMessages(window);
    HWND enable = FindWindowExW(window, nullptr, L"BUTTON", i18n::Text(L"Enable TypeTide", L"启用 TypeTide"));
    Check(enable && (SendMessageW(enable, BM_GETCHECK, 0, 0) == BST_CHECKED) == settings.enabled,
          "a setting saved elsewhere while hidden shows up on reopen");
}

/// 解释页自定义转交目标：方式切换显示对应控件，链接预览随输入实时校验
void CheckHandoffEditor(HWND window) {
    using selftest::Check;
    auto byLabel = [&](const wchar_t* text, int offset) -> HWND {
        HWND label = FindWindowExW(window, nullptr, L"STATIC", text);
        return label ? GetDlgItem(window, GetDlgCtrlID(label) + offset) : nullptr;
    };
    auto textOf = [](HWND h) {
        wchar_t buf[1024]{};
        GetWindowTextW(h, buf, (int)std::size(buf));
        return std::wstring(buf);
    };
    auto has = [&](HWND h, const wchar_t* part) { return textOf(h).find(part) != std::wstring::npos; };
    auto command = [&](HWND control, int code) {
        SendMessageW(window, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(control), code), reinterpret_cast<LPARAM>(control));
        PumpSettingsMessages(window);
    };
    auto pick = [&](HWND combo, int index) {
        SendMessageW(combo, CB_SETCURSEL, index, 0);
        command(combo, CBN_SELCHANGE);
    };
    HWND slot = byLabel(L"目标：", 1);
    HWND remove = byLabel(L"目标：", 2);
    HWND name = byLabel(L"名称：", 1);
    HWND kind = byLabel(L"方式：", 1);
    HWND url = byLabel(L"链接地址：", 1);
    HWND promptName = byLabel(L"转交提示词：", 1);
    HWND promptForm = byLabel(L"转交提示词：", 3);
    HWND workspaceName = byLabel(L"工作空间：", 1);
    HWND workspaceDir = byLabel(L"工作空间：", 2);
    HWND rows = byLabel(L"其他参数：", 0);  // 之后每行 4 个：参数名、=、值、✕；4 行后是「添加参数」和预览
    HWND program = byLabel(L"程序：", 1);
    Check(slot && remove && name && kind && url && promptName && promptForm && workspaceName && workspaceDir && rows &&
              program,
          "hand-off target editor controls exist");
    if (!slot || !remove || !name || !kind || !url || !promptName || !promptForm || !workspaceName || !workspaceDir ||
        !rows || !program)
        return;
    auto row = [&](int r, int part) { return GetDlgItem(window, GetDlgCtrlID(rows) + 1 + r * 4 + part); };
    HWND add = GetDlgItem(window, GetDlgCtrlID(rows) + 17);
    HWND preview = GetDlgItem(window, GetDlgCtrlID(rows) + 18);
    auto& apps = Settings::shared().handoffApps;

    {
        RECT client{}, frame{};
        GetClientRect(name, &client);
        GetWindowRect(name, &frame);
        Check(client.bottom < (frame.bottom - frame.top) - 6, "single-line edits inset their text vertically (centered)");
    }

    Check(apps.empty() && !IsWindowVisible(name) && !IsWindowVisible(url) && !IsWindowEnabled(remove) &&
              SendMessageW(slot, CB_GETCOUNT, 0, 0) == 1,
          "no custom targets: a hint and only the new-target entry");
    pick(slot, 0);
    Check(apps.size() == 1 && IsWindowVisible(url) && IsWindowVisible(promptName) && IsWindowVisible(workspaceDir) &&
              !IsWindowVisible(program) && !IsWindowVisible(row(0, 0)) && IsWindowVisible(add) &&
              SendMessageW(slot, CB_GETCOUNT, 0, 0) == 2,
          "new target: a link with prompt and workspace rows, no extra parameters");
    {
        RECT addRect{}, labelRect{};
        GetWindowRect(add, &addRect);
        GetWindowRect(rows, &labelRect);
        Check(std::abs(addRect.top - labelRect.top) < 10, "with no extra parameters, Add sits on the Other parameters row");
    }
    Check(textOf(preview).rfind(L"从「预设", 0) == 0, "empty link address shows how to start", util::Narrow(textOf(preview)));
    SetWindowTextW(name, L"Web");
    command(name, EN_KILLFOCUS);
    wchar_t item[64]{};
    SendMessageW(slot, CB_GETLBTEXT, 0, reinterpret_cast<LPARAM>(item));
    Check(apps[0].name == L"Web" && std::wstring(item) == L"Web", "renaming updates the target list");

    SetWindowTextW(url, L"https://chatgpt.com/");
    Check(textOf(preview).rfind(L"⚠", 0) == 0 && has(preview, L"转交提示词"), "the prompt parameter name is required",
          util::Narrow(textOf(preview)));
    SetWindowTextW(promptName, L"q");
    Check(has(preview, L"预览：https://chatgpt.com/?q=‹转交内容›") && !has(preview, L"⚠"),
          "link preview shows the prompt parameter", util::Narrow(textOf(preview)));
    SetWindowTextW(url, L"file:///C:/x");
    Check(textOf(preview).rfind(L"⚠", 0) == 0, "blocked link scheme is flagged while typing", util::Narrow(textOf(preview)));
    SetWindowTextW(url, L"https://chatgpt.com/");
    command(url, EN_KILLFOCUS);
    command(promptName, EN_KILLFOCUS);
    Check(apps[0].address == L"https://chatgpt.com/" && apps[0].promptParam == L"q", "address and prompt name are saved");

    command(add, BN_CLICKED);
    RECT addRect{}, rowRect{};
    GetWindowRect(add, &addRect);
    GetWindowRect(row(0, 0), &rowRect);
    Check(IsWindowVisible(row(0, 0)) && !IsWindowVisible(row(1, 0)) && addRect.top >= rowRect.bottom &&
              addRect.top - rowRect.bottom < 20,
          "add parameter shows one row and the controls below follow it");
    SetWindowTextW(row(0, 0), L"mode");
    SetWindowTextW(row(0, 2), L"{folder}");
    Check(textOf(preview).rfind(L"⚠", 0) == 0, "an unknown {variable} in a value is flagged", util::Narrow(textOf(preview)));
    SetWindowTextW(row(0, 2), L"codex");
    command(row(0, 2), EN_KILLFOCUS);
    Check(has(preview, L"?q=‹转交内容›&mode=codex") && apps[0].extraParams.size() == 1 &&
              apps[0].extraParams[0].value == L"codex",
          "extra parameters are sent as typed and saved", util::Narrow(textOf(preview)));

    // 工作空间：参数名 + 目录；目录不存在、没填参数名时提示
    SetWindowTextW(workspaceName, L"path");
    Check(has(preview, L"&path=") && !has(preview, L"⚠"), "a workspace parameter sends the folder",
          util::Narrow(textOf(preview)));
    SetWindowTextW(workspaceDir, L"typetide-selftest-relative");
    Check(has(preview, L"⚠ 工作空间目录无法创建"), "a workspace folder that can't be created is flagged",
          util::Narrow(textOf(preview)));
    wchar_t temp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, temp);
    const std::wstring missingDir = std::wstring(temp) + L"typetide-selftest-missing-workspace";
    SetWindowTextW(workspaceDir, missingDir.c_str());
    Check(has(preview, L"工作空间目录不存在，转交时自动创建") && !has(preview, L"⚠"),
          "a missing workspace folder is created at hand-off", util::Narrow(textOf(preview)));
    Check(!handofflaunch::DirExists(missingDir), "the settings preview never creates the folder");
    command(workspaceDir, EN_KILLFOCUS);
    Check(apps[0].workspaceParam == L"path" && apps[0].workspace == missingDir,
          "workspace name and folder are saved");
    SetWindowTextW(workspaceName, L"");
    Check(has(preview, L"没有填写工作空间的参数名") && !has(preview, L"&path="),
          "a folder without a workspace parameter name is flagged", util::Narrow(textOf(preview)));
    SetWindowTextW(workspaceDir, L"");
    command(workspaceDir, EN_KILLFOCUS);
    {
        wchar_t cue[512]{};
        SendMessageW(workspaceDir, EM_GETCUEBANNER, reinterpret_cast<WPARAM>(cue), (LPARAM)std::size(cue));
        Check(std::wstring(cue) == L"留空 = 默认工作目录", "the workspace folder hint points to the default folder",
              util::Narrow(cue));
    }

    command(row(0, 3), BN_CLICKED);
    Check(!IsWindowVisible(row(0, 0)) && apps[0].extraParams.empty(), "the last extra parameter can be removed");

    pick(kind, 1);
    Check(IsWindowVisible(program) && !IsWindowVisible(url) && !IsWindowVisible(promptName) &&
              !IsWindowVisible(workspaceDir) && apps[0].kind == HandoffKind::App,
          "switching to program shows the program fields");
    pick(kind, 0);
    Check(IsWindowVisible(url) && IsWindowVisible(promptName) && !IsWindowVisible(program) &&
              apps[0].kind == HandoffKind::Link,
          "switching back to link shows the link fields");

    // 内置目标的目录行：提示留空时用哪个目录，目标没勾选时置灰
    HWND chatDir = byLabel(L"目录：", 1);
    HWND chatCheck = FindWindowExW(window, nullptr, L"BUTTON", L"ChatGPT");
    Check(chatDir && chatCheck, "built-in targets have folder rows");
    if (chatDir && chatCheck) {
        wchar_t cue[512]{};
        SendMessageW(chatDir, EM_GETCUEBANNER, reinterpret_cast<WPARAM>(cue), (LPARAM)std::size(cue));
        Check(std::wstring(cue).rfind(L"留空 = 默认：", 0) == 0, "built-in folder hint names the default folder",
              util::Narrow(cue));
        const bool was = Settings::shared().handoffChatGpt;
        SendMessageW(chatCheck, BM_SETCHECK, was ? BST_UNCHECKED : BST_CHECKED, 0);
        command(chatCheck, BN_CLICKED);
        Check(IsWindowEnabled(chatDir) == !was, "the folder row follows its target's check box");
        SendMessageW(chatCheck, BM_SETCHECK, was ? BST_CHECKED : BST_UNCHECKED, 0);
        command(chatCheck, BN_CLICKED);
    }

    pick(slot, 1);
    Check(apps.size() == 2 && SendMessageW(slot, CB_GETCURSEL, 0, 0) == 1 && textOf(name).empty() &&
              textOf(promptName).empty() && SendMessageW(slot, CB_GETCOUNT, 0, 0) == 3,
          "a second target can be added and is selected");
    command(remove, BN_CLICKED);  // 空目标直接删除，不询问
    Check(apps.size() == 1 && SendMessageW(slot, CB_GETCURSEL, 0, 0) == 0 && textOf(name) == L"Web" &&
              textOf(promptName) == L"q",
          "deleting a target selects the remaining one");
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
    CheckPageLayout(window);
    CheckExplainPageScroll(window, L"解释", L"默认工作目录：");
    CheckHandoffEditor(window);
    CheckHideOnClose(window);
}
