//
//  HandoffSelfTests.cpp — 解释转交：共享 contracts（handoffCases，macOS 二期复用同一份数据）、
//  参数截断、转交设置持久化。
//
#include "SelfTests.h"
#include "Handoff.h"
#include "HandoffLaunch.h"
#include "Json.h"
#include "Settings.h"
#include "TestSupport.h"
#include "Util.h"
#include <fstream>
#include <sstream>

using selftest::Check;

namespace {

std::wstring w(const json::Value& v) { return util::Widen(v.asString()); }

Language languageOf(const json::Value& v) { return lang::FromCode(v.asString()).value_or(Language::English); }

void testContracts() {
    printf("[handoff contracts]\n");
    std::ifstream file(TYPETIDE_CONTRACTS_PATH, std::ios::binary);
    std::stringstream buffer;
    buffer << file.rdbuf();
    bool ok = false;
    json::Value root = json::Parse(buffer.str(), &ok);
    const json::Value& cases = root["handoffCases"];
    Check(ok && cases.isObject(), "handoffCases present");
    if (!ok || !cases.isObject()) return;

    if (const json::Array* items = cases["sanitizeCases"].array())
        for (const auto& item : *items) {
            const std::string got = util::Narrow(handoff::SanitizeArg(w(item["text"])));
            Check(got == item["expected"].asString(), "sanitize", got);
        }
    if (const json::Array* items = cases["quoteCases"].array())
        for (const auto& item : *items) {
            const std::string got = util::Narrow(handoff::QuoteArg(w(item["arg"])));
            Check(got == item["expected"].asString(), "quote", got);
        }
    if (const json::Array* items = cases["commandLineCases"].array())
        for (const auto& item : *items) {
            const std::wstring program = w(item["program"]), arg = w(item["arg"]);
            const std::string params = util::Narrow(handoff::Parameters(program, arg));
            const std::string line = util::Narrow(handoff::CommandLine(program, arg));
            Check(params == item["parameters"].asString(), "parameters", params);
            Check(line == item["expected"].asString(), "command line", line);
        }
    if (const json::Array* items = cases["urlCases"].array())
        for (const auto& item : *items) {
            const std::string got = util::Narrow(handoff::ClaudeDesktopUrl(w(item["text"])));
            Check(got == item["expected"].asString(), "claude desktop url", got);
        }
    if (const json::Array* items = cases["linkCases"].array())
        for (const auto& item : *items) {
            static const char* keys[handoff::kLinkVarCount] = {"prompt", "text", "dir", "lang"};
            handoff::LinkSpec spec;
            handoff::LinkValues values;
            spec.address = w(item["address"]);
            if (const json::Array* params = item["params"].array())
                for (const auto& p : *params) spec.params.push_back({w(p["name"]), w(p["value"])});
            for (size_t i = 0; i < handoff::kLinkVarCount; ++i) values.values[i] = w(item["values"][keys[i]]);
            static const char* errors[] = {"none", "emptyAddress", "addressTooLong", "addressChars", "noScheme",
                                           "blockedScheme", "paramName", "duplicateParam", "noParam",
                                           "paramValue", "unknownVariable", "tooManyParams"};
            const std::string error = errors[(int)handoff::ValidateLink(spec)];
            Check(error == item["error"].asString(), ("link validation: " + item["address"].asString()).c_str(), error);
            if (item["scheme"].isString()) {
                const std::string scheme = util::Narrow(handoff::LinkScheme(spec.address));
                Check(scheme == item["scheme"].asString(), "link scheme", scheme);
            }
            if (item["expected"].isString()) {
                const std::string got = util::Narrow(handoff::BuildLink(spec, values));
                Check(got == item["expected"].asString(), "build link", got);
            }
        }
    if (const json::Array* items = cases["fullTextCases"].array())
        for (const auto& item : *items) {
            const std::string got = util::Narrow(
                handoff::FullText(languageOf(item["language"]), w(item["original"]), w(item["explanation"])));
            Check(got == item["expected"].asString(), "full text", got);
        }
    if (const json::Array* items = cases["condenseInputCases"].array())
        for (const auto& item : *items) {
            const std::string got = util::Narrow(handoff::CondenseInput(w(item["original"]), w(item["explanation"])));
            Check(got == item["expected"].asString(), "condense input", got);
        }
    if (const json::Array* items = cases["condensePromptCases"].array())
        for (const auto& item : *items) {
            const std::string prompt = handoff::CondenseSystemPrompt(languageOf(item["language"]));
            if (const json::Array* required = item["required"].array())
                for (const auto& r : *required)
                    Check(prompt.find(r.asString()) != std::string::npos,
                          ("condense prompt requires " + r.asString()).c_str());
        }
    if (const json::Array* items = cases["briefCases"].array())
        for (const auto& item : *items) {
            const Language language = languageOf(item["language"]);
            const std::string text = util::Narrow(handoff::BriefText(language, w(item["brief"])));
            const std::string cli = util::Narrow(handoff::CliPrompt(language, w(item["brief"])));
            Check(text == item["text"].asString(), "brief text", text);
            Check(cli == item["cli"].asString(), "cli prompt", cli);
        }
}

void testArgumentCap() {
    printf("[handoff argument cap]\n");
    const std::wstring sentence = std::wstring(1990, L'a') + L". " + std::wstring(100, L'b');
    const std::wstring cut = handoff::SanitizeArg(sentence);
    Check(cut.size() == 1991 && cut.back() == L'.', "long argument is cut at the last sentence end");

    const std::wstring hard = handoff::SanitizeArg(std::wstring(2100, L'a'));
    Check(hard.size() == handoff::kMaxArgChars, "argument without sentence ends is hard-capped");

    // 代理对不被拆开：1999 个 a + 😀（2 个 UTF-16 单元）+ 更多
    const std::wstring emoji = std::wstring(1999, L'a') + L"\U0001F600" + std::wstring(50, L'b');
    const std::wstring safe = handoff::SanitizeArg(emoji);
    Check(safe.size() == 1999, "cap never splits a surrogate pair");

    const std::wstring sanitized = handoff::SanitizeArg(L"x\"y%z!w^v&u|t<s>r(q)p;o`n$m\\l\r\nk");
    Check(sanitized.find_first_of(L"\"%!^&|<>();`$\\\r\n") == std::wstring::npos,
          "no shell metacharacters survive sanitizing");
}

void testLinks() {
    printf("[handoff links]\n");
    // 内置链接与旧的专用函数一致
    handoff::LinkValues values;
    values[handoff::LinkVar::Prompt] = L"a b&c 中";
    Check(handoff::BuildLink(handofflaunch::ClaudeDesktopLink(), values) == handoff::ClaudeDesktopUrl(L"a b&c 中"),
          "Claude Desktop link matches ClaudeDesktopUrl");
    Check(handoff::ValidateLink(handofflaunch::ClaudeDesktopLink()) == handoff::LinkError::None &&
              handoff::ValidateLink(handofflaunch::ChatGptLink()) == handoff::LinkError::None,
          "built-in links are valid");
    values[handoff::LinkVar::Dir] = L"D:\\proj";
    Check(handoff::BuildLink(handofflaunch::ChatGptLink(), values) ==
              L"codex://threads/new?prompt=a%20b%26c%20%E4%B8%AD&path=D%3A%5Cproj",
          "ChatGPT link carries prompt and path");
    Check(handoff::LinkUses(handofflaunch::ChatGptLink(), handoff::LinkVar::Prompt) &&
              handoff::LinkUses(handofflaunch::ChatGptLink(), handoff::LinkVar::Dir) &&
              !handoff::LinkUses(handofflaunch::ChatGptLink(), handoff::LinkVar::Text),
          "LinkUses finds the variables a link references");
    // 预览不编码：显示变量名
    handoff::LinkValues names;
    names[handoff::LinkVar::Prompt] = L"<content>";
    names[handoff::LinkVar::Dir] = L"<folder>";
    Check(handoff::BuildLink(handofflaunch::ChatGptLink(), names, false) ==
              L"codex://threads/new?prompt=<content>&path=<folder>",
          "preview build leaves values unencoded");

    Check(handoff::LinkText(L"  abc \n") == L"abc", "link text is trimmed");
    Check(handoff::LinkText(std::wstring(600, L'x')).size() == handoff::kMaxLinkTextChars, "link text is capped");
    const std::wstring emoji = std::wstring(handoff::kMaxLinkTextChars - 1, L'x') + L"\U0001F600";
    Check(handoff::LinkText(emoji).size() == handoff::kMaxLinkTextChars - 1, "link text cap never splits a surrogate pair");

    handoff::LinkSpec longAddress;
    longAddress.address = L"codex://" + std::wstring(handoff::kMaxLinkAddressChars, L'a');
    longAddress.params = {{L"q", L"{prompt}"}};
    Check(handoff::ValidateLink(longAddress) == handoff::LinkError::AddressTooLong, "over-long address is rejected");
    handoff::LinkSpec longParam;
    longParam.address = L"codex://x";
    longParam.params = {{std::wstring(handoff::kMaxLinkParamChars + 1, L'q'), L"{prompt}"}};
    Check(handoff::ValidateLink(longParam) == handoff::LinkError::ParamName, "over-long parameter name is rejected");
    longParam.params = {{L"q", std::wstring(handoff::kMaxLinkValueChars + 1, L'v')}};
    Check(handoff::ValidateLink(longParam) == handoff::LinkError::ParamValue, "over-long parameter value is rejected");
    longParam.params = {{L"q", L"a\nb"}};
    Check(handoff::ValidateLink(longParam) == handoff::LinkError::ParamValue, "control characters in a value are rejected");

    Check(handofflaunch::ProtocolRegistered(L"https") && !handofflaunch::ProtocolRegistered(L"") &&
              !handofflaunch::ProtocolRegistered(L"typetide-selftest-unregistered"),
          "protocol detection: https always, unknown schemes never");
}

void testSettingsRoundTrip() {
    printf("[handoff settings]\n");
    std::wstring outer = util::AppDataDir();
    SetEnvironmentVariableW(L"TYPETIDE_DATA_DIR", (outer + L"\\selftest-handoff").c_str());

    Settings defaults;
    Check(defaults.handoffClaudeDesktop && defaults.handoffClaudeCode && defaults.handoffCodex &&
              defaults.claudeCodePath.empty() && defaults.handoffWorkDir.empty() && defaults.handoffApps.empty(),
          "hand-off defaults: built-in targets on, no custom targets");

    Settings s;
    s.handoffClaudeDesktop = false;
    s.handoffCodex = false;
    s.claudeCodePath = L"C:\\工具\\claude.exe";
    s.handoffWorkDir = L"D:\\research";
    s.handoffChatGptDir = L"D:\\项目\\chat";
    s.claudeCodeDir = L"D:\\code";
    s.codexDir = L"E:\\codex";
    s.handoffApps.push_back({L"ChatGPT", L"C:\\Apps\\ChatGPT\\ChatGPT.exe", true, HandoffKind::App});
    s.handoffChatGpt = false;
    HandoffApp link;
    link.name = L"ChatGPT 项目";
    link.address = L"codex://threads/new";
    link.promptParam = L"prompt";
    link.workspaceParam = L"path";
    link.workspace = L"D:\\链接";
    link.extraParams = {{L"mode", L"codex"}, {L"q", L"{text} 中"}};
    link.promptBrief = true;
    s.handoffApps.push_back(link);
    Check(s.save(), "hand-off settings save");

    Settings loaded;
    loaded.load();
    Check(!loaded.handoffClaudeDesktop && loaded.handoffClaudeCode && !loaded.handoffCodex, "hand-off switches persist");
    Check(loaded.claudeCodePath == L"C:\\工具\\claude.exe" && loaded.handoffWorkDir == L"D:\\research",
          "hand-off paths persist (non-ASCII)");
    Check(loaded.handoffApps.size() == 2 && loaded.handoffApps[0].name == L"ChatGPT" &&
              loaded.handoffApps[0].path == L"C:\\Apps\\ChatGPT\\ChatGPT.exe" && loaded.handoffApps[0].autoSend,
          "custom program target persists");
    if (loaded.handoffApps.size() == 2) {
        const HandoffApp& linkLoaded = loaded.handoffApps[1];
        const auto& p = linkLoaded.extraParams;
        Check(!loaded.handoffChatGpt && loaded.handoffApps[0].kind == HandoffKind::App &&
                  linkLoaded.kind == HandoffKind::Link && linkLoaded.name == L"ChatGPT 项目" &&
                  linkLoaded.address == L"codex://threads/new" && linkLoaded.promptParam == L"prompt" &&
                  linkLoaded.workspaceParam == L"path" && linkLoaded.workspace == L"D:\\链接" && p.size() == 2 &&
                  p[0].name == L"mode" && p[0].value == L"codex" && p[1].value == L"{text} 中" && linkLoaded.promptBrief,
              "custom link target persists (prompt, workspace, extra parameters in order)");
        const handoff::LinkSpec spec = linkLoaded.linkSpec();
        Check(spec.params.size() == 4 && spec.params[0].name == L"prompt" && spec.params[0].value == L"{prompt}" &&
                  spec.params[1].name == L"path" && spec.params[1].value == L"{path}" && spec.params[2].name == L"mode",
              "link spec: prompt row, workspace row, then extra parameters");
        HandoffApp noWorkspace = linkLoaded;
        noWorkspace.workspaceParam.clear();
        Check(!handoff::LinkUses(noWorkspace.linkSpec(), handoff::LinkVar::Dir),
              "no workspace parameter name: the folder isn't sent");
        HandoffApp noPrompt = linkLoaded;
        noPrompt.promptParam.clear();
        Check(handoff::ValidateLink(noPrompt.linkSpec()) == handoff::LinkError::ParamName,
              "the prompt parameter name is required");
    }
    Check(loaded.handoffChatGptDir == L"D:\\项目\\chat" && loaded.claudeCodeDir == L"D:\\code" &&
              loaded.codexDir == L"E:\\codex",
          "built-in target folders persist");
    {
        loaded.handoffChatGpt = loaded.handoffCodex = true;
        bool chat = false, code = false, codex = false, custom = false;
        for (const auto& t : handofflaunch::Targets(loaded)) {
            chat |= t.kind == handofflaunch::Kind::ChatGpt && t.dir == L"D:\\项目\\chat";
            code |= t.kind == handofflaunch::Kind::ClaudeCode && t.dir == L"D:\\code";
            codex |= t.kind == handofflaunch::Kind::Codex && t.dir == L"E:\\codex";
            custom |= t.kind == handofflaunch::Kind::Link && t.dir == L"D:\\链接" && t.link.params.size() == 4;
        }
        Check(chat && code && codex && custom, "each menu target carries its own folder");
    }
    Check(defaults.handoffChatGpt && HandoffApp{}.kind == HandoffKind::Link, "ChatGPT on, new targets default to links");

    // 旧版设置：没有 kind 时填了路径的是程序；空槽位不保留；Plan A 的参数名字段、Plan C 的参数行
    // 转成「转交提示词 / 工作空间 / 其他参数」，Plan D 的 dir 成为工作空间目录
    {
        std::ofstream legacy(util::AppDataDir() + L"\\settings.json", std::ios::binary | std::ios::trunc);
        legacy << R"({"handoffApps":[{"name":"Old","path":"C:\\Old\\old.exe","autoSend":true},{"name":"","path":""},)"
                  R"({"name":"Bad","url":"codex://x\u0001","promptParam":"q"},)"
                  R"({"name":"A","kind":"link","url":"codex://threads/new","promptParam":"prompt","dirParam":"path","langParam":"hl"},)"
                  R"({"name":"B","kind":"link","url":"https://x.example/","dir":"D:\\wb","params":[{"name":"mode","value":"x"},{"name":"q","value":"{prompt}"},{"name":"","value":""},{"name":"bad","value":"a\u0002"},{"name":"d","value":"{path}"}]},)"
                  R"({"name":"6"},{"name":"7"},{"name":"8"}]})";
    }
    Settings migrated;
    migrated.load();
    const auto& m = migrated.handoffApps;
    Check(m.size() == kMaxHandoffApps, "empty legacy slots are dropped; at most kMaxHandoffApps targets load");
    if (m.size() == kMaxHandoffApps) {
        Check(m[0].kind == HandoffKind::App && m[0].autoSend && m[0].name == L"Old",
              "legacy slots without kind: programs stay programs");
        Check(m[1].name == L"Bad" && m[1].address.empty() && m[1].promptParam == L"q",
              "link address with control characters is dropped on load");
        const HandoffApp& a = m[2];
        Check(a.promptParam == L"prompt" && a.workspaceParam == L"path" && a.extraParams.size() == 1 &&
                  a.extraParams[0].name == L"hl" && a.extraParams[0].value == L"{lang}",
              "Plan A parameter names migrate to prompt / workspace / extra parameters");
        const HandoffApp& b = m[3];
        Check(b.promptParam == L"q" && b.workspaceParam == L"d" && b.workspace == L"D:\\wb" && b.extraParams.size() == 2 &&
                  b.extraParams[0].name == L"mode" && b.extraParams[1].name == L"bad" && b.extraParams[1].value.empty(),
              "Plan C rows migrate; blank rows and control characters in values are dropped; Plan D folder kept");
    }

    // Plan C 的值下拉把整项文字存进了值；固定目录写成了普通参数
    {
        std::ofstream legacy(util::AppDataDir() + L"\\settings.json", std::ios::binary | std::ios::trunc);
        legacy << R"({"handoffApps":[{"name":"WB","kind":"link","url":"workbuddy://task?action=start&","dir":"",)"
                  R"("params":[{"name":"prompt","value":"{prompt}\u3000转交内容（全文或简报）"},{"name":"dir","value":"F:\\work\\wb"},{"name":"mode","value":"x"}]},)"
                  R"({"name":"T","kind":"link","url":"x://y","params":[{"name":"q","value":"{prompt}"},{"name":"p","value":"{path}"},{"name":"d","value":"D:\\keep"}]}]})";
    }
    Settings repaired;
    repaired.load();
    const auto& r = repaired.handoffApps;
    Check(r.size() == 2 && r[0].promptParam == L"prompt" && r[0].workspaceParam == L"dir" &&
              r[0].workspace == L"F:\\work\\wb" && r[0].extraParams.size() == 1 && r[0].extraParams[0].name == L"mode",
          "a {prompt} value with the dropdown description and a fixed folder value migrate to prompt / workspace");
    Check(r.size() == 2 && r[1].workspaceParam == L"p" && r[1].workspace.empty() && r[1].extraParams.size() == 1 &&
              r[1].extraParams[0].value == L"D:\\keep",
          "with a {path} row, folder-like extra values stay extra parameters");

    SetEnvironmentVariableW(L"TYPETIDE_DATA_DIR", outer.c_str());
}

/// 工作目录取值：目标目录 → 默认目录 → ~/.typetide → 用户目录（不存在的转交时创建）；用临时目录代替用户目录
void testWorkDir() {
    printf("[handoff working folder]\n");
    using handofflaunch::ResolveWorkDir;
    wchar_t temp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, temp);
    const std::wstring home = std::wstring(temp) + L"typetide-selftest-workdir-" + std::to_wstring(GetCurrentProcessId());
    const std::wstring target = home + L"\\目标", fallback = home + L"\\default", own = home + L"\\.typetide";
    const std::wstring missing = home + L"\\missing";
    CreateDirectoryW(home.c_str(), nullptr);
    CreateDirectoryW(target.c_str(), nullptr);
    CreateDirectoryW(fallback.c_str(), nullptr);

