#include "HandoffLaunch.h"
#include "Clipboard.h"
#include "Elevation.h"
#include "Handoff.h"
#include "Keyboard.h"
#include "LocalDiagnostics.h"
#include "Localization.h"
#include "Logger.h"
#include "Util.h"
#include <ole2.h>
#include <dwmapi.h>
#include <exdisp.h>
#include <shellapi.h>
#include <shldisp.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <uiautomation.h>
#include <wrl/client.h>
#include <chrono>
#include <cwctype>
#include <thread>

using Microsoft::WRL::ComPtr;

namespace handofflaunch {

namespace {

bool fileExists(const std::wstring& path) {
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

bool dirExists(const std::wstring& path) {
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring envVar(const wchar_t* name) {
    wchar_t buf[32767];
    const DWORD n = GetEnvironmentVariableW(name, buf, (DWORD)std::size(buf));
    return n > 0 && n < std::size(buf) ? std::wstring(buf, n) : std::wstring();
}

std::wstring baseName(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return util::ToLower(slash == std::wstring::npos ? path : path.substr(slash + 1));
}

std::wstring dirOf(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

std::wstring processExe(DWORD pid) {
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) return {};
    wchar_t path[MAX_PATH * 2]{};
    DWORD size = (DWORD)std::size(path);
    std::wstring exe = QueryFullProcessImageNameW(proc, 0, path, &size) ? baseName(std::wstring(path, size)) : L"";
    CloseHandle(proc);
    return exe;
}

std::wstring foregroundExe() {
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    return pid ? processExe(pid) : L"";
}

const char* kindCode(Kind kind) {
    switch (kind) {
    case Kind::ClaudeDesktop: return "claudeDesktop";
    case Kind::ChatGpt: return "chatgpt";
    case Kind::Link: return "link";  // 自定义链接不记地址
    case Kind::ClaudeCode: return "claudeCode";
    case Kind::Codex: return "codex";
    default: return "app";  // 自定义程序不记名字
    }
}

const char* outcomeCode(Outcome outcome) {
    switch (outcome) {
    case Outcome::Launched: return "launched";
    case Outcome::Pasted: return "pasted";
    case Outcome::Copied: return "copied";
    default: return "failure";
    }
}

VARIANT bstrVariant(const std::wstring& s) {
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_BSTR;
    v.bstrVal = SysAllocString(s.c_str());
    return v;
}

/// 经资源管理器（普通权限）执行：TypeTide 以管理员运行时，子进程不继承管理员权限。
/// 调用线程须已 CoInitializeEx(STA)。
bool shellExecuteUnelevated(const std::wstring& file, const std::wstring& params, const std::wstring& dir) {
    ComPtr<IShellWindows> windows;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&windows))))
        return false;
    VARIANT empty;
    VariantInit(&empty);
    long hwnd = 0;
    ComPtr<IDispatch> desktop;
    if (windows->FindWindowSW(&empty, &empty, SWC_DESKTOP, &hwnd, SWFO_NEEDDISPATCH, &desktop) != S_OK || !desktop)
        return false;
    ComPtr<IServiceProvider> provider;
    ComPtr<IShellBrowser> browser;
    ComPtr<IShellView> view;
    ComPtr<IDispatch> background;
    ComPtr<IShellFolderViewDual> folderView;
    ComPtr<IDispatch> application;
    ComPtr<IShellDispatch2> shell;
    if (FAILED(desktop.As(&provider)) ||
        FAILED(provider->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&browser))) ||
        FAILED(browser->QueryActiveShellView(&view)) ||
        FAILED(view->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARGS(&background))) ||
        FAILED(background.As(&folderView)) || FAILED(folderView->get_Application(&application)) ||
        FAILED(application.As(&shell)))
        return false;

    BSTR fileBstr = SysAllocString(file.c_str());
    VARIANT args = bstrVariant(params), workDir = bstrVariant(dir), verb = bstrVariant(L"open");
    VARIANT show;
    VariantInit(&show);
    show.vt = VT_I4;
    show.lVal = SW_SHOWNORMAL;
    const HRESULT hr = shell->ShellExecute(fileBstr, args, workDir, verb, show);
    SysFreeString(fileBstr);
    VariantClear(&args);
    VariantClear(&workDir);
    VariantClear(&verb);
    return SUCCEEDED(hr);
}

