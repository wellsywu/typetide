//
//  Logger.h — 运行日志。
//  位置：<exe 目录>\log\，写不进（例如装在 Program Files）退回 %LOCALAPPDATA%\TypeTide\log\；
//  TYPETIDE_LOG_DIR 环境变量可覆盖（自检用）。
//  文件名取该文件第一条记录的本地时间：typetide-YYYYMMDD-HHMMSS.log；超过 5MB 另起一个，只留最近 20 个。
//  INFO / WARN / ERROR / FATAL 总是写；DEBUG 只在设置 TYPETIDE_DEBUG 时写（util::Log 走 DEBUG）。
//  不记录选中文字、译文与密钥 —— 只记长度、进程名、错误码这类排查信息。
//
#pragma once
#include <windows.h>
#include <atomic>
#include <cstdarg>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace applog {

enum class Level { Debug, Info, Warn, Error, Fatal };

/// typetide-YYYYMMDD-HHMMSS.log
std::wstring FileNameFor(const SYSTEMTIME& t);
/// 是否本模块生成的日志文件名
bool IsLogFileName(const std::wstring& name);
/// 只留最新 keep 个日志文件（文件名含时间戳，字典序即时间序）；返回应删除的文件名。非日志文件不动。
std::vector<std::wstring> FilesToPrune(std::vector<std::wstring> names, size_t keep);
/// 一行日志（不含换行）：2026-11-03 09:32:39.291 [1234] INFO  module: message
std::string FormatLine(const SYSTEMTIME& t, DWORD threadId, Level level, const char* module,
                       const std::string& message);

/// 一个日志输出目标（全局日志用一个；自检可以单独建一个指向临时目录）
class Sink {
public:
    struct Options {
        std::vector<std::wstring> dirs;        // 依次尝试，第一个能建文件的胜出
        size_t maxBytes = 5 * 1024 * 1024;     // 单文件上限，超过后下一条记录起新文件
        size_t keepFiles = 20;
        std::function<SYSTEMTIME()> clock;     // 空 = GetLocalTime（自检注入）
    };
    explicit Sink(Options options);
    ~Sink();
    Sink(const Sink&) = delete;
    Sink& operator=(const Sink&) = delete;

    void write(Level level, const char* module, const std::string& message);
    /// 当前文件完整路径（还没写过 = 空）
    std::wstring path() const;
    /// 实际使用的目录在 dirs 中的下标（-1 = 还没打开 / 全部失败）
    int dirIndex() const;
    /// 崩溃路径：不加锁、不分配堆，直接追加到当前文件
    void writeRaw(const char* data, DWORD length);

private:
    bool openFor(const SYSTEMTIME& t);
    void closeFile();

    Options options_;
    mutable std::mutex mutex_;
    std::atomic<HANDLE> file_{INVALID_HANDLE_VALUE};
    std::wstring path_;
    int dirIndex_ = -1;
    size_t bytes_ = 0;
    bool failed_ = false;   // 所有目录都打不开：本次进程不再尝试
};

/// 建全局日志（进程启动尽早调一次；未调用时首条日志会自动调用）
void Init();
bool DebugEnabled();
/// 全局日志当前文件路径
std::wstring CurrentPath();
/// 全局日志是否退回到了 %LOCALAPPDATA%（exe 目录不可写）
bool UsingFallbackDir();

void Write(Level level, const char* module, const char* fmt, ...);
void VWrite(Level level, const char* module, const char* fmt, va_list args);
void Info(const char* module, const char* fmt, ...);
void Warn(const char* module, const char* fmt, ...);
void Error(const char* module, const char* fmt, ...);

/// 崩溃路径专用：line 已带换行；不加锁、不分配堆
void WriteFatalRaw(const char* line);

} // namespace applog
