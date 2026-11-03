#include "TrayIcon.h"
#include "Localization.h"
#include "Settings.h"
#include "resource.h"

namespace {
enum MenuId : UINT {
    kMenuUpdate = 1,
    kMenuToggle,
    kMenuReadHint,
    kMenuRewriteHint,
    kMenuSpeakHint,
    kMenuSettings,
    kMenuRestartElevated,
    kMenuQuit,
};

const wchar_t* actionName(ShortcutAction action) {
    switch (action) {
    case ShortcutAction::NativePopup: return i18n::Text(L"To native · popup", L"译为母语 · 弹窗");
    case ShortcutAction::ForeignPopup: return i18n::Text(L"To foreign · popup", L"译为外语 · 弹窗");
    case ShortcutAction::SmartReplace: return i18n::Text(L"Smart translate · replace", L"智能翻译 · 替换");
    case ShortcutAction::NativeReplace: return i18n::Text(L"To native · replace", L"译为母语 · 替换");
    case ShortcutAction::ForeignReplace: return i18n::Text(L"To foreign · replace", L"译为外语 · 替换");
    case ShortcutAction::SmartPopup:
    default: return i18n::Text(L"Smart translate · popup", L"智能翻译 · 弹窗");
    }
}
}

void TrayIcon::add(HWND owner, UINT callbackMessage) {
    nid_ = {};
    nid_.cbSize = sizeof(nid_);
    nid_.hWnd = owner;
    nid_.uID = 1;
    nid_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid_.uCallbackMessage = callbackMessage;
    nid_.hIcon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APPICON),
                                   IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                   GetSystemMetrics(SM_CYSMICON), 0);
    if (!nid_.hIcon) nid_.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy_s(nid_.szTip, elevated_ ? i18n::Text(L"TypeTide (administrator)", L"TypeTide（管理员）") : L"TypeTide");
    added_ = Shell_NotifyIconW(NIM_ADD, &nid_);
    nid_.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &nid_);
}

void TrayIcon::remove() {
    if (added_) {
        Shell_NotifyIconW(NIM_DELETE, &nid_);
        added_ = false;
    }
}

void TrayIcon::showMenu(HWND owner) {
    const Settings& s = Settings::shared();
    HMENU menu = CreatePopupMenu();

    if (updateAvailable_) {
        AppendMenuW(menu, MF_STRING, kMenuUpdate, i18n::Text(L"⬇ New update available", L"⬇ 有可用更新"));
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    }

    AppendMenuW(menu, MF_STRING | (s.enabled ? MF_CHECKED : 0), kMenuToggle,
                s.enabled ? i18n::Text(L"TypeTide is On", L"TypeTide 已启用")
                          : i18n::Text(L"TypeTide is Off", L"TypeTide 已停用"));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    std::wstring readHint = std::wstring(actionName(s.readShortcutAction)) + L":  " + s.readShortcut.displayString();
    std::wstring rewriteHint = std::wstring(actionName(s.rewriteShortcutAction)) + L":  " + s.rewriteShortcut.displayString();
    AppendMenuW(menu, MF_STRING | MF_GRAYED, kMenuReadHint, readHint.c_str());
    AppendMenuW(menu, MF_STRING | MF_GRAYED, kMenuRewriteHint, rewriteHint.c_str());
    std::wstring speakHint = i18n::Text(L"Read selection aloud:  ", L"朗读选中文字：  ") + s.speakShortcut.displayString();
    AppendMenuW(menu, MF_STRING | MF_GRAYED, kMenuSpeakHint, speakHint.c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    AppendMenuW(menu, MF_STRING, kMenuSettings, i18n::Text(L"Settings…", L"设置…"));
    if (!elevated_ && onRestartElevated)
        AppendMenuW(menu, MF_STRING, kMenuRestartElevated,
                    i18n::Text(L"Restart as Administrator", L"以管理员身份重启"));
    AppendMenuW(menu, MF_STRING, kMenuQuit, i18n::Text(L"Quit TypeTide", L"退出 TypeTide"));

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(owner);  // 官方要求：否则菜单点外部不消失
    UINT cmd = (UINT)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                                    pt.x, pt.y, 0, owner, nullptr);
    DestroyMenu(menu);

    switch (cmd) {
    case kMenuUpdate:
        if (onOpenReleases) onOpenReleases();
        break;
    case kMenuToggle:
        if (onToggleEnabled) onToggleEnabled();
        break;
    case kMenuSettings:
        if (onOpenSettings) onOpenSettings();
        break;
    case kMenuRestartElevated:
        if (onRestartElevated) onRestartElevated();
        break;
    case kMenuQuit:
        if (onQuit) onQuit();
        break;
    }
}
