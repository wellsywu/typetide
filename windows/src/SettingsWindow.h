//
//  SettingsWindow.h — 设置窗口（对应 macOS 的 SettingsView）。
//  Tab 页：General / Backend / Explain / Language / Shortcuts / Behavior / Skip Apps / Diagnostics / About。
//  所有更改即改即存。
//
#pragma once
#include <windows.h>

namespace SettingsWindow {

/// 打开（或前置已打开的）设置窗口。appWindow 用于设置变更后通知重装配。
void open(HWND appWindow);

/// 弹窗边缘拖动改了宽高设置后，若设置窗口开着就刷新输入框
void refreshPopupSize();

} // namespace SettingsWindow
