//
//  main.cpp — 入口：单实例、COM/控件初始化、消息循环。
//  `--selftest` / `--selftest-translate` / `--selftest-speech` 走内建自检（stdout 输出）。
//
#include <windows.h>
#include "App.h"
#include "BuiltInModel.h"
#include "CrashDump.h"
#include "Elevation.h"
#include "Localization.h"
#include "Logger.h"
#include "SelfTest.h"
#include "Settings.h"
#include "Util.h"
#include <objbase.h>
#include <shellapi.h>
#include <cstdio>
#include <atomic>
#include <string>

namespace {

int runSelfTest(bool live) {
    // stdout 已被重定向（管道/文件）就直接用；否则挂到父进程控制台
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (out == nullptr || out == INVALID_HANDLE_VALUE) {
        if (!AttachConsole(ATTACH_PARENT_PROCESS)) AllocConsole();
        FILE* f = nullptr;
        freopen_s(&f, "CONOUT$", "w", stdout);
        SetConsoleOutputCP(CP_UTF8);
    }
    int failures = RunSelfTests(live);
    fflush(stdout);
    return failures;
}

int runSpeechSelfTest() {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (out == nullptr || out == INVALID_HANDLE_VALUE) {
        if (!AttachConsole(ATTACH_PARENT_PROCESS)) AllocConsole();
        FILE* f = nullptr;
        freopen_s(&f, "CONOUT$", "w", stdout);
        SetConsoleOutputCP(CP_UTF8);
    }
    int failures = RunSpeechSelfTest();
    fflush(stdout);
    return failures;
}

int runBuiltInSelfTest() {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (out == nullptr || out == INVALID_HANDLE_VALUE) {
        if (!AttachConsole(ATTACH_PARENT_PROCESS)) AllocConsole();
        FILE* stream = nullptr;
        freopen_s(&stream, "CONOUT$", "w", stdout);
        SetConsoleOutputCP(CP_UTF8);
    }
    std::atomic<bool> cancel{false};
    std::wstring error;
    int lastPercent = -1;
    if (!builtin::Download(cancel, [&](double fraction, const std::wstring&) {
        const int percent = int(fraction * 100);
        if (percent >= lastPercent + 10) {
            lastPercent = percent;
            printf("Model download: %d%%\n", percent);
            fflush(stdout);
        }
    }, &error)) {
        printf("Built-in model download failed: %s\n", util::Narrow(error).c_str());
        return 1;
    }
    for (const TranslationRequest& request : {
        TranslationRequest{L"你好世界，今天天气很好。", Language::Chinese, Language::English, RewriteStyle::Faithful},
        TranslationRequest{L"Please save the document before closing the window.", Language::English, Language::Chinese, RewriteStyle::Faithful},
        TranslationRequest{L"Please save the document before closing the window.", Language::English, Language::Vietnamese, RewriteStyle::Faithful},
        TranslationRequest{L"Vui lòng lưu tài liệu trước khi đóng cửa sổ.", Language::Vietnamese, Language::English, RewriteStyle::Faithful}
    }) {
        std::wstring full;
        if (!builtin::Stream(request, 1, [](uint64_t, const std::wstring&) {}, cancel, &full, &error) ||
            util::Trim(full).empty()) {
            printf("Built-in translation failed: %s\n", util::Narrow(error).c_str());
            builtin::Shutdown();
            return 1;
        }
        if ((request.target == Language::Vietnamese && lang::Detect(full) != Language::Vietnamese) ||
            (request.source == Language::Vietnamese && util::ToLower(full).find(L"save") == std::wstring::npos)) {
            printf("Vietnamese offline translation did not match the expected language/meaning: %s\n", util::Narrow(full).c_str());
            builtin::Shutdown();
            return 1;
        }
        printf("Built-in translation: %s\n", util::Narrow(full).c_str());
    }
    builtin::Shutdown();
    fflush(stdout);
    return 0;
}

/// 真实系统版本（GetVersionEx 受兼容清单影响会"说谎"）
void osVersion(DWORD* major, DWORD* minor, DWORD* build) {
    *major = *minor = *build = 0;
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    auto fn = (RtlGetVersionFn)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    OSVERSIONINFOW vi{sizeof(vi)};
    if (fn && fn(&vi) == 0) {
        *major = vi.dwMajorVersion;
        *minor = vi.dwMinorVersion;
        *build = vi.dwBuildNumber;
    }
}

void logStartup(const std::wstring& args) {
    applog::Init();
    wchar_t exe[MAX_PATH * 2]{};
    GetModuleFileNameW(nullptr, exe, (DWORD)std::size(exe));
    DWORD major, minor, build;
    osVersion(&major, &minor, &build);
    const DWORD rid = elevation::SelfIntegrityRid();
    applog::Info("app", "TypeTide %s started pid=%lu exe=%s args=\"%s\" os=%lu.%lu.%lu elevated=%d integrity=%s",
                 TYPETIDE_VERSION_STRING, GetCurrentProcessId(), util::Narrow(exe).c_str(),
                 util::Narrow(args).c_str(), major, minor, build, elevation::SelfIsElevated() ? 1 : 0,
                 elevation::RidName(rid));
    applog::Info("app", "log file=%s%s", util::Narrow(applog::CurrentPath()).c_str(),
                 applog::UsingFallbackDir() ? " (exe directory not writable, using fallback)" : "");
}

/// 单实例。返回 true = 本进程继续运行（mutex 由本进程持有）；false = 交给已有实例，本进程退出。
bool acquireSingleInstance(bool elevatedRestart, HANDLE* mutexOut) {
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\TypeTideSingleInstance");
    const DWORD error = GetLastError();
    *mutexOut = mutex;

    if (!mutex && error == ERROR_ACCESS_DENIED) {
        // 已有更高权限（管理员）实例：它创建的互斥量本进程打不开，不是 ERROR_ALREADY_EXISTS
        applog::Warn("app", "another TypeTide instance with higher privileges is running; exiting");
        HWND existing = FindWindowW(kAppWindowClass, nullptr);
        if (!existing || !PostMessageW(existing, WM_APP_OPEN_SETTINGS, 0, 0)) {
            i18n::SetLanguage(Settings::shared().uiLanguage);
            MessageBoxW(nullptr,
                        i18n::Text(L"TypeTide is already running as administrator. Use its tray icon, or quit it first.",
                                   L"TypeTide 已经以管理员身份在运行。请使用它的托盘图标，或先退出它。"),
                        L"TypeTide", MB_OK | MB_ICONINFORMATION);
        }
        return false;
    }
    if (!mutex) {
        applog::Warn("app", "CreateMutex failed error=%lu; continuing without single-instance guard", error);
        return true;
    }
    if (error != ERROR_ALREADY_EXISTS) return true;

    if (elevatedRestart) {
        // 以管理员身份重启：旧实例在 UAC 通过后退出，等它释放互斥量再接手
        const DWORD wait = WaitForSingleObject(mutex, 15000);
        if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED) {
            applog::Info("app", "took over from the previous instance (elevated restart)");
            return true;
        }
        applog::Error("app", "elevated restart: previous instance did not exit (wait=%lu); exiting", wait);
        CloseHandle(mutex);
        *mutexOut = nullptr;
        return false;
    }

