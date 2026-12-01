//
//  Handoff.h — 解释转交到其他 Agent 工具：交接文本、精简提示词、命令行参数清洗与引号、
//  Claude Desktop 链接、自定义链接目标的校验与拼接。纯函数，与 macOS 共用 contracts（handoffCases）。
//
//  防注入：交给 CLI 的参数先经 SanitizeArg（控制字符 → 空格，危险 ASCII 符号 → 全角），
//  再由 CommandLine 加引号；.cmd / .bat 壳会被 cmd.exe 再解析一遍，只靠引号防不住。
//
#pragma once
#include "Language.h"
#include <string>
#include <vector>

namespace handoff {

/// CLI 参数上限（字符，远低于 cmd.exe 的 8191）
constexpr size_t kMaxArgChars = 2000;
/// claude:// 链接总长上限；超过改用精简版（上限需实测，保守取值）
constexpr size_t kMaxUrlChars = 8000;

/// 交接全文（粘贴 / Claude Desktop）：开场指令 + 原文 + 解释，按解释语言写标签
std::wstring FullText(Language language, const std::wstring& original, const std::wstring& explanation);

/// 精简任务：系统提示词（输出一段纯文本调研简报，用解释语言）
std::string CondenseSystemPrompt(Language language);
/// 精简任务：用户内容（原文 + 解释）
std::wstring CondenseInput(const std::wstring& original, const std::wstring& explanation);

/// 简报交接文本：开场指令 + 简报（Claude Desktop 链接用，未清洗）
std::wstring BriefText(Language language, const std::wstring& brief);
/// CLI 参数：SanitizeArg(BriefText)
std::wstring CliPrompt(Language language, const std::wstring& brief);

/// 命令行参数清洗：控制字符 / 行分隔符 → 空格；字母、数字、非 ASCII、安全 ASCII 符号保留；
/// 其余 ASCII 符号 → 全角；空白折叠；超过 kMaxArgChars 时在句末截断（不足一半则硬截）
std::wstring SanitizeArg(const std::wstring& text);

/// 按 CommandLineToArgvW 规则给一个参数加引号（总是加引号）
std::wstring QuoteArg(const std::wstring& arg);

/// 是否批处理（.cmd / .bat，需经 cmd.exe 启动）
bool IsBatchFile(const std::wstring& path);

/// 启动参数（不含程序本身）：exe 为 "参数"；批处理为 /d /s /c ""程序" "参数""（交给 cmd.exe）。
/// 参数须已清洗（不含 " % ! 等）
std::wstring Parameters(const std::wstring& program, const std::wstring& arg);
/// 完整命令行：exe 为 "程序" "参数"；批处理为 cmd.exe /d /s /c ""程序" "参数""
std::wstring CommandLine(const std::wstring& program, const std::wstring& arg);

/// claude://claude.ai/new?q=<UTF-8 百分号编码>（只预填，不自动发送）
std::wstring ClaudeDesktopUrl(const std::wstring& text);

// ---------- 链接（协议）目标 ----------
//  用户按目标填写「参数名 = 值」行；值是固定文本，可含 TypeTide 定义的变量 {prompt} {text} {path} {lang}。
//  变量替换后整个值百分号编码，地址只校验不改写：值里的 & # ? = 无法注入参数或改路径。

/// 链接地址上限（字符）
constexpr size_t kMaxLinkAddressChars = 1024;
/// 参数名上限（字符）
constexpr size_t kMaxLinkParamChars = 64;
/// 参数值（替换前）上限（字符）
constexpr size_t kMaxLinkValueChars = 256;
/// 参数行上限
constexpr size_t kMaxLinkParams = 6;
/// 「原文」变量上限（字符，超出截断；中文编码后约 9 倍长）
constexpr size_t kMaxLinkTextChars = 500;

/// 变量：转交内容 / 原文 / 工作目录 / 语言
enum class LinkVar { Prompt, Text, Dir, Lang };
constexpr size_t kLinkVarCount = 4;
/// 变量在参数值里的写法：{prompt} {text} {path} {lang}
const wchar_t* LinkVarToken(LinkVar v);

struct LinkParam {
    std::wstring name;   // 参数名
    std::wstring value;  // 固定文本，可含 {变量}
};

struct LinkSpec {
    std::wstring address;           // 协议 + 路径（可带固定参数），如 codex://threads/new
    std::vector<LinkParam> params;  // 按行顺序拼接；参数名和值都空的行忽略
};

struct LinkValues {
    std::wstring values[kLinkVarCount];  // 按 LinkVar 下标；空值不传
    std::wstring& operator[](LinkVar v) { return values[(size_t)v]; }
    const std::wstring& operator[](LinkVar v) const { return values[(size_t)v]; }
};

enum class LinkError {
    None,
    EmptyAddress,
    AddressTooLong,
    AddressChars,    // 含空白、控制字符或 #
    NoScheme,        // 不是「协议名:」开头（单字母视为盘符）
    BlockedScheme,   // file: / javascript: / ms-msdt: …
    ParamName,       // 参数名为空（值不空）、含非法字符或超长
    DuplicateParam,  // 参数名重复，或与地址里已有参数重名
    NoParam,         // 一行参数都没填
    ParamValue,      // 值为空（参数名不空）、超长或含控制字符
    UnknownVar,      // 值里有未定义的 {变量}
    TooManyParams,   // 超过 kMaxLinkParams 行
};

/// 协议名（小写）；不是合法协议开头返回空
std::wstring LinkScheme(const std::wstring& address);
LinkError ValidateLink(const LinkSpec& spec);
/// 是否有参数行用到该变量
bool LinkUses(const LinkSpec& spec, LinkVar v);
/// 拼接：地址 + ?/& + 参数名=值（变量替换后百分号编码），按行顺序。
/// 用到的变量为空（或替换后为空）的行不传。调用前须 ValidateLink；encode = false 只用于设置页预览
std::wstring BuildLink(const LinkSpec& spec, const LinkValues& values, bool encode = true);
/// UTF-8 百分号编码（只保留 A-Z a-z 0-9 - . _ ~）
std::wstring PercentEncode(const std::wstring& text);
/// 「原文」变量：去首尾空白，超过 kMaxLinkTextChars 截断（不拆代理对）
std::wstring LinkText(const std::wstring& original);

} // namespace handoff