bool createProcess(const std::wstring& file, const std::wstring& params, const std::wstring& dir, DWORD flags) {
    std::wstring cmdline = handoff::QuoteArg(file);
    if (!params.empty()) cmdline += L" " + params;
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(file.c_str(), cmdline.data(), nullptr, nullptr, FALSE, flags | CREATE_UNICODE_ENVIRONMENT,
                        nullptr, dir.empty() ? nullptr : dir.c_str(), &si, &pi))
        return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

bool start(const std::wstring& file, const std::wstring& params, const std::wstring& dir, DWORD flags) {
    AllowSetForegroundWindow(ASFW_ANY);  // 让目标窗口能来到前台
    return elevation::SelfIsElevated() ? shellExecuteUnelevated(file, params, dir)
                                       : createProcess(file, params, dir, flags);
}

bool openUrl(const std::wstring& url) {
    AllowSetForegroundWindow(ASFW_ANY);
    if (elevation::SelfIsElevated()) return shellExecuteUnelevated(url, L"", L"");
    SHELLEXECUTEINFOW info{sizeof(info)};
    info.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    info.lpVerb = L"open";
    info.lpFile = url.c_str();
    info.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&info) != FALSE;
}

std::wstring systemCmd() {
    wchar_t dir[MAX_PATH]{};
    const UINT n = GetSystemDirectoryW(dir, MAX_PATH);
    return (n > 0 && n < MAX_PATH ? std::wstring(dir, n) : std::wstring(L"C:\\Windows\\System32")) + L"\\cmd.exe";
}

/// 可见、无所有者、有标题、未隐藏（cloaked）的顶层窗口里，第一个属于 exe 的
HWND findAppWindow(const std::wstring& exe) {
    struct Ctx {
        std::wstring exe;
        HWND found = nullptr;
    } ctx{exe};
    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<Ctx*>(lp);
        if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER) || GetWindowTextLengthW(hwnd) == 0) return TRUE;
        DWORD cloaked = 0;
        if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return TRUE;
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid && processExe(pid) == c->exe) {
            c->found = hwnd;
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
    return ctx.found;
}

/// UIA 焦点元素属于 exe 且可编辑（Edit，或值可写的 ValuePattern）
bool focusEditable(const std::wstring& exe) {
    ComPtr<IUIAutomation> uia;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&uia))))
        return false;
    ComPtr<IUIAutomationElement> element;
    if (FAILED(uia->GetFocusedElement(&element)) || !element) return false;
    int pid = 0;
    if (FAILED(element->get_CurrentProcessId(&pid)) || processExe((DWORD)pid) != exe) return false;
    ComPtr<IUIAutomationValuePattern> value;
    element->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&value));
    BOOL readOnly = FALSE;
    if (value && SUCCEEDED(value->get_CurrentIsReadOnly(&readOnly))) return !readOnly;
    CONTROLTYPEID type = 0;
    return SUCCEEDED(element->get_CurrentControlType(&type)) && type == UIA_EditControlTypeId;
}

void sendEnter() {
    INPUT keys[2]{};
    keys[0].type = keys[1].type = INPUT_KEYBOARD;
    keys[0].ki.wVk = keys[1].ki.wVk = VK_RETURN;
    keys[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, keys, sizeof(INPUT));
}

Result result(Outcome outcome, std::wstring message) { return {outcome, std::move(message)}; }

Result runLink(const Job& job) {
    const std::wstring& label = job.target.label;
    if (!job.clipboardText.empty() && !clipboard::SetText(job.clipboardText))
        return result(Outcome::Failed, i18n::Text(L"Couldn't copy to the clipboard.", L"无法写入剪贴板。"));
    if (!openUrl(job.payload))
        return result(Outcome::Failed, i18n::Text(L"Couldn't open ", L"未能打开 ") + label +
                                           L" (" + std::to_wstring(GetLastError()) + L")");
    if (!job.clipboardText.empty())
        return result(Outcome::Copied, i18n::Text(L"Too long for a link — copied. Press Ctrl+V in ", L"内容较长，已复制，请在 ") +
                                           label + i18n::Text(L".", L" 中按 Ctrl+V 粘贴。"));
    return result(Outcome::Launched, i18n::Text(L"Opened in ", L"已在 ") + label +
                                         i18n::Text(L" — review and send.", L" 中打开，确认后发送。"));
}

