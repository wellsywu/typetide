#include "Handoff.h"
#include "Util.h"
#include <cwctype>
#include <vector>

namespace handoff {

namespace {

bool isChinese(Language language) { return language == Language::Chinese; }

std::wstring trimmed(const std::wstring& s) { return util::Trim(s); }

bool isSpaceLike(wchar_t c) {
    return c == L' ' || c == 0x3000 || c == 0x00A0;
}

/// 控制字符与 Unicode 行 / 段分隔符：换成空格
bool isControl(wchar_t c) {
    return c < 0x20 || c == 0x7F || c == 0x85 || c == 0x2028 || c == 0x2029;
}

bool isAsciiAlnum(wchar_t c) {
    return (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z');
}

/// cmd.exe / CommandLineToArgvW / PowerShell 都不特殊处理的 ASCII 符号
bool isSafeAsciiSymbol(wchar_t c) {
    return wcschr(L",.:?-_/'+=#@*~", c) != nullptr;
}

bool isSentenceEnd(wchar_t c) {
    return c == L'.' || c == L'?' || c == L'\x3002' /* 。 */ || c == 0xFF01 /* ！ */ || c == 0xFF1F /* ？ */;
}

} // namespace

std::wstring FullText(Language language, const std::wstring& original, const std::wstring& explanation) {
    if (isChinese(language))
        return L"以下是我在 TypeTide 中查到的内容，请基于它继续深入调研，用中文回答。\n\n原文：\n" +
               trimmed(original) + L"\n\n解释：\n" + trimmed(explanation);
    return L"Below is what I looked up in TypeTide. Please continue researching it in depth and answer in " +
           util::Widen(lang::PromptName(language)) + L".\n\nText:\n" + trimmed(original) +
           L"\n\nExplanation:\n" + trimmed(explanation);
}

std::string CondenseSystemPrompt(Language language) {
    return std::string("You turn a looked-up text and its explanation into a research brief for an AI agent "
                       "that will continue the research. Write it in ") +
           lang::PromptName(language) +
           " as one plain-text paragraph with no line breaks, quotation marks, Markdown or code: say what the "
           "text is, the key facts already known, and two or three open questions worth researching next. "
           "Keep it under 150 words. Output only the brief.";
}

std::wstring CondenseInput(const std::wstring& original, const std::wstring& explanation) {
    return L"Text:\n" + trimmed(original) + L"\n\nExplanation:\n" + trimmed(explanation);
}

std::wstring BriefText(Language language, const std::wstring& brief) {
    const std::wstring lead = isChinese(language)
        ? L"以下是我在 TypeTide 中查到的内容的调研简报，请基于它继续深入调研，用中文回答："
        : L"Below is a research brief from TypeTide. Continue researching it in depth and answer in " +
              util::Widen(lang::PromptName(language)) + L": ";
    return lead + trimmed(brief);
}

std::wstring CliPrompt(Language language, const std::wstring& brief) {
    return SanitizeArg(BriefText(language, brief));
}

std::wstring SanitizeArg(const std::wstring& text) {
    std::wstring out;
    out.reserve(text.size());
    bool pendingSpace = false;
    for (wchar_t c : text) {
        if (isControl(c) || isSpaceLike(c)) {
            pendingSpace = !out.empty();
            continue;
        }
        wchar_t mapped = c;
        if (c < 0x80 && !isAsciiAlnum(c) && !isSafeAsciiSymbol(c))
            mapped = (wchar_t)(c + 0xFEE0);  // ! " # … ~ → 全角（U+FF01–FF5E）
        if (pendingSpace) out += L' ';
        pendingSpace = false;
        out += mapped;
    }
    if (out.size() <= kMaxArgChars) return out;

    for (size_t i = kMaxArgChars; i-- > kMaxArgChars / 2;)
        if (isSentenceEnd(out[i])) return out.substr(0, i + 1);
    std::wstring cut = out.substr(0, kMaxArgChars);
    if (!cut.empty() && cut.back() >= 0xD800 && cut.back() <= 0xDBFF) cut.pop_back();  // 不拆代理对
    while (!cut.empty() && cut.back() == L' ') cut.pop_back();
    return cut;
}

std::wstring QuoteArg(const std::wstring& arg) {
    std::wstring out = L"\"";
    size_t backslashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') {
            ++backslashes;
            continue;
        }
        if (c == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
        } else {
            out.append(backslashes, L'\\');
        }
        out += c;
        backslashes = 0;
    }
    out.append(backslashes * 2, L'\\');
    out += L'"';
    return out;
}

