//
//  SapiSpeech.cpp — 系统朗读引擎（SAPI 5，Windows 自带，无三方依赖）。
//  异步 Speak，事件经 SetNotifyWindowMessage 回到主线程；
//  音色同时枚举 Desktop 与 OneCore（Win10/11 自带、覆盖语言更多）两类令牌。
//
#include "Speech.h"
#include "Localization.h"
#include "Util.h"
#include <sapi.h>
#include <map>

namespace speech {
namespace {

constexpr wchar_t kOneCoreVoices[] = L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech_OneCore\\Voices";

template <class T>
void release(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

std::wstring takeString(wchar_t* s) {
    std::wstring out = s ? s : L"";
    if (s) CoTaskMemFree(s);
    return out;
}

/// 令牌 Attributes\Language 是十六进制 LCID 列表（"804;409"），取第一个转成区域名
std::wstring localeFromLanguageAttribute(const std::wstring& attr) {
    LCID lcid = (LCID)wcstoul(attr.c_str(), nullptr, 16);
    if (!lcid) return {};
    wchar_t name[LOCALE_NAME_MAX_LENGTH]{};
    if (!LCIDToLocaleName(lcid, name, LOCALE_NAME_MAX_LENGTH, 0)) return {};
    return name;
}

std::wstring hrMessage(const wchar_t* what, HRESULT hr) {
    wchar_t buf[96];
    swprintf_s(buf, L"%s (0x%08lX)", what, (unsigned long)hr);
    return buf;
}

class SapiProvider : public Provider {
public:
    SapiProvider(HWND hwnd, UINT msg) : hwnd_(hwnd), msg_(msg) {}
    ~SapiProvider() override {
        if (voice_) voice_->Speak(L"", SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr);
        release(voice_);
    }

    Engine engine() const override { return Engine::System; }

    std::vector<Voice> voices() override { return EnumerateSystemVoices(); }

    bool speak(const Request& request, std::wstring* error) override {
        if (!ensureVoice(error)) return false;
        voice_->Speak(L"", SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr);

        ISpObjectToken* token = nullptr;
        if (!request.voiceId.empty()) {
            HRESULT hr = CoCreateInstance(CLSID_SpObjectToken, nullptr, CLSCTX_ALL,
                                          IID_ISpObjectToken, (void**)&token);
            if (SUCCEEDED(hr)) hr = token->SetId(nullptr, request.voiceId.c_str(), FALSE);
            if (FAILED(hr)) {
                release(token);
                if (error) *error = hrMessage(i18n::Text(L"voice unavailable", L"语音不可用"), hr);
                return false;
            }
        }
        HRESULT hr = voice_->SetVoice(token);  // nullptr = 系统默认音色
        release(token);
        if (FAILED(hr)) {
            if (error) *error = hrMessage(i18n::Text(L"voice unavailable", L"语音不可用"), hr);
            return false;
        }
        voice_->SetRate(SapiRate(request.rate));

        // 蓝牙耳机等输出设备空闲后重新出声要几百毫秒，期间的音频会丢（单词前半截读不出来）。
        // 先排一段静音让设备醒来；标记由 SilenceMarkup 生成、只含数字，与选中文字无关。
        // 静音流不登记到 streams_，它的事件 id 为 0，Service 会忽略。
        const std::wstring silence = SilenceMarkup(request.leadingSilenceMs);
        if (!silence.empty()) voice_->Speak(silence.c_str(), SPF_ASYNC | SPF_IS_XML, nullptr);

        ULONG stream = 0;
        // SPF_IS_NOT_XML：选中文字绝不能被当作 SAPI XML/SSML 标记解析
        hr = voice_->Speak(request.text.c_str(), SPF_ASYNC | SPF_IS_NOT_XML, &stream);
        if (FAILED(hr)) {
            if (error) *error = hrMessage(i18n::Text(L"speech engine error", L"语音引擎错误"), hr);
            return false;
        }
        streams_.clear();  // 之前的流已被清空
        streams_[stream] = request.id;
        return true;
    }

    void stop() override {
        if (voice_) voice_->Speak(L"", SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr);
        streams_.clear();
    }

    void drainEvents(std::vector<Event>& out) override {
        if (!voice_) return;
        SPEVENT ev{};
        ULONG fetched = 0;
        while (SUCCEEDED(voice_->GetEvents(1, &ev, &fetched)) && fetched == 1) {
            auto it = streams_.find(ev.ulStreamNum);
            const uint64_t id = it != streams_.end() ? it->second : 0;
            switch (ev.eEventId) {
            case SPEI_START_INPUT_STREAM:
                out.push_back({id, EventType::Started});
                break;
            case SPEI_WORD_BOUNDARY:
                out.push_back({id, EventType::WordBoundary, (size_t)ev.lParam, (size_t)ev.wParam});
                break;
            case SPEI_END_INPUT_STREAM:
                out.push_back({id, EventType::Finished});
                if (it != streams_.end()) streams_.erase(it);
                break;
            default:
                break;
            }
            clearEvent(ev);
        }
    }

private:
    bool ensureVoice(std::wstring* error) {
        if (voice_) return true;
        HRESULT hr = CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_ISpVoice, (void**)&voice_);
        if (FAILED(hr)) {
            voice_ = nullptr;
            if (error) *error = hrMessage(i18n::Text(L"speech engine unavailable", L"语音引擎不可用"), hr);
            return false;
        }
        const ULONGLONG interest = SPFEI(SPEI_START_INPUT_STREAM) | SPFEI(SPEI_END_INPUT_STREAM) |
                                   SPFEI(SPEI_WORD_BOUNDARY);
        voice_->SetInterest(interest, interest);
        voice_->SetNotifyWindowMessage(hwnd_, msg_, 0, 0);
        return true;
    }

    // 等价于 sphelper.h 的 SpClearEvent（不引入依赖 ATL 的头文件）
    static void clearEvent(SPEVENT& ev) {
        switch (ev.elParamType) {
        case SPET_LPARAM_IS_POINTER:
        case SPET_LPARAM_IS_STRING:
            CoTaskMemFree((void*)ev.lParam);
            break;
        case SPET_LPARAM_IS_TOKEN:
        case SPET_LPARAM_IS_OBJECT:
            if (ev.lParam) ((IUnknown*)ev.lParam)->Release();
            break;
        default:
            break;
        }
        ev = SPEVENT{};
    }

public:
    static void enumerate(const wchar_t* categoryId, std::vector<Voice>& out) {
        ISpObjectTokenCategory* category = nullptr;
        IEnumSpObjectTokens* tokens = nullptr;
        if (FAILED(CoCreateInstance(CLSID_SpObjectTokenCategory, nullptr, CLSCTX_ALL,
                                    IID_ISpObjectTokenCategory, (void**)&category)) ||
            FAILED(category->SetId(categoryId, FALSE)) ||
            FAILED(category->EnumTokens(nullptr, nullptr, &tokens))) {
            release(category);
            return;  // OneCore 类别在旧系统上可能不存在
        }
        ISpObjectToken* token = nullptr;
        while (tokens->Next(1, &token, nullptr) == S_OK) {
            Voice v;
            wchar_t* raw = nullptr;
            if (SUCCEEDED(token->GetId(&raw))) v.id = takeString(raw);
            raw = nullptr;
            if (SUCCEEDED(token->GetStringValue(nullptr, &raw))) v.name = takeString(raw);
            ISpDataKey* attributes = nullptr;
            if (SUCCEEDED(token->OpenKey(L"Attributes", &attributes))) {
                raw = nullptr;
                if (SUCCEEDED(attributes->GetStringValue(L"Language", &raw)))
                    v.locale = localeFromLanguageAttribute(takeString(raw));
                release(attributes);
            }
            const std::wstring lower = util::ToLower(v.name);
            v.quality = (lower.find(L"natural") != std::wstring::npos ||
                         lower.find(L"neural") != std::wstring::npos) ? 1 : 0;
            bool duplicate = false;
            for (const Voice& existing : out)
                if (_wcsicmp(existing.id.c_str(), v.id.c_str()) == 0) duplicate = true;
            if (!v.id.empty() && !v.locale.empty() && !duplicate) out.push_back(std::move(v));
            release(token);
        }
        release(tokens);
        release(category);
    }

private:
    HWND hwnd_;
    UINT msg_;
    ISpVoice* voice_ = nullptr;
    std::map<ULONG, uint64_t> streams_;  // SAPI 流编号 → 请求 id
};

} // namespace

std::unique_ptr<Provider> MakeSapiProvider(HWND notifyWindow, UINT notifyMessage) {
    return std::make_unique<SapiProvider>(notifyWindow, notifyMessage);
}

std::vector<Voice> EnumerateSystemVoices() {
    std::vector<Voice> result;
    for (const wchar_t* category : {SPCAT_VOICES, kOneCoreVoices})
        SapiProvider::enumerate(category, result);
    return result;
}

} // namespace speech
