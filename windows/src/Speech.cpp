#include "Speech.h"
#include "Localization.h"
#include "LocalDiagnostics.h"
#include "Settings.h"
#include "Util.h"
#include <algorithm>
#include <cmath>

namespace speech {

// ---------- 纯函数 ----------

const wchar_t* PreferredLocale(Language l) {
    switch (l) {
    case Language::English: return L"en-US";
    case Language::Chinese: return L"zh-CN";
    case Language::Hindi: return L"hi-IN";
    case Language::Spanish: return L"es-ES";
    case Language::French: return L"fr-FR";
    case Language::Arabic: return L"ar-SA";
    case Language::Bengali: return L"bn-IN";
    case Language::Russian: return L"ru-RU";
    case Language::Portuguese: return L"pt-BR";
    case Language::Indonesian: return L"id-ID";
    case Language::Vietnamese: return L"vi-VN";
    }
    return L"en-US";
}

namespace {

/// "es_MX" / "ES-mx" → "es-mx"，便于比较
std::wstring normalizeLocale(std::wstring locale) {
    std::replace(locale.begin(), locale.end(), L'_', L'-');
    return util::ToLower(util::Trim(locale));
}

} // namespace

std::optional<Language> LanguageForLocale(const std::wstring& locale) {
    std::wstring norm = normalizeLocale(locale);
    std::wstring prefix = norm.substr(0, norm.find(L'-'));
    for (Language l : lang::All)
        if (prefix == util::Widen(lang::Code(l))) return l;
    return std::nullopt;
}

std::optional<Voice> SelectVoice(const std::vector<Voice>& voices, Language language,
                                 const std::wstring& preferredId) {
    const Voice* best = nullptr;
    int bestScore = -1;
    const std::wstring preferredLocale = normalizeLocale(PreferredLocale(language));
    for (const Voice& v : voices) {
        if (LanguageForLocale(v.locale) != language) continue;
        if (!preferredId.empty() && v.id == preferredId) return v;
        // 区域优先，同区域再比音质；分数相同保留先出现的
        int score = (normalizeLocale(v.locale) == preferredLocale ? 1000 : 0) + std::clamp(v.quality, 0, 999);
        if (score > bestScore) {
            best = &v;
            bestScore = score;
        }
    }
    if (!best) return std::nullopt;
    return *best;
}

int SapiRate(double multiplier) {
    multiplier = std::clamp(multiplier, 0.5, 2.0);
    return std::clamp((int)std::lround(10.0 * std::log(multiplier) / std::log(3.0)), -10, 10);
}

std::wstring SilenceMarkup(int milliseconds) {
    if (milliseconds <= 0) return {};
    wchar_t buf[48];
    swprintf_s(buf, L"<silence msec=\"%d\"/>", std::min(milliseconds, kMaxLeadingSilenceMs));
    return buf;
}

Language SingleWordLanguage(const std::wstring& word, bool inEnglishDictionary,
                            std::optional<Language> source, Language foreign) {
    if (inEnglishDictionary) return Language::English;
    if (auto detected = lang::Detect(word)) return *detected;
    return source.value_or(foreign);
}

std::wstring PrepareText(const std::wstring& text) {
    std::wstring trimmed = util::Trim(text);
    if (trimmed.size() > kMaxCharacters) trimmed.resize(kMaxCharacters);
    return trimmed;
}

const wchar_t* SampleText(Language l) {
    switch (l) {
    case Language::English: return L"Hello! This is how TypeTide reads English.";
    case Language::Chinese: return L"你好！这是 TypeTide 朗读中文的效果。";
    case Language::Hindi: return L"नमस्ते! TypeTide हिंदी ऐसे पढ़ता है।";
    case Language::Spanish: return L"¡Hola! Así lee TypeTide en español.";
    case Language::French: return L"Bonjour ! Voici comment TypeTide lit le français.";
    case Language::Arabic: return L"مرحبا! هكذا يقرأ TypeTide اللغة العربية.";
    case Language::Bengali: return L"নমস্কার! TypeTide এভাবে বাংলা পড়ে।";
    case Language::Russian: return L"Привет! Так TypeTide читает по-русски.";
    case Language::Portuguese: return L"Olá! É assim que o TypeTide lê em português.";
    case Language::Indonesian: return L"Halo! Beginilah TypeTide membaca bahasa Indonesia.";
    case Language::Vietnamese: return L"Xin chào! Đây là cách TypeTide đọc tiếng Việt.";
    }
    return L"Hello!";
}

// ---------- Service ----------

Service& Service::shared() {
    static Service s;
    return s;
}

void Service::init(HWND notifyWindow, UINT notifyMessage) {
    notifyWindow_ = notifyWindow;
    notifyMessage_ = notifyMessage;
}

Provider* Service::provider() {
    // Plan B 时按 Settings 的 speechEngine 选择；目前只有系统引擎
    if (!provider_ && notifyWindow_) provider_ = MakeSapiProvider(notifyWindow_, notifyMessage_);
    return provider_.get();
}

void Service::refreshVoices() {
    voices_.reset();
}

std::vector<Voice> Service::voices(Language language) {
    std::vector<Voice> result;
    Provider* p = provider();
    if (!p) return result;
    if (!voices_) voices_ = p->voices();
    for (const Voice& v : *voices_)
        if (LanguageForLocale(v.locale) == language) result.push_back(v);
    return result;
}

bool Service::speak(const std::wstring& text, std::optional<Language> language, Source source,
                    std::wstring* error) {
    auto fail = [&](const wchar_t* message, const char* category) {
        if (error) *error = message;
        diagnostics::Record("speech", "failure", "system", {}, category, -1, -1, (int)text.size());
        return false;
    };

    std::wstring prepared = PrepareText(text);
    if (prepared.empty()) return fail(i18n::Text(L"There is no text to read aloud.", L"没有可朗读的文本。"), "empty");
    Provider* p = provider();
    if (!p) return fail(i18n::Text(L"Speech is not available.", L"朗读功能不可用。"), "engine");

    const Settings& s = Settings::shared();
    Request request{++nextId_, prepared, L"", s.speechRate, s.speechLeadingSilenceMs};
    if (language) {
        if (!voices_) voices_ = p->voices();
        auto it = s.speechVoices.find(lang::Code(*language));
        auto voice = SelectVoice(*voices_, *language, it != s.speechVoices.end() ? it->second : L"");
        if (!voice) {
            voices_.reset();  // 下次重新枚举，用户可能正去安装语音
            std::wstring message = i18n::Text(L"No ", L"尚未安装 ") + util::Widen(lang::PromptName(*language)) +
                i18n::Text(L" voice is installed. Add one in Windows Settings → Time & language → Speech.",
                           L" 语音。请在 Windows 设置 → 时间和语言 → 语音中添加。");
            if (error) *error = message;
            diagnostics::Record("speech", "failure", "system", {}, "noVoice", -1, -1, (int)prepared.size());
            return false;
        }
        request.voiceId = voice->id;
    }

    if (speakingId_) finish("cancelled");
    std::wstring engineError;
    if (!p->speak(request, &engineError)) {
        if (error) *error = i18n::Text(L"Couldn't read aloud: ", L"无法朗读：") + engineError;
        diagnostics::Record("speech", "failure", "system", {}, "engine", -1, -1, (int)prepared.size());
        if (onStateChanged) onStateChanged();
        return false;
    }
    speakingId_ = request.id;
    source_ = source;
    startedAt_ = GetTickCount64();
    firstAudioMs_ = -1;
    characters_ = (int)prepared.size();
    if (onStateChanged) onStateChanged();
    return true;
}

void Service::stop() {
    if (!speakingId_) return;
    if (provider_) provider_->stop();
    finish("cancelled");
    if (onStateChanged) onStateChanged();
}

void Service::finish(const char* outcome, const std::string& errorCategory) {
    diagnostics::Record("speech", outcome, "system", {}, errorCategory, firstAudioMs_,
                        (int)(GetTickCount64() - startedAt_), characters_);
    speakingId_ = 0;
}

void Service::handleNotify() {
    if (!provider_) return;
    std::vector<Event> events;
    provider_->drainEvents(events);
    bool changed = false;
    for (const Event& e : events) {
        if (e.id == 0 || e.id != speakingId_) continue;  // 已被打断的旧请求
        switch (e.type) {
        case EventType::Started:
            break;  // 流开始时还没出声，首音延迟以第一个词边界为准
        case EventType::WordBoundary:
            // 二期逐词高亮也从这里取位置
            if (firstAudioMs_ < 0) firstAudioMs_ = (int)(GetTickCount64() - startedAt_);
            break;
        case EventType::Finished:
            finish("success");
            changed = true;
            break;
        case EventType::Failed:
            util::Log("speech: engine failure %s", util::Narrow(e.error).c_str());
            finish("failure", "engine");
            changed = true;
            break;
        }
    }
    if (changed && onStateChanged) onStateChanged();
}

} // namespace speech