Result runCli(const Job& job) {
    const std::wstring& program = job.target.program;
    if (!fileExists(program))
        return result(Outcome::Failed, i18n::Text(L"Program not found: ", L"找不到程序：") + program);
    const bool batch = handoff::IsBatchFile(program);
    // 批处理路径本身会被 cmd 解析：含这些字符时拒绝，而不是冒险
    if (batch && program.find_first_of(L"%!\"^") != std::wstring::npos)
        return result(Outcome::Failed, i18n::Text(L"The program path contains % ! \" or ^ — move it or use the .exe.",
                                                  L"程序路径含 % ! \" ^，请换个位置或改用 .exe。"));
    const std::wstring file = batch ? systemCmd() : program;
    if (!start(file, handoff::Parameters(program, job.payload), job.workDir, CREATE_NEW_CONSOLE))
        return result(Outcome::Failed, i18n::Text(L"Couldn't start ", L"未能启动 ") + job.target.label +
                                           L" (" + std::to_wstring(GetLastError()) + L")");
    return result(Outcome::Launched, i18n::Text(L"Started ", L"已在新窗口启动 ") + job.target.label +
                                         i18n::Text(L" in a new window.", L"。"));
}

Result runApp(const Job& job) {
    const std::wstring& program = job.target.program;
    const std::wstring& label = job.target.label;
    if (!fileExists(program))
        return result(Outcome::Failed, i18n::Text(L"Program not found: ", L"找不到程序：") + program);
    if (!clipboard::SetText(job.payload))
        return result(Outcome::Failed, i18n::Text(L"Couldn't copy to the clipboard.", L"无法写入剪贴板。"));
    const Result copied = result(Outcome::Copied, i18n::Text(L"Copied — press Ctrl+V in ", L"已复制，请在 ") + label +
                                                      i18n::Text(L".", L" 中按 Ctrl+V 粘贴。"));
    const std::wstring exe = baseName(program);

    HWND window = findAppWindow(exe);
    if (!window) {
        if (!start(program, L"", dirOf(program), 0))
            return result(Outcome::Failed, i18n::Text(L"Couldn't start ", L"未能启动 ") + label);
        for (int i = 0; i < 50 && !window; ++i) {  // 冷启动最多等 10 秒
            Sleep(200);
            window = findAppWindow(exe);
        }
        if (!window) return copied;
        Sleep(1000);  // 启动画面 / 界面就绪
        if (HWND again = findAppWindow(exe)) window = again;
    }
    if (IsIconic(window)) ShowWindow(window, SW_RESTORE);
    SetForegroundWindow(window);
    bool foreground = false;
    for (int i = 0; i < 15 && !foreground; ++i) {
        Sleep(200);
        foreground = foregroundExe() == exe;
    }
    if (!foreground) return copied;
    Sleep(300);

    // 粘贴前校验：焦点在目标的输入框、目标不比我们权限高、前台仍是目标
    bool editable = focusEditable(exe);
    if (!editable) {
        Sleep(500);  // Chromium / Electron 的 UIA 树首次查询时才生成
        editable = focusEditable(exe);
    }
    if (!editable || elevation::ForegroundTarget().access != elevation::TargetAccess::Allowed ||
        foregroundExe() != exe)
        return copied;

    keyboard::SendPaste();
    if (job.target.autoSend) {
        Sleep(300);
        sendEnter();
        return result(Outcome::Pasted, i18n::Text(L"Sent to ", L"已发送到 ") + label);
    }
    return result(Outcome::Pasted, i18n::Text(L"Pasted into ", L"已粘贴到 ") + label +
                                       i18n::Text(L" — review and send.", L"，确认后发送。"));
}

} // namespace

std::wstring ResolveCli(const wchar_t* name, const std::wstring& configured) {
    if (!configured.empty()) return fileExists(configured) ? configured : std::wstring();
    // 只查 PATH 与已知位置，不查当前目录（避免被同名文件劫持）
    const std::wstring path = envVar(L"PATH");
    size_t begin = 0;
    while (begin <= path.size()) {
        size_t end = path.find(L';', begin);
        if (end == std::wstring::npos) end = path.size();
        std::wstring dir = util::Trim(path.substr(begin, end - begin));
        if (dir.size() >= 2 && dir.front() == L'"' && dir.back() == L'"') dir = dir.substr(1, dir.size() - 2);
        const bool absolute = (dir.size() > 1 && dir[1] == L':') || dir.rfind(L"\\\\", 0) == 0;
        if (absolute) {
            if (dir.back() != L'\\') dir += L'\\';
            for (const wchar_t* ext : {L".exe", L".cmd"})
                if (fileExists(dir + name + ext)) return dir + name + ext;
        }
        begin = end + 1;
    }
    const std::wstring known[] = {envVar(L"USERPROFILE") + L"\\.local\\bin\\" + name + L".exe",
                                  envVar(L"APPDATA") + L"\\npm\\" + name + L".cmd"};
    for (const auto& candidate : known)
        if (fileExists(candidate)) return candidate;
    return {};
}

