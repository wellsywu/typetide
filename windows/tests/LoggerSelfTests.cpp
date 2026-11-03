#include "SelfTests.h"
#include "Logger.h"
#include "TestSupport.h"
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using selftest::Check;

namespace {

std::wstring makeTempDir() {
    wchar_t base[MAX_PATH]{};
    GetTempPathW(MAX_PATH, base);
    wchar_t name[MAX_PATH];
    swprintf_s(name, L"%stypetide-logtest-%lu-%lu", base, GetCurrentProcessId(), GetTickCount());
    CreateDirectoryW(name, nullptr);
    return name;
}

std::vector<std::wstring> listLogs(const std::wstring& dir) {
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*.log").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return names;
    do {
        names.push_back(fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return names;
}

std::string readAll(const std::wstring& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

void removeTree(const std::wstring& dir) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            std::wstring n = fd.cFileName;
            if (n == L"." || n == L"..") continue;
            std::wstring full = dir + L"\\" + n;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) removeTree(full);
            else DeleteFileW(full.c_str());
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir.c_str());
}

SYSTEMTIME at(WORD hour, WORD minute, WORD second, WORD ms = 0) {
    SYSTEMTIME t{};
    t.wYear = 2026;
    t.wMonth = 11;
    t.wDay = 3;
    t.wHour = hour;
    t.wMinute = minute;
    t.wSecond = second;
    t.wMilliseconds = ms;
    return t;
}

} // namespace

void RunLoggerSelfTests() {
    printf("[logger]\n");

    Check(applog::FileNameFor(at(9, 32, 39)) == L"typetide-20261103-093239.log",
          "log file name uses the first record time to the second");
    Check(applog::IsLogFileName(L"typetide-20261103-093239.log"), "recognizes own log file name");
    Check(!applog::IsLogFileName(L"typetide-2026110-093239.log") && !applog::IsLogFileName(L"notes.log") &&
              !applog::IsLogFileName(L"typetide-20261103-093239.txt"),
          "ignores other file names");

    {
        std::vector<std::wstring> names;
        for (int i = 0; i < 22; ++i) names.push_back(applog::FileNameFor(at(9, 0, (WORD)i)));
        names.push_back(L"keep-me.log");
        auto prune = applog::FilesToPrune(names, 20);
        Check(prune.size() == 2 && prune[0] == applog::FileNameFor(at(9, 0, 0)) &&
                  prune[1] == applog::FileNameFor(at(9, 0, 1)),
              "prune keeps the newest 20 log files and ignores foreign files");
        Check(applog::FilesToPrune({applog::FileNameFor(at(9, 0, 0))}, 20).empty(), "nothing to prune under the limit");
    }

    {
        std::string line = applog::FormatLine(at(9, 32, 39, 291), 1234, applog::Level::Warn, "capture", "uia miss");
        Check(line == "2026-11-03 09:32:39.291 [1234] WARN  capture: uia miss", "line format", line);
    }

    const std::wstring root = makeTempDir();

    {
        // 第一条记录决定文件名；内容逐行落盘
        const std::wstring dir = root + L"\\basic";
        int tick = 0;
        applog::Sink::Options options;
        options.dirs = {dir};
        options.clock = [&tick] { return at(9, 32, (WORD)(39 + tick)); };
        applog::Sink sink(std::move(options));
        Check(sink.path().empty(), "no file before the first record");
        sink.write(applog::Level::Info, "app", "started");
        ++tick;
        sink.write(applog::Level::Error, "app", "boom");
        Check(sink.path() == dir + L"\\typetide-20261103-093239.log", "file named after the first record and dir created");
        const std::string content = readAll(sink.path());
        Check(content.find("INFO  app: started\r\n") != std::string::npos &&
                  content.find("ERROR app: boom\r\n") != std::string::npos,
              "records are appended line by line", content);
        Check(listLogs(dir).size() == 1, "later records stay in the same file");
    }

    {
        // 超过上限后下一条记录另起文件，文件名用那条记录的时间；只保留 keepFiles 个
        const std::wstring dir = root + L"\\rotate";
        int tick = 0;
        applog::Sink::Options options;
        options.dirs = {dir};
        options.maxBytes = 10;  // 每条记录都超过上限
        options.keepFiles = 3;
        options.clock = [&tick] { return at(10, 0, (WORD)tick); };
        applog::Sink sink(std::move(options));
        for (tick = 0; tick < 6; ++tick) sink.write(applog::Level::Info, "rotate", "line");
        auto logs = listLogs(dir);
        Check(logs.size() == 3, "rotation keeps only the newest files", std::to_string(logs.size()));
        Check(sink.path() == dir + L"\\" + applog::FileNameFor(at(10, 0, 5)), "rotated file named after its first record");
    }

    {
        // 首选目录不可写（父路径是个文件）→ 退回第二个目录
        const std::wstring blocker = root + L"\\blocker";
        HANDLE f = CreateFileW(blocker.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
        applog::Sink::Options options;
        options.dirs = {blocker + L"\\log", root + L"\\fallback"};
        applog::Sink sink(std::move(options));
        sink.write(applog::Level::Info, "app", "hello");
        Check(sink.dirIndex() == 1 && listLogs(root + L"\\fallback").size() == 1,
              "falls back to the next directory when the first is not writable");
        DeleteFileW(blocker.c_str());
    }

    {
        // 所有目录都不可写：静默丢弃，不崩溃
        applog::Sink::Options options;
        options.dirs = {L"Z:\\definitely\\missing\\\x01"};
        applog::Sink sink(std::move(options));
        sink.write(applog::Level::Info, "app", "dropped");
        sink.writeRaw("raw\r\n", 5);
        Check(sink.path().empty() && sink.dirIndex() == -1, "unwritable directories drop records quietly");
    }

    removeTree(root);
}
