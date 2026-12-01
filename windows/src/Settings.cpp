#include "Settings.h"
#include "Localization.h"
#include "PopupPlacement.h"
#include "Speech.h"
#include "Credentials.h"
#include "Json.h"
#include "Util.h"
#include <algorithm>
#include <atomic>
#include <cwctype>
#include <fstream>
#include <sstream>

std::wstring Hotkey::displayString() const {
    if (!isConfigured()) return i18n::Text(L"Not set", L"未设置");
    std::wstring s;
    if (modifiers & MOD_CONTROL) s += L"Ctrl+";
    if (modifiers & MOD_SHIFT) s += L"Shift+";
    if (modifiers & MOD_ALT) s += L"Alt+";
    if (modifiers & MOD_WIN) s += L"Win+";

    wchar_t name[64]{};
    UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    LONG l = (LONG)(scan << 16);
    switch (vk) {  // 扩展键需要置扩展位才能取到正确名字
    case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN:
    case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT:
    case VK_INSERT: case VK_DELETE:
        l |= 1 << 24; break;
    }
    if (GetKeyNameTextW(l, name, 64) > 0) s += name;
    else s += (wchar_t)vk;
    return s;
}

handoff::LinkSpec HandoffApp::linkSpec() const {
    handoff::LinkSpec spec;
    spec.address = address;
    spec.params.push_back({promptParam, handoff::LinkVarToken(handoff::LinkVar::Prompt)});
    if (!workspaceParam.empty()) spec.params.push_back({workspaceParam, handoff::LinkVarToken(handoff::LinkVar::Dir)});
    spec.params.insert(spec.params.end(), extraParams.begin(), extraParams.end());
    return spec;
}

bool Settings::hasDuplicateShortcuts() const {
    const Hotkey* all[] = {&readShortcut, &rewriteShortcut, &speakShortcut, &explainShortcut};
    for (size_t i = 0; i < std::size(all); ++i)
        for (size_t j = i + 1; j < std::size(all); ++j)
            if (all[i]->isConfigured() && *all[i] == *all[j]) return true;
    return false;
}

Settings& Settings::shared() {
    static Settings s = [] {
        Settings v;
        v.load();
        return v;
    }();
    return s;
}

std::wstring Settings::filePath() {
    return util::AppDataDir() + L"\\settings.json";
}

