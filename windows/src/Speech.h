//
//  Speech.h — 朗读（对应 macOS 的 Speech/*）。
//  Service 负责选音色 / 状态 / 诊断，具体发声交给可切换的 Provider：
//  本期只有系统 SAPI（SapiSpeech.cpp）；云端等引擎只需再实现一个 speech::Provider。
//  所有方法只在主线程调用；Provider 的事件以窗口消息投递回主线程，不阻塞消息循环。
//
#pragma once
#include <windows.h>
#include "Language.h"
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace speech {

enum class Engine { System };

struct Voice {
    std::wstring id;      // 引擎内唯一标识（SAPI 为令牌 id）
    std::wstring name;    // 展示名
    std::wstring locale;  // BCP-47，如 "zh-CN"
    int quality = 0;      // 越大越好（自然/神经音色更高）
};

struct Request {
    uint64_t id = 0;
    std::wstring text;
    std::wstring voiceId;  // 空 = 引擎默认音色
    double rate = 1.0;     // 0.5–2.0 倍速
    int leadingSilenceMs = 0;  // 正文前先播的静音，让蓝牙耳机等输出设备先唤醒
};

enum class EventType { Started, WordBoundary, Finished, Failed };

struct Event {
    uint64_t id = 0;
    EventType type = EventType::Finished;
    size_t position = 0, length = 0;  // WordBoundary：在 Request::text 中的位置
    std::wstring error;
};

class Provider {
public:
    virtual ~Provider() = default;
    virtual Engine engine() const = 0;
    virtual std::vector<Voice> voices() = 0;
    /// 开始朗读（打断正在读的内容）；失败返回 false 并写 error
    virtual bool speak(const Request& request, std::wstring* error) = 0;
    virtual void stop() = 0;
    /// 收到通知消息后取出待处理事件
    virtual void drainEvents(std::vector<Event>& out) = 0;
};

std::unique_ptr<Provider> MakeSapiProvider(HWND notifyWindow, UINT notifyMessage);
/// 枚举系统（SAPI Desktop + OneCore）音色。不依赖 Provider 状态，可在工作线程调用（调用方负责 CoInitializeEx）
std::vector<Voice> EnumerateSystemVoices();

/// 谁发起的朗读：弹窗按钮需要据此切换 Listen / Stop
enum class Source { Popup, Shortcut, Preview };

class Service {
public:
    static Service& shared();

    void init(HWND notifyWindow, UINT notifyMessage);
    /// 朗读 text；language 为空时用系统默认音色。失败返回 false 并写 error（可直接展示）。
    bool speak(const std::wstring& text, std::optional<Language> language, Source source,
               std::wstring* error = nullptr);
    void stop();
    bool isSpeaking() const { return speakingId_ != 0; }
    Source source() const { return source_; }

    /// 某语言可用的音色（设置页下拉框用）
    std::vector<Voice> voices(Language language);
    /// 重新枚举系统音色（用户可能刚在系统设置里装了新语音）
    void refreshVoices();
    /// 已有音色缓存（没有时 voices() 会在当前线程同步枚举）
    bool hasVoices() const { return voices_.has_value(); }
    /// 用工作线程枚举好的结果替换缓存（主线程调用）
    void setVoices(std::vector<Voice> voices) { voices_ = std::move(voices); }

    /// 处理 Provider 的通知消息
    void handleNotify();

    std::function<void()> onStateChanged;

private:
    Service() = default;
    Provider* provider();
    void finish(const char* outcome, const std::string& errorCategory = {});

    HWND notifyWindow_ = nullptr;
    UINT notifyMessage_ = 0;
    std::unique_ptr<Provider> provider_;
    std::optional<std::vector<Voice>> voices_;
    uint64_t nextId_ = 0;
    uint64_t speakingId_ = 0;
    Source source_ = Source::Popup;
    ULONGLONG startedAt_ = 0;
    int firstAudioMs_ = -1;
    int characters_ = 0;
};

// ---- 纯函数（SelfTest + contracts，与 macOS SpeechVoiceSelector 一致）----

/// 各语言首选区域（"zh" → "zh-CN"）
const wchar_t* PreferredLocale(Language l);
/// 区域属于哪种语言（"es_MX" → Spanish）；不认识返回 nullopt
std::optional<Language> LanguageForLocale(const std::wstring& locale);
/// 选音色：用户为该语言选过且仍安装 → 首选区域 → 同语言其他区域；同档按 quality 高者优先
std::optional<Voice> SelectVoice(const std::vector<Voice>& voices, Language language,
                                 const std::wstring& preferredId);
/// 倍速 → SAPI 语速（-10..10，±10 约为 3 倍 / 三分之一）
int SapiRate(double multiplier);
/// 去掉首尾空白并限制长度
std::wstring PrepareText(const std::wstring& text);
/// 设置页试听用的示例句
const wchar_t* SampleText(Language l);
/// 朗读前静音的 SAPI XML（固定格式，只含数字；<= 0 返回空，超过上限截断）
std::wstring SilenceMarkup(int milliseconds);
/// 单个单词朗读用的语言：离线英语词典命中 → 英语；否则检测 → 请求来源语言 → 外语设置
Language SingleWordLanguage(const std::wstring& word, bool inEnglishDictionary,
                            std::optional<Language> source, Language foreign);

constexpr double kRates[] = {0.5, 0.75, 1.0, 1.25, 1.5, 1.75, 2.0};
constexpr size_t kMaxCharacters = 5000;
constexpr int kDefaultLeadingSilenceMs = 400;  // 实测蓝牙耳机 300ms 足够，留余量
constexpr int kMaxLeadingSilenceMs = 2000;
constexpr int kLeadingSilenceChoices[] = {0, 200, 400, 600, 800, 1000};

} // namespace speech