bool IsBatchFile(const std::wstring& path) {
    if (path.size() < 4) return false;
    std::wstring ext = path.substr(path.size() - 4);
    for (auto& c : ext) c = (wchar_t)std::towlower(c);
    return ext == L".cmd" || ext == L".bat";
}

std::wstring Parameters(const std::wstring& program, const std::wstring& arg) {
    // /s：去掉最外层引号后原样执行；/d：不跑 AutoRun
    return IsBatchFile(program) ? L"/d /s /c \"" + QuoteArg(program) + L" " + QuoteArg(arg) + L"\""
                                : QuoteArg(arg);
}

std::wstring CommandLine(const std::wstring& program, const std::wstring& arg) {
    return (IsBatchFile(program) ? std::wstring(L"cmd.exe") : QuoteArg(program)) + L" " + Parameters(program, arg);
}

std::wstring PercentEncode(const std::wstring& text) {
    static const char* hex = "0123456789ABCDEF";
    std::wstring out;
    for (unsigned char b : util::Narrow(text)) {
        if (isAsciiAlnum(b) || b == '-' || b == '_' || b == '.' || b == '~') {
            out += (wchar_t)b;
        } else {
            out += L'%';
            out += (wchar_t)hex[b >> 4];
            out += (wchar_t)hex[b & 15];
        }
    }
    return out;
}

std::wstring ClaudeDesktopUrl(const std::wstring& text) {
    return L"claude://claude.ai/new?q=" + PercentEncode(text);
}

namespace {

bool isParamChar(wchar_t c) { return isAsciiAlnum(c) || c == L'-' || c == L'.' || c == L'_' || c == L'~'; }

bool isBlankRow(const LinkParam& p) { return p.name.empty() && p.value.empty(); }

/// 逐段遍历参数值：{字母} 是变量，其余是原样文本（不成对或含非字母的「{」也算文本）。
/// onText(text) / onVar(var, known) 返回 false 时停止，函数返回 false
template <typename Text, typename Var>
bool scanValue(const std::wstring& value, Text onText, Var onVar) {
    size_t pos = 0;
    while (pos < value.size()) {
        const size_t open = value.find(L'{', pos);
        if (open == std::wstring::npos) return onText(value.substr(pos));
        const size_t close = value.find(L'}', open + 1);
        bool letters = close != std::wstring::npos && close > open + 1;
        for (size_t i = open + 1; letters && i < close; ++i)
            letters = (value[i] >= L'a' && value[i] <= L'z') || (value[i] >= L'A' && value[i] <= L'Z');
        if (!letters) {
            if (!onText(value.substr(pos, open + 1 - pos))) return false;
            pos = open + 1;
            continue;
        }
        if (open > pos && !onText(value.substr(pos, open - pos))) return false;
        const std::wstring token = value.substr(open, close + 1 - open);
        LinkVar var = LinkVar::Prompt;
        bool known = false;
        for (size_t v = 0; v < kLinkVarCount && !known; ++v)
            if (token == LinkVarToken((LinkVar)v)) {
                var = (LinkVar)v;
                known = true;
            }
        if (!onVar(var, known)) return false;
        pos = close + 1;
    }
    return true;
}

bool anyText(const std::wstring&) { return true; }

/// 地址里已有的参数名（? 之后，按 & 分隔，取 = 之前）
std::vector<std::wstring> existingParams(const std::wstring& address) {
    std::vector<std::wstring> names;
    const size_t q = address.find(L'?');
    if (q == std::wstring::npos) return names;
    size_t begin = q + 1;
    while (begin < address.size()) {
        size_t end = address.find(L'&', begin);
        if (end == std::wstring::npos) end = address.size();
        const std::wstring pair = address.substr(begin, end - begin);
        if (!pair.empty()) names.push_back(pair.substr(0, pair.find(L'=')));
        begin = end + 1;
    }
    return names;
}

} // namespace

const wchar_t* LinkVarToken(LinkVar v) {
    switch (v) {
    case LinkVar::Prompt: return L"{prompt}";
    case LinkVar::Text: return L"{text}";
    case LinkVar::Dir: return L"{path}";
    case LinkVar::Lang: return L"{lang}";
    }
    return L"";
}