void Settings::load() {
    std::ifstream f(filePath(), std::ios::binary);
    if (!f) return;
    f.seekg(0, std::ios::end);
    const auto length = f.tellg();
    if (length < 0 || length > 1024 * 1024) {
        util::Log("settings: refusing invalid file size");
        return;
    }
    f.seekg(0, std::ios::beg);
    std::stringstream ss;
    ss << f.rdbuf();
    bool ok = false;
    json::Value root = json::Parse(ss.str(), &ok);
    if (!ok || !root.isObject()) {
        util::Log("settings: invalid JSON, using safe defaults");
        return;
    }

    auto str = [&](const char* k, const std::string& def) {
        return root[k].isString() ? root[k].asString() : def;
    };
    auto boolean = [&](const char* k, bool def) {
        return root[k].type() == json::Value::Type::Bool ? root[k].asBool() : def;
    };

    enabled = boolean("enabled", enabled);
    uiLanguage = i18n::NormalizeLanguage(str("uiLanguage", "system"));
    const std::string backendCode = str("backend", "builtin");
    backend = backendCode == "builtin" ? TranslationBackend::BuiltIn
            : backendCode == "openai" ? TranslationBackend::OpenAI : TranslationBackend::Ollama;

    ollamaHost = str("ollamaHost", ollamaHost);
    ollamaPort = root["ollamaPort"].isNull() ? ollamaPort : root["ollamaPort"].asInt(ollamaPort);
    if (ollamaPort < 1 || ollamaPort > 65535) ollamaPort = 11434;
    ollamaModel = str("ollamaModel", ollamaModel);
    if (ollamaHost.size() > 2048) ollamaHost = "http://127.0.0.1";
    if (ollamaModel.size() > 256) ollamaModel = "qwen2.5:3b";

    openAIBaseURL = str("openAIBaseURL", openAIBaseURL);
    if (openAIBaseURL.size() > 2048) openAIBaseURL = "https://api.openai.com/v1";
    const std::string legacyKey = str("openAIKey", "");
    wchar_t testDir[2]{};
    const bool isolatedTest = GetEnvironmentVariableW(L"TYPETIDE_DATA_DIR", testDir, 2) != 0;
    bool migratedLegacyKey = false;
    if (isolatedTest) {
        openAIKey = legacyKey;
    } else {
        openAIKey = credentials::LoadCloudApiKey();
        if (openAIKey.empty() && !legacyKey.empty()) {
            openAIKey = legacyKey;
            credentials::SaveCloudApiKey(openAIKey); // migrate old plaintext settings
            migratedLegacyKey = true;
        }
    }
    openAIModel = str("openAIModel", openAIModel);
    if (openAIModel.size() > 256) openAIModel = "gpt-5-mini";

    if (auto l = lang::FromCode(str("nativeLanguage", ""))) nativeLanguage = *l;
    if (auto l = lang::FromCode(str("foreignLanguage", ""))) foreignLanguage = *l;
    if (auto d = lang::DirectionFromCode(str("readDirection", ""))) readDirection = *d;
    if (auto d = lang::DirectionFromCode(str("rewriteDirection", ""))) rewriteDirection = *d;

    auto loadHotkey = [&](const char* k, Hotkey& hk) {
        const json::Value& v = root[k];
        if (v.isObject()) {
            UINT modifiers = (UINT)v["modifiers"].asInt((int)hk.modifiers);
            UINT vk = (UINT)v["vk"].asInt((int)hk.vk);
            constexpr UINT allowed = MOD_ALT | MOD_CONTROL | MOD_SHIFT | MOD_WIN;
            if ((modifiers & ~allowed) == 0 && vk < 256) {
                hk.modifiers = modifiers;
                hk.vk = vk;
            }
        }
    };
    loadHotkey("readShortcut", readShortcut);
    loadHotkey("rewriteShortcut", rewriteShortcut);
    loadHotkey("speakShortcut", speakShortcut);
    loadHotkey("explainShortcut", explainShortcut);
    auto loadAction = [&](const char* key, ShortcutAction fallback) {
        const std::string value = str(key, "");
        if (value == "nativePopup") return ShortcutAction::NativePopup;
        if (value == "foreignPopup") return ShortcutAction::ForeignPopup;
        if (value == "smartReplace") return ShortcutAction::SmartReplace;
        if (value == "nativeReplace") return ShortcutAction::NativeReplace;
        if (value == "foreignReplace") return ShortcutAction::ForeignReplace;
        if (value == "smartPopup") return ShortcutAction::SmartPopup;
        return fallback;
    };
    readShortcutAction = loadAction("readShortcutAction", ShortcutAction::SmartPopup);
    rewriteShortcutAction = loadAction("rewriteShortcutAction", ShortcutAction::SmartReplace);

    std::string trig = str("selectionTrigger", "none");
    selectionTrigger = trig == "icon" ? SelectionTrigger::Icon
                     : trig == "auto" ? SelectionTrigger::Auto
                     : SelectionTrigger::None;
    rewritePreview = boolean("rewritePreview", rewritePreview);
    if (auto s2 = lang::StyleFromCode(str("readStyle", ""))) readStyle = *s2;
    if (auto s2 = lang::StyleFromCode(str("rewriteStyle", ""))) rewriteStyle = *s2;
    if (rewriteStyle == RewriteStyle::Readable) rewriteStyle = RewriteStyle::Faithful;  // 易读仅用于阅读

    popupDismiss = str("popupDismiss", "clickOutside") == "manual" ? PopupDismiss::Manual
                                                                 : PopupDismiss::ClickOutside;
    popupMaxWidth = popupplacement::SanitizeSize(root["popupMaxWidth"].asInt(popupMaxWidth), popupplacement::kMinWidth);
    popupMaxHeight = popupplacement::SanitizeSize(root["popupMaxHeight"].asInt(popupMaxHeight), popupplacement::kMinHeight);
    // 旧版另存的拖动尺寸并入宽高设置（之后不再写出这两个键）
    const int legacyW = root["popupWidth"].asInt(0), legacyH = root["popupHeight"].asInt(0);
    if (legacyW > 0 && legacyH > 0) {
        popupMaxWidth = popupplacement::SanitizeSize(legacyW, popupplacement::kMinWidth);
        popupMaxHeight = popupplacement::SanitizeSize(legacyH, popupplacement::kMinHeight);
    }

    if (root["speechRate"].type() == json::Value::Type::Number) {
        const double rate = root["speechRate"].asNumber(speechRate);
        speechRate = rate >= 0.5 && rate <= 2.0 ? rate : 1.0;
    }
    autoSpeakTranslation = boolean("autoSpeakTranslation", autoSpeakTranslation);
    if (root["speechLeadingSilenceMs"].type() == json::Value::Type::Number) {
        const int ms = root["speechLeadingSilenceMs"].asInt(400);
        speechLeadingSilenceMs = ms >= 0 && ms <= speech::kMaxLeadingSilenceMs ? ms : 400;
    }
    speechVoices.clear();
    if (const json::Object* voices = root["speechVoices"].object())
        for (const auto& [code, id] : *voices)
            if (lang::FromCode(code) && id.isString() && !id.asString().empty() && id.asString().size() <= 512)
                speechVoices[code] = util::Widen(id.asString());

    skipApps.clear();
    if (const json::Array* arr = root["skipApps"].array())
        for (auto& item : *arr) {
            if (!item.isString() || skipApps.size() >= 100) continue;
            std::wstring app = util::Trim(util::Widen(item.asString()));
            if (app.empty() || app.size() > 260) continue;
            bool duplicate = false;
            for (const auto& existing : skipApps)
                if (util::ToLower(existing) == util::ToLower(app)) duplicate = true;
            if (!duplicate) skipApps.push_back(std::move(app));
        }

    const std::string explainBackendCode = str("explainBackend", "follow");
    explainBackend = explainBackendCode == "ollama" ? ExplainBackend::Ollama
                   : explainBackendCode == "openai" ? ExplainBackend::OpenAI : ExplainBackend::Follow;
    explainOllamaModel = str("explainOllamaModel", "");
    if (explainOllamaModel.size() > 256) explainOllamaModel.clear();
    explainOpenAIBaseURL = str("explainOpenAIBaseURL", "");
    if (explainOpenAIBaseURL.size() > 2048) explainOpenAIBaseURL.clear();
    explainOpenAIModel = str("explainOpenAIModel", "");
    if (explainOpenAIModel.size() > 256) explainOpenAIModel.clear();
    explainOpenAIKey = isolatedTest ? str("explainOpenAIKey", "") : credentials::LoadExplainApiKey();
    if (auto d = lang::ExplainDetailFromCode(str("explainDetail", ""))) explainDetail = *d;
    explainWebSearch = websearch::ProviderFromCode(str("explainWebSearch", "off")).value_or(websearch::Provider::Off);
    tavilyApiKey = isolatedTest ? str("tavilyApiKey", "") : credentials::LoadTavilyApiKey();
    bochaApiKey = isolatedTest ? str("bochaApiKey", "") : credentials::LoadBochaApiKey();
    if (tavilyApiKey.size() > 512) tavilyApiKey.clear();
    if (bochaApiKey.size() > 512) bochaApiKey.clear();
    // 转交：路径 / 名称超长或含控制字符视为无效
    auto cleanText = [&](const char* k, size_t maxChars) {
        std::wstring v = util::Trim(util::Widen(str(k, "")));
        for (wchar_t c : v)
            if (c < 0x20) return std::wstring();
        return v.size() <= maxChars ? v : std::wstring();
    };
    handoffClaudeDesktop = boolean("handoffClaudeDesktop", true);
    handoffChatGpt = boolean("handoffChatGpt", true);
    handoffChatGptDir = cleanText("handoffChatGptDir", 1024);
    handoffClaudeCode = boolean("handoffClaudeCode", true);
    claudeCodePath = cleanText("claudeCodePath", 1024);
    claudeCodeDir = cleanText("claudeCodeDir", 1024);
    handoffCodex = boolean("handoffCodex", true);
    codexPath = cleanText("codexPath", 1024);
    codexDir = cleanText("codexDir", 1024);
    handoffWorkDir = cleanText("handoffWorkDir", 1024);
    handoffApps.clear();
    if (const json::Array* arr = root["handoffApps"].array())
        for (const json::Value& item : *arr) {
            if (handoffApps.size() >= kMaxHandoffApps) break;
            if (!item.isObject()) continue;
            // 含控制字符或超长的字段整个丢弃
            auto text = [](const json::Value& v, size_t maxChars) {
                std::wstring s = v.isString() ? util::Trim(util::Widen(v.asString())) : L"";
                for (wchar_t c : s)
                    if (c < 0x20) return std::wstring();
                return s.size() <= maxChars ? s : std::wstring();
            };
            auto field = [&](const char* k, size_t maxChars) { return text(item[k], maxChars); };
            auto flag = [&](const char* k) { return item[k].type() == json::Value::Type::Bool && item[k].asBool(); };
            HandoffApp app;
            app.name = field("name", 40);
            app.path = field("path", 1024);
            app.autoSend = flag("autoSend");
            // 旧版只有程序：没有 kind 时按是否填了路径判断
            const std::string kind = item["kind"].isString() ? item["kind"].asString() : "";
            app.kind = kind == "app" || (kind != "link" && !app.path.empty()) ? HandoffKind::App : HandoffKind::Link;
            app.address = field("url", handoff::kMaxLinkAddressChars);
            app.promptBrief = flag("promptBrief");
            auto row = [&](const json::Value& p) {
                return handoff::LinkParam{text(p["name"], handoff::kMaxLinkParamChars),
                                          text(p["value"], handoff::kMaxLinkValueChars)};
            };
            if (const json::Array* extras = item["extraParams"].array()) {
                app.promptParam = field("promptParam", handoff::kMaxLinkParamChars);
                app.workspaceParam = field("workspaceParam", handoff::kMaxLinkParamChars);
                app.workspace = field("workspace", 1024);
                for (const json::Value& p : *extras) {
                    if (app.extraParams.size() >= kMaxHandoffExtraParams) break;
                    handoff::LinkParam r = row(p);
                    if (!r.name.empty() || !r.value.empty()) app.extraParams.push_back(std::move(r));
                }
            } else {
                // 旧格式的参数行：值为 {prompt} 的是转交提示词，{path} 的是工作空间，其余是其他参数
                std::vector<handoff::LinkParam> rows;
                if (const json::Array* params = item["params"].array()) {  // Plan C：「参数名 = 值」行
                    for (const json::Value& p : *params)
                        if (handoff::LinkParam r = row(p); !r.name.empty() || !r.value.empty()) rows.push_back(std::move(r));
                } else {  // Plan A：每个变量一个参数名
                    const std::pair<const char*, handoff::LinkVar> legacy[] = {
                        {"promptParam", handoff::LinkVar::Prompt}, {"textParam", handoff::LinkVar::Text},
                        {"dirParam", handoff::LinkVar::Dir}, {"langParam", handoff::LinkVar::Lang}};
                    for (const auto& [key, var] : legacy)
                        if (std::wstring name = field(key, handoff::kMaxLinkParamChars); !name.empty())
                            rows.push_back({std::move(name), handoff::LinkVarToken(var)});
                }
                // Plan C 的值下拉有时把整项文字存进值（"{prompt}　转交内容…"）：变量名后跟空格即视为该变量
                auto isVar = [](const std::wstring& value, handoff::LinkVar var) {
                    const std::wstring token = handoff::LinkVarToken(var);
                    return value.rfind(token, 0) == 0 &&
                           (value.size() == token.size() || value[token.size()] == L' ' || value[token.size()] == L'\x3000');
                };
                for (auto& r : rows) {
                    if (isVar(r.value, handoff::LinkVar::Prompt) && app.promptParam.empty()) app.promptParam = std::move(r.name);
                    else if (isVar(r.value, handoff::LinkVar::Dir) && app.workspaceParam.empty()) app.workspaceParam = std::move(r.name);
                    else if (app.extraParams.size() < kMaxHandoffExtraParams) app.extraParams.push_back(std::move(r));
                }
                app.workspace = field("dir", 1024);  // Plan D 的链接目标工作目录
                // 没有 {path} 行时，值是绝对目录（X:\… 或 \\…）的参数就是工作空间（以前只能这样写固定目录）
                if (app.workspaceParam.empty() && app.workspace.empty()) {
                    auto isFolder = [](const std::wstring& v) {
                        return (v.size() >= 3 && iswalpha(v[0]) && v[1] == L':' && (v[2] == L'\\' || v[2] == L'/')) ||
                               v.rfind(L"\\\\", 0) == 0;
                    };
                    auto& rest = app.extraParams;
                    if (auto it = std::find_if(rest.begin(), rest.end(),
                                               [&](const handoff::LinkParam& p) { return !p.name.empty() && isFolder(p.value); });
                        it != rest.end()) {
                        app.workspaceParam = it->name;
                        app.workspace = it->value.substr(0, 1024);
                        rest.erase(it);
                    }
                }
            }
            // 什么都没填的目标（旧版的空槽位）不保留
            if (app.name.empty() && app.path.empty() && app.address.empty() && app.promptParam.empty() &&
                app.workspaceParam.empty() && app.workspace.empty() && app.extraParams.empty())
                continue;
            handoffApps.push_back(std::move(app));
        }

    hasCompletedFirstLaunch = boolean("hasCompletedFirstLaunch", false);
    lastUpdateCheck = (long long)root["lastUpdateCheck"].asNumber(0);
    if (migratedLegacyKey) save(); // rewrite JSON without the plaintext key
}