    using handofflaunch::CanCreateDir;
    const std::wstring nested = missing + L"\\a\\b";
    const std::wstring blockerFile = home + L"\\blocker", underFile = blockerFile + L"\\sub";
    {
        std::ofstream blocker(blockerFile, std::ios::binary);  // 路径中间是文件：建不了目录
        blocker << "x";
    }

    Check(ResolveWorkDir(target, fallback, home, true) == target, "the target's own folder comes first");
    Check(ResolveWorkDir(L"", fallback, home, true) == fallback, "no target folder: the default folder");
    Check(CanCreateDir(home + L"\\x") && !CanCreateDir(L"") && !CanCreateDir(L"rel\\dir") &&
              !CanCreateDir(L"\\\\server\\share\\dir") && !CanCreateDir(L"C:") && !CanCreateDir(L"1:\\dir"),
          "only full local drive paths can be created");
    Check(ResolveWorkDir(nested, fallback, home, false) == nested && !handofflaunch::DirExists(missing),
          "settings display: a missing folder the user typed is shown, not created");
    Check(ResolveWorkDir(missing, missing, home, false) == missing && !handofflaunch::DirExists(own),
          "settings display: nothing is created");
    Check(ResolveWorkDir(nested, fallback, home, true) == nested && handofflaunch::DirExists(nested),
          "hand-off: a missing target folder is created with its parents");
    RemoveDirectoryW(nested.c_str());
    RemoveDirectoryW((missing + L"\\a").c_str());
    RemoveDirectoryW(missing.c_str());
    Check(ResolveWorkDir(L"", missing, home, true) == missing && handofflaunch::DirExists(missing),
          "hand-off: a missing default folder is created");
    RemoveDirectoryW(missing.c_str());
    Check(ResolveWorkDir(underFile, fallback, home, true) == fallback,
          "a target folder that can't be created falls back to the default");
    Check(ResolveWorkDir(L"rel\\dir", L"typetide-missing-rel", home, false) == own && !handofflaunch::DirExists(own),
          "neither folder can be created: ~/.typetide");
    DeleteFileW(blockerFile.c_str());
    Check(ResolveWorkDir(L"", L"", home, true) == own && handofflaunch::DirExists(own),
          "hand-off: ~/.typetide is created when nothing is set");
    Check(ResolveWorkDir(L"", L"", home, true) == own, "an existing ~/.typetide is reused");
    RemoveDirectoryW(own.c_str());
    {
        std::ofstream blocker(own, std::ios::binary);  // 同名文件：建不了目录
        blocker << "x";
    }
    Check(ResolveWorkDir(L"", L"", home, true) == home, "~/.typetide can't be created: the user folder");
    DeleteFileW(own.c_str());
    Check(handofflaunch::TypeTideFolder().size() > 10 &&
              handofflaunch::TypeTideFolder().rfind(L"\\.typetide") == handofflaunch::TypeTideFolder().size() - 10,
          "TypeTideFolder is <profile>\\.typetide");

    using handofflaunch::Kind;
    handofflaunch::Target t;
    t.kind = Kind::ClaudeCode;
    const bool cli = handofflaunch::UsesWorkDir(t);
    t.kind = Kind::ChatGpt;
    t.link = handofflaunch::ChatGptLink();
    const bool chat = handofflaunch::UsesWorkDir(t);
    t.kind = Kind::ClaudeDesktop;
    t.link = handofflaunch::ClaudeDesktopLink();
    const bool desktop = handofflaunch::UsesWorkDir(t);
    t.kind = Kind::App;
    const bool app = handofflaunch::UsesWorkDir(t);
    Check(cli && chat && !desktop && !app, "only CLIs and links with {path} use a working folder");

    RemoveDirectoryW(target.c_str());
    RemoveDirectoryW(fallback.c_str());
    RemoveDirectoryW(home.c_str());
}

} // namespace

void RunHandoffSelfTests() {
    testContracts();
    testArgumentCap();
    testLinks();
    testSettingsRoundTrip();
    testWorkDir();
}
