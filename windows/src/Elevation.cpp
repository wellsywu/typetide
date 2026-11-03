#include "Elevation.h"
#include <objbase.h>
#include <shellapi.h>
#include <vector>

namespace elevation {

namespace {

std::optional<DWORD> tokenRid(HANDLE token) {
    DWORD size = 0;
    GetTokenInformation(token, TokenIntegrityLevel, nullptr, 0, &size);
    if (!size) return std::nullopt;
    std::vector<BYTE> buf(size);
    if (!GetTokenInformation(token, TokenIntegrityLevel, buf.data(), size, &size)) return std::nullopt;
    auto* label = reinterpret_cast<TOKEN_MANDATORY_LABEL*>(buf.data());
    PSID sid = label->Label.Sid;
    if (!sid || !IsValidSid(sid)) return std::nullopt;
    UCHAR count = *GetSidSubAuthorityCount(sid);
    if (!count) return std::nullopt;
    return *GetSidSubAuthority(sid, count - 1);
}

std::wstring baseName(const std::wstring& path) {
    auto slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

} // namespace

TargetAccess Classify(DWORD selfRid, std::optional<DWORD> targetRid, DWORD openError) {
    if (targetRid) return *targetRid > selfRid ? TargetAccess::Blocked : TargetAccess::Allowed;
    // 读不到令牌：被拒绝且自身不是 SYSTEM，基本就是更高权限（管理员 / 系统进程）
    if (openError == ERROR_ACCESS_DENIED && selfRid < SECURITY_MANDATORY_SYSTEM_RID)
        return TargetAccess::BlockedPresumed;
    return TargetAccess::Allowed;  // 其他原因读不到：不拦，照常尝试
}

const char* RidName(DWORD rid) {
    if (rid >= SECURITY_MANDATORY_PROTECTED_PROCESS_RID) return "protected";
    if (rid >= SECURITY_MANDATORY_SYSTEM_RID) return "system";
    if (rid >= SECURITY_MANDATORY_HIGH_RID) return "high";
    if (rid >= SECURITY_MANDATORY_MEDIUM_PLUS_RID) return "medium+";
    if (rid >= SECURITY_MANDATORY_MEDIUM_RID) return "medium";
    if (rid >= SECURITY_MANDATORY_LOW_RID) return "low";
    return "untrusted";
}

DWORD SelfIntegrityRid() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return SECURITY_MANDATORY_MEDIUM_RID;
    std::optional<DWORD> rid = tokenRid(token);
    CloseHandle(token);
    return rid.value_or(SECURITY_MANDATORY_MEDIUM_RID);
}

bool SelfIsElevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION elevation{};
    DWORD size = 0;
    bool elevated = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size) &&
                    elevation.TokenIsElevated != 0;
    CloseHandle(token);
    return elevated;
}

Target ForegroundTarget() {
    Target t;
    HWND fg = GetForegroundWindow();
    if (!fg) return t;
    GetWindowThreadProcessId(fg, &t.pid);
    if (!t.pid || t.pid == GetCurrentProcessId()) return t;

    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, t.pid);
    if (!proc) {
        t.error = GetLastError();
    } else {
        wchar_t path[MAX_PATH * 2]{};
        DWORD size = (DWORD)std::size(path);
        if (QueryFullProcessImageNameW(proc, 0, path, &size)) t.exe = baseName(std::wstring(path, size));
        HANDLE token = nullptr;
        if (OpenProcessToken(proc, TOKEN_QUERY, &token)) {
            t.rid = tokenRid(token);
            if (!t.rid) t.error = GetLastError();
            CloseHandle(token);
        } else {
            t.error = GetLastError();
        }
        CloseHandle(proc);
    }
    t.access = Classify(SelfIntegrityRid(), t.rid, t.error);
    return t;
}

DWORD LaunchSelfElevated(const std::wstring& args) {
    wchar_t exe[MAX_PATH * 2]{};
    DWORD n = GetModuleFileNameW(nullptr, exe, (DWORD)std::size(exe));
    if (!n || n >= std::size(exe)) return GetLastError() ? GetLastError() : ERROR_FILE_NOT_FOUND;
    std::wstring dir(exe, n);
    auto slash = dir.find_last_of(L"\\/");
    dir = slash == std::wstring::npos ? std::wstring{} : dir.substr(0, slash);

    // ShellExecuteEx 官方建议先初始化 COM（工作线程）
    HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    SHELLEXECUTEINFOW sei{sizeof(sei)};
    sei.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    sei.lpVerb = L"runas";
    sei.lpFile = exe;
    sei.lpParameters = args.c_str();
    sei.lpDirectory = dir.empty() ? nullptr : dir.c_str();
    sei.nShow = SW_SHOWNORMAL;
    DWORD result = ShellExecuteExW(&sei) ? 0 : GetLastError();
    if (SUCCEEDED(co)) CoUninitialize();
    return result;
}

} // namespace elevation
