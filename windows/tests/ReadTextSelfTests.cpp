//
//  ReadTextSelfTests.cpp — 阅读文本处理与音标：共享 contracts（与 macOS ReadTextTests 同一份数据）。
//
#include "SelfTests.h"
#include "Json.h"
#include "Phonetics.h"
#include "PopupWindow.h"
#include "ReadText.h"
#include "TestSupport.h"
#include "Util.h"
#include <fstream>
#include <sstream>

using selftest::Check;

namespace {

std::string show(const std::wstring& s) {
    std::string out = util::Narrow(s);
    for (size_t i = 0; (i = out.find('\n', i)) != std::string::npos; i += 2) out.replace(i, 1, "\\n");
    return "\"" + out + "\"";
}

json::Value loadContracts() {
    std::ifstream file(TYPETIDE_CONTRACTS_PATH, std::ios::binary);
    std::stringstream buffer;
    buffer << file.rdbuf();
    bool ok = false;
    json::Value root = json::Parse(buffer.str(), &ok);
    Check(ok, "parse contracts");
    return root;
}

void testNormalize(const json::Value& root) {
    const json::Array* cases = root["normalizeCases"].array();
    Check(cases != nullptr, "normalizeCases present");
    if (!cases) return;
    for (const auto& c : *cases) {
        const std::wstring actual = readtext::Normalize(util::Widen(c["input"].asString()));
        const std::wstring expected = util::Widen(c["expected"].asString());
        Check(actual == expected, ("normalize: " + c["name"].asString()).c_str(),
              "got " + show(actual) + " want " + show(expected));
    }
}

void testParagraphize(const json::Value& root) {
    const json::Array* cases = root["paragraphCases"].array();
    Check(cases != nullptr, "paragraphCases present");
    if (!cases) return;
    for (const auto& c : *cases) {
        const std::wstring actual =
            readtext::Paragraphize(util::Widen(c["input"].asString()), c["streaming"].asBool());
        const std::wstring expected = util::Widen(c["expected"].asString());
        Check(actual == expected, ("paragraphize: " + c["name"].asString()).c_str(),
              "got " + show(actual) + " want " + show(expected));
    }
}

void testSingleWord(const json::Value& root) {
    const json::Array* cases = root["singleWordCases"].array();
    Check(cases != nullptr, "singleWordCases present");
    if (!cases) return;
    for (const auto& c : *cases) {
        const bool actual = readtext::IsSingleWord(util::Widen(c["text"].asString()));
        Check(actual == c["expected"].asBool(), ("single word: \"" + c["text"].asString() + "\"").c_str());
    }
}

void testPhoneticLine(const json::Value& root) {
    const json::Array* cases = root["phoneticLineCases"].array();
    Check(cases != nullptr, "phoneticLineCases present");
    if (!cases) return;
    for (const auto& c : *cases) {
        const auto split = readtext::SplitPhoneticLine(util::Widen(c["raw"].asString()), c["finished"].asBool());
        const bool ok = split.phonetic == util::Widen(c["phonetic"].asString()) &&
                        split.body == util::Widen(c["body"].asString()) &&
                        split.pending == c["pending"].asBool();
        Check(ok, ("phonetic line: " + show(util::Widen(c["raw"].asString())) +
                   (c["finished"].asBool() ? " finished" : " streaming")).c_str(),
              "got phonetic=" + show(split.phonetic) + " body=" + show(split.body) +
                  " pending=" + (split.pending ? "1" : "0"));
    }
}

void testPhoneticLookup(const json::Value& root) {
    const json::Array* cases = root["phoneticLookupCases"].array();
    Check(cases != nullptr, "phoneticLookupCases present");
    if (!cases) return;
    for (const auto& c : *cases) {
        const auto actual = phonetics::Lookup(util::Widen(c["word"].asString()));
        const json::Value& expected = c["expected"];
        const bool ok = expected.isNull() ? !actual.has_value()
                                          : actual && *actual == util::Widen(expected.asString());
        Check(ok, ("phonetic lookup: " + c["word"].asString()).c_str(),
              actual ? "got " + show(*actual) : "got none");
    }
    // 二分查找边界：首行、末行、比首行小、比末行大
    const std::string data = "able\teɪbəl\nbook\tbʊk\nzoo\tzu\n";
    Check(phonetics::LookupIn(data, "able") == std::optional<std::string>("eɪbəl"), "lookup first line");
    Check(phonetics::LookupIn(data, "zoo") == std::optional<std::string>("zu"), "lookup last line");
    Check(phonetics::LookupIn(data, "book") == std::optional<std::string>("bʊk"), "lookup middle line");
    Check(!phonetics::LookupIn(data, "aaa") && !phonetics::LookupIn(data, "zzz") &&
              !phonetics::LookupIn(data, "boo"), "lookup misses");
    Check(!phonetics::LookupIn({}, "able"), "lookup empty data");
    const std::string crlf = "able\teɪbəl\r\nbook\tbʊk\r\nzoo\tzu\r\n";
    Check(phonetics::LookupIn(crlf, "book") == std::optional<std::string>("bʊk") &&
              phonetics::LookupIn(crlf, "zoo") == std::optional<std::string>("zu"), "lookup tolerates CRLF");
}

void testPopupReadingOptions() {
    auto& popup = PopupWindow::shared();
    const RECT anchor{200, 200, 300, 220};
    popup.show(L"serendipity", Language::Chinese, anchor, true);
    popup.setReadingOptions(L"", /*parsePhoneticLine=*/true, /*paragraphize=*/true);
    popup.appendDelta(L"/ˌsɛrənˈdɪp");
    Check(popup.translation().empty(), "popup holds back an unfinished phonetic line");
    popup.appendDelta(L"ɪti/\n意外发现");
    popup.finishTranslation();
    Check(popup.translation() == L"意外发现" && popup.replaceText() == L"意外发现",
          "popup body excludes the model phonetic line", show(popup.translation()));
    popup.close();

    popup.show(L"apple", Language::Chinese, anchor, true);
    popup.setReadingOptions(L"/ˈæpəl/", /*parsePhoneticLine=*/false, /*paragraphize=*/false);
    popup.appendDelta(L"/not a phonetic/ stays");
    popup.finishTranslation();
    Check(popup.translation() == L"/not a phonetic/ stays", "dictionary phonetic leaves the body untouched");
    popup.close();
}

} // namespace

void RunReadTextSelfTests() {
    printf("[read text]\n");
    const json::Value root = loadContracts();
    testNormalize(root);
    testParagraphize(root);
    testSingleWord(root);
    testPhoneticLine(root);
    testPhoneticLookup(root);
    testPopupReadingOptions();
}