bool ProtocolRegistered(const std::wstring& scheme) {
    if (scheme.empty()) return false;
    if (scheme == L"http" || scheme == L"https") return true;
    // 商店（MSIX）应用的协议由 AppX ProgId 处理，没有 shell\open\command，
    // AssocQueryString 查不到；先问系统当前的协议处理程序
    ComPtr<IApplicationAssociationRegistration> registration;
    if (SUCCEEDED(CoCreateInstance(CLSID_ApplicationAssociationRegistration, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&registration)))) {
        PWSTR progId = nullptr;
        const bool found = SUCCEEDED(registration->QueryCurrentDefault(scheme.c_str(), AT_URLPROTOCOL, AL_EFFECTIVE, &progId)) &&
                           progId && *progId;
        CoTaskMemFree(progId);
        if (found) return true;
    }
    wchar_t command[MAX_PATH * 2]{};
    DWORD size = (DWORD)std::size(command);
    return AssocQueryStringW(ASSOCF_IS_PROTOCOL, ASSOCSTR_COMMAND, scheme.c_str(), nullptr, command, &size) == S_OK;
}

bool ClaudeDesktopInstalled() { return ProtocolRegistered(L"claude"); }

bool ChatGptInstalled() { return ProtocolRegistered(L"codex"); }

handoff::LinkSpec ClaudeDesktopLink() {
    handoff::LinkSpec link;
    link.address = L"claude://claude.ai/new";
    link.params = {{L"q", L"{prompt}"}};
    return link;
}

bool IsLink(Kind kind) { return kind == Kind::ClaudeDesktop || kind == Kind::ChatGpt || kind == Kind::Link; }

bool UsesWorkDir(const Target& target) {
    if (target.kind == Kind::ClaudeCode || target.kind == Kind::Codex) return true;
    return IsLink(target.kind) && handoff::LinkUses(target.link, handoff::LinkVar::Dir);
}

handoff::LinkSpec ChatGptLink() {
    handoff::LinkSpec link;
    link.address = L"codex://threads/new";
    link.params = {{L"prompt", L"{prompt}"}, {L"path", L"{path}"}};
    return link;
}

namespace {
std::wstring profileDir() {
    PWSTR profile = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Profile, 0, nullptr, &profile))) dir = profile;
    CoTaskMemFree(profile);
    return dir;
}

std::wstring typeTideFolderIn(const std::wstring& home) {
    if (home.empty()) return {};
    return home + (home.back() == L'\\' ? L"" : L"\\") + L".typetide";
}
} // namespace

bool DirExists(const std::wstring& path) { return !path.empty() && dirExists(path); }

std::wstring TypeTideFolder() { return typeTideFolderIn(profileDir()); }

bool CanCreateDir(const std::wstring& path) {
    // 只接受本地盘符开头的完整路径（X:\...）；网络路径、映射的网络盘、相对路径不自动创建
    if (path.size() < 4 || !iswalpha(path[0]) || path[1] != L':' || (path[2] != L'\\' && path[2] != L'/'))
        return false;
    const wchar_t root[] = {path[0], L':', L'\\', 0};
    const UINT type = GetDriveTypeW(root);
    return type == DRIVE_FIXED || type == DRIVE_REMOVABLE || type == DRIVE_RAMDISK;
}

namespace {
/// 目录可用：已存在，或可创建（create = true 时真正逐级创建）
bool usableDir(const std::wstring& dir, bool create) {
    if (DirExists(dir)) return true;
    if (!CanCreateDir(dir)) return false;
    if (!create) return true;
    wchar_t full[MAX_PATH]{};
    const DWORD n = GetFullPathNameW(dir.c_str(), MAX_PATH, full, nullptr);
    if (n == 0 || n >= MAX_PATH) return false;
    const int rc = SHCreateDirectoryExW(nullptr, full, nullptr);
    return (rc == ERROR_SUCCESS || rc == ERROR_ALREADY_EXISTS || rc == ERROR_FILE_EXISTS) && dirExists(full);
}
} // namespace

