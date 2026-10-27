//
//  Settings.h — 全局设置（对应 macOS 的 AppSettings），
//  JSON 持久化到 %APPDATA%\TypeTide\settings.json。
//
#pragma once
#include <windows.h>
#include "Language.h"
#include <map>
#include <string>
#include <vector>

enum class TranslationBackend { BuiltIn, Ollama, OpenAI };

/// 名词解释用哪个后端：Follow = 跟随翻译后端
enum class ExplainBackend { Follow, Ollama, OpenAI };

/// 弹窗关闭方式：点外部关闭 / 仅手动（✕ 或 Esc）
enum class PopupDismiss { ClickOutside, Manual };

/// 划词触发方式
enum class SelectionTrigger {
    None,  // 仅快捷键
    Icon,  // 划词后显示小图标，点击翻译
    Auto,  // 划词后直接弹出翻译
};

enum class ShortcutAction {
    SmartPopup,
    NativePopup,
    ForeignPopup,
    SmartReplace,
    NativeReplace,
    ForeignReplace,
};

/// 全局快捷键（RegisterHotKey 语义）
struct Hotkey {
    UINT modifiers = MOD_ALT;  // MOD_ALT / MOD_CONTROL / MOD_SHIFT / MOD_WIN 组合
    UINT vk = 'D';

    std::wstring displayString() const;
    bool isConfigured() const { return vk != 0; }
    bool operator==(const Hotkey&) const = default;
};

struct Settings {
    std::string uiLanguage = "system"; // system / en / zh-CN; independent of translation languages
    bool enabled = true;
    TranslationBackend backend = TranslationBackend::BuiltIn;

    // Ollama
    std::string ollamaHost = "http://127.0.0.1";
    int ollamaPort = 11434;
    std::string ollamaModel = "qwen2.5:3b";

    // OpenAI 兼容
    std::string openAIBaseURL = "https://api.openai.com/v1";
    std::string openAIKey;
    std::string openAIModel = "gpt-5-mini";

    // 语言（native = 母语，foreign = 外语）
    Language nativeLanguage = Language::Chinese;
    Language foreignLanguage = Language::English;
    TranslationDirection readDirection = TranslationDirection::Auto;
    TranslationDirection rewriteDirection = TranslationDirection::Auto;

    // 快捷键
    Hotkey readShortcut{MOD_ALT, 'D'};
    Hotkey rewriteShortcut{MOD_ALT, 'R'};
    ShortcutAction readShortcutAction = ShortcutAction::SmartPopup;
    ShortcutAction rewriteShortcutAction = ShortcutAction::SmartReplace;
    Hotkey speakShortcut{MOD_ALT, 'S'};  // 朗读选中文字（再按一次停止）
    Hotkey explainShortcut{MOD_ALT, 'E'};  // 名词解释

    // 行为
    SelectionTrigger selectionTrigger = SelectionTrigger::None;
    bool rewritePreview = false;  // false = 直接替换
    RewriteStyle readStyle = RewriteStyle::Faithful;
    RewriteStyle rewriteStyle = RewriteStyle::Faithful;

    // 弹窗（尺寸均为逻辑像素，取值范围见 PopupPlacement.h）
    PopupDismiss popupDismiss = PopupDismiss::ClickOutside;
    int popupMaxWidth = 520;   // 自动与手动尺寸都受限
    int popupMaxHeight = 440;
    int popupWidth = 0;        // 用户拖边缘调出的尺寸；0 = 按内容自动
    int popupHeight = 0;

    // 朗读
    double speechRate = 1.0;               // 0.5–2.0 倍速
    bool autoSpeakTranslation = false;     // 翻译完成后自动朗读译文
    std::map<std::string, std::wstring> speechVoices;  // 语言代码 → 音色 id（缺省 = 自动）

    // 名词解释（独立模型配置；空字段 = 沿用翻译设置）
    ExplainBackend explainBackend = ExplainBackend::Follow;
    std::string explainOllamaModel;
    std::string explainOpenAIBaseURL;
    std::string explainOpenAIKey;      // 持久化在 Windows 凭据管理器
    std::string explainOpenAIModel;
    ExplainDetail explainDetail = ExplainDetail::Concise;

    // 跳过的应用（exe 名，不区分大小写，可不带 .exe）
    std::vector<std::wstring> skipApps;

    bool hasCompletedFirstLaunch = false;
    long long lastUpdateCheck = 0;  // Unix 秒

    /// 已配置的快捷键（翻译 / 改写 / 解释 / 朗读）是否有重复
    bool hasDuplicateShortcuts() const;

    // --- 持久化 ---
    static Settings& shared();
    void load();
    /// 原子保存；失败时保留旧文件并返回 false。
    bool save() const;
    static std::wstring filePath();
};
