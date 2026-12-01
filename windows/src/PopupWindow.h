//
//  PopupWindow.h — 翻译弹窗（对应 macOS 的 PopupController + TranslationPopupView）。
//  无激活置顶窗口：流式展示译文，Listen / Copy / Replace / 改目标语言 / Esc / 点外部关闭。
//
#pragma once
#include <windows.h>
#include "Language.h"
#include <functional>
#include <string>
#include <optional>
#include <vector>

/// 弹窗菜单项（「转交 ▾」）
struct PopupMenuItem {
    std::wstring label;
    bool enabled = true;
};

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
    void setSource(std::optional<Language> source) { source_ = source; }
    std::optional<Language> source() const { return source_; }
    void selectSource(Language source);
    /// 重新进入 loading（重定向语言后重新翻译）
    void resetForRetranslate();
    /// 解释前联网搜索中（等待区显示"正在联网搜索"；收到正文或重置后自动不显示）
    void setSearching(bool searching);
    /// 解释模式标题里的联网状态（"已联网" / "未联网" / "联网未配置"；空 = 不显示）
    void setWebStatus(const std::wstring& status);
    /// 朗读状态（Listen ⇄ Stop）
    void setSpeaking(bool speaking);
    /// 按钮上方的一行提示（例如没有可用音色）；空串清除
    void setNotice(const std::wstring& notice);
    /// 错误态主按钮的文字（默认"重试"；每次 show 恢复默认）。在 setError 之前设置。
    void setRetryLabel(const std::wstring& label) { retryLabel_ = label; }

    void close();
    bool isVisible() const { return hwnd_ != nullptr; }
    /// 显示中的正文（去掉模型首行音标、按需分段）：Copy / 朗读 / 空结果判断用
    const std::wstring& translation() const { return display_; }
    /// 原地替换用：去掉音标行、不额外分段，保持原选区结构
    const std::wstring& replaceText() const { return replaceText_; }
    /// 阅读选项（每次 show 重置为关闭；切换翻译/解释时重设）。
    /// phonetic = 词典音标（空 = 无）；parsePhoneticLine = 模型首行是 /IPA/；paragraphize = 长段分段兜底
    void setReadingOptions(const std::wstring& phonetic, bool parsePhoneticLine, bool paragraphize);
    Language target() const { return target_; }

    /// 切换弹窗模式（标题、按钮随之变化；正文缓冲区共用）
    void setMode(PopupMode mode);
    PopupMode mode() const { return mode_; }

    /// 点击 Replace（App 负责关弹窗 + 替换）
    std::function<void()> onReplace;
    /// 弹窗里改选目标语言
    std::function<void(Language)> onRetarget;
    /// 错误弹窗里改选本次请求的源语言（不写回设置）
    std::function<void(Language)> onSourceChange;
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
    /// 解释模式「转交 ▾」：点开时取菜单项，选中后回调序号（两者都设置才显示按钮）
    std::function<std::vector<PopupMenuItem>()> handoffItems;
    std::function<void(int)> onHandoff;

private:
    PopupWindow() = default;
    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp);

    enum class Region { None, Close, Lang, Source, Listen, Copy, Replace, Retry, Switch, Handoff };

    void layoutAndResize();
    bool showListen() const;
    /// Explain / Translation 切换按钮是否可见（完整结果 + 对应回调已设置）
    bool showSwitch() const;
    /// Replace 只在翻译模式出现（解释文本不能替换回原文）
    bool replaceVisible() const { return showReplace_ && mode_ == PopupMode::Translation; }
    /// 「转交 ▾」只在解释完整成功后出现
    bool showHandoff() const {
        return mode_ == PopupMode::Explanation && finished_ && !display_.empty() && error_.empty() &&
               handoffItems && onHandoff;
    }
    void showHandoffMenu();
    void paint(HDC dc);
    Region hitTest(POINT pt) const;
    void showLangMenu(bool source = false);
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
    bool searching_ = false;
    std::wstring webStatus_;
    PopupMode mode_ = PopupMode::Translation;
    bool dark_ = false;
    bool highContrast_ = false;
    UINT dpi_ = 96;

    std::wstring original_;
    std::wstring translation_;   // 模型原始输出（累积）
    std::wstring display_;       // 显示用正文
    std::wstring replaceText_;   // 替换用正文
    std::wstring dictPhonetic_;  // 离线词典音标
    std::wstring modelPhonetic_; // 模型首行解析出的音标
    bool parsePhonetic_ = false;
    bool paragraphize_ = false;
    void refreshDisplay();
    /// 还没有可显示的正文：显示原文（次要色）
    bool showingOriginal() const { return display_.empty() && !finished_; }
    const std::wstring& phoneticText() const { return dictPhonetic_.empty() ? modelPhonetic_ : dictPhonetic_; }
    /// 排好的正文块（音标行 / 段落）：layoutAndResize 量一次，paint 只画视口内的块，不再逐帧重排
    struct TextBlock {
        std::wstring text;
        int top = 0;     // 相对正文顶部
        int height = 0;
        bool secondary = false;  // 次要色（音标行、尚未出译文时的原文）
    };
    std::vector<TextBlock> blocks_;
    /// 正文排版：音标行 + 按空行拆段（段距半行），结果写入 blocks_，返回总高度
    int buildBlocks(HDC dc, int width, const std::wstring& text, bool secondaryText);
    RECT textClip_{};  // 正文视口（客户区坐标）：潮汐动画只重绘这里

    // 常驻双缓冲：只在尺寸变化时重建（原来每次 WM_PAINT 都新建整窗位图）
    HDC backDC_ = nullptr;
    HBITMAP backBitmap_ = nullptr;
    HGDIOBJ backOldBitmap_ = nullptr;
    SIZE backSize_{};
    HDC backBuffer(HDC reference, int width, int height);
    void releaseBackBuffer();
    std::wstring error_;
    std::wstring retryLabel_;  // 空 = "重试"
    bool loading_ = true;
    Language target_ = Language::English;
    std::optional<Language> source_;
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
    bool replacePressed_ = false;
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
    // 拖动 / 缩放的鼠标位置合并：钩子只记最新位置，队列里最多一条 kDragMouse，处理时只移到最新位置；
    // WM_MOUSEMOVE 直接移动，与上次位置相同则跳过（原来每个鼠标事件两路各移一次，
    // 高回报率鼠标每秒上千次 SetWindowPos）
    POINT pendingDragPoint_{};
    POINT lastDragPoint_{};
    bool hasPendingDrag_ = false;
    bool dragReleasePending_ = false;
    bool dragPosted_ = false;
    void queueDragPoint(POINT screenPoint, bool release);
    void applyPendingDrag();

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

    RECT rcClose_{}, rcLang_{}, rcSource_{}, rcListen_{}, rcCopy_{}, rcReplace_{}, rcRetry_{}, rcSwitch_{}, rcHandoff_{};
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
