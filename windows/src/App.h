//
//  App.h — 主编排（对应 macOS 的 TriggerController + AppDelegate）：
//  隐藏主窗口接收热键 / 托盘 / 工作线程消息，串起取词 → 翻译 → 弹窗/替换。
//
#pragma once
#include <windows.h>
#include "Elevation.h"
#include "HandoffLaunch.h"
#include "Language.h"
#include "PopupWindow.h"
#include "SelectionCapture.h"
#include "Translator.h"
#include "TrayIcon.h"
#include <functional>
#include <optional>
#include <string>

enum class ShortcutAction;

// 主窗口自定义消息
constexpr UINT WM_APP_TRAY = WM_APP + 1;
constexpr UINT WM_APP_TR_DELTA = WM_APP + 2;    // wParam=reqId, lParam=std::wstring*（接收方释放）
constexpr UINT WM_APP_TR_DONE = WM_APP + 3;     // wParam=reqId, lParam=DoneMsg*
constexpr UINT WM_APP_REWRITE_DONE = WM_APP + 4;// lParam=RewriteResult*
constexpr UINT WM_APP_UPDATE = WM_APP + 5;      // 有新版本
constexpr UINT WM_APP_OPEN_SETTINGS = WM_APP + 6;
constexpr UINT WM_APP_MODELS = WM_APP + 7;          // lParam=std::vector<std::wstring>*（接收方释放）
constexpr UINT WM_APP_READ_CAPTURED = WM_APP + 8;   // lParam=capture::Capture*（可空；接收方释放）
constexpr UINT WM_APP_REWRITE_CAPTURED = WM_APP + 9;// 同上
constexpr UINT WM_APP_TTS_EVENT = WM_APP + 10;      // SAPI 朗读事件通知
constexpr UINT WM_APP_SPEAK_CAPTURED = WM_APP + 11; // wParam=1 前台是终端；lParam=capture::Capture*（可空；接收方释放）
constexpr UINT WM_APP_EXPLAIN_CAPTURED = WM_APP + 12;// lParam=capture::Capture*（可空；接收方释放）
constexpr UINT WM_APP_TR_STATUS = WM_APP + 14;      // wParam=reqId, lParam=translator::StreamStatus
constexpr UINT WM_APP_ELEVATE_RESULT = WM_APP + 13; // wParam=LaunchSelfElevated 的错误码（0 = 新实例已启动）
constexpr UINT WM_APP_HANDOFF_CONDENSED = WM_APP + 15; // wParam=转交序号，lParam=CondenseMsg*（接收方释放）
constexpr UINT WM_APP_HANDOFF_DONE = WM_APP + 16;      // lParam=handofflaunch::Result*（接收方释放）

constexpr wchar_t kAppWindowClass[] = L"TypeTideApp";

class App {
public:
    static App& shared();

    bool init(HINSTANCE inst);
    HWND hwnd() const { return hwnd_; }
    bool shortcutsRegistered() const { return shortcutsReady_; }
    const std::wstring& shortcutIssue() const { return shortcutIssue_; }

