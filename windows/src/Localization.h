#pragma once
#include <windows.h>
#include <atomic>
#include <string_view>

// UI language is separate from the language pair used for translation.
// Workers read this atomic snapshot, never Settings::shared().
namespace i18n {

enum class Language { English, SimplifiedChinese };

inline const char* NormalizeLanguage(std::string_view code) {
    if (code == "en") return "en";
    if (code == "zh-CN") return "zh-CN";
    return "system";
}

inline Language ResolveLanguage(std::string_view code, LANGID systemLanguage) {
    if (code == "en") return Language::English;
    if (code == "zh-CN") return Language::SimplifiedChinese;
    return PRIMARYLANGID(systemLanguage) == LANG_CHINESE
        ? Language::SimplifiedChinese : Language::English;
}

inline std::atomic<Language> activeLanguage{Language::English};

inline void SetLanguage(std::string_view code) {
    activeLanguage.store(ResolveLanguage(code, GetUserDefaultUILanguage()), std::memory_order_relaxed);
}

// Literal pairs keep source and translation together. An untranslated entry
// falls back to English; returned strings have static lifetime.
inline const wchar_t* Text(const wchar_t* english, const wchar_t* chinese) {
    return activeLanguage.load(std::memory_order_relaxed) == Language::SimplifiedChinese &&
           chinese && *chinese ? chinese : english;
}

} // namespace i18n
