//
//  Settings.h — 全局设置（对应 macOS 的 AppSettings），
//  JSON 持久化到 %APPDATA%\TypeTide\settings.json。
//
#pragma once
#include <windows.h>
#include "Handoff.h"
#include "Language.h"
#include "WebSearch.h"
#include <array>
#include <map>
#include <string>
#include <vector>

enum class TranslationBackend { BuiltIn, Ollama, OpenAI };

/// 名词解释用哪个后端：Follow = 跟随翻译后端
enum class ExplainBackend { Follow, Ollama, OpenAI };

/// 自定义转交目标的方式：链接（协议预填）/ 程序（复制后自动粘贴）
enum class HandoffKind { Link, App };

/// 解释转交的自定义目标（填了名称和链接地址 / 程序路径才出现在「转交」菜单）
struct HandoffApp {
    std::wstring name;
    std::wstring path;           // 程序：exe 路径
    bool autoSend = false;       // 程序：自动粘贴后按 Enter 发送
    HandoffKind kind = HandoffKind::Link;
    // 链接：地址 + 转交提示词（必填）+ 工作空间（可选）+ 其他参数
    std::wstring address;
    std::wstring promptParam;    // 转交提示词的参数名，值 = 转交内容
    bool promptBrief = false;    // 转交内容用精简简报（默认全文）
    std::wstring workspaceParam; // 工作空间的参数名；空 = 不传目录
    std::wstring workspace;      // 工作空间目录；空 = 默认工作目录
    std::vector<handoff::LinkParam> extraParams;  // 其他参数：值按原样发送（旧配置里的 {变量} 照常替换）

    /// 拼成通用链接设置：提示词行（名称可能为空，校验时报错）、工作空间行（填了参数名才有）、其他参数
    handoff::LinkSpec linkSpec() const;
};
/// 自定义目标上限
constexpr size_t kMaxHandoffApps = 5;
/// 自定义链接目标「其他参数」上限（加上提示词和工作空间不超过 handoff::kMaxLinkParams）
constexpr size_t kMaxHandoffExtraParams = handoff::kMaxLinkParams - 2;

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

inline constexpr Hotkey kDefaultReadShortcut{MOD_ALT, 'D'};
inline constexpr Hotkey kDefaultRewriteShortcut{MOD_CONTROL | MOD_SHIFT, 'R'};
inline constexpr Hotkey kDefaultSpeakShortcut{MOD_ALT, 'S'};
inline constexpr Hotkey kDefaultExplainShortcut{MOD_ALT, 'E'};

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
    Hotkey readShortcut = kDefaultReadShortcut;
    Hotkey rewriteShortcut = kDefaultRewriteShortcut;
    ShortcutAction readShortcutAction = ShortcutAction::SmartPopup;
    ShortcutAction rewriteShortcutAction = ShortcutAction::SmartReplace;
    Hotkey speakShortcut = kDefaultSpeakShortcut;      // 朗读选中文字（再按一次停止）
    Hotkey explainShortcut = kDefaultExplainShortcut;  // 名词解释

    // 行为
    SelectionTrigger selectionTrigger = SelectionTrigger::None;
    bool rewritePreview = false;  // false = 直接替换
    RewriteStyle readStyle = RewriteStyle::Readable;  // 新安装默认易读；已保存的设置保持原值
    RewriteStyle rewriteStyle = RewriteStyle::Faithful;

    // 弹窗（尺寸均为逻辑像素，取值范围见 PopupPlacement.h）
    PopupDismiss popupDismiss = PopupDismiss::ClickOutside;
    int popupMaxWidth = 520;   // 固定宽度；0 = 自动（屏幕 1/3）。拖左右边缘会改写
    int popupMaxHeight = 440;  // 高度随内容长到此值后滚动；0 = 不限。拖下边缘会改写

    // 朗读
    double speechRate = 1.0;               // 0.5–2.0 倍速
    bool autoSpeakTranslation = false;     // 翻译完成后自动朗读译文
    int speechLeadingSilenceMs = 400;      // 朗读前的静音（0–2000）：蓝牙耳机唤醒会吞掉开头
    std::map<std::string, std::wstring> speechVoices;  // 语言代码 → 音色 id（缺省 = 自动）

    // 名词解释（独立模型配置；空字段 = 沿用翻译设置）
    ExplainBackend explainBackend = ExplainBackend::Follow;
    std::string explainOllamaModel;
    std::string explainOpenAIBaseURL;
    std::string explainOpenAIKey;      // 持久化在 Windows 凭据管理器
    std::string explainOpenAIModel;
    ExplainDetail explainDetail = ExplainDetail::Concise;
    /// 解释前联网搜索（默认关闭）；Key 持久化在 Windows 凭据管理器
    websearch::Provider explainWebSearch = websearch::Provider::Off;
    std::string tavilyApiKey;
    std::string bochaApiKey;
    /// 解释转交：程序路径空 = 自动检测。各目标的目录空 = 用默认工作目录 handoffWorkDir，
    /// 它也空 = ~/.typetide（见 handofflaunch::WorkDir）
    bool handoffClaudeDesktop = true;
    bool handoffChatGpt = true;  // ChatGPT 桌面版（codex:// 链接）
    std::wstring handoffChatGptDir;
    bool handoffClaudeCode = true;
    std::wstring claudeCodePath;
    std::wstring claudeCodeDir;
    bool handoffCodex = true;
    std::wstring codexPath;
    std::wstring codexDir;
    std::wstring handoffWorkDir;  // 默认工作目录
    std::vector<HandoffApp> handoffApps;  // 最多 kMaxHandoffApps 个，按菜单顺序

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
    /// 每次 save() 加一（主线程）。设置窗口隐藏期间若有别处改动并保存，再次打开时据此重建控件
    static unsigned revision();
};
