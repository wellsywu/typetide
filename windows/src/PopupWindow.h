//
//  PopupWindow.h — 翻译弹窗（对应 macOS 的 PopupController + TranslationPopupView）。
//  无激活置顶窗口：流式展示译文，Listen / Copy / Replace / 改目标语言 / Esc / 点外部关闭。
//
#pragma once
#include <windows.h>
#include "Language.h"
#include <functional>
#include <string>

/// 弹窗模式：翻译 / 名词解释（同一窗口，正文缓冲区共用）
enum class PopupMode { Translation, Explanation };

class PopupWindow {
public:
    static PopupWindow& shared();
    /// 译文增量合并重排的定时器（自检直接发 WM_TIMER 触发）
    static constexpr UINT_PTR kLayoutTimerId = 3;

    /// 在锚点（屏幕像素矩形)附近显示弹窗并进入 loading 态。
    /// showReplace 控制是否显示 Replace 按钮。
    void show(const std::wstring& original, Language target, RECT anchor, bool showReplace);

    void appendDelta(const std::wstring& delta);
    /// 流结束：完成最后一次潮汐扫过；空结果由 App 转成错误。
    void finishTranslation();
    void setError(const std::wstring& error);
    void setTarget(Language target);
    /// 重新进入 loading（重定向语言后重新翻译）
    void resetForRetranslate();
    /// 朗读状态（Listen ⇄ Stop）
    void setSpeaking(bool speaking);
    /// 按钮上方的一行提示（例如没有可用音色）；空串清除
    void setNotice(const std::wstring& notice);
    /// 错误态主按钮的文字（默认"重试"；每次 show 恢复默认）。在 setError 之前设置。
    void setRetryLabel(const std::wstring& label) { retryLabel_ = label; }

    void close();
    bool isVisible() const { return hwnd_ != nullptr; }
    const std::wstring& translation() const { return translation_; }
    Language target() const { return target_; }

    /// 切换弹窗模式（标题、按钮随之变化；正文缓冲区共用）
    void setMode(PopupMode mode);
    PopupMode mode() const { return mode_; }

    /// 点击 Replace（App 负责关弹窗 + 替换）
    std::function<void()> onReplace;
    /// 弹窗里改选目标语言
    std::function<void(Language)> onRetarget;
    /// 错误状态下重试当前请求
    std::function<void()> onRetry;
    /// 点击 Listen / Stop（App 负责朗读或停止）
    std::function<void()> onSpeak;
    /// 弹窗关闭（App 取消未完成的流）
    std::function<void()> onClosed;
    /// 翻译模式点 Explain（解释原文）
    std::function<void()> onExplain;
    /// 解释模式点 Translation（回到译文）
    std::function<void()> onShowTranslation;

private:
    PopupWindow() = default;
    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp);

    enum class Region { None, Close, Lang, Listen, Copy, Replace, Retry, Switch };

    void layoutAndResize();
    bool showListen() const;
    /// Explain / Translation 切换按钮是否可见（完整结果 + 对应回调已设置）
    bool showSwitch() const;
    /// Replace 只在翻译模式出现（解释文本不能替换回原文）
    bool replaceVisible() const { return showReplace_ && mode_ == PopupMode::Translation; }
    void paint(HDC dc);
    Region hitTest(POINT pt) const;
    void showLangMenu();
    void installDismissMonitors();
    void removeDismissMonitors();
    void updateFonts();
    const wchar_t* retryText() const;

    HWND hwnd_ = nullptr;
    RECT anchor_{};
    // 打开时一次性定好的左上角与可用高度；此后顶边不动，只向下长
    bool framed_ = false;
    POINT frameOrigin_{};
    int frameMaxHeight_ = 0;
    int streamHeight_ = 0;      // 流式期间高度只增不减
    bool followTail_ = true;    // 超出限高后跟随最新输出；用户上滚则停止
    bool layoutPending_ = false;  // 译文增量合并重排
    void flushLayout();
    bool showReplace_ = false;
    PopupMode mode_ = PopupMode::Translation;
    bool dark_ = false;
    bool highContrast_ = false;
    UINT dpi_ = 96;

    std::wstring original_;
    std::wstring translation_;
    std::wstring error_;
    std::wstring retryLabel_;  // 空 = "重试"
    bool loading_ = true;
    Language target_ = Language::English;
    bool copiedFlash_ = false;
    bool finished_ = false;   // 译文已完整（才允许朗读）
    bool speaking_ = false;
    std::wstring notice_;
    int noticeHeight_ = 0;
    enum class TidePhase { Waiting, Flowing, Settling, Complete, Failed };
    TidePhase tidePhase_ = TidePhase::Waiting;
    bool animationsEnabled_ = true;
    unsigned tideTick_ = 0;
    unsigned settleTicks_ = 0;
    int width_ = 420;
    int textHeight_ = 0;
    int viewportHeight_ = 0;
    int scrollY_ = 0;

    Region hover_ = Region::None;
    bool trackingMouse_ = false;
    bool menuOpen_ = false;
    // 标题栏拖动：拖过一次后本弹窗不再按锚点重新定位
    bool dragging_ = false;
    bool userMoved_ = false;
    POINT dragStartCursor_{};
    POINT dragStartWindow_{};
    bool inDragArea(POINT pt) const;
    void moveDrag(POINT screenPoint);
    void endDrag();

    // 边缘缩放：左/右/下边与下方两角（上边是标题栏拖动区）。拖出的宽/高写回设置，之后弹窗沿用
    enum ResizeEdge : unsigned { kEdgeNone = 0, kEdgeLeft = 1, kEdgeRight = 2, kEdgeBottom = 4 };
    unsigned resizeEdge_ = kEdgeNone;
    RECT resizeStartRect_{};
    int minWidth_ = 0, minHeight_ = 0;  // 手动缩放下限（物理像素，随布局更新）
    unsigned edgeAt(POINT clientPt) const;
    void moveResize(POINT screenPoint);
    void endResize();

    bool heightPinned_ = false;  // 本弹窗拖过下边缘：高度不随内容收缩

    // 仅手动关闭（✕ / Esc）：点外部不关，新的翻译复用本弹窗
    bool keepOpen_ = false;

    RECT rcClose_{}, rcLang_{}, rcListen_{}, rcCopy_{}, rcReplace_{}, rcRetry_{}, rcSwitch_{};
    HFONT fontHeader_ = nullptr, fontBody_ = nullptr, fontSmall_ = nullptr;

    int mouseHookId_ = 0, keyHookId_ = 0;
    // Esc 优先注册成系统热键：前台是管理员窗口时，低级键盘钩子收不到按键（UIPI），热键不受影响。
    // 注册失败（Esc 被别的程序占用）才退回钩子。
    bool escHotkey_ = false;
    void registerEscHotkey();  // 注册失败则装键盘钩子兜底
    void unregisterEscHotkey();

public:
    // 自检用：Esc 当前是否走系统热键
    bool escUsesHotkey() const { return escHotkey_; }
    static constexpr int kEscHotkeyId = 1;
};
