//
//  ReadText.cpp — 见 ReadText.h。规则改动需同步 macOS ReadText.swift 与 contracts。
//
#include "ReadText.h"
#include <windows.h>
#include <vector>

namespace readtext {
namespace {

constexpr size_t kShortLine = 25;         // 更短且下一行非小写开头：视为标题/地址/诗行，不合并
constexpr size_t kLongParagraphCJK = 150;
constexpr size_t kLongParagraphOther = 450;
constexpr size_t kChunkCJK = 80;
constexpr size_t kChunkOther = 200;
constexpr size_t kMaxWord = 40;
constexpr size_t kMaxPhonetic = 60;
constexpr size_t kPendingLimit = 80;

bool isCJK(wchar_t c) {
    return (c >= 0x2E80 && c <= 0x9FFF) ||   // 部首、CJK 符号、假名、注音、统一汉字
           (c >= 0xAC00 && c <= 0xD7AF) ||   // 韩文音节
           (c >= 0xF900 && c <= 0xFAFF) ||   // 兼容汉字
           (c >= 0xFF00 && c <= 0xFFEF);     // 全角
}

bool isNoSpaceScript(wchar_t c) {
    return isCJK(c) || (c >= 0x0E00 && c <= 0x0E7F) || (c >= 0x1100 && c <= 0x11FF);  // + 泰文、韩文字母
}

bool isSpace(wchar_t c) { return c == L' ' || c == L'\t' || c == 0x00A0 || c == 0x3000; }
bool isLetter(wchar_t c) { return IsCharAlphaW(c) != FALSE; }
bool isLower(wchar_t c) { return IsCharLowerW(c) != FALSE; }

bool isClosing(wchar_t c) {
    return c == L')' || c == L']' || c == L'"' || c == L'\'' || c == 0x201D || c == 0x2019 ||
           c == 0x300D || c == 0x300F || c == 0xFF09 || c == 0x3011;
}

bool isLineTerminator(wchar_t c) {
    return c == L'.' || c == L'!' || c == L'?' || c == L':' || c == L';' || c == 0x2026 ||
           c == 0x3002 || c == 0xFF01 || c == 0xFF1F || c == 0xFF1A || c == 0xFF1B;
}

std::wstring_view rtrim(std::wstring_view s) {
    while (!s.empty() && (isSpace(s.back()) || s.back() == L'\r')) s.remove_suffix(1);
    return s;
}

std::wstring_view ltrim(std::wstring_view s) {
    while (!s.empty() && isSpace(s.front())) s.remove_prefix(1);
    return s;
}

std::wstring_view trimAll(std::wstring_view s) {
    while (!s.empty() && (isSpace(s.front()) || s.front() == L'\n' || s.front() == L'\r')) s.remove_prefix(1);
    while (!s.empty() && (isSpace(s.back()) || s.back() == L'\n' || s.back() == L'\r')) s.remove_suffix(1);
    return s;
}

bool isBlank(std::wstring_view line) { return ltrim(line).empty(); }

bool isCode(std::wstring_view line) {
    return !line.empty() && (line.front() == L'\t' || line.substr(0, 4) == L"    ");
}

bool isListItem(std::wstring_view line) {
    line = ltrim(line);
    if (line.empty()) return false;
    const wchar_t c = line.front();
    if (c == L'-' || c == L'*' || c == L'+' || c == 0x2022 || c == 0x00B7 || c == 0x25AA || c == 0x25E6)
        return line.size() > 1 && isSpace(line[1]);
    size_t i = 0;
    while (i < line.size() && i < 3 && line[i] >= L'0' && line[i] <= L'9') ++i;
    if (i == 0 && line.size() >= 2 && ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z'))) i = 1;
    if (i == 0 || i >= line.size()) return false;
    const wchar_t m = line[i];
    if (m == 0x3001) return true;  // 1、
    return (m == L'.' || m == L')') && i + 1 < line.size() && isSpace(line[i + 1]);
}

bool endsSentence(std::wstring_view line) {
    while (!line.empty() && isClosing(line.back())) line.remove_suffix(1);
    return !line.empty() && isLineTerminator(line.back());
}

bool shouldJoin(std::wstring_view prev, std::wstring_view next) {
    if (isBlank(prev) || isBlank(next)) return false;
    if (isCode(prev) || isCode(next) || isListItem(next)) return false;
    if (endsSentence(prev)) return false;
    const std::wstring_view n = ltrim(next);
    if (ltrim(prev).size() < kShortLine && !isLower(n.front())) return false;
    return true;
}

std::vector<std::wstring_view> splitLines(std::wstring_view s) {
    std::vector<std::wstring_view> lines;
    size_t start = 0;
    for (size_t i = 0; i <= s.size(); ++i) {
        if (i == s.size() || s[i] == L'\n') {
            lines.push_back(s.substr(start, i - start));
            start = i + 1;
        }
    }
    return lines;
}

std::vector<std::wstring_view> splitParagraphs(std::wstring_view s) {
    std::vector<std::wstring_view> paragraphs;
    size_t start = 0, i = 0;
    while (i < s.size()) {
        if (s[i] == L'\n') {
            // 换行后只有空白再换行 = 段落分隔
            size_t j = i + 1;
            while (j < s.size() && isSpace(s[j])) ++j;
            if (j < s.size() && s[j] == L'\n') {
                paragraphs.push_back(s.substr(start, i - start));
                while (j < s.size() && (s[j] == L'\n' || isSpace(s[j]))) ++j;
                start = i = j;
                continue;
            }
        }
        ++i;
    }
    paragraphs.push_back(s.substr(start));
    return paragraphs;
}

bool isAbbreviation(std::wstring_view before) {
    size_t b = before.size();
    while (b > 0 && (isLetter(before[b - 1]) || before[b - 1] == L'.')) --b;
    const std::wstring_view word = before.substr(b);
    if (word.size() == 1) return true;  // 单字母缩写 / 首字母
    static const wchar_t* kList[] = {L"Mr", L"Mrs", L"Ms", L"Dr", L"Prof", L"St", L"vs", L"etc",
                                     L"e.g", L"i.e", L"Inc", L"Ltd", L"No", L"Fig", L"Jr", L"Sr"};
    for (const wchar_t* a : kList)
        if (word == a) return true;
    return false;
}

struct Sentence {
    std::wstring_view text;
    bool complete;
};

std::vector<Sentence> splitSentences(std::wstring_view p, bool streaming) {
    std::vector<Sentence> out;
    size_t start = 0;
    for (size_t i = 0; i < p.size(); ++i) {
        const wchar_t c = p[i];
        const bool cjkEnd = c == 0x3002 || c == 0xFF01 || c == 0xFF1F;
        const bool latinEnd = c == L'.' || c == L'!' || c == L'?';
        if (!cjkEnd && !latinEnd) continue;
        size_t end = i + 1;
        while (end < p.size() && (isClosing(p[end]) || p[end] == c)) ++end;
        if (latinEnd) {
            if (end < p.size() && !isSpace(p[end])) continue;  // 3.14、a.b
            if (c == L'.' && isAbbreviation(p.substr(start, i - start))) continue;
        }
        if (end == p.size() && streaming) break;  // 末尾的句号可能还没写完（如小数）
        const std::wstring_view sentence = trimAll(p.substr(start, end - start));
        if (!sentence.empty()) out.push_back({sentence, true});
        start = end;
        i = end - 1;
    }
    const std::wstring_view tail = trimAll(p.substr(start));
    if (!tail.empty()) out.push_back({tail, false});
    return out;
}

std::wstring paragraphizeOne(std::wstring_view p, bool streaming) {
    if (p.find(L'\n') != std::wstring_view::npos) return std::wstring(p);  // 已有结构（列表等）
    size_t cjk = 0;
    for (wchar_t c : p) cjk += isCJK(c) ? 1 : 0;
    const bool cjkText = cjk * 3 > p.size();
    if (p.size() < (cjkText ? kLongParagraphCJK : kLongParagraphOther)) return std::wstring(p);
    const size_t target = cjkText ? kChunkCJK : kChunkOther;

    std::vector<std::wstring> chunks;
    std::wstring cur;
    for (const Sentence& s : splitSentences(p, streaming)) {
        if (!cur.empty() && !isCJK(cur.back()) && !isCJK(s.text.front())) cur += L' ';
        cur += s.text;
        if (s.complete && cur.size() >= target) {
            chunks.push_back(std::move(cur));
            cur.clear();
        }
    }
    if (!cur.empty()) {
        if (!streaming && !chunks.empty() && cur.size() < target / 3) {
            std::wstring& last = chunks.back();
            if (!isCJK(last.back()) && !isCJK(cur.front())) last += L' ';
            last += cur;
        } else {
            chunks.push_back(std::move(cur));
        }
    }
    std::wstring out;
    for (size_t i = 0; i < chunks.size(); ++i) {
        if (i) out += L"\n\n";
        out += chunks[i];
    }
    return out;
}

} // namespace

std::wstring Normalize(std::wstring_view text) {
    std::wstring s;
    s.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        const wchar_t c = text[i];
        if (c == L'\r') {
            s += L'\n';
            if (i + 1 < text.size() && text[i + 1] == L'\n') ++i;
        } else if (c == 0x2028 || c == 0x2029) {
            s += L'\n';
        } else {
            s += c;
        }
    }
    if (s.find(L"```") != std::wstring::npos) return std::wstring(trimAll(s));