std::wstring ResolveWorkDir(const std::wstring& targetDir, const std::wstring& defaultDir,
                            const std::wstring& home, bool create) {
    // 填了但不存在的目录：转交时逐级创建；建不了才退到下一级
    if (usableDir(targetDir, create)) return targetDir;
    if (usableDir(defaultDir, create)) return defaultDir;
    const std::wstring own = typeTideFolderIn(home);
    if (own.empty() || dirExists(own)) return own.empty() ? home : own;
    if (!create) return own;
    if (CreateDirectoryW(own.c_str(), nullptr) || dirExists(own)) return own;
    return home;
}

std::wstring WorkDir(const std::wstring& targetDir, const std::wstring& defaultDir, bool create) {
    return ResolveWorkDir(targetDir, defaultDir, profileDir(), create);
}

std::vector<Target> Targets(const Settings& s) {
    std::vector<Target> out;
    auto builtIn = [&](Kind kind, const wchar_t* label, std::wstring program, bool available) {
        Target t;
        t.kind = kind;
        t.label = label;
        t.program = std::move(program);
        t.available = available;
        t.reason = available ? Unavailable::None : Unavailable::NotInstalled;
        return t;
    };
    if (s.handoffClaudeDesktop) {
        Target t = builtIn(Kind::ClaudeDesktop, L"Claude Desktop", L"", ClaudeDesktopInstalled());
        t.link = ClaudeDesktopLink();
        out.push_back(std::move(t));
    }
    if (s.handoffChatGpt) {
        Target t = builtIn(Kind::ChatGpt, L"ChatGPT", L"", ChatGptInstalled());
        t.link = ChatGptLink();
        t.dir = s.handoffChatGptDir;
        out.push_back(std::move(t));
    }
    if (s.handoffClaudeCode) {
        std::wstring p = ResolveCli(L"claude", s.claudeCodePath);
        Target t = builtIn(Kind::ClaudeCode, L"Claude Code", p, !p.empty());
        t.dir = s.claudeCodeDir;
        out.push_back(std::move(t));
    }
    if (s.handoffCodex) {
        std::wstring p = ResolveCli(L"codex", s.codexPath);
        Target t = builtIn(Kind::Codex, L"Codex", p, !p.empty());
        t.dir = s.codexDir;
        out.push_back(std::move(t));
    }
    for (const auto& app : s.handoffApps) {
        if (app.name.empty()) continue;
        Target t;
        t.label = app.name;
        if (app.kind == HandoffKind::App) {
            if (app.path.empty()) continue;
            t.kind = Kind::App;
            t.program = app.path;
            t.autoSend = app.autoSend;
            t.available = fileExists(app.path);
            t.reason = t.available ? Unavailable::None : Unavailable::ProgramMissing;
        } else {
            if (app.address.empty()) continue;
            t.kind = Kind::Link;
            t.link = app.linkSpec();
            t.promptBrief = app.promptBrief;
            t.dir = app.workspace;
            // 转交提示词的参数名为空时，提示词行没有名称，ValidateLink 报错
            if (handoff::ValidateLink(t.link) != handoff::LinkError::None) {
                t.reason = Unavailable::BadLink;
            } else {
                t.available = ProtocolRegistered(handoff::LinkScheme(app.address));
                t.reason = t.available ? Unavailable::None : Unavailable::NotInstalled;
            }
        }
        out.push_back(std::move(t));
    }
    return out;
}

void RunAsync(Job job, HWND notify, UINT msg) {
    std::thread([job = std::move(job), notify, msg] {
        const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        const auto begin = std::chrono::steady_clock::now();
        Result r;
        switch (job.target.kind) {
        case Kind::ClaudeDesktop:
        case Kind::ChatGpt:
        case Kind::Link: r = runLink(job); break;
        case Kind::ClaudeCode:
        case Kind::Codex: r = runCli(job); break;
        default: r = runApp(job); break;
        }
        const int ms = (int)std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - begin).count();
        applog::Info("handoff", "target=%s outcome=%s ms=%d", kindCode(job.target.kind), outcomeCode(r.outcome), ms);
        diagnostics::Record("handoff", outcomeCode(r.outcome), kindCode(job.target.kind), {}, {}, -1, ms);
        if (SUCCEEDED(co)) CoUninitialize();
        auto* payload = new Result(std::move(r));
        if (!PostMessageW(notify, msg, 0, reinterpret_cast<LPARAM>(payload))) {
            applog::Warn("handoff", "post result failed (%lu)", GetLastError());
            delete payload;
        }
    }).detach();
}

} // namespace handofflaunch