    // 已在运行：让它打开设置窗口
    applog::Info("app", "already running; asking the existing instance to open Settings");
    if (HWND existing = FindWindowW(kAppWindowClass, nullptr))
        PostMessageW(existing, WM_APP_OPEN_SETTINGS, 0, 0);
    CloseHandle(mutex);
    *mutexOut = nullptr;
    return false;
}

} // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdLine, int) {
    std::wstring args = cmdLine ? cmdLine : L"";

    crashdump::Install();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    if (args.find(L"--selftest-builtin") != std::wstring::npos)
        return runBuiltInSelfTest();
    if (args.find(L"--selftest-speech") != std::wstring::npos)
        return runSpeechSelfTest();
    if (args.find(L"--selftest") != std::wstring::npos) {
        const int result = runSelfTest(args.find(L"--selftest-translate") != std::wstring::npos);
        builtin::Shutdown();
        return result;
    }

    logStartup(args);

    // 单实例：已在运行则让它打开设置窗口；以管理员身份重启时等旧实例退出后接手
    HANDLE mutex = nullptr;
    if (!acquireSingleInstance(args.find(elevation::kRestartArg) != std::wstring::npos, &mutex)) return 0;

    if (!App::shared().init(inst)) {
        applog::Error("app", "init failed; exiting");
        return 1;
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    applog::Info("app", "message loop ended code=%d", (int)msg.wParam);
    builtin::Shutdown();

    if (mutex) CloseHandle(mutex);
    CoUninitialize();
    return (int)msg.wParam;
}
