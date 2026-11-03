#include "Logger.h"
#include "Util.h"
#include <shlobj.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>

namespace applog {

namespace {

const char* levelName(Level level) {
    switch (level) {
    case Level::Debug: return "DEBUG";
    case Level::Info: return "INFO ";
    case Level::Warn: return "WARN ";
    case Level::Error: return "ERROR";
    case Level::Fatal: return "FATAL";
    }
    return "?    ";
}

std::wstring exeDir() {
    wchar_t buf[MAX_PATH * 2]{};
    DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)std::size(buf));
    if (!n || n >= std::size(buf)) return {};
    std::wstring path(buf, n);
    auto slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring{} : path.substr(0, slash);
}

std::wstring envVar(const wchar_t* name) {
    wchar_t buf[MAX_PATH * 2]{};
    DWORD n = GetEnvironmentVariableW(name, buf, (DWORD)std::size(buf));
    return (n && n < std::size(buf)) ? std::wstring(buf, n) : std::wstring{};
}

std::string vformat(const char* fmt, va_list args) {
    va_list copy;
    va_copy(copy, args);
    int n = _vscprintf(fmt, copy);
    va_end(copy);
    if (n <= 0) return {};
    std::string out((size_t)n + 1, '\0');
    vsnprintf(out.data(), out.size(), fmt, args);
    out.resize((size_t)n);
    return out;
}

// 全局日志：进程内只建一次，永不释放（ExitProcess / 崩溃路径都还要用）
Sink* g_sink = nullptr;
std::once_flag g_once;
std::atomic<int> g_debug{-1};

Sink& sink() {
    std::call_once(g_once, [] {
        Sink::Options options;
        std::wstring overrideDir = envVar(L"TYPETIDE_LOG_DIR");
        if (!overrideDir.empty()) {
            options.dirs.push_back(overrideDir);
        } else {
            std::wstring exe = exeDir();
            if (!exe.empty()) options.dirs.push_back(exe + L"\\log");
            std::wstring local = envVar(L"LOCALAPPDATA");
            if (!local.empty()) options.dirs.push_back(local + L"\\TypeTide\\log");
        }
        g_sink = new Sink(std::move(options));
    });
    return *g_sink;
}

} // namespace

