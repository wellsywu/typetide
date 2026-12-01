#include "App.h"
#include "Localization.h"
#include "Handoff.h"
#include "Hooks.h"
#include "LocalDiagnostics.h"
#include "Logger.h"
#include "OllamaModels.h"
#include "Phonetics.h"
#include "PopupWindow.h"
#include "ReadText.h"
#include "SelectionIcon.h"
#include "SelectionMonitor.h"
#include "Settings.h"
#include "SettingsWindow.h"
#include "Speech.h"
#include "TextReplacer.h"
#include "Translator.h"
#include "UpdateChecker.h"
#include "Util.h"
#include <shellapi.h>
#include <psapi.h>
#include <memory>
#include <mutex>
#include <thread>

namespace {
constexpr int kReadHotkeyId = 1;
constexpr int kRewriteHotkeyId = 2;
constexpr int kSpeakHotkeyId = 3;
constexpr int kExplainHotkeyId = 4;
// 超过这个长度不翻译：LLM 又慢又贵，弹窗也展示不下
constexpr size_t kMaxInputChars = 5000;

/// 前台是否终端窗口（Windows Terminal / 经典控制台）
bool foregroundIsTerminal() {
    wchar_t cls[64]{};
    HWND fg = GetForegroundWindow();
    if (!fg || !GetClassNameW(fg, cls, (int)std::size(cls))) return false;
    return wcscmp(cls, L"CASCADIA_HOSTING_WINDOW_CLASS") == 0 || wcscmp(cls, L"ConsoleWindowClass") == 0;
}

/// 日志里的前台程序名（读不到为 "?"）
std::string appName(const elevation::Target& t) {
    return t.exe.empty() ? std::string("?") : util::Narrow(t.exe);
}

/// 错误信息写日志前截断（可能带服务端响应体）
std::string clip(const std::wstring& text) {
    return util::Narrow(text.size() > 200 ? text.substr(0, 200) + L"..." : text);
}

/// 弹窗关闭 / 改目标语言时只停弹窗发起的朗读，快捷键朗读不受影响
void stopPopupSpeech() {
    speech::Service& sp = speech::Service::shared();
    if (sp.isSpeaking() && sp.source() == speech::Source::Popup) sp.stop();
}
} // namespace

App& App::shared() {
    static App app;
    return app;
}