bool LinkUses(const LinkSpec& spec, LinkVar v) {
    bool used = false;
    for (const auto& p : spec.params)
        scanValue(p.value, anyText, [&](LinkVar var, bool known) {
            used = used || (known && var == v);
            return true;
        });
    return used;
}

std::wstring LinkScheme(const std::wstring& address) {
    const size_t colon = address.find(L':');
    if (colon == std::wstring::npos || colon < 2) return {};  // 单字母 = 盘符（C:\…）
    std::wstring scheme;
    for (size_t i = 0; i < colon; ++i) {
        const wchar_t c = address[i];
        const bool letter = (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z');
        const bool tail = (c >= L'0' && c <= L'9') || c == L'+' || c == L'-' || c == L'.';
        if (!letter && !(i > 0 && tail)) return {};
        scheme += (wchar_t)std::towlower(c);
    }
    return scheme;
}

LinkError ValidateLink(const LinkSpec& spec) {
    const std::wstring& address = spec.address;
    if (address.empty()) return LinkError::EmptyAddress;
    if (address.size() > kMaxLinkAddressChars) return LinkError::AddressTooLong;
    for (wchar_t c : address)
        if (c <= 0x20 || c == L'#' || isControl(c) || isSpaceLike(c)) return LinkError::AddressChars;
    const std::wstring scheme = LinkScheme(address);
    if (scheme.empty() || address.size() == scheme.size() + 1) return LinkError::NoScheme;
    // 本地文件 / 脚本 / 已知被滥用的系统协议
    static const wchar_t* blocked[] = {L"file", L"javascript", L"vbscript", L"data", L"about", L"shell",
                                       L"ms-msdt", L"search-ms", L"search", L"ms-officecmd", L"ms-word",
                                       L"ms-excel", L"ms-powerpoint", L"ms-appinstaller", L"ms-cxh",
                                       L"ms-cxh-full", L"mk", L"its", L"ms-its", L"hcp", L"res"};
    for (const wchar_t* b : blocked)
        if (scheme == b) return LinkError::BlockedScheme;

    if (spec.params.size() > kMaxLinkParams) return LinkError::TooManyParams;
    std::vector<std::wstring> seen = existingParams(address);
    bool any = false;
    for (const auto& p : spec.params) {
        if (isBlankRow(p)) continue;
        const std::wstring& name = p.name;
        if (name.empty() || name.size() > kMaxLinkParamChars) return LinkError::ParamName;
        for (wchar_t c : name)
            if (!isParamChar(c)) return LinkError::ParamName;
        for (const auto& other : seen)
            if (other == name) return LinkError::DuplicateParam;
        seen.push_back(name);
        if (p.value.empty() || p.value.size() > kMaxLinkValueChars) return LinkError::ParamValue;
        for (wchar_t c : p.value)
            if (isControl(c)) return LinkError::ParamValue;
        bool known = true;
        scanValue(p.value, anyText, [&](LinkVar, bool k) { return known = k; });
        if (!known) return LinkError::UnknownVar;
        any = true;
    }
    return any ? LinkError::None : LinkError::NoParam;
}

std::wstring BuildLink(const LinkSpec& spec, const LinkValues& values, bool encode) {
    std::wstring out = spec.address;
    const bool hasQuery = out.find(L'?') != std::wstring::npos;
    // 地址以 ? 或 & 结尾时直接接参数
    bool needSeparator = !(hasQuery && (out.back() == L'?' || out.back() == L'&'));
    wchar_t separator = hasQuery ? L'&' : L'?';
    for (const auto& p : spec.params) {
        if (p.name.empty()) continue;
        std::wstring value;
        const bool complete = scanValue(
            p.value,
            [&](const std::wstring& text) {
                value += text;
                return true;
            },
            [&](LinkVar var, bool known) {
                if (!known || values[var].empty()) return false;  // 用到的变量为空：整行不传
                value += values[var];
                return true;
            });
        if (!complete || value.empty()) continue;
        if (needSeparator) out += separator;
        needSeparator = true;
        separator = L'&';
        out += p.name + L"=" + (encode ? PercentEncode(value) : value);
    }
    return out;
}

std::wstring LinkText(const std::wstring& original) {
    std::wstring text = trimmed(original);
    if (text.size() <= kMaxLinkTextChars) return text;
    text.resize(kMaxLinkTextChars);
    if (text.back() >= 0xD800 && text.back() <= 0xDBFF) text.pop_back();  // 不拆代理对
    return text;
}

} // namespace handoff
