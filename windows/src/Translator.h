//
//  Translator.h — 翻译服务：提示词、Ollama / OpenAI 兼容后端（流式）、LRU 缓存。
//  对应 macOS 的 TranslationService + providers。
//
//  stream() 在工作线程执行，回调也在工作线程触发；
//  UI 侧（App）负责用 PostMessage 转回主线程。缓存命中时回调在调用线程同步触发。
//
#pragma once
#include "Language.h"
#include "Settings.h"
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

/// 请求任务：翻译，或名词解释（解释走独立的模型配置档与提示词）
enum class TranslationTask { Translate, Explain };

struct TranslationRequest {
    std::wstring text;
    std::optional<Language> source;  // nullopt = 让模型自动判断
    Language target = Language::English;  // Explain 时 = 解释所用语言
    RewriteStyle style = RewriteStyle::Faithful;
    TranslationTask task = TranslationTask::Translate;
    ExplainDetail detail = ExplainDetail::Concise;
};

namespace translator {

struct HealthCheckResult {
    bool ok = false;
    std::wstring message;
    int firstTokenMs = -1;
    int totalMs = 0;
};

/// 一次请求实际使用的后端（与 macOS ModelProfile 对应）。工作线程只读这份快照。
struct ModelProfile {
    TranslationBackend backend = TranslationBackend::BuiltIn;
    std::string model;          // Ollama / OpenAI 模型名；内置为空
    std::string openAIBaseURL;  // 仅 OpenAI
    std::string openAIKey;      // 仅 OpenAI
    std::string ollamaHost = "http://127.0.0.1";
    int ollamaPort = 11434;
};

/// 翻译使用的配置档（当前翻译后端）
ModelProfile TranslationProfile(const Settings& s);
/// 解释使用的配置档；无法解释（跟随内置模型）时返回 nullopt 并填 error。
/// 空字段沿用翻译设置；翻译 Key 只在 base URL 相同时沿用。
std::optional<ModelProfile> ResolveExplainProfile(const Settings& s, std::wstring* error);

/// 超过该字符数按"段落"解释（提取关键术语）
constexpr size_t kExplainPassageThreshold = 120;
/// 解释提示词（与 macOS ExplainPrompt 逐字一致）
std::string ExplainSystemPrompt(Language language, ExplainDetail detail, const std::wstring& text);
std::string ExplainPlainPrompt(const std::wstring& text, Language language, ExplainDetail detail);

/// 提示词构造（与 macOS TranslationPrompt 保持一致）
std::string SystemPrompt(Language target, std::optional<Language> source, RewriteStyle style);
std::string PlainPrompt(const std::wstring& text, Language target, std::optional<Language> source, RewriteStyle style);

using DeltaFn = std::function<void(uint64_t reqId, const std::wstring& delta)>;
using DoneFn = std::function<void(uint64_t reqId, bool ok, const std::wstring& error)>;

/// 发起流式翻译，返回请求 id。命中缓存时同步回调全文 + 完成。
uint64_t Stream(const TranslationRequest& req, DeltaFn onDelta, DoneFn onDone);

/// 取消某个请求（对应流式任务尽快退出，不再回调）
void Cancel(uint64_t reqId);

/// 取消全部活跃请求（退出前调用）
void CancelAll();

/// 阻塞式完整翻译（改写直接替换用）。失败返回 nullopt 并填 error。
std::optional<std::wstring> TranslateFully(const TranslationRequest& req, std::wstring* error);

/// Async backend health check using fixed synthetic text. Invoke on the main thread so
/// backend settings are snapshotted safely; completion runs on a worker thread.
void CheckHealthAsync(std::function<void(HealthCheckResult)> completion);

/// 测试钩子：清空缓存
void ClearCacheForTesting();

/// Pure streaming helpers shared by production parsing and contract self-tests.
std::optional<std::wstring> ParseOpenAISSELine(const std::string& line);
std::vector<std::string> AssembleLinesForTesting(const std::vector<std::string>& fragments);

} // namespace translator
