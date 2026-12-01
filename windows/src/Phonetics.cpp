//
//  Phonetics.cpp — 见 Phonetics.h。
//
#include "Phonetics.h"
#include "resource.h"
#include "Util.h"

namespace phonetics {
namespace {

std::string_view resourceData() {
    static const std::string_view data = [] {
        HMODULE module = GetModuleHandleW(nullptr);
        HRSRC res = FindResourceW(module, MAKEINTRESOURCEW(IDR_PHONETICS_EN), MAKEINTRESOURCEW(10) /*RT_RCDATA*/);
        if (!res) return std::string_view();
        HGLOBAL handle = LoadResource(module, res);
        const void* bytes = handle ? LockResource(handle) : nullptr;  // 进程生命周期内有效
        return bytes ? std::string_view(static_cast<const char*>(bytes), SizeofResource(module, res))
                     : std::string_view();
    }();
    return data;
}

/// 词典只收 ASCII 小写字母、' 和 -：其他字符直接判定查不到
std::optional<std::string> keyFor(std::wstring_view word) {
    std::string key;
    key.reserve(word.size());
    for (wchar_t c : word) {
        if (c >= L'A' && c <= L'Z') c = c - L'A' + L'a';
        if (c == 0x2019) c = L'\'';
        if (!((c >= L'a' && c <= L'z') || c == L'\'' || c == L'-')) return std::nullopt;
        key += static_cast<char>(c);
    }
    if (key.empty()) return std::nullopt;
    return key;
}

} // namespace

std::optional<std::string> LookupIn(std::string_view data, std::string_view key) {
    size_t lo = 0, hi = data.size();
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        size_t lineStart = data.rfind('\n', mid == 0 ? 0 : mid - 1);
        lineStart = (lineStart == std::string_view::npos || lineStart < lo) ? lo : lineStart + 1;
        size_t lineEnd = data.find('\n', lineStart);
        if (lineEnd == std::string_view::npos) lineEnd = data.size();
        std::string_view line = data.substr(lineStart, lineEnd - lineStart);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);  // 容忍 CRLF 检出
        const size_t tab = line.find('\t');
        const std::string_view word = line.substr(0, tab);
        const int cmp = key.compare(word);
        if (cmp == 0) {
            if (tab == std::string_view::npos) return std::nullopt;
            return std::string(line.substr(tab + 1));
        }
        if (cmp < 0) hi = lineStart;
        else lo = lineEnd + 1;
    }
    return std::nullopt;
}

std::optional<std::wstring> Lookup(std::wstring_view word) {
    auto key = keyFor(word);
    if (!key) return std::nullopt;
    auto raw = LookupIn(resourceData(), *key);
    if (!raw || raw->empty()) return std::nullopt;
    // "rɛd\trid" → "/rɛd/, /rid/"
    std::wstring out;
    size_t start = 0;
    const std::wstring w = util::Widen(*raw);
    while (start <= w.size()) {
        size_t tab = w.find(L'\t', start);
        if (tab == std::wstring::npos) tab = w.size();
        if (tab > start) {
            if (!out.empty()) out += L", ";
            out += L'/' + w.substr(start, tab - start) + L'/';
        }
        start = tab + 1;
    }
    return out;
}

} // namespace phonetics
