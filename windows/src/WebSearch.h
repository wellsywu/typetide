//
//  WebSearch.h — 解释前的联网搜索（Tavily / 博查）。
//  纯函数（搜索词、结果格式化、来源、解析）与 macOS WebSearch.swift 逐字一致，contracts 守护。
//  Search() 在工作线程同步执行；配置由主线程快照后带入。
//
#pragma once
#include <atomic>
#include <optional>
#include <string>
#include <vector>

namespace websearch {

enum class Provider { Off, Tavily, Bocha };

const char* ProviderCode(Provider p);                      // "off" / "tavily" / "bocha"
std::optional<Provider> ProviderFromCode(const std::string& code);

struct Config {
    Provider provider = Provider::Off;
    std::string apiKey;
    bool enabled() const { return provider != Provider::Off; }
};

struct Result {
    std::string title;
    std::string url;
    std::string snippet;
    std::string date;
};

struct Outcome {
    bool ok = false;
    std::vector<Result> results;
    std::string error;  // 人读错误，不含查询内容
};

constexpr size_t kMaxResults = 5;
constexpr size_t kMaxQueryChars = 200;
constexpr size_t kMaxSnippetChars = 500;
constexpr size_t kMaxContextChars = 4000;
constexpr int kTimeoutMs = 8000;

/// 选中文本 → 搜索词：折叠空白；超长时在句末截断（≥ 40 字符处），否则硬截
std::wstring BuildQuery(const std::wstring& text);

/// 搜索结果 → 交给模型的参考资料块（UTF-8）
std::string FormatResults(const std::vector<Result>& results);

/// 弹窗末尾的来源列表：\n\n<label>\n[1] 域名 · 标题
std::wstring SourcesFooter(const std::vector<Result>& results, const std::wstring& label);

/// URL → 域名（去协议、端口、路径与 www.）
std::string HostOf(const std::string& url);

std::string RequestBody(Provider p, const std::string& query);
std::vector<Result> ParseTavily(const std::string& body, bool* ok = nullptr);
std::vector<Result> ParseBocha(const std::string& body, bool* ok = nullptr);

/// 同步搜索（工作线程）
Outcome Search(const Config& config, const std::wstring& query, const std::atomic<bool>& cancel);

} // namespace websearch
