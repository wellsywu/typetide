#include "Hooks.h"
#include "Logger.h"
#include <map>
#include <memory>
#include <vector>

namespace hooks {

namespace {

std::map<int, MouseFn> g_mouse;
std::map<int, KeyFn> g_key;
// 订阅者快照：只在增删时重建。钩子回调里复制 shared_ptr（不分配内存），
// 原来每个系统鼠标事件都整份复制 map<int, std::function>，低级钩子又在主线程上同步执行
std::shared_ptr<const std::vector<MouseFn>> g_mouseSnapshot;
std::shared_ptr<const std::vector<KeyFn>> g_keySnapshot;
int g_nextId = 1;

template <class Fn>
std::shared_ptr<const std::vector<Fn>> snapshot(const std::map<int, Fn>& subscribers) {
    if (subscribers.empty()) return nullptr;
    auto list = std::make_shared<std::vector<Fn>>();
    list->reserve(subscribers.size());
    for (const auto& entry : subscribers) list->push_back(entry.second);
    return list;
}
HHOOK g_mouseHook = nullptr;
HHOOK g_keyHook = nullptr;

LRESULT CALLBACK mouseProc(int code, WPARAM wParam, LPARAM lParam) {
    if (code == HC_ACTION) {
        auto* info = (MSLLHOOKSTRUCT*)lParam;
        // 持有当前快照，允许回调中增删订阅者
        const auto subs = g_mouseSnapshot;
        if (subs)
            for (const MouseFn& fn : *subs) fn(wParam, info->pt);
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

LRESULT CALLBACK keyProc(int code, WPARAM wParam, LPARAM lParam) {
    if (code == HC_ACTION && (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN)) {
        auto* info = (KBDLLHOOKSTRUCT*)lParam;
        const auto subs = g_keySnapshot;
        if (subs)
            for (const KeyFn& fn : *subs)
                if (fn(info->vkCode)) return 1;  // 吞掉
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

void syncHooks() {
    g_mouseSnapshot = snapshot(g_mouse);
    g_keySnapshot = snapshot(g_key);
    if (!g_mouse.empty() && !g_mouseHook) {
        g_mouseHook = SetWindowsHookExW(WH_MOUSE_LL, mouseProc, GetModuleHandleW(nullptr), 0);
        if (!g_mouseHook) applog::Error("hooks", "WH_MOUSE_LL install failed error=%lu", GetLastError());
    }
    if (g_mouse.empty() && g_mouseHook) {
        UnhookWindowsHookEx(g_mouseHook);
        g_mouseHook = nullptr;
    }
    if (!g_key.empty() && !g_keyHook) {
        g_keyHook = SetWindowsHookExW(WH_KEYBOARD_LL, keyProc, GetModuleHandleW(nullptr), 0);
        if (!g_keyHook) applog::Error("hooks", "WH_KEYBOARD_LL install failed error=%lu", GetLastError());
    }
    if (g_key.empty() && g_keyHook) {
        UnhookWindowsHookEx(g_keyHook);
        g_keyHook = nullptr;
    }
}

} // namespace

int AddMouse(MouseFn fn) {
    int id = g_nextId++;
    g_mouse[id] = std::move(fn);
    syncHooks();
    return id;
}

void RemoveMouse(int id) {
    g_mouse.erase(id);
    syncHooks();
}

int AddKey(KeyFn fn) {
    int id = g_nextId++;
    g_key[id] = std::move(fn);
    syncHooks();
    return id;
}

void RemoveKey(int id) {
    g_key.erase(id);
    syncHooks();
}

} // namespace hooks
