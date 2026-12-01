#include "SelfTests.h"
#include "Json.h"
#include "Settings.h"
#include "TestSupport.h"
#include "Translator.h"
#include "Util.h"
#include <fstream>
#include <sstream>

using selftest::Check;

namespace {

std::optional<TranslationBackend> backendFromCode(const std::string& code) {
    if (code == "builtin") return TranslationBackend::BuiltIn;
    if (code == "ollama") return TranslationBackend::Ollama;
    if (code == "openai") return TranslationBackend::OpenAI;
    return std::nullopt;
}

void testExplainContracts() {
    printf("[explain contracts]\n");
    std::ifstream file(TYPETIDE_CONTRACTS_PATH, std::ios::binary);
    std::stringstream buffer;
    buffer << file.rdbuf();
    bool ok = false;
    json::Value root = json::Parse(buffer.str(), &ok);
    Check(ok, "parse contracts");
    if (!ok) return;

    const json::Array* prompts = root["explainPromptCases"].array();
    Check(prompts != nullptr, "explainPromptCases present");
    if (prompts) {
        for (const auto& item : *prompts) {
            auto language = lang::FromCode(item["language"].asString());
            auto detail = lang::ExplainDetailFromCode(item["detail"].asString());
            Check(language && detail, "explain contract codes");
            if (!language || !detail) continue;
            const std::string prompt =
                translator::ExplainSystemPrompt(*language, *detail, util::Widen(item["text"].asString()),
                                                item["phonetic"].asBool(), item["webSearch"].asBool(),
                                                item["suggestWebSearch"].asBool());
            if (const json::Array* markers = item["required"].array())
                for (const auto& m : *markers)
                    Check(prompt.find(m.asString()) != std::string::npos,
                          ("explain prompt requires " + m.asString()).c_str(), prompt);
            if (const json::Array* markers = item["forbidden"].array())
                for (const auto& m : *markers)
                    Check(prompt.find(m.asString()) == std::string::npos,
                          ("explain prompt forbids " + m.asString()).c_str(), prompt);
            // exact：与 macOS 逐字一致的完整提示词
            if (item["exact"].isString())
                Check(prompt == item["exact"].asString(), "explain prompt exact match", prompt);
        }
    }

    const json::Array* profiles = root["explainProfileCases"].array();
    Check(profiles != nullptr, "explainProfileCases present");
    if (!profiles) return;
    for (const auto& item : *profiles) {
        const std::string name = item["name"].asString();
        const json::Value& t = item["translation"];
        const json::Value& e = item["explain"];
        Settings s;
        auto backend = backendFromCode(t["backend"].asString());
        Check(backend.has_value(), ("backend code: " + name).c_str());
        if (!backend) continue;
        s.backend = *backend;
        s.ollamaModel = t["ollamaModel"].asString();
        s.openAIBaseURL = t["openAIBaseURL"].asString();
        s.openAIKey = t["openAIKey"].asString();
        s.openAIModel = t["openAIModel"].asString();
        const std::string eb = e["backend"].asString();
        s.explainBackend = eb == "ollama" ? ExplainBackend::Ollama
                         : eb == "openai" ? ExplainBackend::OpenAI : ExplainBackend::Follow;
        s.explainOllamaModel = e["ollamaModel"].asString();
        s.explainOpenAIBaseURL = e["openAIBaseURL"].asString();
        s.explainOpenAIKey = e["openAIKey"].asString();
        s.explainOpenAIModel = e["openAIModel"].asString();

        std::wstring error;
        auto profile = translator::ResolveExplainProfile(s, &error);
        const json::Value& expected = item["expected"];
        if (expected.isNull()) {
            Check(!profile && util::Narrow(error).find(item["errorContains"].asString()) != std::string::npos,
                  ("profile rejected: " + name).c_str(), util::Narrow(error));
            continue;
        }
        auto expectedBackend = backendFromCode(expected["backend"].asString());
        const bool matches = profile && expectedBackend && profile->backend == *expectedBackend &&
                             profile->model == expected["model"].asString() &&
                             profile->openAIBaseURL == expected["openAIBaseURL"].asString() &&
                             profile->openAIKey == expected["openAIKey"].asString();
        Check(matches, ("profile: " + name).c_str());
    }
}

void testExplainSettingsRoundTrip() {
    printf("[explain settings]\n");
    // 隔离到子目录，避免覆盖外层准备好的 settings.json
    std::wstring outer = util::AppDataDir();
    SetEnvironmentVariableW(L"TYPETIDE_DATA_DIR", (outer + L"\\selftest-explain").c_str());

    Settings s;
    s.explainBackend = ExplainBackend::OpenAI;
    s.explainOllamaModel = "qwen3:8b";
    s.explainOpenAIBaseURL = "https://api.deepseek.com";
    s.explainOpenAIKey = "sk-explain";
    s.explainOpenAIModel = "deepseek-chat";
    s.explainDetail = ExplainDetail::Detailed;
    s.explainShortcut = {MOD_CONTROL | MOD_ALT, 'E'};
    Check(s.save(), "explain settings save");

    Settings loaded;
    loaded.load();
    Check(loaded.explainBackend == ExplainBackend::OpenAI, "explain backend");
    Check(loaded.explainOllamaModel == "qwen3:8b" && loaded.explainOpenAIModel == "deepseek-chat",
          "explain models");
    Check(loaded.explainOpenAIBaseURL == "https://api.deepseek.com" && loaded.explainOpenAIKey == "sk-explain",
          "explain endpoint + key");
    Check(loaded.explainDetail == ExplainDetail::Detailed, "explain detail");
    Check(loaded.explainShortcut == Hotkey{MOD_CONTROL | MOD_ALT, 'E'}, "explain hotkey");
    Check(loaded.explainWebSearch == websearch::Provider::Off, "web search defaults to off");

    loaded.explainWebSearch = websearch::Provider::Bocha;
    loaded.tavilyApiKey = "tvly-test";
    loaded.bochaApiKey = "sk-bocha";
    Check(loaded.save(), "web search settings save");
    Settings reloaded;
    reloaded.load();
    Check(reloaded.explainWebSearch == websearch::Provider::Bocha, "web search provider persists");
    Check(reloaded.tavilyApiKey == "tvly-test" && reloaded.bochaApiKey == "sk-bocha", "web search keys persist");
    const websearch::Config cfg = translator::WebSearchConfig(reloaded);
    Check(cfg.enabled() && cfg.apiKey == "sk-bocha", "web search config uses the selected service's key");

    Settings defaults;
    Check(defaults.explainBackend == ExplainBackend::Follow && defaults.explainDetail == ExplainDetail::Concise &&
          defaults.explainShortcut == Hotkey{MOD_ALT, 'E'}, "explain defaults");

    Settings dup;
    dup.explainShortcut = dup.readShortcut;
    Check(dup.hasDuplicateShortcuts(), "explain shortcut participates in duplicate check");

    SetEnvironmentVariableW(L"TYPETIDE_DATA_DIR", outer.c_str());
}

} // namespace

void RunExplainSelfTests() {
    testExplainContracts();
    testExplainSettingsRoundTrip();
    RunWebSearchSelfTests();
    RunHandoffSelfTests();
}
