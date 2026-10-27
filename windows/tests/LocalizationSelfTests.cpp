#include "SelfTests.h"
#include "Localization.h"
#include "Settings.h"
#include "TestSupport.h"
#include "Util.h"
#include <fstream>
#include <string>

void RunLocalizationSelfTests() {
    using selftest::Check;
    using i18n::Language;
    printf("[interface localization]\n");
    Check(i18n::ResolveLanguage("system", MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED)) ==
          Language::SimplifiedChinese, "Chinese system chooses Chinese UI");
    Check(i18n::ResolveLanguage("system", MAKELANGID(LANG_GERMAN, SUBLANG_DEFAULT)) ==
          Language::English, "unsupported system language falls back to English");
    Check(i18n::ResolveLanguage("en", MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED)) ==
          Language::English, "explicit English overrides system language");
    Check(i18n::ResolveLanguage("zh-CN", MAKELANGID(LANG_ENGLISH, SUBLANG_DEFAULT)) ==
          Language::SimplifiedChinese, "explicit Chinese overrides system language");

    const auto previous = i18n::activeLanguage.load();
    i18n::SetLanguage("zh-CN");
    Check(std::wstring(i18n::Text(L"Settings", L"设置")) == L"设置", "Chinese UI strings");
    Check(std::wstring(i18n::Text(L"Fallback", L"")) == L"Fallback", "missing translation falls back");
    i18n::SetLanguage("en");
    Check(std::wstring(i18n::Text(L"Settings", L"设置")) == L"Settings", "switch back to English");
    i18n::activeLanguage.store(previous);

    const auto outer = util::AppDataDir();
    SetEnvironmentVariableW(L"TYPETIDE_DATA_DIR", (outer + L"\\selftest-localization").c_str());
    for (const char* code : {"system", "en", "zh-CN"}) {
        Settings settings;
        settings.uiLanguage = code;
        settings.nativeLanguage = ::Language::French;
        settings.foreignLanguage = ::Language::English;
        Check(settings.save(), "UI language settings save");
        Settings loaded;
        loaded.load();
        Check(loaded.uiLanguage == code, "UI language survives reload");
        Check(loaded.nativeLanguage == ::Language::French && loaded.foreignLanguage == ::Language::English,
              "UI language preserves translation language pair");
    }
    {
        std::ofstream file(Settings::filePath(), std::ios::binary);
        file << "{\"uiLanguage\":\"unsupported\"}";
    }
    Settings invalid;
    invalid.load();
    Check(invalid.uiLanguage == "system", "invalid preference falls back to system");
    {
        std::ofstream file(Settings::filePath(), std::ios::binary);
        file << "{}";
    }
    Settings legacy;
    legacy.load();
    Check(legacy.uiLanguage == "system", "existing settings default to system UI language");
    SetEnvironmentVariableW(L"TYPETIDE_DATA_DIR", outer.c_str());
}