LRESULT CALLBACK App::wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_CREATE) return 0;
    App& self = App::shared();
    if (self.hwnd_ == nullptr || hwnd == self.hwnd_) {
        self.hwnd_ = hwnd;
        return self.handle(msg, wp, lp);
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool App::init(HINSTANCE inst) {
    i18n::SetLanguage(Settings::shared().uiLanguage);
    WNDCLASSW wc{};
    wc.lpfnWndProc = wndProc;
    wc.hInstance = inst;
    wc.lpszClassName = kAppWindowClass;
    RegisterClassW(&wc);

    // 隐藏主窗口（顶层不可见；托盘与热键的宿主）
    hwnd_ = CreateWindowExW(0, kAppWindowClass, L"TypeTide", 0, 0, 0, 0, 0,
                            nullptr, nullptr, inst, nullptr);
    if (!hwnd_) return false;

    tray_.onToggleEnabled = [this] {
        Settings& s = Settings::shared();
        s.enabled = !s.enabled;
        s.save();
        applyEnabledState();
    };
    tray_.onOpenSettings = [this] { openSettings(); };
    tray_.onOpenReleases = [] { updatechecker::OpenReleasesPage(); };
    tray_.onQuit = [this] { quit(); };
    tray_.onRestartElevated = [this] { restartElevated(); };
    tray_.setElevated(elevation::SelfIsElevated());
    tray_.add(hwnd_, WM_APP_TRAY);
    // explorer.exe 重启后托盘图标会消失，收到 TaskbarCreated 时重挂
    taskbarCreatedMsg_ = RegisterWindowMessageW(L"TaskbarCreated");
    // 以管理员身份运行时，UIPI 会挡掉普通权限进程发来的消息：放行托盘回调、TaskbarCreated
    // 与再次启动的实例发来的"打开设置"
    ChangeWindowMessageFilterEx(hwnd_, WM_APP_TRAY, MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(hwnd_, WM_APP_OPEN_SETTINGS, MSGFLT_ALLOW, nullptr);
    if (taskbarCreatedMsg_) ChangeWindowMessageFilterEx(hwnd_, taskbarCreatedMsg_, MSGFLT_ALLOW, nullptr);

    speech::Service& speaker = speech::Service::shared();
    speaker.init(hwnd_, WM_APP_TTS_EVENT);
    speaker.onStateChanged = [] {
        const speech::Service& sp = speech::Service::shared();
        PopupWindow::shared().setSpeaking(sp.isSpeaking() && sp.source() == speech::Source::Popup);
    };

    applyEnabledState();

    // 首次启动：打开设置窗口，让用户立刻完成配置
    Settings& s = Settings::shared();
    if (!s.hasCompletedFirstLaunch || !shortcutIssue_.empty()) {
        openSettings();
    }

    updatechecker::CheckIfDue(hwnd_, WM_APP_UPDATE);

    // 配置的 Ollama 模型未安装时自动挑一个已装的（避免开箱即败）。
    // 网络在工作线程，Settings 的读写回到主线程（WM_APP_MODELS）。
    ollamamodels::FetchInstalledAsync(hwnd_, WM_APP_MODELS);

    return true;
}

void App::applyEnabledState() {
    UnregisterHotKey(hwnd_, kReadHotkeyId);
    UnregisterHotKey(hwnd_, kRewriteHotkeyId);
    UnregisterHotKey(hwnd_, kSpeakHotkeyId);
    UnregisterHotKey(hwnd_, kExplainHotkeyId);
    SelectionMonitor::shared().stop();
    SelectionIcon::shared().hide();
    readShortcutRegistered_ = false;
    rewriteShortcutRegistered_ = false;
    speakShortcutRegistered_ = false;
    explainShortcutRegistered_ = false;
    shortcutsReady_ = false;
    shortcutIssue_.clear();

    const Settings& s = Settings::shared();
    if (!s.enabled) {
        speech::Service::shared().stop();
        SettingsWindow::refreshShortcutStatus();
        return;
    }

    if (s.hasDuplicateShortcuts()) {
        diagnostics::Record("shortcutRegistration", "failure", {}, {}, "duplicate");
        applog::Warn("shortcut", "duplicate shortcuts; none registered");
        shortcutIssue_ = i18n::Text(L"Translate, rewrite, explain and read aloud use the same shortcut. Choose different combinations below.",
                                    L"翻译、改写、解释和朗读用了相同的快捷键。请在下方选择不同的组合。");
        SettingsWindow::refreshShortcutStatus();
        setupSelectionTrigger();
        return;
    }

    struct Slot {
        int id;
        const Hotkey& hotkey;
        const wchar_t* label;
        bool& registered;
    };
    Slot slots[] = {
        {kReadHotkeyId, s.readShortcut, i18n::Text(L"Translate selection", L"翻译选中文字"), readShortcutRegistered_},
        {kRewriteHotkeyId, s.rewriteShortcut, i18n::Text(L"Rewrite & replace", L"改写并替换"), rewriteShortcutRegistered_},
        {kSpeakHotkeyId, s.speakShortcut, i18n::Text(L"Read aloud", L"朗读"), speakShortcutRegistered_},
        {kExplainHotkeyId, s.explainShortcut, i18n::Text(L"Explain term", L"解释词语"), explainShortcutRegistered_},
    };
    bool anyConfigured = false, allRegistered = true;
    for (Slot& slot : slots) {
        if (!slot.hotkey.isConfigured()) {
            slot.registered = true;
            continue;
        }
        anyConfigured = true;
        slot.registered = RegisterHotKey(hwnd_, slot.id, slot.hotkey.modifiers | MOD_NOREPEAT,
                                         slot.hotkey.vk) != FALSE;
        if (!slot.registered) {
            const DWORD error = GetLastError();
            applog::Warn("shortcut", "RegisterHotKey failed id=%d combo=%s error=%lu", slot.id,
                         util::Narrow(slot.hotkey.displayString()).c_str(), error);
            allRegistered = false;
            if (!shortcutIssue_.empty()) shortcutIssue_ += L"\n";
            shortcutIssue_ += std::wstring(slot.label) + L": " + slot.hotkey.displayString();
            shortcutIssue_ += error == ERROR_HOTKEY_ALREADY_REGISTERED
                ? std::wstring(i18n::Text(L" is in use by another application.", L" 已被其他应用占用。"))
                : std::wstring(i18n::Text(L" could not register (Windows error ", L" 注册失败（Windows 错误 ")) +
                      std::to_wstring(error) + i18n::Text(L").", L"）。");
        }
    }
    shortcutsReady_ = anyConfigured && allRegistered;
    diagnostics::Record("shortcutRegistration", shortcutsReady_ ? "success" : "failure",
                        {}, {}, shortcutsReady_ ? "" : (!anyConfigured ? "notConfigured" : "unavailable"));
    SettingsWindow::refreshShortcutStatus();

    setupSelectionTrigger();
}

void App::setupSelectionTrigger() {
    const Settings& s = Settings::shared();
    if (s.selectionTrigger == SelectionTrigger::None) return;

    SelectionMonitor::shared().onSelection = [this](const capture::Capture& cap, POINT mouse) {
        const Settings& st = Settings::shared();
        if (!st.enabled || foregroundAppSkipped()) return;
        if (st.selectionTrigger == SelectionTrigger::Icon) {
            capture::Capture copy = cap;
            SelectionIcon::shared().show(cap.anchor, cap.hasAnchor, mouse,
                                         [this, copy] { presentRead(copy); });
        } else if (st.selectionTrigger == SelectionTrigger::Auto) {
            presentRead(cap);
        }
    };
    SelectionMonitor::shared().start();
}

void App::openSettings() {
    SettingsWindow::open(hwnd_, !shortcutIssue_.empty());
}

void App::quit() {
    applog::Info("app", "quit");
    PopupWindow::shared().close();
    SelectionIcon::shared().hide();
    SelectionMonitor::shared().stop();
    translator::CancelAll();
    speech::Service::shared().stop();
    tray_.remove();
    // 直接结束进程：分离的工作线程（流式翻译/替换）不再有机会
    // 在静态对象析构后继续跑（那是退出崩溃的经典来源）。
    ExitProcess(0);
}

// ---------- 方向决策（与 macOS resolveDirection 一致）----------

App::Direction App::resolveDirection(const std::wstring& text, TranslationDirection mode, bool isWrite) const {
    const Settings& s = Settings::shared();
    auto route = lang::ResolveDirection(text, mode, isWrite, s.nativeLanguage, s.foreignLanguage);
    return {route.source, route.target};
}

// ---------- 跳过列表 ----------

bool App::foregroundAppSkipped() const {
    const Settings& s = Settings::shared();
    if (s.skipApps.empty()) return false;

    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (!pid) return false;
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) return false;
    wchar_t path[MAX_PATH]{};
    DWORD size = MAX_PATH;
    bool got = QueryFullProcessImageNameW(proc, 0, path, &size);
    CloseHandle(proc);
    if (!got) return false;

    std::wstring exe = path;
    auto slash = exe.find_last_of(L"\\/");
    if (slash != std::wstring::npos) exe = exe.substr(slash + 1);
    std::wstring exeLower = util::ToLower(exe);
    std::wstring exeNoExt = exeLower;
    if (exeNoExt.size() > 4 && exeNoExt.rfind(L".exe") == exeNoExt.size() - 4)
        exeNoExt.resize(exeNoExt.size() - 4);

    for (const auto& entry : s.skipApps) {
        std::wstring e = util::ToLower(util::Trim(entry));
        if (e.empty()) continue;
        if (e.size() > 4 && e.rfind(L".exe") == e.size() - 4) e.resize(e.size() - 4);
        if (e == exeNoExt) return true;
    }
    return false;
}

// ---------- 读·划词翻译 ----------

void App::performShortcutAction(ShortcutAction action) {
    const Settings& s = Settings::shared();
    switch (action) {
    case ShortcutAction::NativePopup: handleRead(s.nativeLanguage); break;
    case ShortcutAction::ForeignPopup: handleRead(s.foreignLanguage); break;
    case ShortcutAction::NativeReplace: handleRewrite(s.nativeLanguage); break;
    case ShortcutAction::ForeignReplace: handleRewrite(s.foreignLanguage); break;
    case ShortcutAction::SmartReplace: handleRewrite(); break;
    case ShortcutAction::SmartPopup:
    default: handleRead(); break;
    }
}

void App::handleRead(std::optional<Language> targetOverride) {
    const Settings& s = Settings::shared();
    util::Log("handleRead enabled=%d", s.enabled);
    if (!s.enabled || foregroundAppSkipped()) return;
    const elevation::Target fg = elevation::ForegroundTarget();
    if (blockedByElevation(fg, "read")) return;
    const std::string app = appName(fg);

    // UIA 快路径在主线程（无睡眠）；拿不到再去工作线程走剪贴板兜底
    // （兜底要等最多 400ms，主线程睡了低级钩子会被系统摘掉）
    if (auto cap = capture::UIAReadSelection()) {
        diagnostics::Record("selectionCapture", "success", {}, "uia", {}, -1, -1,
                            (int)cap->text.size());
        applog::Info("capture", "read: uia ok len=%zu app=%s", cap->text.size(), app.c_str());
        presentRead(*cap, targetOverride);
        return;
    }
    HWND hwnd = hwnd_;
    std::thread([hwnd, targetOverride, app] {
        applog::Info("capture", "uia miss, trying clipboard fallback app=%s", app.c_str());
        auto copied = capture::ClipboardFallbackCopy();
        capture::Capture* cap = nullptr;
        if (copied) {
            applog::Info("capture", "clipboard fallback ok len=%zu app=%s", copied->size(), app.c_str());
            diagnostics::Record("selectionCapture", "success", {}, "clipboardFallback", {}, -1, -1,
                                (int)copied->size());
            cap = new capture::Capture;
            cap->text = *copied;
            cap->anchor = capture::CursorAnchor();
            cap->hasAnchor = true;
        }
        else {
            applog::Warn("capture", "clipboard fallback failed app=%s", app.c_str());
            diagnostics::Record("selectionCapture", "failure");
        }
        if (!PostMessageW(hwnd, WM_APP_READ_CAPTURED,
                          targetOverride ? (WPARAM)((int)*targetOverride + 1) : 0, (LPARAM)cap)) delete cap;
    }).detach();
}

bool App::rejectIfTooLong(const capture::Capture& cap) {
    if (cap.text.size() <= kMaxInputChars) return false;
    RECT anchor = cap.hasAnchor ? cap.anchor : capture::CursorAnchor();
    wchar_t msg[128];
    swprintf_s(msg, i18n::Text(L"Selection is too long (%zu characters, max %zu)", L"所选文字过长（%zu 个字符，最多 %zu 个）"),
               cap.text.size(), kMaxInputChars);
    showErrorPopup(cap.text.substr(0, 80), Settings::shared().nativeLanguage, anchor, msg);
    return true;
}

void App::presentRead(const capture::Capture& cap, std::optional<Language> targetOverride) {
    if (rejectIfTooLong(cap)) return;
    const Settings& s = Settings::shared();
    RECT anchor = cap.hasAnchor ? cap.anchor : capture::CursorAnchor();
    // PDF/网页复制的句中硬换行先合并，模型拿到的是完整句子
    const std::wstring text = readtext::Normalize(cap.text);
    Direction dir = targetOverride ? Direction{lang::Detect(text), *targetOverride}
                                   : resolveDirection(text, s.readDirection, false);

    currentSource_ = dir.from;
    prepareReadText(text);
    currentStyle_ = s.readStyle;
    currentReplaceSelectAll_ = false;

    speech::Service::shared().stop();  // 新翻译开始，停止之前的朗读
    PopupWindow& popup = PopupWindow::shared();
    popup.show(text, dir.to, anchor, /*showReplace=*/true);
    configureReadTranslation();

    startStream(text, dir.from, dir.to, s.readStyle);
}

void App::prepareReadText(const std::wstring& text) {
    currentText_ = text;
    currentSingleWord_ = readtext::IsSingleWord(text);
    currentPhonetic_.clear();
    if (currentSingleWord_)
        if (auto ipa = phonetics::Lookup(util::Trim(text))) currentPhonetic_ = *ipa;
}

bool App::wantsModelPhonetic(TranslationTask task) const {
    if (!currentSingleWord_ || !currentPhonetic_.empty()) return false;
    return task == TranslationTask::Explain || Settings::shared().backend != TranslationBackend::BuiltIn;
}

void App::configureReadTranslation() {
    PopupWindow& popup = PopupWindow::shared();
    popup.setMode(PopupMode::Translation);
    configureSourceChange();
    popup.setReadingOptions(currentPhonetic_, wantsModelPhonetic(TranslationTask::Translate),
                            currentStyle_ == RewriteStyle::Readable);
    popup.onShowTranslation = nullptr;
    popup.onReplace = [this] {
        std::wstring t = PopupWindow::shared().replaceText();
        if (util::Trim(t).empty()) return;
        bool selectAll = currentReplaceSelectAll_;
        PopupWindow::shared().close();
        replacer::ReplaceAsync(std::move(t), selectAll);
    };
    popup.onRetarget = [this](Language newTarget) {
        translator::Cancel(currentReq_);
        stopPopupSpeech();
        PopupWindow& p = PopupWindow::shared();
        p.setTarget(newTarget);
        p.resetForRetranslate();
        startStream(currentText_, currentSource_, newTarget, currentStyle_);
    };
    popup.onRetry = [this] {
        PopupWindow& p = PopupWindow::shared();
        p.resetForRetranslate();
        startStream(currentText_, currentSource_, p.target(), currentStyle_);
    };
    popup.onSpeak = [this] { speakPopupTranslation(true); };
    popup.onClosed = [this] {
        translator::Cancel(currentReq_);
        stopPopupSpeech();
    };
    popup.onExplain = [this] {
        translator::Cancel(currentReq_);
        stopPopupSpeech();
        const Language translatedTo = PopupWindow::shared().target();
        configureExplanation([this, translatedTo] {
            translator::Cancel(currentReq_);
            stopPopupSpeech();
            PopupWindow& p = PopupWindow::shared();
            p.setTarget(translatedTo);
            p.resetForRetranslate();
            configureReadTranslation();
            startStream(currentText_, currentSource_, translatedTo, currentStyle_);  // 命中缓存，瞬时回到译文
        });
    };
}

/// 错误弹窗里可改选本次请求的源语言（不写回设置），选定后重新翻译
void App::configureSourceChange() {
    PopupWindow& popup = PopupWindow::shared();
    popup.setSource(currentSource_);
    popup.onSourceChange = [this](Language source) {
        // 只改本次请求的源语言，不写回设置
        translator::Cancel(currentReq_);
        stopPopupSpeech();
        currentSource_ = source;
        PopupWindow& p = PopupWindow::shared();
        p.setSource(source);
        p.resetForRetranslate();
        startStream(currentText_, source, p.target(), currentStyle_);
    };
}

void App::configureExplanation(std::function<void()> backToTranslation) {
    PopupWindow& popup = PopupWindow::shared();
    const Settings& s = Settings::shared();
    const Language language = s.nativeLanguage;
    popup.setMode(PopupMode::Explanation);
    {
        const websearch::Config search = translator::WebSearchConfig(s);
        popup.setWebStatus(!search.enabled() ? i18n::Text(L"No web search", L"未联网")
                           : search.apiKey.empty() ? i18n::Text(L"Web search not set up", L"联网未配置")
                           : i18n::Text(L"Web search on", L"已联网"));
    }
    popup.setReadingOptions(currentPhonetic_, wantsModelPhonetic(TranslationTask::Explain), false);
    popup.setTarget(language);
    popup.resetForRetranslate();
    popup.onExplain = nullptr;
    popup.onReplace = nullptr;
    popup.onSourceChange = nullptr;
    popup.onShowTranslation = std::move(backToTranslation);
    popup.onRetarget = [this](Language newLanguage) {
        translator::Cancel(currentReq_);
        stopPopupSpeech();
        PopupWindow& p = PopupWindow::shared();
        p.setTarget(newLanguage);
        p.resetForRetranslate();
        startExplainStream(currentText_, newLanguage);
    };
    popup.onRetry = [this] {
        PopupWindow& p = PopupWindow::shared();
        p.resetForRetranslate();
        startExplainStream(currentText_, p.target());
    };
    popup.onSpeak = [this] { speakPopupTranslation(true); };
    popup.onClosed = [this] {
        translator::Cancel(currentReq_);
        stopPopupSpeech();
        cancelHandoff();
    };
    popup.handoffItems = [this] { return handoffMenu(); };
    popup.onHandoff = [this](int index) { startHandoff(index); };
    startExplainStream(currentText_, language);
}

// ---------- 解释转交 ----------

std::vector<PopupMenuItem> App::handoffMenu() {
    handoffTargets_ = handofflaunch::Targets(Settings::shared());
    std::vector<PopupMenuItem> items;
    for (const auto& t : handoffTargets_) {
        std::wstring label = t.label;
        switch (t.reason) {
        case handofflaunch::Unavailable::ProgramMissing: label += i18n::Text(L" (program not found)", L"（找不到程序）"); break;
        case handofflaunch::Unavailable::BadLink: label += i18n::Text(L" (check the link settings)", L"（链接设置有误）"); break;
        case handofflaunch::Unavailable::NotInstalled: label += i18n::Text(L" (not installed)", L"（未检测到）"); break;
        default: break;
        }
        items.push_back({label, t.available});
    }
    items.push_back({i18n::Text(L"Hand-off settings…", L"转交设置…"), true});
    return items;
}

void App::cancelHandoff() {
    if (pendingHandoff_) translator::Cancel(condenseReq_);
    pendingHandoff_.reset();
}

void App::startHandoff(int index) {
    if (index < 0) return;
    if ((size_t)index >= handoffTargets_.size()) {
        SettingsWindow::openExplainPage(hwnd_);
        return;
    }
    cancelHandoff();
    PopupWindow& popup = PopupWindow::shared();
    PendingHandoff pending;
    pending.id = ++handoffSeq_;
    pending.target = handoffTargets_[(size_t)index];
    pending.language = popup.target();
    pending.fullText = handoff::FullText(pending.language, currentText_, popup.translation());
    // 目标自己的目录 → 默认工作目录 → ~/.typetide（用得到目录时才取，此时才创建）
    if (handofflaunch::UsesWorkDir(pending.target))
        pending.workDir = handofflaunch::WorkDir(pending.target.dir, Settings::shared().handoffWorkDir, true);

    handofflaunch::Job job{pending.target, {}, {}, pending.workDir};
    if (pending.target.kind == handofflaunch::Kind::App) {
        job.payload = pending.fullText;
        launchHandoff(std::move(job));
        return;
    }
    if (handofflaunch::IsLink(pending.target.kind)) {
        using handoff::LinkVar;
        handoff::LinkValues& values = pending.linkValues;
        values[LinkVar::Text] = handoff::LinkText(currentText_);
        values[LinkVar::Dir] = pending.workDir;
        values[LinkVar::Lang] = util::Widen(lang::Code(pending.language));
        const bool sendsPrompt = handoff::LinkUses(pending.target.link, LinkVar::Prompt);
        if (!sendsPrompt || !pending.target.promptBrief) {
            handoff::LinkValues full = values;
            full[LinkVar::Prompt] = pending.fullText;
            std::wstring url = handoff::BuildLink(pending.target.link, full);
            if (url.size() <= handoff::kMaxUrlChars) {
                job.payload = std::move(url);
                launchHandoff(std::move(job));
                return;
            }
            if (!sendsPrompt) {  // 不带内容仍超长（目录太长）：无法兜底
                popup.setNotice(i18n::Text(L"The link is too long to open.", L"链接过长，无法打开。"));
                return;
            }
        }
        // 选了精简简报，或链接放不下全文：先精简
    }

    // 用解释模型把原文 + 解释整理成简报（不缓存）
    TranslationRequest req{handoff::CondenseInput(currentText_, popup.translation()), std::nullopt,
                           pending.language, RewriteStyle::Faithful};
    req.task = TranslationTask::Condense;
    const uint64_t id = pending.id;
    pendingHandoff_ = std::move(pending);
    popup.setNotice(i18n::Text(L"Summarizing for hand-off…", L"正在整理交接内容…"));
    auto text = std::make_shared<std::wstring>();
    auto mu = std::make_shared<std::mutex>();
    HWND hwnd = hwnd_;
    condenseReq_ = translator::Stream(
        req,
        [text, mu](uint64_t, const std::wstring& delta) {
            std::lock_guard lock(*mu);
            *text += delta;
        },
        [text, mu, hwnd, id](uint64_t, bool ok, const std::wstring& error) {
            std::wstring out;
            {
                std::lock_guard lock(*mu);
                out = ok ? *text : error;
            }
            auto* msg = new CondenseMsg{ok, std::move(out)};
            if (!PostMessageW(hwnd, WM_APP_HANDOFF_CONDENSED, (WPARAM)id, (LPARAM)msg)) delete msg;
        });
}

void App::onHandoffCondensed(uint64_t id, const CondenseMsg& msg) {
    if (!pendingHandoff_ || pendingHandoff_->id != id) return;  // 已取消或被新的转交取代
    const PendingHandoff pending = std::move(*pendingHandoff_);
    pendingHandoff_.reset();
    PopupWindow& popup = PopupWindow::shared();
    const std::wstring brief = util::Trim(msg.text);
    if (!msg.ok || brief.empty()) {
        if (popup.isVisible())
            popup.setNotice(i18n::Text(L"Couldn't summarize for hand-off: ", L"整理交接内容失败：") +
                            (msg.ok ? std::wstring(i18n::Text(L"empty result", L"结果为空")) : msg.text));
        return;
    }
    handofflaunch::Job job{pending.target, {}, {}, pending.workDir};
    if (handofflaunch::IsLink(pending.target.kind)) {
        handoff::LinkValues values = pending.linkValues;
        values[handoff::LinkVar::Prompt] = handoff::BriefText(pending.language, brief);
        std::wstring url = handoff::BuildLink(pending.target.link, values);
        if (url.size() > handoff::kMaxUrlChars) {
            // 简报仍放不下：复制全文，不带内容打开（用到 {prompt} 的行不传，其余照传）
            values[handoff::LinkVar::Prompt].clear();
            url = handoff::BuildLink(pending.target.link, values);
            job.clipboardText = pending.fullText;
        }
        if (url.size() > handoff::kMaxUrlChars) {
            if (popup.isVisible()) popup.setNotice(i18n::Text(L"The link is too long to open.", L"链接过长，无法打开。"));
            return;
        }
        job.payload = std::move(url);
    } else {
        job.payload = handoff::CliPrompt(pending.language, brief);
    }
    launchHandoff(std::move(job));
}

void App::launchHandoff(handofflaunch::Job job) {
    PopupWindow& popup = PopupWindow::shared();
    if (popup.isVisible())
        popup.setNotice(i18n::Text(L"Opening ", L"正在打开 ") + job.target.label + L"…");
    handofflaunch::RunAsync(std::move(job), hwnd_, WM_APP_HANDOFF_DONE);
}

void App::startStream(const std::wstring& text, std::optional<Language> from, Language to, RewriteStyle style) {
    TranslationRequest req{text, from, to, style};
    req.phonetic = wantsModelPhonetic(TranslationTask::Translate);
    startRequest(req);
}

void App::startExplainStream(const std::wstring& text, Language language) {
    TranslationRequest req{text, std::nullopt, language, RewriteStyle::Faithful};
    req.task = TranslationTask::Explain;
    req.detail = Settings::shared().explainDetail;  // 主线程读设置
    req.phonetic = wantsModelPhonetic(TranslationTask::Explain);
    startRequest(req);
}

void App::startRequest(const TranslationRequest& req) {
    HWND hwnd = hwnd_;
    currentReq_ = translator::Stream(
        req,
        [hwnd](uint64_t id, const std::wstring& delta) {
            auto* payload = new std::wstring(delta);
            if (!PostMessageW(hwnd, WM_APP_TR_DELTA, (WPARAM)id, (LPARAM)payload))
                delete payload;
        },
        [hwnd](uint64_t id, bool ok, const std::wstring& error) {
            auto* payload = new DoneMsg{ok, error};
            if (!PostMessageW(hwnd, WM_APP_TR_DONE, (WPARAM)id, (LPARAM)payload))
                delete payload;
        },
        [hwnd](uint64_t id, translator::StreamStatus status) {
            PostMessageW(hwnd, WM_APP_TR_STATUS, (WPARAM)id, (LPARAM)status);
        });
}

// ---------- 写·输入改写 ----------

void App::handleRewrite(std::optional<Language> targetOverride) {
    const Settings& s = Settings::shared();
    if (!s.enabled || foregroundAppSkipped()) return;
    const elevation::Target fg = elevation::ForegroundTarget();
    if (blockedByElevation(fg, "rewrite")) return;
    const std::string app = appName(fg);

    // 与 handleRead 同理：UIA 主线程快路径，剪贴板兜底进工作线程
    if (auto cap = capture::UIACaptureForRewrite()) {
        diagnostics::Record("selectionCapture", "success", {}, "uia", {}, -1, -1,
                            (int)cap->text.size());
        applog::Info("capture", "rewrite: uia ok len=%zu app=%s", cap->text.size(), app.c_str());
        proceedRewrite(*cap, targetOverride);
        return;
    }
    HWND hwnd = hwnd_;
    std::thread([hwnd, targetOverride, app] {
        applog::Info("capture", "uia miss, trying clipboard fallback app=%s", app.c_str());
        auto copied = capture::ClipboardFallbackCopy();
        capture::Capture* cap = nullptr;
        if (copied) {
            applog::Info("capture", "clipboard fallback ok len=%zu app=%s", copied->size(), app.c_str());
            diagnostics::Record("selectionCapture", "success", {}, "clipboardFallback", {}, -1, -1,
                                (int)copied->size());
            cap = new capture::Capture;
            cap->text = *copied;
            cap->anchor = capture::CursorAnchor();
            cap->hasAnchor = true;
        }
        else {
            applog::Warn("capture", "clipboard fallback failed app=%s", app.c_str());
            diagnostics::Record("selectionCapture", "failure");
        }
        if (!PostMessageW(hwnd, WM_APP_REWRITE_CAPTURED,
                          targetOverride ? (WPARAM)((int)*targetOverride + 1) : 0, (LPARAM)cap)) delete cap;
    }).detach();
}

void App::proceedRewrite(const capture::Capture& capIn, std::optional<Language> targetOverride) {
    if (rejectIfTooLong(capIn)) return;
    const Settings& s = Settings::shared();
    const capture::Capture* cap = &capIn;

    Direction dir = targetOverride ? Direction{lang::Detect(cap->text), *targetOverride}
                                   : resolveDirection(cap->text, s.rewriteDirection, true);

    if (s.rewritePreview) {
        // 先预览：弹窗显示译文 + Replace（整框改写替换时先全选）
        RECT anchor = cap->hasAnchor ? cap->anchor : capture::CursorAnchor();
        currentSource_ = dir.from;
        currentText_ = cap->text;
        currentSingleWord_ = false;  // 改写预览不做音标/分段
        currentPhonetic_.clear();
        currentStyle_ = s.rewriteStyle;
        currentReplaceSelectAll_ = cap->isWholeField;

        speech::Service::shared().stop();
        PopupWindow& popup = PopupWindow::shared();
        popup.show(cap->text, dir.to, anchor, /*showReplace=*/true);
        configureRewritePreview();

        startStream(cap->text, dir.from, dir.to, s.rewriteStyle);
    } else {
        // 直接替换：在主线程拍配置快照并启动异步流，完成后回主线程粘贴。
        HWND hwnd = hwnd_;
        capture::Capture c = *cap;
        Direction d = dir;
        RewriteStyle style = s.rewriteStyle;
        struct RewriteStreamState {
            std::mutex mutex;
            std::wstring result;
        };
        auto state = std::make_shared<RewriteStreamState>();
        translator::Stream(
            {c.text, d.from, d.to, style},
            [state](uint64_t, const std::wstring& delta) {
                std::lock_guard lock(state->mutex);
                state->result += delta;
            },
            [hwnd, state, c, d, style](uint64_t, bool ok, const std::wstring& error) {
                std::lock_guard lock(state->mutex);
                std::wstring cleaned = util::Trim(state->result);
                const bool emptyResponse = ok && cleaned.empty();
                auto* msg = new RewriteResult{
                    ok && !cleaned.empty(),
                    std::move(cleaned),
                    emptyResponse ? i18n::Text(L"Empty translation", L"译文为空") : error,
                    c.isWholeField,
                    c.hasAnchor ? c.anchor : capture::CursorAnchor(),
                    true,
                    c.text,
                    d.to,
                    d.from,
                    style,
                };
                if (!PostMessageW(hwnd, WM_APP_REWRITE_DONE, 0, (LPARAM)msg)) delete msg;
            });
    }
}

void App::configureRewritePreview() {
    PopupWindow& popup = PopupWindow::shared();
    popup.onExplain = nullptr;  // 改写预览不提供解释
    popup.onShowTranslation = nullptr;
    popup.onReplace = [this] {
        std::wstring t = PopupWindow::shared().replaceText();
        if (util::Trim(t).empty()) return;
        bool selectAll = currentReplaceSelectAll_;
        PopupWindow::shared().close();
        replacer::ReplaceAsync(std::move(t), selectAll);
    };
    popup.onRetarget = [this](Language newTarget) {
        translator::Cancel(currentReq_);
        stopPopupSpeech();
        PopupWindow& p = PopupWindow::shared();
        p.setTarget(newTarget);
        p.resetForRetranslate();
        startStream(currentText_, currentSource_, newTarget, currentStyle_);
    };
    popup.onRetry = [this] {
        PopupWindow& p = PopupWindow::shared();
        p.resetForRetranslate();
        startStream(currentText_, currentSource_, p.target(), currentStyle_);
    };
    popup.onSpeak = [this] { speakPopupTranslation(true); };
    popup.onClosed = [this] {
        translator::Cancel(currentReq_);
        stopPopupSpeech();
    };
    configureSourceChange();
}

// ---------- 名词解释 ----------

void App::handleExplain() {
    const Settings& s = Settings::shared();
    if (!s.enabled || foregroundAppSkipped()) return;
    const elevation::Target fg = elevation::ForegroundTarget();
    if (blockedByElevation(fg, "explain")) return;
    const std::string app = appName(fg);
    // 取词与 handleRead 相同：UIA 主线程快路径，剪贴板兜底进工作线程
    if (auto cap = capture::UIAReadSelection()) {
        diagnostics::Record("selectionCapture", "success", {}, "uia", {}, -1, -1, (int)cap->text.size());
        applog::Info("capture", "explain: uia ok len=%zu app=%s", cap->text.size(), app.c_str());
        presentExplain(*cap);
        return;
    }
    HWND hwnd = hwnd_;
    std::thread([hwnd, app] {
        applog::Info("capture", "uia miss, trying clipboard fallback app=%s", app.c_str());
        auto copied = capture::ClipboardFallbackCopy();
        capture::Capture* cap = nullptr;
        if (copied) {
            applog::Info("capture", "clipboard fallback ok len=%zu app=%s", copied->size(), app.c_str());
            diagnostics::Record("selectionCapture", "success", {}, "clipboardFallback", {}, -1, -1,
                                (int)copied->size());
            cap = new capture::Capture;
            cap->text = *copied;
            cap->anchor = capture::CursorAnchor();
            cap->hasAnchor = true;
        } else {
            applog::Warn("capture", "clipboard fallback failed app=%s", app.c_str());
            diagnostics::Record("selectionCapture", "failure");
        }
        if (!PostMessageW(hwnd, WM_APP_EXPLAIN_CAPTURED, 0, (LPARAM)cap)) delete cap;
    }).detach();
}

void App::presentExplain(const capture::Capture& cap) {
    if (rejectIfTooLong(cap)) return;
    RECT anchor = cap.hasAnchor ? cap.anchor : capture::CursorAnchor();
    const std::wstring text = readtext::Normalize(cap.text);
    prepareReadText(text);
    currentSource_ = std::nullopt;
    currentReplaceSelectAll_ = false;
    speech::Service::shared().stop();  // 新请求开始，停止之前的朗读
    PopupWindow::shared().show(text, Settings::shared().nativeLanguage, anchor, /*showReplace=*/false);
    configureExplanation(nullptr);
}

// ---------- 朗读 ----------

void App::handleSpeak() {
    const Settings& s = Settings::shared();
    if (!s.enabled) return;
    speech::Service& sp = speech::Service::shared();
    if (sp.isSpeaking()) {  // 再按一次 = 停止
        sp.stop();
        return;
    }
    if (foregroundAppSkipped()) return;
    const elevation::Target fg = elevation::ForegroundTarget();
    if (blockedByElevation(fg, "speak")) return;
    const std::string app = appName(fg);

    // 取词与 handleRead 相同：UIA 主线程快路径，剪贴板兜底进工作线程
    if (auto cap = capture::UIAReadSelection()) {
        diagnostics::Record("selectionCapture", "success", {}, "uia", {}, -1, -1,
                            (int)cap->text.size());
        applog::Info("capture", "speak: uia ok len=%zu app=%s", cap->text.size(), app.c_str());
        speakCaptured(*cap);
        return;
    }
    HWND hwnd = hwnd_;
    // 按键当下判断：失败时终端需要专门的提示（见 WM_APP_SPEAK_CAPTURED）
    const bool terminal = foregroundIsTerminal();
    std::thread([hwnd, terminal, app] {
        applog::Info("capture", "uia miss, trying clipboard fallback app=%s", app.c_str());
        auto copied = capture::ClipboardFallbackCopy();
        capture::Capture* cap = nullptr;
        if (copied) {
            applog::Info("capture", "clipboard fallback ok len=%zu app=%s", copied->size(), app.c_str());
            diagnostics::Record("selectionCapture", "success", {}, "clipboardFallback", {}, -1, -1,
                                (int)copied->size());
            cap = new capture::Capture;
            cap->text = *copied;
            cap->anchor = capture::CursorAnchor();
            cap->hasAnchor = true;
        }
        else {
            applog::Warn("capture", "clipboard fallback failed app=%s terminal=%d", app.c_str(), terminal ? 1 : 0);
            diagnostics::Record("selectionCapture", "failure", {}, {}, terminal ? "terminal" : "");
        }
        if (!PostMessageW(hwnd, WM_APP_SPEAK_CAPTURED, terminal ? 1 : 0, (LPARAM)cap)) delete cap;
    }).detach();
}

void App::speakCaptured(const capture::Capture& cap) {
    if (rejectIfTooLong(cap)) return;
    std::optional<Language> language = lang::Detect(cap.text);
    // 单个单词检测不出语言时会落到系统默认音色（中文系统是中文音色）：按单词规则选
    if (readtext::IsSingleWord(cap.text)) {
        const bool inDictionary = phonetics::Lookup(util::Trim(cap.text)).has_value();
        language = speech::SingleWordLanguage(util::Trim(cap.text), inDictionary, std::nullopt,
                                              Settings::shared().foreignLanguage);
    }
    std::wstring error;
    if (!speech::Service::shared().speak(cap.text, language, speech::Source::Shortcut, &error)) {
        applog::Warn("speech", "speak failed: %s", clip(error).c_str());
        RECT anchor = cap.hasAnchor ? cap.anchor : capture::CursorAnchor();
        showErrorPopup(cap.text.substr(0, 80), language.value_or(Settings::shared().nativeLanguage),
                       anchor, error);
    }
}

void App::speakPopupTranslation(bool toggle) {
    speech::Service& sp = speech::Service::shared();
    if (sp.isSpeaking() && sp.source() == speech::Source::Popup) {
        if (toggle) sp.stop();
        return;
    }
    PopupWindow& popup = PopupWindow::shared();
    if (!popup.isVisible()) return;
    std::wstring error;
    popup.setNotice({});
    bool ok;
    if (currentSingleWord_) {
        // 单词：只读原词，方便跟读
        const Language language = speech::SingleWordLanguage(util::Trim(currentText_), !currentPhonetic_.empty(),
                                                             currentSource_, Settings::shared().foreignLanguage);
        ok = sp.speak(util::Trim(currentText_), language, speech::Source::Popup, &error);
    } else {
        ok = sp.speak(popup.translation(), popup.target(), speech::Source::Popup, &error);
    }
    if (!ok) popup.setNotice(error);
}

void App::showErrorPopup(const std::wstring& original, Language target, RECT anchor, const std::wstring& error) {
    PopupWindow& popup = PopupWindow::shared();
    popup.show(original, target, anchor, /*showReplace=*/false);
    popup.onReplace = nullptr;
    popup.onRetarget = nullptr;
    popup.onRetry = nullptr;
    popup.onSpeak = nullptr;
    popup.onClosed = nullptr;
    popup.onExplain = nullptr;
    popup.onShowTranslation = nullptr;
    popup.setError(error);
}

// ---------- 管理员权限的目标程序 ----------

bool App::blockedByElevation(const elevation::Target& fg, const char* action) {
    if (fg.access == elevation::TargetAccess::Allowed) return false;
    applog::Warn("elevation", "%s blocked: app=%s pid=%lu target=%s self=%s%s error=%lu", action,
                 appName(fg).c_str(), fg.pid, fg.rid ? elevation::RidName(*fg.rid) : "unreadable",
                 elevation::RidName(elevation::SelfIntegrityRid()),
                 fg.access == elevation::TargetAccess::BlockedPresumed ? " (presumed)" : "", fg.error);
    diagnostics::Record("selectionCapture", "failure", {}, {}, "elevatedTarget");
    showElevationPopup(fg);
    return true;
}

void App::showElevationPopup(const elevation::Target& fg) {
    const bool canElevate = !elevation::SelfIsElevated();
    const bool presumed = fg.access == elevation::TargetAccess::BlockedPresumed;
    std::wstring message = fg.exe.empty() ? std::wstring(i18n::Text(L"The app", L"目标程序"))
                                          : L"\u201C" + fg.exe + L"\u201D";
    if (!canElevate)
        message += i18n::Text(L" runs with higher privileges than TypeTide. ", L" 的权限高于 TypeTide，");
    else if (presumed)
        message += i18n::Text(L" seems to run as administrator. ", L" 可能正以管理员身份运行，");
    else
        message += i18n::Text(L" is running as administrator. ", L" 正以管理员身份运行，");
    message += i18n::Text(L"Windows doesn't let a normal app read its selected text or type into it.",
                          L"Windows 不允许普通权限的程序读取它的选中文字或向它输入。");
    if (canElevate)
        message += i18n::Text(L" Restart TypeTide as administrator to use it there.",
                              L"以管理员身份重启 TypeTide 后即可在其中使用。");

    PopupWindow& popup = PopupWindow::shared();
    popup.show(i18n::Text(L"Administrator app", L"管理员程序"), Settings::shared().nativeLanguage,
               capture::CursorAnchor(), /*showReplace=*/false);
    popup.onReplace = nullptr;
    popup.onRetarget = nullptr;
    popup.onRetry = nullptr;
    popup.onSpeak = nullptr;
    popup.onClosed = nullptr;
    popup.onExplain = nullptr;
    popup.onShowTranslation = nullptr;
    if (canElevate) {
        popup.setRetryLabel(i18n::Text(L"Restart as Administrator", L"以管理员身份重启"));
        popup.onRetry = [this] { restartElevated(); };
    }
    popup.setError(message);
}

void App::restartElevated() {
    if (restartingElevated_) return;
    restartingElevated_ = true;
    applog::Info("elevation", "restart as administrator requested");
    // UAC 窗口由 consent.exe 弹出：允许它到前台（用户刚点的是不激活的弹窗 / 托盘）
    AllowSetForegroundWindow(ASFW_ANY);
    HWND hwnd = hwnd_;
    // ShellExecuteEx("runas") 会阻塞到用户在 UAC 中做出选择，主线程不能等
    std::thread([hwnd] {
        const DWORD error = elevation::LaunchSelfElevated(elevation::kRestartArg);
        PostMessageW(hwnd, WM_APP_ELEVATE_RESULT, (WPARAM)error, 0);
    }).detach();
}

// ---------- 消息处理 ----------

LRESULT App::handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_HOTKEY:
        if (wp == kReadHotkeyId) performShortcutAction(Settings::shared().readShortcutAction);
        else if (wp == kRewriteHotkeyId) performShortcutAction(Settings::shared().rewriteShortcutAction);
        else if (wp == kSpeakHotkeyId) handleSpeak();
        else if (wp == kExplainHotkeyId) handleExplain();
        return 0;

    case WM_APP_TRAY: {
        // NOTIFYICON_VERSION_4：左键单击 / 键盘选中 → 设置；右键（含 Shift+F10 / 菜单键）→ 菜单。
        // 右键还会先发 WM_RBUTTONUP，只认 WM_CONTEXTMENU，免得菜单弹两次
        UINT event = LOWORD(lp);
        if (event == WM_CONTEXTMENU)
            tray_.showMenu(hwnd_);
        else if (event == NIN_SELECT || event == NIN_KEYSELECT)
            openSettings();
        return 0;
    }

    case WM_APP_TR_DELTA: {
        auto* delta = (std::wstring*)lp;
        if ((uint64_t)wp == currentReq_ && PopupWindow::shared().isVisible())
            PopupWindow::shared().appendDelta(*delta);
        delete delta;
        return 0;
    }

    case WM_APP_TR_STATUS:
        if ((uint64_t)wp == currentReq_ && PopupWindow::shared().isVisible())
            PopupWindow::shared().setSearching((translator::StreamStatus)lp == translator::StreamStatus::Searching);
        return 0;

    case WM_APP_TR_DONE: {
        auto* done = (DoneMsg*)lp;
        if (!done->ok)
            applog::Warn("translate", "request %llu failed: %s", (unsigned long long)wp, clip(done->error).c_str());
        if ((uint64_t)wp == currentReq_ && PopupWindow::shared().isVisible()) {
            if (!done->ok)
                PopupWindow::shared().setError(done->error);
            else if (util::Trim(PopupWindow::shared().translation()).empty())
                PopupWindow::shared().setError(PopupWindow::shared().mode() == PopupMode::Explanation
                                                   ? i18n::Text(L"No explanation returned", L"未返回解释内容")
                                                   : i18n::Text(L"No translation returned", L"未返回译文"));
            else {
                PopupWindow::shared().finishTranslation();
                // 自动朗读只针对译文，解释不自动读
                if (Settings::shared().autoSpeakTranslation &&
                    PopupWindow::shared().mode() == PopupMode::Translation)
                    speakPopupTranslation(false);
            }
        }
        delete done;
        return 0;
    }

    case WM_APP_TTS_EVENT:
        speech::Service::shared().handleNotify();
        return 0;

    case WM_APP_SPEAK_CAPTURED: {
        auto* cap = (capture::Capture*)lp;
        if (cap) {
            speakCaptured(*cap);
            delete cap;
        } else if (wp) {
            // 终端程序（如 Claude Code）开启鼠标模式后，高亮是程序自己画的，
            // 终端本身没有选区，UIA 与 Ctrl+C 都拿不到；Shift+拖动才是终端原生选区。
            showErrorPopup(i18n::Text(L"No selection", L"未选中文字"), Settings::shared().nativeLanguage, capture::CursorAnchor(),
                           i18n::Text(L"Couldn't read selected text. Terminal apps that capture the mouse (such as "
                                      L"Claude Code) draw their own highlight, which Windows can't see. Hold Shift while "
                                      L"dragging to make a terminal selection, then press the read-aloud shortcut once.",
                                      L"无法读取选中文字。接管鼠标的终端程序（如 Claude Code）会自行绘制高亮，Windows 无法识别。请按住 Shift 拖动以创建终端选区，然后按一次朗读快捷键。"));
        } else {
            showErrorPopup(i18n::Text(L"No selection", L"未选中文字"), Settings::shared().nativeLanguage, capture::CursorAnchor(),
                           i18n::Text(L"Couldn't read selected text. Select some text, then press the read-aloud shortcut again.",
                                      L"无法读取选中文字。请先选中文字，再按一次朗读快捷键。"));
        }
        return 0;
    }

    case WM_APP_EXPLAIN_CAPTURED: {
        auto* cap = (capture::Capture*)lp;
        if (cap) {
            presentExplain(*cap);
            delete cap;
        } else {
            showErrorPopup(i18n::Text(L"No selection", L"未选中文字"), Settings::shared().nativeLanguage, capture::CursorAnchor(),
                           i18n::Text(L"Couldn't read selected text. Select a word or phrase, then press the explain shortcut again.",
                                      L"无法读取选中文字。请先选中词语或短语，再按一次解释快捷键。"));
        }
        return 0;
    }

    case WM_APP_REWRITE_DONE: {
        auto* r = (RewriteResult*)lp;
        if (!r->ok) applog::Warn("rewrite", "failed: %s", clip(r->error).c_str());
        if (r->ok)
            replacer::ReplaceAsync(std::move(r->text), r->isWholeField);
        else {
            currentText_ = r->original;
            currentSource_ = r->source;
            currentStyle_ = r->style;
            currentReplaceSelectAll_ = r->isWholeField;
            currentSingleWord_ = false;
            currentPhonetic_.clear();
            speech::Service::shared().stop();
            auto& popup = PopupWindow::shared();
            popup.show(r->original, r->target, r->anchor, true);
            configureRewritePreview();
            popup.setError(r->error);
        }
        delete r;
        return 0;
    }

    case WM_APP_HANDOFF_CONDENSED: {
        std::unique_ptr<CondenseMsg> condensed((CondenseMsg*)lp);
        onHandoffCondensed((uint64_t)wp, *condensed);
        return 0;
    }

    case WM_APP_HANDOFF_DONE: {
        std::unique_ptr<handofflaunch::Result> result((handofflaunch::Result*)lp);
        if (PopupWindow::shared().isVisible()) PopupWindow::shared().setNotice(result->message);
        return 0;
    }

    case WM_APP_ELEVATE_RESULT: {
        const DWORD error = (DWORD)wp;
        restartingElevated_ = false;
        if (error == 0) {
            applog::Info("elevation", "administrator instance launched; this instance exits");
            quit();
        } else if (error == ERROR_CANCELLED) {
            applog::Info("elevation", "restart cancelled in UAC");
        } else {
            applog::Error("elevation", "restart as administrator failed error=%lu", error);
            wchar_t text[160];
            swprintf_s(text, i18n::Text(L"Couldn't restart TypeTide as administrator (error %lu).",
                                        L"无法以管理员身份重启 TypeTide（错误 %lu）。"), error);
            showErrorPopup(i18n::Text(L"Administrator app", L"管理员程序"), Settings::shared().nativeLanguage,
                           capture::CursorAnchor(), text);
        }
        return 0;
    }

    case WM_APP_UPDATE:
        tray_.setUpdateAvailable(true);
        return 0;

    case WM_APP_OPEN_SETTINGS:
        openSettings();
        return 0;

    case WM_APP_MODELS: {
        // 工作线程拉回的已装模型列表；Settings 的比对与保存在主线程做
        auto* models = (std::vector<std::wstring>*)lp;
        ollamamodels::ApplyResolvedModels(*models);
        ollamamodels::PreloadAsync();
        delete models;
        return 0;
    }

    case WM_APP_READ_CAPTURED: {
        auto* cap = (capture::Capture*)lp;
        if (cap) {
            std::optional<Language> target = wp ? std::optional<Language>((Language)((int)wp - 1)) : std::nullopt;
            presentRead(*cap, target);
            delete cap;
        }
        return 0;
    }

    case WM_APP_REWRITE_CAPTURED: {
        auto* cap = (capture::Capture*)lp;
        if (cap) {
            std::optional<Language> target = wp ? std::optional<Language>((Language)((int)wp - 1)) : std::nullopt;
            proceedRewrite(*cap, target);
            delete cap;
        }
        return 0;
    }

    case WM_DESTROY:
        tray_.remove();
        return 0;
    }

    // explorer 重启 → 托盘图标丢失，重挂
    if (taskbarCreatedMsg_ && msg == taskbarCreatedMsg_) {
        tray_.remove();
        tray_.add(hwnd_, WM_APP_TRAY);
        return 0;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}
