//
//  TrayIcon.h — 系统托盘图标与菜单（对应 macOS 的 MenuBarView）。
//
#pragma once
#include <windows.h>
#include <shellapi.h>
#include <functional>
#include <string>

class TrayIcon {
public:
    /// owner 接收 WM_APP_TRAY 回调消息
    void add(HWND owner, UINT callbackMessage);
    void remove();

    /// 托盘菜单（在 owner 收到回调消息时调用）
    void showMenu(HWND owner);

    void setUpdateAvailable(bool available) { updateAvailable_ = available; }
    /// 已提权：提示文字加"（管理员）"，菜单不再显示"以管理员身份重启"。在 add 之前设置。
    void setElevated(bool elevated) { elevated_ = elevated; }

    std::function<void()> onToggleEnabled;
    std::function<void()> onOpenSettings;
    std::function<void()> onOpenReleases;
    std::function<void()> onQuit;
    std::function<void()> onRestartElevated;

private:
    NOTIFYICONDATAW nid_{};
    bool added_ = false;
    bool updateAvailable_ = false;
    bool elevated_ = false;
};
