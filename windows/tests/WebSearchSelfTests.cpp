//
//  WebSearchSelfTests.cpp — 联网搜索纯函数：共享 contracts（与 macOS WebSearchTests 同一份数据）。
//
#include "SelfTests.h"
#include "Json.h"
#include "TestSupport.h"
#include "Translator.h"
#include "Util.h"
#include "WebSearch.h"
#include <fstream>
#include <sstream>

using selftest::Check;

namespace {

std::vector<websearch::Result> resultsFrom(const json::Value& array) {
    std::vector<websearch::Result> out;
    if (const json::Array* items = array.array())
        for (const auto& r : *items)
            out.push_back({r["title"].asString(), r["url"].asString(), r["snippet"].asString(), r["date"].asString()});
    return out;
}

bool sameResults(const std::vector<websearch::Result>& a, const std::vector<websearch::Result>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].title != b[i].title || a[i].url != b[i].url || a[i].snippet != b[i].snippet || a[i].date != b[i].date)
            return false;
    return true;
}

} // namespace

void RunWebSearchSelfTests() {
    printf("[web search contracts]\n");
    std::ifstream file(TYPETIDE_CONTRACTS_PATH, std::ios::binary);
    std::stringstream buffer;
    buffer << file.rdbuf();
    bool ok = false;
    json::Value root = json::Parse(buffer.str(), &ok);
    const json::Value& cases = root["webSearchCases"];
    Check(ok && cases.isObject(), "webSearchCases present");
    if (!ok || !cases.isObject()) return;

    if (const json::Array* items = cases["queryCases"].array())
        for (const auto& item : *items) {
            const std::string got = util::Narrow(websearch::BuildQuery(util::Widen(item["text"].asString())));
            Check(got == item["expected"].asString(), "query", got);
        }

    if (const json::Array* items = cases["formatCases"].array())
        for (const auto& item : *items) {
            const std::string got = websearch::FormatResults(resultsFrom(item["results"]));
            Check(got == item["expected"].asString(), "format results", got);
        }

    if (const json::Array* items = cases["footerCases"].array())
        for (const auto& item : *items) {
            const std::string got = util::Narrow(websearch::SourcesFooter(resultsFrom(item["results"]),
                                                                          util::Widen(item["label"].asString())));
            Check(got == item["expected"].asString(), "sources footer", got);
        }

    if (const json::Array* items = cases["hostCases"].array())
        for (const auto& item : *items) {
            const std::string got = websearch::HostOf(item["url"].asString());
            Check(got == item["expected"].asString(), ("host of " + item["url"].asString()).c_str(), got);
        }

    if (const json::Array* items = cases["parseCases"].array())
        for (const auto& item : *items) {
            const std::string body = item["response"].dump();
            bool parsed = false;
            const auto got = item["provider"].asString() == "tavily" ? websearch::ParseTavily(body, &parsed)
                                                                    : websearch::ParseBocha(body, &parsed);
            const std::string name = "parse: " + item["name"].asString();
            Check(parsed == item["ok"].asBool(), (name + " ok flag").c_str());
            Check(sameResults(got, resultsFrom(item["expected"])), (name + " results").c_str());
        }

    if (const json::Array* items = cases["userContentCases"].array())
        for (const auto& item : *items) {
            const std::string got = translator::ExplainUserContent(util::Widen(item["text"].asString()),
                                                                   item["webContext"].asString());
            Check(got == item["expected"].asString(), "explain user content", got);
        }

    // 请求体：只含查询与固定参数（不带 Key）
    const std::string tavily = websearch::RequestBody(websearch::Provider::Tavily, "q");
    Check(tavily.find("\"max_results\":5") != std::string::npos && tavily.find("\"search_depth\":\"basic\"") != std::string::npos,
          "tavily request body", tavily);
    const std::string bocha = websearch::RequestBody(websearch::Provider::Bocha, "q");
    Check(bocha.find("\"count\":5") != std::string::npos && bocha.find("\"summary\":true") != std::string::npos,
          "bocha request body", bocha);

    // 未配置 Key 不发请求
    std::atomic<bool> cancel{false};
    const auto missing = websearch::Search({websearch::Provider::Tavily, ""}, L"q", cancel);
    Check(!missing.ok && missing.error == "missing API key", "search without a key fails before any request");
}
