#include "CrashDump.h"
#include "Logger.h"
#include "Util.h"
#include <windows.h>
#include <dbghelp.h>
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace crashdump {

namespace {

// 致命但不经过 SetUnhandledExceptionFilter 的异常（堆损坏 / 栈溢出检查失败走 fail-fast）
constexpr DWORD kHeapCorruption = 0xC0000374;
constexpr DWORD kStackBufferOverrun = 0xC0000409;

volatile LONG g_dumped = 0;  // 同一次崩溃 VEH 与过滤器只各写一次 dump

std::wstring crashesDir() {
    std::wstring dir = util::AppDataDir() + L"\\crashes";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

/// 只保留最近 5 个 dump
void pruneOld(const std::wstring& dir) {
    std::vector<std::wstring> dumps;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*.dmp").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        dumps.push_back(fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    if (dumps.size() <= 5) return;
    std::sort(dumps.begin(), dumps.end());  // 文件名含时间戳，字典序即时间序
    for (size_t i = 0; i + 5 < dumps.size(); ++i)
        DeleteFileW((dir + L"\\" + dumps[i]).c_str());
}

/// 往运行日志写一行 FATAL：异常码 + 出错模块 + 偏移。只用栈上缓冲，不分配堆（堆可能已损坏）。
void logFatal(const char* source, EXCEPTION_POINTERS* info) {
    DWORD code = info && info->ExceptionRecord ? info->ExceptionRecord->ExceptionCode : 0;
    void* address = info && info->ExceptionRecord ? info->ExceptionRecord->ExceptionAddress : nullptr;
    char module[MAX_PATH] = "?";
    uintptr_t offset = (uintptr_t)address;
    HMODULE mod = nullptr;
    if (address && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                      GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                      (LPCWSTR)address, &mod) && mod) {
        wchar_t wide[MAX_PATH]{};
        DWORD n = GetModuleFileNameW(mod, wide, MAX_PATH);
        const wchar_t* base = wide;
        for (DWORD i = 0; i < n; ++i)
            if (wide[i] == L'\\' || wide[i] == L'/') base = wide + i + 1;
        WideCharToMultiByte(CP_UTF8, 0, base, -1, module, (int)sizeof(module), nullptr, nullptr);
        offset = (uintptr_t)address - (uintptr_t)mod;
    }
    SYSTEMTIME st;
    GetLocalTime(&st);
    char line[512];
    _snprintf_s(line, sizeof(line), _TRUNCATE,
                "%04u-%02u-%02u %02u:%02u:%02u.%03u [%lu] FATAL crash: %s code=0x%08lX at %s+0x%llX\r\n",
                st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
                GetCurrentThreadId(), source, code, module, (unsigned long long)offset);
    applog::WriteFatalRaw(line);
}

void writeDump(EXCEPTION_POINTERS* info) {
    if (InterlockedExchange(&g_dumped, 1) != 0) return;
    wchar_t path[MAX_PATH * 2];
    std::wstring dir = crashesDir();
    SYSTEMTIME st;
    GetLocalTime(&st);
    swprintf_s(path, L"%s\\crash-%04d%02d%02d-%02d%02d%02d.dmp",
               dir.c_str(), st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION mei{GetCurrentThreadId(), info, FALSE};
        MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file,
                          MiniDumpNormal, info ? &mei : nullptr, nullptr, nullptr);
        CloseHandle(file);
    }
    pruneOld(dir);
}

LONG WINAPI unhandledFilter(EXCEPTION_POINTERS* info) {
    // 崩溃路径里只做最少的事：先记一行日志（最便宜、最可能成功），再写 dump
    logFatal("unhandled exception", info);
    writeDump(info);
    return EXCEPTION_EXECUTE_HANDLER;
}

/// 堆损坏等 fail-fast 异常不进未处理过滤器：VEH 能看到时尽力记一笔并写 dump，然后照常结束进程
LONG CALLBACK vectoredHandler(EXCEPTION_POINTERS* info) {
    if (!info || !info->ExceptionRecord) return EXCEPTION_CONTINUE_SEARCH;
    const DWORD code = info->ExceptionRecord->ExceptionCode;
    if (code != kHeapCorruption && code != kStackBufferOverrun) return EXCEPTION_CONTINUE_SEARCH;
    logFatal(code == kHeapCorruption ? "heap corruption" : "stack buffer overrun", info);
    writeDump(info);
    return EXCEPTION_CONTINUE_SEARCH;
}

} // namespace

void Install() {
    SetUnhandledExceptionFilter(unhandledFilter);
    AddVectoredExceptionHandler(1, vectoredHandler);
}

} // namespace crashdump