    /// 根据开关 + 快捷键 + 划词设置重新装配触发（设置变化后调用）
    void applyEnabledState();
    void openSettings();

private:
    App() = default;
    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp);

    struct DoneMsg {
        bool ok;
        std::wstring error;
    };
    struct CondenseMsg {
        bool ok;
        std::wstring text;  // ok：简报；否则错误
    };
    struct RewriteResult {
        bool ok;
        std::wstring text;    // 译文（ok 时）
        std::wstring error;
        bool isWholeField;
        RECT anchor;
        bool hasAnchor;
        std::wstring original;
        Language target;
        std::optional<Language> source;
        RewriteStyle style;
    };
    struct Direction {
        std::optional<Language> from;
        Language to;
    };

    void performShortcutAction(ShortcutAction action);
    void handleRead(std::optional<Language> targetOverride = std::nullopt);
    void handleRewrite(std::optional<Language> targetOverride = std::nullopt);
    void presentRead(const capture::Capture& cap, std::optional<Language> targetOverride = std::nullopt);
    void proceedRewrite(const capture::Capture& cap, std::optional<Language> targetOverride = std::nullopt);
    /// 朗读快捷键：正在读则停止，否则取词并朗读（不弹窗）
    void handleSpeak();
    void speakCaptured(const capture::Capture& cap);
    /// 弹窗 Listen 按钮（toggle=true，正在读则停止）/ 自动朗读：朗读当前译文
    void speakPopupTranslation(bool toggle);
    /// 解释快捷键：取词 → 解释弹窗
    void handleExplain();
    void presentExplain(const capture::Capture& cap);
    /// 读弹窗的翻译模式回调（Replace / 改目标语言 / Retry / Explain）
    void configureReadTranslation();
    /// 弹窗切到解释模式；backToTranslation 为空时不显示 Translation 按钮
    void configureExplanation(std::function<void()> backToTranslation);
    /// 超长输入直接弹错误提示（LLM 又慢又贵，弹窗也放不下）；返回 true = 已拦截
    bool rejectIfTooLong(const capture::Capture& cap);
    Direction resolveDirection(const std::wstring& text, TranslationDirection mode, bool isWrite) const;
    void startStream(const std::wstring& text, std::optional<Language> from, Language to, RewriteStyle style);
    void startExplainStream(const std::wstring& text, Language language);
    /// 发起流式请求（翻译 / 解释共用），结果经 WM_APP_TR_DELTA / WM_APP_TR_DONE 回主线程
    void startRequest(const TranslationRequest& req);
    /// 改写预览 / 改写失败弹窗的回调（Replace / 改目标语言 / Retry / 改源语言）
    void configureRewritePreview();
    /// 弹窗可改选本次请求的源语言（错误状态下显示）
    void configureSourceChange();
    void setupSelectionTrigger();
    bool foregroundAppSkipped() const;
    void showErrorPopup(const std::wstring& original, Language target, RECT anchor, const std::wstring& error);
    /// 前台是更高权限（管理员）程序：记日志 + 弹专门提示（含"以管理员身份重启"），返回 true = 已拦截。
    /// UIPI 下 UIA 与合成按键注定失败，不再走注定空等的剪贴板兜底。
    bool blockedByElevation(const elevation::Target& fg, const char* action);
    void showElevationPopup(const elevation::Target& fg);
    /// 以管理员身份重启（UAC 在工作线程等待，结果经 WM_APP_ELEVATE_RESULT 回来）
    void restartElevated();
    void quit();

    // 解释转交（弹窗「转交 ▾」）
    std::vector<PopupMenuItem> handoffMenu();
    void startHandoff(int index);
    void onHandoffCondensed(uint64_t id, const CondenseMsg& msg);
    void launchHandoff(handofflaunch::Job job);
    void cancelHandoff();
    struct PendingHandoff {
        uint64_t id = 0;
        handofflaunch::Target target;
        std::wstring fullText;
        Language language = Language::English;
        std::wstring workDir;
        handoff::LinkValues linkValues;  // 链接目标：转交内容以外的变量
    };
    std::vector<handofflaunch::Target> handoffTargets_;  // 最近一次菜单对应的目标
    std::optional<PendingHandoff> pendingHandoff_;       // 等待模型精简
    uint64_t handoffSeq_ = 0;
    uint64_t condenseReq_ = 0;

    HWND hwnd_ = nullptr;
    TrayIcon tray_;
    uint64_t currentReq_ = 0;
    std::optional<Language> currentSource_;   // 弹窗重定向语言时沿用
    std::wstring currentText_;
    RewriteStyle currentStyle_ = RewriteStyle::Faithful;
    bool currentReplaceSelectAll_ = false;    // 弹窗 Replace 时是否先全选
    bool currentSingleWord_ = false;          // 单个单词：显示音标、朗读只读原词
    std::wstring currentPhonetic_;            // 离线词典音标（空 = 词典没有）
    /// 设置当前文本并判定单词/查音标（阅读、解释入口调用）
    void prepareReadText(const std::wstring& text);
    /// 单词且词典没有：让模型首行输出音标（内置翻译模型不支持）
    bool wantsModelPhonetic(TranslationTask task) const;
    std::wstring shortcutIssue_;              // 快捷键注册问题（设置页「快捷键」内联显示）
    bool readShortcutRegistered_ = false;
    bool rewriteShortcutRegistered_ = false;
    bool speakShortcutRegistered_ = false;
    bool explainShortcutRegistered_ = false;
    bool shortcutsReady_ = false;
    UINT taskbarCreatedMsg_ = 0;   // explorer 重启后重挂托盘图标
    bool restartingElevated_ = false;
};