    const auto lines = splitLines(s);
    std::wstring out;
    out.reserve(s.size());
    bool pendingBlank = false;
    std::wstring_view prev;  // 上一条物理行
    bool started = false;
    for (std::wstring_view raw : lines) {
        const std::wstring_view line = rtrim(raw);
        if (isBlank(line)) {
            pendingBlank = started;  // 连续空行折叠成一个段落分隔
            prev = {};
            continue;
        }
        if (!started) {
            out += line;
            started = true;
        } else if (pendingBlank) {
            out += L"\n\n";
            out += line;
        } else if (shouldJoin(prev, line)) {
            const std::wstring_view next = ltrim(line);
            if (out.size() >= 2 && out.back() == L'-' && isLetter(out[out.size() - 2]) && isLower(next.front())) {
                out.pop_back();  // experi-\nment → experiment
            } else if (!isCJK(out.back()) && !isCJK(next.front())) {
                out += L' ';
            }
            out += next;
        } else {
            out += L'\n';
            out += line;
        }
        pendingBlank = false;
        prev = line;
    }
    return out;
}

std::wstring Paragraphize(std::wstring_view text, bool streaming) {
    const auto paragraphs = splitParagraphs(text);
    std::wstring out;
    out.reserve(text.size() + 16);
    for (size_t i = 0; i < paragraphs.size(); ++i) {
        // 段间统一成一个空行；流式时最后一段的尾部空白原样保留，方便后续增量衔接
        const bool last = i + 1 == paragraphs.size();
        std::wstring_view p = paragraphs[i];
        if (!(last && streaming)) p = rtrim(p);
        if (i) out += L"\n\n";
        out += paragraphizeOne(p, streaming && last);
    }
    return out;
}

bool IsSingleWord(std::wstring_view text) {
    const std::wstring_view w = trimAll(text);
    if (w.empty() || w.size() > kMaxWord) return false;
    bool letter = false;
    for (size_t i = 0; i < w.size(); ++i) {
        const wchar_t c = w[i];
        if (c >= 0xD800 && c <= 0xDFFF) return false;
        if (c == L'\'' || c == 0x2019 || c == L'-') {
            if (i == 0 || i + 1 == w.size()) return false;
            continue;
        }
        if (!isLetter(c) || isNoSpaceScript(c)) return false;
        letter = true;
    }
    return letter;
}

PhoneticSplit SplitPhoneticLine(std::wstring_view raw, bool finished) {
    PhoneticSplit r;
    size_t start = 0;
    while (start < raw.size() && (isSpace(raw[start]) || raw[start] == L'\n' || raw[start] == L'\r')) ++start;
    if (start == raw.size()) {
        r.pending = !finished;
        return r;
    }
    const wchar_t open = raw[start];
    if (open != L'/' && open != L'[') {
        r.body = std::wstring(raw);
        return r;
    }
    const wchar_t close = open == L'/' ? L'/' : L']';
    size_t end = start + 1;
    while (end < raw.size() && raw[end] != close && raw[end] != L'\n') ++end;
    if (end < raw.size() && raw[end] == close && end - start - 1 >= 1 && end - start - 1 <= kMaxPhonetic) {
        // 读音可能有第二个：/rɛd/, /rid/ —— 同一行里的其余部分若仍是音标则一并收下
        size_t lineEnd = raw.find(L'\n', end);
        if (!finished && lineEnd == std::wstring_view::npos && raw.size() - start <= kPendingLimit) {
            r.pending = true;  // 首行还没写完（可能还有第二个读音）
            return r;
        }
        std::wstring_view restOfLine = raw.substr(end + 1, lineEnd == std::wstring_view::npos
                                                               ? std::wstring_view::npos : lineEnd - end - 1);
        size_t phonEnd = end + 1;
        std::wstring_view more = ltrim(restOfLine);
        if (!more.empty() && (more.front() == L',' || more.front() == L';')) {
            std::wstring_view m2 = ltrim(more.substr(1));
            if (!m2.empty() && m2.front() == open) {
                size_t c2 = m2.find(close, 1);
                if (c2 != std::wstring_view::npos && c2 <= kMaxPhonetic)
                    phonEnd = (size_t)(m2.data() - raw.data()) + c2 + 1;
            }
        }
        r.phonetic = std::wstring(raw.substr(start, phonEnd - start));
        r.body = std::wstring(trimAll(raw.substr(phonEnd)));
        return r;
    }
    if (!finished && (end == raw.size()) && end - start <= kPendingLimit) {
        r.pending = true;  // 首个音标还没闭合
        return r;
    }
    r.body = std::wstring(raw);
    return r;
}

} // namespace readtext