namespace {
std::atomic<unsigned> g_saveRevision{0};
} // namespace

unsigned Settings::revision() { return g_saveRevision.load(std::memory_order_relaxed); }

bool Settings::save() const {
    g_saveRevision.fetch_add(1, std::memory_order_relaxed);
    json::Object root;
    root["enabled"] = enabled;
    root["uiLanguage"] = i18n::NormalizeLanguage(uiLanguage);
    root["backend"] = backend == TranslationBackend::BuiltIn ? "builtin"
                    : backend == TranslationBackend::OpenAI ? "openai" : "ollama";

    root["ollamaHost"] = ollamaHost;
    root["ollamaPort"] = ollamaPort;
    root["ollamaModel"] = ollamaModel;

    root["openAIBaseURL"] = openAIBaseURL;
    wchar_t testDir[2]{};
    const bool isolatedTest = GetEnvironmentVariableW(L"TYPETIDE_DATA_DIR", testDir, 2) != 0;
    if (isolatedTest) root["openAIKey"] = openAIKey;
    else if (!credentials::SaveCloudApiKey(openAIKey)) {
        util::Log("settings: credential save failed (%lu)", GetLastError());
        return false;
    }
    root["openAIModel"] = openAIModel;

    root["nativeLanguage"] = lang::Code(nativeLanguage);
    root["foreignLanguage"] = lang::Code(foreignLanguage);
    root["readDirection"] = lang::DirectionCode(readDirection);
    root["rewriteDirection"] = lang::DirectionCode(rewriteDirection);

    auto hotkeyJson = [](const Hotkey& hk) {
        json::Object o;
        o["modifiers"] = (int)hk.modifiers;
        o["vk"] = (int)hk.vk;
        return json::Value(std::move(o));
    };
    root["readShortcut"] = hotkeyJson(readShortcut);
    root["rewriteShortcut"] = hotkeyJson(rewriteShortcut);
    root["speakShortcut"] = hotkeyJson(speakShortcut);
    root["explainShortcut"] = hotkeyJson(explainShortcut);
    auto actionCode = [](ShortcutAction action) -> std::string {
        switch (action) {
        case ShortcutAction::NativePopup: return "nativePopup";
        case ShortcutAction::ForeignPopup: return "foreignPopup";
        case ShortcutAction::SmartReplace: return "smartReplace";
        case ShortcutAction::NativeReplace: return "nativeReplace";
        case ShortcutAction::ForeignReplace: return "foreignReplace";
        case ShortcutAction::SmartPopup:
        default: return "smartPopup";
        }
    };
    root["readShortcutAction"] = actionCode(readShortcutAction);
    root["rewriteShortcutAction"] = actionCode(rewriteShortcutAction);

    root["selectionTrigger"] = selectionTrigger == SelectionTrigger::Icon ? "icon"
                             : selectionTrigger == SelectionTrigger::Auto ? "auto"
                             : "none";
    root["rewritePreview"] = rewritePreview;
    root["readStyle"] = lang::StyleCode(readStyle);
    root["rewriteStyle"] = lang::StyleCode(rewriteStyle);

    root["popupDismiss"] = popupDismiss == PopupDismiss::Manual ? "manual" : "clickOutside";
    root["popupMaxWidth"] = popupMaxWidth;
    root["popupMaxHeight"] = popupMaxHeight;

    root["speechRate"] = speechRate;
    root["autoSpeakTranslation"] = autoSpeakTranslation;
    root["speechLeadingSilenceMs"] = speechLeadingSilenceMs;
    json::Object voices;
    for (const auto& [code, id] : speechVoices) voices[code] = util::Narrow(id);
    root["speechVoices"] = json::Value(std::move(voices));

    json::Array apps;
    for (auto& a : skipApps) apps.push_back(util::Narrow(a));
    root["skipApps"] = json::Value(std::move(apps));

    root["explainBackend"] = explainBackend == ExplainBackend::Ollama ? "ollama"
                           : explainBackend == ExplainBackend::OpenAI ? "openai" : "follow";
    root["explainOllamaModel"] = explainOllamaModel;
    root["explainOpenAIBaseURL"] = explainOpenAIBaseURL;
    root["explainOpenAIModel"] = explainOpenAIModel;
    root["explainDetail"] = lang::ExplainDetailCode(explainDetail);
    if (isolatedTest) root["explainOpenAIKey"] = explainOpenAIKey;
    else if (!credentials::SaveExplainApiKey(explainOpenAIKey)) {
        util::Log("settings: explain credential save failed (%lu)", GetLastError());
        return false;
    }
    root["explainWebSearch"] = websearch::ProviderCode(explainWebSearch);
    if (isolatedTest) {
        root["tavilyApiKey"] = tavilyApiKey;
        root["bochaApiKey"] = bochaApiKey;
    } else if (!credentials::SaveTavilyApiKey(tavilyApiKey) || !credentials::SaveBochaApiKey(bochaApiKey)) {
        util::Log("settings: web search credential save failed (%lu)", GetLastError());
        return false;
    }

    root["handoffClaudeDesktop"] = handoffClaudeDesktop;
    root["handoffChatGpt"] = handoffChatGpt;
    root["handoffChatGptDir"] = util::Narrow(handoffChatGptDir);
    root["handoffClaudeCode"] = handoffClaudeCode;
    root["claudeCodePath"] = util::Narrow(claudeCodePath);
    root["claudeCodeDir"] = util::Narrow(claudeCodeDir);
    root["handoffCodex"] = handoffCodex;
    root["codexPath"] = util::Narrow(codexPath);
    root["codexDir"] = util::Narrow(codexDir);
    root["handoffWorkDir"] = util::Narrow(handoffWorkDir);
    {
        json::Array slots;
        for (const auto& app : handoffApps) {
            json::Object o;
            o["name"] = util::Narrow(app.name);
            o["path"] = util::Narrow(app.path);
            o["autoSend"] = app.autoSend;
            o["kind"] = app.kind == HandoffKind::App ? "app" : "link";
            o["url"] = util::Narrow(app.address);
            o["promptParam"] = util::Narrow(app.promptParam);
            o["promptBrief"] = app.promptBrief;
            o["workspaceParam"] = util::Narrow(app.workspaceParam);
            o["workspace"] = util::Narrow(app.workspace);
            json::Array extras;  // 有这个数组 = Plan E 格式（读入时据此区分旧格式）
            for (const auto& p : app.extraParams) {
                json::Object row;
                row["name"] = util::Narrow(p.name);
                row["value"] = util::Narrow(p.value);
                extras.push_back(json::Value(std::move(row)));
            }
            o["extraParams"] = json::Value(std::move(extras));
            slots.push_back(json::Value(std::move(o)));
        }
        root["handoffApps"] = json::Value(std::move(slots));
    }

    root["hasCompletedFirstLaunch"] = hasCompletedFirstLaunch;
    root["lastUpdateCheck"] = (double)lastUpdateCheck;

    // 原子写：先写临时文件再 rename 替换，进程中途被杀也不会留下半截 JSON
    std::wstring path = filePath();
    std::wstring tmp = path + L".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) {
            util::Log("settings: cannot open temp file (%lu)", GetLastError());
            return false;
        }
        f << json::Value(std::move(root)).dump();
        f.flush();
        if (!f) {
            util::Log("settings: temp write failed");
            f.close();
            DeleteFileW(tmp.c_str());
            return false;
        }
    }
    // 杀毒软件/索引器可能短暂占用目标文件，做有限重试但不阻塞太久。
    for (int attempt = 0; attempt < 4; ++attempt) {
        if (MoveFileExW(tmp.c_str(), path.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return true;
        if (attempt < 3) Sleep(15 * (attempt + 1));
    }
    util::Log("settings: atomic replace failed (%lu)", GetLastError());
    DeleteFileW(tmp.c_str());
    return false;
}
