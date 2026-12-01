//
//  HandoffLaunch.h — 解释转交的系统侧：发现目标（Claude Desktop / ChatGPT 协议、claude / codex CLI、
//  自定义链接与 exe）、启动（新控制台 / 协议链接 / 桌面程序）、桌面程序的校验后自动粘贴。
//
//  Targets() 在主线程调用（读设置快照）；RunAsync 在工作线程执行，结果 PostMessage 回主线程。
//  TypeTide 以管理员运行时，经资源管理器以普通权限启动目标（子进程不继承管理员权限）。
//  日志只记目标类型、结果与耗时，不记内容、命令行和程序名。
//
#pragma once
#include <windows.h>
#include "Settings.h"
#include <string>
#include <vector>

namespace handofflaunch {

/// ChatGPT / Link 都是链接目标（ChatGPT 内置参数，Link 来自自定义设置）
enum class Kind { ClaudeDesktop, ChatGpt, ClaudeCode, Codex, App, Link };

/// 目标不可用的原因（菜单置灰时标注）
enum class Unavailable { None, NotInstalled, ProgramMissing, BadLink };

struct Target {
    Kind kind = Kind::App;
    std::wstring label;      // 菜单显示名
    std::wstring program;    // 解析后的程序路径（链接目标为空）
    bool autoSend = false;   // 自定义程序：粘贴后按 Enter
    bool available = false;  // 已检测到 / 程序存在 / 链接有效且协议已注册
    Unavailable reason = Unavailable::None;
    handoff::LinkSpec link;  // 链接目标：地址与参数名
    bool promptBrief = false;  // 链接目标：转交内容用精简简报
    std::wstring dir;          // 目标自己的工作目录（设置原值，可能为空或不存在；Claude Desktop / 程序不用）
};

/// 内置 Claude Desktop 的链接参数（claude://claude.ai/new?q=…）
handoff::LinkSpec ClaudeDesktopLink();
/// 内置 ChatGPT 桌面版的链接参数（codex://threads/new?prompt=…&path=…）
handoff::LinkSpec ChatGptLink();
/// 是否链接目标（Claude Desktop / ChatGPT / 自定义链接）
bool IsLink(Kind kind);

/// 是否用到工作目录：Claude Code / Codex（启动目录）、链接里用了 {path}（ChatGPT 内置用了）
bool UsesWorkDir(const Target& target);

/// 菜单目标：已启用的内置目标（含未检测到的，available = false）+ 已填名称的自定义目标
std::vector<Target> Targets(const Settings& s);

/// CLI 路径：configured 非空则用它（不存在返回空）；否则在 PATH 与常见安装位置找 name.exe / name.cmd
std::wstring ResolveCli(const wchar_t* name, const std::wstring& configured);
/// 协议是否有系统处理程序（http / https 视为总有）
bool ProtocolRegistered(const std::wstring& scheme);
/// claude:// 协议是否已注册（Claude Desktop）
bool ClaudeDesktopInstalled();
/// codex:// 协议是否已注册（ChatGPT 桌面版）
bool ChatGptInstalled();
/// 没有设置目录时的工作目录：~/.typetide（%USERPROFILE%\.typetide；只返回路径，不创建）
std::wstring TypeTideFolder();
/// 工作目录：目标目录 → 默认目录 → ~/.typetide → 用户目录；前两级存在或可创建（CanCreateDir）即用。
/// create = true（转交时）：不存在的目录逐级创建，建不了才退到下一级；
/// create = false（设置页显示）：只判断，不创建（返回转交时会用的目录）
std::wstring WorkDir(const std::wstring& targetDir, const std::wstring& defaultDir, bool create);
/// 同上，用户目录由调用方给出（自检用临时目录代替）
std::wstring ResolveWorkDir(const std::wstring& targetDir, const std::wstring& defaultDir,
                            const std::wstring& home, bool create);
/// 路径是否为已存在的目录
bool DirExists(const std::wstring& path);
/// 不存在时能否自动创建：本地盘符开头的完整路径（固定 / 可移动 / RAM 盘），不含网络路径和映射网络盘
bool CanCreateDir(const std::wstring& path);

enum class Outcome { Launched, Pasted, Copied, Failed };
struct Result {
    Outcome outcome = Outcome::Failed;
    std::wstring message;  // 弹窗提示（已本地化）
};

struct Job {
    Target target;
    /// 链接目标：完整链接；CLI：已清洗的参数；自定义程序：要粘贴的全文
    std::wstring payload;
    /// 非空 = 先把它复制到剪贴板（链接放不下内容时的兜底）
    std::wstring clipboardText;
    std::wstring workDir;
};

/// 工作线程执行；完成后 PostMessage(notify, msg, 0, (LPARAM)new Result)（接收方释放）
void RunAsync(Job job, HWND notify, UINT msg);

} // namespace handofflaunch