std::wstring FileNameFor(const SYSTEMTIME& t) {
    wchar_t name[64];
    swprintf_s(name, L"typetide-%04u%02u%02u-%02u%02u%02u.log",
               t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    return name;
}

bool IsLogFileName(const std::wstring& name) {
    // typetide-YYYYMMDD-HHMMSS.log
    if (name.size() != 28 || name.rfind(L"typetide-", 0) != 0 || name.compare(24, 4, L".log") != 0 ||
        name[17] != L'-')
        return false;
    for (size_t i = 9; i < 24; ++i)
        if (i != 17 && !iswdigit(name[i])) return false;
    return true;
}

std::vector<std::wstring> FilesToPrune(std::vector<std::wstring> names, size_t keep) {
    names.erase(std::remove_if(names.begin(), names.end(),
                               [](const std::wstring& n) { return !IsLogFileName(n); }),
                names.end());
    std::sort(names.begin(), names.end());
    if (names.size() <= keep) return {};
    names.resize(names.size() - keep);
    return names;
}

std::string FormatLine(const SYSTEMTIME& t, DWORD threadId, Level level, const char* module,
                       const std::string& message) {
    char head[96];
    snprintf(head, sizeof(head), "%04u-%02u-%02u %02u:%02u:%02u.%03u [%lu] %s %s: ",
             t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds,
             (unsigned long)threadId, levelName(level), module ? module : "-");
    return head + message;
}

// ---------- Sink ----------

Sink::Sink(Options options) : options_(std::move(options)) {}

Sink::~Sink() {
    std::lock_guard lock(mutex_);
    closeFile();
}

void Sink::closeFile() {
    HANDLE h = file_.exchange(INVALID_HANDLE_VALUE);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    bytes_ = 0;
}

bool Sink::openFor(const SYSTEMTIME& t) {
    const std::wstring name = FileNameFor(t);
    for (size_t i = 0; i < options_.dirs.size(); ++i) {
        const std::wstring& dir = options_.dirs[i];
        SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);  // 递归建目录；已存在也无妨
        const std::wstring full = dir + L"\\" + name;
        HANDLE h = CreateFileW(full.c_str(), FILE_APPEND_DATA,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                               OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;

        LARGE_INTEGER size{};
        GetFileSizeEx(h, &size);
        bytes_ = (size_t)size.QuadPart;
        file_.store(h);
        path_ = full;
        dirIndex_ = (int)i;

        // 清理旧日志（当前文件最新，不会被选中）
        std::vector<std::wstring> names;
        WIN32_FIND_DATAW fd;
        HANDLE find = FindFirstFileW((dir + L"\\typetide-*.log").c_str(), &fd);
        if (find != INVALID_HANDLE_VALUE) {
            do {
                names.push_back(fd.cFileName);
            } while (FindNextFileW(find, &fd));
            FindClose(find);
        }
        for (const std::wstring& old : FilesToPrune(std::move(names), options_.keepFiles))
            if (old != name) DeleteFileW((dir + L"\\" + old).c_str());
        return true;
    }
    return false;
}

void Sink::write(Level level, const char* module, const std::string& message) {
    SYSTEMTIME t{};
    if (options_.clock) t = options_.clock();
    else GetLocalTime(&t);
    std::string line = FormatLine(t, GetCurrentThreadId(), level, module, message);
    line += "\r\n";

    std::lock_guard lock(mutex_);
    if (failed_) return;
    if (file_.load() != INVALID_HANDLE_VALUE && bytes_ >= options_.maxBytes) closeFile();
    if (file_.load() == INVALID_HANDLE_VALUE && !openFor(t)) {
        failed_ = true;
        return;
    }
    DWORD written = 0;
    // 无 CRT 缓冲：进程随后崩溃，这一行也已经在文件里
    WriteFile(file_.load(), line.data(), (DWORD)line.size(), &written, nullptr);
    bytes_ += written;
}

std::wstring Sink::path() const {
    std::lock_guard lock(mutex_);
    return path_;
}

int Sink::dirIndex() const {
    std::lock_guard lock(mutex_);
    return dirIndex_;
}

void Sink::writeRaw(const char* data, DWORD length) {
    HANDLE h = file_.load();
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(h, data, length, &written, nullptr);
    FlushFileBuffers(h);
}

// ---------- 全局日志 ----------

void Init() { (void)sink(); }

bool DebugEnabled() {
    int v = g_debug.load();
    if (v < 0) {
        v = envVar(L"TYPETIDE_DEBUG").empty() ? 0 : 1;
        g_debug.store(v);
    }
    return v == 1;
}

std::wstring CurrentPath() { return sink().path(); }

bool UsingFallbackDir() {
    return envVar(L"TYPETIDE_LOG_DIR").empty() && sink().dirIndex() > 0;
}

void VWrite(Level level, const char* module, const char* fmt, va_list args) {
    if (level == Level::Debug && !DebugEnabled()) return;
    sink().write(level, module, vformat(fmt, args));
}

void Write(Level level, const char* module, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    VWrite(level, module, fmt, args);
    va_end(args);
}

void Info(const char* module, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    VWrite(Level::Info, module, fmt, args);
    va_end(args);
}

void Warn(const char* module, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    VWrite(Level::Warn, module, fmt, args);
    va_end(args);
}

void Error(const char* module, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    VWrite(Level::Error, module, fmt, args);
    va_end(args);
}

void WriteFatalRaw(const char* line) {
    if (!g_sink || !line) return;
    g_sink->writeRaw(line, (DWORD)strlen(line));
}

} // namespace applog
