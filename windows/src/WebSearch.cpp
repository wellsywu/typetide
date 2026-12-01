#include "WebSearch.h"
#include "Http.h"
#include "Json.h"
#include "Util.h"

namespace websearch {

namespace {

bool isSpace(wchar_t c) {
    return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == 0x3000 || c == 0x00A0;
}

/// 连续空白折叠为一个空格并去首尾
std::wstring collapse(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size());
    bool pendingSpace = false;
    for (wchar_t c : s) {
        if (isSpace(c)) {
            pendingSpace = !out.empty();
            continue;
        }
        if (pendingSpace) out += L' ';
        pendingSpace = false;
        out += c;
    }
    return out;
}

std::wstring cut(const std::wstring& s, size_t max) {
    return s.size() <= max ? s : s.substr(0, max);
}

std::string clean(const std::string& s, size_t max) {
    return util::Narrow(cut(collapse(util::Widen(s)), max));
}

Result makeResult(const std::string& title, const std::string& url, const std::string& snippet,
                  const std::string& date) {
    Result r;
    r.url = util::Trim(url);
    r.title = clean(title, 200);
    r.snippet = clean(snippet, kMaxSnippetChars);
    r.date = util::Trim(date);
    return r;
}

} // namespace

const char* ProviderCode(Provider p) {
    switch (p) {
    case Provider::Tavily: return "tavily";
    case Provider::Bocha: return "bocha";
    case Provider::Off: break;
    }
    return "off";
}

std::optional<Provider> ProviderFromCode(const std::string& code) {
    if (code == "off") return Provider::Off;
    if (code == "tavily") return Provider::Tavily;
    if (code == "bocha") return Provider::Bocha;
    return std::nullopt;
}

std::wstring BuildQuery(const std::wstring& text) {
    const std::wstring s = collapse(text);
    if (s.size() <= kMaxQueryChars) return s;
    static const std::wstring enders = L"。！？.!?";
    for (size_t i = kMaxQueryChars; i-- > 0;) {
        if (enders.find(s[i]) != std::wstring::npos) {
            if (i + 1 >= 40) return util::Trim(s.substr(0, i + 1));
            break;
        }
    }
    return util::Trim(s.substr(0, kMaxQueryChars));
}

std::string FormatResults(const std::vector<Result>& results) {
    std::string out;
    size_t total = 0;  // 按字符（UTF-16 单元）计
    size_t n = 0;
    for (const Result& r : results) {
        if (n == kMaxResults) break;
        std::string entry = "[" + std::to_string(n + 1) + "] " + r.title + "\n" + r.url + "\n";
        if (!r.date.empty()) entry += "Published: " + r.date + "\n";
        entry += r.snippet;
        const size_t len = util::Widen(entry).size() + (n ? 2 : 0);
        if (n > 0 && total + len > kMaxContextChars) break;
        if (n) out += "\n\n";
        out += entry;
        total += len;
        ++n;
    }
    return out;
}

std::string HostOf(const std::string& url) {
    std::string s = url;
    const size_t scheme = s.find("://");
    if (scheme != std::string::npos) s = s.substr(scheme + 3);
    const size_t end = s.find_first_of("/:?#");
    if (end != std::string::npos) s = s.substr(0, end);
    for (char& c : s) c = (char)tolower((unsigned char)c);
    if (s.rfind("www.", 0) == 0) s = s.substr(4);
    return s;
}

std::wstring SourcesFooter(const std::vector<Result>& results, const std::wstring& label) {
    if (results.empty()) return L"";
    std::wstring out = L"\n\n" + label;
    size_t n = 0;
    for (const Result& r : results) {
        if (n == kMaxResults) break;
        ++n;
        out += L"\n[" + std::to_wstring(n) + L"] " + util::Widen(HostOf(r.url));
        if (!r.title.empty()) out += L" · " + cut(util::Widen(r.title), 80);
    }
    return out;
}

std::string RequestBody(Provider p, const std::string& query) {
    json::Object body;
    body["query"] = query;
    if (p == Provider::Tavily) {
        body["max_results"] = (int)kMaxResults;
        body["search_depth"] = "basic";
        body["include_published_date"] = true;
    } else {
        body["count"] = (int)kMaxResults;
        body["summary"] = true;
    }
    return json::Value(std::move(body)).dump();
}

std::vector<Result> ParseTavily(const std::string& body, bool* ok) {
    std::vector<Result> out;
    bool parsed = false;
    json::Value root = json::Parse(body, &parsed);
    const json::Array* items = parsed ? root["results"].array() : nullptr;
    if (ok) *ok = items != nullptr;
    if (!items) return out;
    for (const auto& item : *items) {
        Result r = makeResult(item["title"].asString(), item["url"].asString(), item["content"].asString(),
                              item["published_date"].asString());
        if (!r.url.empty()) out.push_back(std::move(r));
    }
    return out;
}

std::vector<Result> ParseBocha(const std::string& body, bool* ok) {
    std::vector<Result> out;
    bool parsed = false;
    json::Value root = json::Parse(body, &parsed);
    // 官方示例无外层；实际响应常包一层 {"code":200,"data":{...}}，两种都认
    const json::Value& payload = root["data"].isObject() ? root["data"] : root;
    const json::Array* items = parsed ? payload["webPages"]["value"].array() : nullptr;
    // 无结果时 webPages 可能缺失：只要是合法的 SearchResponse 就算成功
    // 外层 code 非 200 表示业务错误（欠费、Key 无效等）
    const json::Value& code = root["code"];
    const bool businessError = code.type() == json::Value::Type::Number && code.asInt() != 200;
    const bool recognized = !businessError && (items != nullptr || (parsed && payload["_type"].isString()));
    if (ok) *ok = recognized;
    if (!items || !recognized) return out;
    for (const auto& item : *items) {
        const std::string& summary = item["summary"].asString();
        Result r = makeResult(item["name"].asString(), item["url"].asString(),
                              util::Trim(summary).empty() ? item["snippet"].asString() : summary,
                              item["datePublished"].asString());
        if (!r.url.empty()) out.push_back(std::move(r));
    }
    return out;
}

Outcome Search(const Config& config, const std::wstring& query, const std::atomic<bool>& cancel) {
    Outcome out;
    if (!config.enabled()) { out.error = "disabled"; return out; }
    if (config.apiKey.empty()) { out.error = "missing API key"; return out; }
    const wchar_t* url = config.provider == Provider::Tavily ? L"https://api.tavily.com/search"
                                                             : L"https://api.bochaai.com/v1/web-search";
    const std::wstring headers = L"Authorization: Bearer " + util::Widen(config.apiKey) + L"\r\n";
    http::Result r = http::Post(url, RequestBody(config.provider, util::Narrow(query)), headers, kTimeoutMs, cancel);
    if (!r.ok) {
        out.error = r.error.empty() ? "request failed" : r.error;
        return out;
    }
    bool parsed = false;
    out.results = config.provider == Provider::Tavily ? ParseTavily(r.body, &parsed) : ParseBocha(r.body, &parsed);
    if (!parsed) { out.error = "unexpected response"; return out; }
    out.ok = true;
    return out;
}

} // namespace websearch
