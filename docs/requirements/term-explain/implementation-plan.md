# 名词解释 + 弹窗拖动 Implementation Plan

> 编写时间：2026-10-23
> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 双平台新增"名词解释"（独立快捷键 + 翻译弹窗 Explain 按钮，解释模型独立配置，详略可选），并让翻译/解释弹窗可用鼠标拖动。

**Architecture:** 方案 A——请求带 `task`（translate / explain），解释模型由纯函数 `ModelProfileResolver` 从"解释设置 + 翻译设置"解析成 `ModelProfile`，Provider 由 profile 构造；流式、缓存、取消、诊断全部复用现有链路。弹窗复用同一窗口，增加 `mode`（translation / explanation）和标题栏拖动。

**Tech Stack:** macOS SwiftUI/AppKit + XCTest；Windows Win32 C++20 + 内建 `--selftest`；双平台共享 `contracts/translation-contracts.json`。

---

## 0. 全局约定（先读）

- **分支**：开工前 `git checkout -b feature/term-explain`（当前在 `master`）。
- **Windows 构建/测试**（本机可跑）：
  ```powershell
  cmake -S windows -B windows/build -G Ninja -DCMAKE_BUILD_TYPE=Release; cmake --build windows/build
  windows/build/TypeTide.exe --selftest | Out-Host
  ```
  期望最后一行 `all tests passed`。需在 VS Developer PowerShell（或先跑 `VsDevCmd.bat`）中执行。
- **macOS 构建/测试**（**必须在 Mac 上**，本 Windows 机无法编译 Swift）：
  ```bash
  cd macos && xcodebuild -project TypeTide.xcodeproj -scheme TypeTide -configuration Debug \
    -destination 'platform=macOS' CODE_SIGNING_ALLOWED=NO CODE_SIGN_IDENTITY= test
  ```
  Xcode 工程使用文件夹同步组（`PBXFileSystemSynchronizedRootGroup`），新建的 `.swift` 自动加入，无需改 pbxproj。
- **测试位置**：按用户规则，Windows 新增测试放 `windows/tests/`；macOS 测试放既有 `macos/TypeTideTests/`。
- **文案**：两端提示词、错误文案必须逐字一致（由 contracts 守护）。
- **提交**：每个 Task 结束提交一次；提交信息结尾加 `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`。

## 文件结构

| 文件 | 动作 | 职责 |
|------|------|------|
| `contracts/translation-contracts.json` | 改 | 新增 `explainPromptCases`、`explainProfileCases` |
| `windows/src/PopupPlacement.h` | 新 | 纯函数：把弹窗夹进显示器工作区 |
| `windows/src/PopupWindow.h/.cpp` | 改 | 标题栏拖动；`PopupMode`；Explain/Translation 切换按钮 |
| `windows/src/Language.h/.cpp` | 改 | `ExplainDetail` 枚举与编码 |
| `windows/src/Settings.h/.cpp` | 改 | `ExplainBackend` + 解释设置字段 + `explainShortcut` |
| `windows/src/Credentials.h/.cpp` | 改 | 解释 API Key 独立凭据条目 |
| `windows/src/Translator.h/.cpp` | 改 | `TranslationTask`、`ModelProfile`、解析器、解释提示词、按 task 选提示词/缓存/诊断 |
| `windows/src/App.h/.cpp` | 改 | Alt+E 热键、`handleExplain`、弹窗模式切换 |
| `windows/src/SettingsWindow.cpp` | 改 | 页枚举化 + 新「Explain」页 + 快捷键页新增一行 |
| `windows/src/SelfTest.cpp`、`windows/CMakeLists.txt` | 改 | 挂接 `windows/tests/*` |
| `windows/tests/TestSupport.h`、`SelfTests.h`、`ExplainSelfTests.cpp`、`PopupPlacementSelfTests.cpp` | 新 | Windows 自检 |
| `macos/TypeTide/UI/PopupDragHandle.swift` | 新 | 标题栏拖动 NSView |
| `macos/TypeTide/Translation/ModelProfile.swift` | 新 | `BackendSettings` / `ExplainSettings` / `ModelProfile` / 解析器 |
| `macos/TypeTide/Translation/ExplainPrompt.swift` | 新 | 解释提示词 |
| `macos/TypeTide/Translation/TranslationProvider.swift` | 改 | `TranslationTask`；按 task 取提示词 |
| `macos/TypeTide/Translation/{Ollama,OpenAI,LocalTranslation}Provider.swift` | 改 | 用 `TranslationPrompt.*(for:)`；`init(profile:)`；内置拒绝解释 |
| `macos/TypeTide/Translation/TranslationService.swift` | 改 | `explain(text:in:detail:)`，抽出公共 `run` |
| `macos/TypeTide/Services/{Credentials,LocalDiagnostics}.swift` | 改 | 解释 Key；`explanation` 诊断事件 |
| `macos/TypeTide/Config/AppSettings.swift` | 改 | 解释设置键与访问器、`ExplainBackend`、`ExplainDetail` |
| `macos/TypeTide/UI/TranslationPopupView.swift` | 改 | `mode`、Explain/Translation 按钮、拖动区 |
| `macos/TypeTide/Core/TriggerController.swift` | 改 | ⌥E、`handleExplain`、模式切换、公共流式 |
| `macos/TypeTide/Views/SettingsView/{ExplainSettingsView,PreferencesSection,SettingsView,ShortcutsSettingsView}.swift` | 新/改 | 设置 UI |
| `macos/TypeTideTests/{SharedContractTests,ExplainTests}.swift` | 改/新 | macOS 测试 |
| `AGENTS.md`、`README.md`、`README.zh-CN.md`、`docs/overview/module-intro.md` | 改 | 文档 |

---

# Phase 1：弹窗可拖动

## Task 1：Windows 弹窗位置夹取纯函数（TDD）

**Files:**
- Create: `windows/src/PopupPlacement.h`
- Create: `windows/tests/TestSupport.h`, `windows/tests/SelfTests.h`, `windows/tests/PopupPlacementSelfTests.cpp`
- Modify: `windows/CMakeLists.txt`, `windows/src/SelfTest.cpp`

- [ ] **Step 1: 测试基建**

`windows/tests/TestSupport.h`
```cpp
//
//  TestSupport.h — windows/tests 下自检共用的断言与计数（并入 --selftest 总结果）。
//
#pragma once
#include <cstdio>
#include <string>

namespace selftest {

inline int& Failures() {
    static int failures = 0;
    return failures;
}

inline void Check(bool cond, const char* name, const std::string& detail = {}) {
    if (cond) {
        printf("  ok   %s\n", name);
    } else {
        ++Failures();
        printf("  FAIL %s%s%s\n", name, detail.empty() ? "" : " — ", detail.c_str());
    }
}

} // namespace selftest
```

`windows/tests/SelfTests.h`
```cpp
//
//  SelfTests.h — windows/tests 中的自检入口，由 src/SelfTest.cpp 的 RunSelfTests 调用。
//
#pragma once

void RunPopupPlacementSelfTests();
void RunExplainSelfTests();
```

- [ ] **Step 2: 写失败测试** `windows/tests/PopupPlacementSelfTests.cpp`
```cpp
#include "SelfTests.h"
#include "PopupPlacement.h"
#include "TestSupport.h"

using selftest::Check;

void RunPopupPlacementSelfTests() {
    printf("[popup placement]\n");
    const RECT wa{0, 0, 1920, 1040};
    POINT kept = popupplacement::ClampToWorkArea(100, 200, 420, 300, wa, 8);
    Check(kept.x == 100 && kept.y == 200, "position inside work area is kept");
    POINT right = popupplacement::ClampToWorkArea(1800, 200, 420, 300, wa, 8);
    Check(right.x == 1920 - 420 - 8 && right.y == 200, "clamped to right edge");
    POINT bottom = popupplacement::ClampToWorkArea(100, 1000, 420, 300, wa, 8);
    Check(bottom.y == 1040 - 300 - 8, "clamped to bottom edge");
    POINT topLeft = popupplacement::ClampToWorkArea(-50, -50, 420, 300, wa, 8);
    Check(topLeft.x == 8 && topLeft.y == 8, "clamped to top-left");
    const RECT second{1920, 0, 3840, 1080};
    POINT other = popupplacement::ClampToWorkArea(2000, 100, 420, 300, second, 8);
    Check(other.x == 2000 && other.y == 100, "second monitor position is kept");
}

void RunExplainSelfTests() {}  // Task 4 填充
```

- [ ] **Step 3: 挂接到构建与自检**

`windows/CMakeLists.txt`：在 `src/SelfTest.cpp` 之后加两行源文件，并在 `target_compile_definitions` 之前加 include 目录：
```cmake
    src/SelfTest.cpp
    tests/PopupPlacementSelfTests.cpp
    tests/ExplainSelfTests.cpp
```
```cmake
target_include_directories(TypeTide PRIVATE src tests)
```
同时新建空实现文件 `windows/tests/ExplainSelfTests.cpp`：
```cpp
#include "SelfTests.h"
```
并把 Step 2 末尾的 `void RunExplainSelfTests() {}` 移到该文件（PopupPlacementSelfTests.cpp 中删除这一行）。

`windows/src/SelfTest.cpp`：include 区加 `#include "SelfTests.h"` 与 `#include "TestSupport.h"`；`RunSelfTests` 中 `testModelRecommendation();` 之后插入：
```cpp
    RunPopupPlacementSelfTests();
    RunExplainSelfTests();
    g_failures += selftest::Failures();
```

- [ ] **Step 4: 构建，确认失败**：`cmake --build windows/build` → 期望编译错误 `PopupPlacement.h: No such file`。

- [ ] **Step 5: 实现** `windows/src/PopupPlacement.h`
```cpp
//
//  PopupPlacement.h — 弹窗定位纯函数（便于自检）。
//
#pragma once
#include <windows.h>
#include <algorithm>

namespace popupplacement {

/// 把左上角 (x,y)、尺寸 width×height 的窗口夹进工作区 wa（四周留 margin），返回新左上角。
/// 窗口比工作区还大时贴左/上边。
inline POINT ClampToWorkArea(int x, int y, int width, int height, const RECT& wa, int margin) {
    const int cx = std::max((int)wa.left + margin, std::min(x, (int)wa.right - width - margin));
    const int cy = std::max((int)wa.top + margin, std::min(y, (int)wa.bottom - height - margin));
    return POINT{cx, cy};
}

} // namespace popupplacement
```

- [ ] **Step 6: 构建并跑自检**：期望 `[popup placement]` 5 条 `ok`，末行 `all tests passed`。

- [ ] **Step 7: Commit**
```bash
git add windows/src/PopupPlacement.h windows/tests windows/CMakeLists.txt windows/src/SelfTest.cpp
git commit -m "test(windows): add tests/ self-test harness and popup clamp helper"
```

## Task 2：Windows 弹窗标题栏拖动

**Files:** Modify `windows/src/PopupWindow.h`, `windows/src/PopupWindow.cpp`

- [ ] **Step 1: 头文件新增成员**（`PopupWindow.h` private 区，`menuOpen_` 之后）
```cpp
    // 标题栏拖动：拖过一次后本弹窗不再按锚点重新定位
    bool dragging_ = false;
    bool userMoved_ = false;
    POINT dragStartCursor_{};
    POINT dragStartWindow_{};
    bool inDragArea(POINT pt) const;
```

- [ ] **Step 2: `show()` 复位**：在 `hover_ = Region::None;` 后加
```cpp
    dragging_ = false;
    userMoved_ = false;
```
`close()` 中 `removeDismissMonitors();` 后加 `dragging_ = false;`（DestroyWindow 会自动释放 capture）。

- [ ] **Step 3: `layoutAndResize()` 定位段改为尊重拖动位置**。`#include "PopupPlacement.h"`，把从 `// 定位：优先锚点下方…` 到 `SetWindowPos(...)` 的整段替换为：
```cpp
    // 定位：拖动过 → 保持当前位置（只夹回当前显示器工作区）；
    // 否则优先锚点下方，放不下改上方；夹在锚点所在显示器工作区内
    int x, y;
    if (userMoved_) {
        RECT wr{};
        GetWindowRect(hwnd_, &wr);
        MONITORINFO ci{sizeof(ci)};
        GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &ci);
        POINT p = popupplacement::ClampToWorkArea(wr.left, wr.top, width, height, ci.rcWork, px(8));
        x = p.x;
        y = p.y;
    } else {
        HMONITOR mon = MonitorFromRect(&anchor_, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(mon, &mi);
        const RECT& wa = mi.rcWork;
        x = anchor_.left;
        y = anchor_.bottom + px(8);
        if (!placedAbove_ && y + height > wa.bottom - px(8)) placedAbove_ = true;
        if (placedAbove_) {
            y = anchor_.top - px(8) - height;
            if (y < wa.top + px(8)) y = wa.top + px(8);
        }
        POINT p = popupplacement::ClampToWorkArea(x, y, width, height, wa, px(8));
        x = p.x;
        y = p.y;
    }

    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE);
```

- [ ] **Step 4: 拖动区域判定**（放在 `hitTest` 之后）
```cpp
bool PopupWindow::inDragArea(POINT pt) const {
    const int headerH = MulDiv(36, (int)dpi_, 96);
    return pt.y >= 0 && pt.y < headerH && hitTest(pt) == Region::None;
}
```

- [ ] **Step 5: 消息处理**（`handle()`）
  - `WM_MOUSEMOVE` 开头插入拖动分支，并删除该 case 里的 `SetCursor(...)` 行（光标统一由 WM_SETCURSOR 设置）：
```cpp
    case WM_MOUSEMOVE: {
        if (dragging_) {
            POINT c{};
            GetCursorPos(&c);
            SetWindowPos(hwnd_, nullptr, dragStartWindow_.x + c.x - dragStartCursor_.x,
                         dragStartWindow_.y + c.y - dragStartCursor_.y, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            userMoved_ = true;
            return 0;
        }
        // …原有 TrackMouseEvent / hover 逻辑保持不变（去掉 SetCursor）…
```
  - `WM_LBUTTONDOWN` 的 `default:` 分支改为：
```cpp
        default:
            if (inDragArea(pt)) {
                RECT wr{};
                GetWindowRect(hwnd_, &wr);
                GetCursorPos(&dragStartCursor_);
                dragStartWindow_ = {wr.left, wr.top};
                dragging_ = true;
                SetCapture(hwnd_);
            }
            return 0;
```
  - 新增三个 case（放在 `WM_MOUSEWHEEL` 之前）：
```cpp
    case WM_LBUTTONUP:
        if (dragging_) {
            dragging_ = false;
            ReleaseCapture();
        }
        return 0;
    case WM_CAPTURECHANGED:
        dragging_ = false;
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd_, &pt);
            LPCWSTR cursor = dragging_ || inDragArea(pt) ? IDC_SIZEALL
                           : hitTest(pt) != Region::None ? IDC_HAND : IDC_ARROW;
            SetCursor(LoadCursorW(nullptr, cursor));
            return TRUE;
        }
        break;
```

- [ ] **Step 6: 构建 + 自检**：`all tests passed`。
- [ ] **Step 7: 手动验证**（Windows）：划词 Alt+D → 拖标题栏空白处移动弹窗；流式输出继续时窗口**不跳回**选区；拖到屏幕边缘外松手后下一次内容增长被夹回屏内；点 ✕ / 语言 chip 仍可用；点弹窗外关闭、Esc 关闭正常；再次 Alt+D 弹窗回到选区下方。悬停标题栏光标为四向箭头，悬停按钮为手形。
- [ ] **Step 8: Commit** `git commit -am "feat(windows): drag translation popup by its header"`

## Task 3：macOS 弹窗标题栏拖动

**Files:** Create `macos/TypeTide/UI/PopupDragHandle.swift`; Modify `macos/TypeTide/UI/TranslationPopupView.swift`

- [ ] **Step 1: 拖动 NSView**
```swift
//
//  PopupDragHandle.swift
//  TypeTide
//
//  弹窗标题栏拖动区：在空白处按下即拖动整个无边框面板（不激活面板，不抢焦点）。
//

import SwiftUI
import AppKit

struct PopupDragHandle: NSViewRepresentable {
    func makeNSView(context: Context) -> DragView { DragView() }
    func updateNSView(_ nsView: DragView, context: Context) {}

    final class DragView: NSView {
        override var mouseDownCanMoveWindow: Bool { true }
        override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }
        override func mouseDown(with event: NSEvent) { window?.performDrag(with: event) }
        override func resetCursorRects() { addCursorRect(bounds, cursor: .openHand) }
    }
}
```
- [ ] **Step 2: 挂到标题栏**：`TranslationPopupView.header` 的 `.padding(.vertical, 9)` 之后追加
```swift
        .background(PopupDragHandle())
```
（按钮、语言菜单在上层优先命中；`PopupController.computeFrame` 只在 `show()` 时调用，拖动后的位置在本次弹窗生命周期内天然保留。）
- [ ] **Step 3: Mac 上构建 + 测试**：上方 xcodebuild test 命令全部通过。
- [ ] **Step 4: 手动验证**（Mac）：⌥D 弹窗 → 拖标题栏空白处可移动，前台应用不失焦（拖完继续在原应用打字）；按钮/语言菜单/关闭可点；点外部、Esc 关闭正常；下一次弹窗回到选区旁。
- [ ] **Step 5: Commit** `git commit -m "feat(macos): drag translation popup by its header"`

---

# Phase 2：名词解释

## Task 4：共享 contracts（解释提示词 + 配置档解析）

**Files:** Modify `contracts/translation-contracts.json`

- [ ] **Step 1: 在根对象末尾（最后一个键之后）追加两个键**。注意 `"passage"` 用例的 text 必须 >120 个 ASCII 字符。
```json
  "explainPromptCases": [
    {
      "language": "zh", "detail": "concise", "text": "idempotent",
      "required": ["You are a concise terminology explainer.", "Explain the user's text in Chinese.", "one- or two-sentence definition", "under 120 words"],
      "forbidden": ["key terms", "Output ONLY the translation", "origin or word formation"]
    },
    {
      "language": "en", "detail": "detailed", "text": "幂等",
      "required": ["You are a thorough terminology explainer.", "Explain the user's text in English.", "origin or word formation", "related or easily confused terms", "under 300 words"],
      "forbidden": ["key terms"]
    },
    {
      "language": "zh", "detail": "concise",
      "text": "An idempotent operation can be applied multiple times without changing the result beyond the initial application, which matters for retries.",
      "required": ["The user's text is a passage: identify its key terms and explain each in Chinese."],
      "forbidden": ["Explain the user's text in"]
    }
  ],
  "explainProfileCases": [
    {
      "name": "follow + built-in is rejected",
      "translation": {"backend": "builtin", "ollamaModel": "qwen2.5:3b", "openAIBaseURL": "https://api.openai.com/v1", "openAIKey": "sk-t", "openAIModel": "gpt-5-mini"},
      "explain": {"backend": "follow", "ollamaModel": "", "openAIBaseURL": "", "openAIKey": "", "openAIModel": ""},
      "expected": null, "errorContains": "Explain settings"
    },
    {
      "name": "follow + ollama reuses translation model",
      "translation": {"backend": "ollama", "ollamaModel": "qwen2.5:3b", "openAIBaseURL": "https://api.openai.com/v1", "openAIKey": "sk-t", "openAIModel": "gpt-5-mini"},
      "explain": {"backend": "follow", "ollamaModel": "", "openAIBaseURL": "", "openAIKey": "", "openAIModel": ""},
      "expected": {"backend": "ollama", "model": "qwen2.5:3b", "openAIBaseURL": "", "openAIKey": ""}
    },
    {
      "name": "ollama with empty model inherits translation ollama model",
      "translation": {"backend": "builtin", "ollamaModel": "qwen2.5:3b", "openAIBaseURL": "https://api.openai.com/v1", "openAIKey": "", "openAIModel": "gpt-5-mini"},
      "explain": {"backend": "ollama", "ollamaModel": "  ", "openAIBaseURL": "", "openAIKey": "", "openAIModel": ""},
      "expected": {"backend": "ollama", "model": "qwen2.5:3b", "openAIBaseURL": "", "openAIKey": ""}
    },
    {
      "name": "ollama with own model",
      "translation": {"backend": "builtin", "ollamaModel": "qwen2.5:3b", "openAIBaseURL": "https://api.openai.com/v1", "openAIKey": "", "openAIModel": "gpt-5-mini"},
      "explain": {"backend": "ollama", "ollamaModel": "qwen3:8b", "openAIBaseURL": "", "openAIKey": "", "openAIModel": ""},
      "expected": {"backend": "ollama", "model": "qwen3:8b", "openAIBaseURL": "", "openAIKey": ""}
    },
    {
      "name": "openai empty fields inherit translation API incl. key",
      "translation": {"backend": "builtin", "ollamaModel": "qwen2.5:3b", "openAIBaseURL": "https://api.openai.com/v1", "openAIKey": "sk-t", "openAIModel": "gpt-5-mini"},
      "explain": {"backend": "openai", "ollamaModel": "", "openAIBaseURL": "", "openAIKey": "", "openAIModel": ""},
      "expected": {"backend": "openai", "model": "gpt-5-mini", "openAIBaseURL": "https://api.openai.com/v1", "openAIKey": "sk-t"}
    },
    {
      "name": "same base URL modulo trailing slash still inherits key",
      "translation": {"backend": "openai", "ollamaModel": "qwen2.5:3b", "openAIBaseURL": "https://api.openai.com/v1", "openAIKey": "sk-t", "openAIModel": "gpt-5-mini"},
      "explain": {"backend": "openai", "ollamaModel": "", "openAIBaseURL": "https://API.openai.com/v1/", "openAIKey": "", "openAIModel": "gpt-5"},
      "expected": {"backend": "openai", "model": "gpt-5", "openAIBaseURL": "https://API.openai.com/v1/", "openAIKey": "sk-t"}
    },
    {
      "name": "different base URL never receives the translation key",
      "translation": {"backend": "openai", "ollamaModel": "qwen2.5:3b", "openAIBaseURL": "https://api.openai.com/v1", "openAIKey": "sk-t", "openAIModel": "gpt-5-mini"},
      "explain": {"backend": "openai", "ollamaModel": "", "openAIBaseURL": "https://api.deepseek.com", "openAIKey": "", "openAIModel": "deepseek-chat"},
      "expected": {"backend": "openai", "model": "deepseek-chat", "openAIBaseURL": "https://api.deepseek.com", "openAIKey": ""}
    },
    {
      "name": "own key wins",
      "translation": {"backend": "openai", "ollamaModel": "qwen2.5:3b", "openAIBaseURL": "https://api.openai.com/v1", "openAIKey": "sk-t", "openAIModel": "gpt-5-mini"},
      "explain": {"backend": "openai", "ollamaModel": "", "openAIBaseURL": "https://api.deepseek.com", "openAIKey": "sk-e", "openAIModel": "deepseek-chat"},
      "expected": {"backend": "openai", "model": "deepseek-chat", "openAIBaseURL": "https://api.deepseek.com", "openAIKey": "sk-e"}
    }
  ]
```
- [ ] **Step 2: 校验 JSON**：`python -I -c "import json;json.load(open('contracts/translation-contracts.json',encoding='utf-8'))"` 无输出即通过。
- [ ] **Step 3: Commit** `git commit -am "test(contracts): add explain prompt and profile resolution cases"`

## Task 5：Windows 解释核心（枚举/设置/凭据/解析器/提示词，TDD）

**Files:** Modify `windows/src/Language.h/.cpp`, `Settings.h/.cpp`, `Credentials.h/.cpp`, `Translator.h/.cpp`; Modify `windows/tests/ExplainSelfTests.cpp`

- [ ] **Step 1: 写失败测试** —— 用以下内容替换 `windows/tests/ExplainSelfTests.cpp`
```cpp
#include "SelfTests.h"
#include "Json.h"
#include "Settings.h"
#include "TestSupport.h"
#include "Translator.h"
#include "Util.h"
#include <fstream>
#include <sstream>

using selftest::Check;

namespace {

std::optional<TranslationBackend> backendFromCode(const std::string& code) {
    if (code == "builtin") return TranslationBackend::BuiltIn;
    if (code == "ollama") return TranslationBackend::Ollama;
    if (code == "openai") return TranslationBackend::OpenAI;
    return std::nullopt;
}

void testExplainContracts() {
    printf("[explain contracts]\n");
    std::ifstream file(TYPETIDE_CONTRACTS_PATH, std::ios::binary);
    std::stringstream buffer;
    buffer << file.rdbuf();
    bool ok = false;
    json::Value root = json::Parse(buffer.str(), &ok);
    Check(ok, "parse contracts");
    if (!ok) return;

    const json::Array* prompts = root["explainPromptCases"].array();
    Check(prompts != nullptr, "explainPromptCases present");
    if (prompts) {
        for (const auto& item : *prompts) {
            auto language = lang::FromCode(item["language"].asString());
            auto detail = lang::ExplainDetailFromCode(item["detail"].asString());
            Check(language && detail, "explain contract codes");
            if (!language || !detail) continue;
            const std::string prompt =
                translator::ExplainSystemPrompt(*language, *detail, util::Widen(item["text"].asString()));
            if (const json::Array* markers = item["required"].array())
                for (const auto& m : *markers)
                    Check(prompt.find(m.asString()) != std::string::npos,
                          ("explain prompt requires " + m.asString()).c_str(), prompt);
            if (const json::Array* markers = item["forbidden"].array())
                for (const auto& m : *markers)
                    Check(prompt.find(m.asString()) == std::string::npos,
                          ("explain prompt forbids " + m.asString()).c_str(), prompt);
        }
    }

    const json::Array* profiles = root["explainProfileCases"].array();
    Check(profiles != nullptr, "explainProfileCases present");
    if (!profiles) return;
    for (const auto& item : *profiles) {
        const std::string name = item["name"].asString();
        const json::Value& t = item["translation"];
        const json::Value& e = item["explain"];
        Settings s;
        auto backend = backendFromCode(t["backend"].asString());
        Check(backend.has_value(), ("backend code: " + name).c_str());
        if (!backend) continue;
        s.backend = *backend;
        s.ollamaModel = t["ollamaModel"].asString();
        s.openAIBaseURL = t["openAIBaseURL"].asString();
        s.openAIKey = t["openAIKey"].asString();
        s.openAIModel = t["openAIModel"].asString();
        const std::string eb = e["backend"].asString();
        s.explainBackend = eb == "ollama" ? ExplainBackend::Ollama
                         : eb == "openai" ? ExplainBackend::OpenAI : ExplainBackend::Follow;
        s.explainOllamaModel = e["ollamaModel"].asString();
        s.explainOpenAIBaseURL = e["openAIBaseURL"].asString();
        s.explainOpenAIKey = e["openAIKey"].asString();
        s.explainOpenAIModel = e["openAIModel"].asString();

        std::wstring error;
        auto profile = translator::ResolveExplainProfile(s, &error);
        const json::Value& expected = item["expected"];
        if (expected.isNull()) {
            Check(!profile && util::Narrow(error).find(item["errorContains"].asString()) != std::string::npos,
                  ("profile rejected: " + name).c_str(), util::Narrow(error));
            continue;
        }
        auto expectedBackend = backendFromCode(expected["backend"].asString());
        const bool matches = profile && expectedBackend && profile->backend == *expectedBackend &&
                             profile->model == expected["model"].asString() &&
                             profile->openAIBaseURL == expected["openAIBaseURL"].asString() &&
                             profile->openAIKey == expected["openAIKey"].asString();
        Check(matches, ("profile: " + name).c_str());
    }
}

void testExplainSettingsRoundTrip() {
    printf("[explain settings]\n");
    std::wstring outer = util::AppDataDir();
    SetEnvironmentVariableW(L"TYPETIDE_DATA_DIR", (outer + L"\\selftest-explain").c_str());

    Settings s;
    s.explainBackend = ExplainBackend::OpenAI;
    s.explainOllamaModel = "qwen3:8b";
    s.explainOpenAIBaseURL = "https://api.deepseek.com";
    s.explainOpenAIKey = "sk-explain";
    s.explainOpenAIModel = "deepseek-chat";
    s.explainDetail = ExplainDetail::Detailed;
    s.explainShortcut = {MOD_CONTROL | MOD_ALT, 'E'};
    Check(s.save(), "explain settings save");

    Settings loaded;
    loaded.load();
    Check(loaded.explainBackend == ExplainBackend::OpenAI, "explain backend");
    Check(loaded.explainOllamaModel == "qwen3:8b" && loaded.explainOpenAIModel == "deepseek-chat",
          "explain models");
    Check(loaded.explainOpenAIBaseURL == "https://api.deepseek.com" && loaded.explainOpenAIKey == "sk-explain",
          "explain endpoint + key");
    Check(loaded.explainDetail == ExplainDetail::Detailed, "explain detail");
    Check(loaded.explainShortcut == Hotkey{MOD_CONTROL | MOD_ALT, 'E'}, "explain hotkey");

    Settings defaults;
    Check(defaults.explainBackend == ExplainBackend::Follow && defaults.explainDetail == ExplainDetail::Concise &&
          defaults.explainShortcut == Hotkey{MOD_ALT, 'E'}, "explain defaults");

    Settings dup;
    dup.explainShortcut = dup.readShortcut;
    Check(dup.hasDuplicateShortcuts(), "explain shortcut participates in duplicate check");

    SetEnvironmentVariableW(L"TYPETIDE_DATA_DIR", outer.c_str());
}

} // namespace

void RunExplainSelfTests() {
    testExplainContracts();
    testExplainSettingsRoundTrip();
}
```
- [ ] **Step 2: 构建确认失败**：期望编译错误（`ExplainDetailFromCode` / `ExplainBackend` / `ResolveExplainProfile` 未定义）。

- [ ] **Step 3: `Language.h/.cpp` 加 ExplainDetail**（放在 `RewriteStyle` 相关声明之后）

`Language.h`
```cpp
/// 名词解释详略
enum class ExplainDetail { Concise, Detailed };

namespace lang {
const char* ExplainDetailCode(ExplainDetail d);
std::optional<ExplainDetail> ExplainDetailFromCode(const std::string& s);
} // namespace lang
```
`Language.cpp`（`namespace lang` 内）
```cpp
const char* ExplainDetailCode(ExplainDetail d) {
    return d == ExplainDetail::Detailed ? "detailed" : "concise";
}

std::optional<ExplainDetail> ExplainDetailFromCode(const std::string& s) {
    if (s == "concise") return ExplainDetail::Concise;
    if (s == "detailed") return ExplainDetail::Detailed;
    return std::nullopt;
}
```

- [ ] **Step 4: `Settings.h` 新增**（`enum class TranslationBackend` 下一行加枚举；`speakShortcut` 后加快捷键；`skipApps` 前加解释块）
```cpp
/// 名词解释用哪个后端：Follow = 跟随翻译后端
enum class ExplainBackend { Follow, Ollama, OpenAI };
```
```cpp
    Hotkey explainShortcut{MOD_ALT, 'E'};  // 名词解释
```
```cpp
    // 名词解释（独立模型配置；空字段 = 沿用翻译设置）
    ExplainBackend explainBackend = ExplainBackend::Follow;
    std::string explainOllamaModel;
    std::string explainOpenAIBaseURL;
    std::string explainOpenAIKey;      // 持久化在 Windows 凭据管理器
    std::string explainOpenAIModel;
    ExplainDetail explainDetail = ExplainDetail::Concise;
```
`hasDuplicateShortcuts` 注释改为"翻译 / 改写 / 解释 / 朗读"。

- [ ] **Step 5: `Credentials` 独立条目**

`Credentials.h` 追加：
```cpp
std::string LoadExplainApiKey();
bool SaveExplainApiKey(const std::string& key);
```
`Credentials.cpp`：把两个函数体改为按 target 的私有实现并新增解释条目：
```cpp
namespace {
constexpr wchar_t kTarget[] = L"TypeTide/OpenAICompatibleApiKey";
constexpr wchar_t kExplainTarget[] = L"TypeTide/ExplainApiKey";

std::string load(const wchar_t* target) {
    PCREDENTIALW credential = nullptr;
    if (!CredReadW(target, CRED_TYPE_GENERIC, 0, &credential)) return {};
    std::string key;
    if (credential->CredentialBlob && credential->CredentialBlobSize) {
        const char* bytes = reinterpret_cast<const char*>(credential->CredentialBlob);
        key.assign(bytes, bytes + credential->CredentialBlobSize);
    }
    CredFree(credential);
    return key;
}

bool save(const wchar_t* target, const std::string& key) {
    if (key.empty()) {
        return CredDeleteW(target, CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
    }
    CREDENTIALW credential{};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = const_cast<LPWSTR>(target);
    credential.CredentialBlobSize = static_cast<DWORD>(key.size());
    credential.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char*>(key.data()));
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    credential.UserName = const_cast<LPWSTR>(L"TypeTide");
    return CredWriteW(&credential, 0) != FALSE;
}
} // namespace

namespace credentials {
std::string LoadCloudApiKey() { return load(kTarget); }
bool SaveCloudApiKey(const std::string& key) { return save(kTarget, key); }
std::string LoadExplainApiKey() { return load(kExplainTarget); }
bool SaveExplainApiKey(const std::string& key) { return save(kExplainTarget, key); }
} // namespace credentials
```

- [ ] **Step 6: `Settings.cpp` 读写**
  - `hasDuplicateShortcuts`：`const Hotkey* all[] = {&readShortcut, &rewriteShortcut, &speakShortcut, &explainShortcut};`
  - `load()`：`loadHotkey("speakShortcut", speakShortcut);` 后加 `loadHotkey("explainShortcut", explainShortcut);`；`hasCompletedFirstLaunch = …` 之前加：
```cpp
    const std::string explainBackendCode = str("explainBackend", "follow");
    explainBackend = explainBackendCode == "ollama" ? ExplainBackend::Ollama
                   : explainBackendCode == "openai" ? ExplainBackend::OpenAI : ExplainBackend::Follow;
    explainOllamaModel = str("explainOllamaModel", "");
    if (explainOllamaModel.size() > 256) explainOllamaModel.clear();
    explainOpenAIBaseURL = str("explainOpenAIBaseURL", "");
    if (explainOpenAIBaseURL.size() > 2048) explainOpenAIBaseURL.clear();
    explainOpenAIModel = str("explainOpenAIModel", "");
    if (explainOpenAIModel.size() > 256) explainOpenAIModel.clear();
    explainOpenAIKey = isolatedTest ? str("explainOpenAIKey", "") : credentials::LoadExplainApiKey();
    if (auto d = lang::ExplainDetailFromCode(str("explainDetail", ""))) explainDetail = *d;
```
  - `save()`：`root["speakShortcut"] = …` 后加 `root["explainShortcut"] = hotkeyJson(explainShortcut);`；`root["hasCompletedFirstLaunch"]` 之前加：
```cpp
    root["explainBackend"] = explainBackend == ExplainBackend::Ollama ? "ollama"
                           : explainBackend == ExplainBackend::OpenAI ? "openai" : "follow";
    root["explainOllamaModel"] = explainOllamaModel;
    root["explainOpenAIBaseURL"] = explainOpenAIBaseURL;
    root["explainOpenAIModel"] = explainOpenAIModel;
    root["explainDetail"] = lang::ExplainDetailCode(explainDetail);
    if (isolatedTest) root["explainOpenAIKey"] = explainOpenAIKey;
    else if (!credentials::SaveExplainApiKey(explainOpenAIKey)) {
        util::Log("settings: explain credential save failed (%lu)", GetLastError());
        return false;
    }
```

- [ ] **Step 7: `Translator.h` 公共接口**。`#include "Settings.h"`；`TranslationRequest` 改为：
```cpp
enum class TranslationTask { Translate, Explain };

struct TranslationRequest {
    std::wstring text;
    std::optional<Language> source;  // nullopt = 让模型自动判断
    Language target = Language::English;  // Explain 时 = 解释所用语言
    RewriteStyle style = RewriteStyle::Faithful;
    TranslationTask task = TranslationTask::Translate;
    ExplainDetail detail = ExplainDetail::Concise;
};
```
`namespace translator` 内（`HealthCheckResult` 之后）新增：
```cpp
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
/// OpenAI 空字段沿用翻译设置；翻译 Key 只在 base URL 相同时沿用。
std::optional<ModelProfile> ResolveExplainProfile(const Settings& s, std::wstring* error);

/// 超过该字符数按"段落"解释（提取关键术语）
constexpr size_t kExplainPassageThreshold = 120;
/// 解释提示词（与 macOS ExplainPrompt 逐字一致）
std::string ExplainSystemPrompt(Language language, ExplainDetail detail, const std::wstring& text);
std::string ExplainPlainPrompt(const std::wstring& text, Language language, ExplainDetail detail);
```

- [ ] **Step 8: `Translator.cpp` 实现解析器与提示词**（放在 `PlainPrompt` 之后）
```cpp
ModelProfile TranslationProfile(const Settings& s) {
    ModelProfile p;
    p.backend = s.backend;
    p.ollamaHost = s.ollamaHost;
    p.ollamaPort = s.ollamaPort;
    switch (s.backend) {
    case TranslationBackend::Ollama:
        p.model = s.ollamaModel;
        break;
    case TranslationBackend::OpenAI:
        p.model = s.openAIModel;
        p.openAIBaseURL = s.openAIBaseURL;
        p.openAIKey = s.openAIKey;
        break;
    case TranslationBackend::BuiltIn:
        break;
    }
    return p;
}

namespace {
std::string orFallback(const std::string& value, const std::string& fallback) {
    std::string trimmed = util::Trim(value);
    return trimmed.empty() ? fallback : trimmed;
}

std::string normalizedBaseURL(std::string url) {
    url = util::Trim(url);
    while (!url.empty() && url.back() == '/') url.pop_back();
    for (char& c : url) c = (char)tolower((unsigned char)c);
    return url;
}
} // namespace

std::optional<ModelProfile> ResolveExplainProfile(const Settings& s, std::wstring* error) {
    ModelProfile p;
    p.ollamaHost = s.ollamaHost;
    p.ollamaPort = s.ollamaPort;
    switch (s.explainBackend) {
    case ExplainBackend::Follow:
        if (s.backend == TranslationBackend::BuiltIn) {
            if (error) *error = L"The built-in model can only translate. Choose Ollama or an "
                                L"OpenAI-compatible API in Explain settings.";
            return std::nullopt;
        }
        return TranslationProfile(s);
    case ExplainBackend::Ollama:
        p.backend = TranslationBackend::Ollama;
        p.model = orFallback(s.explainOllamaModel, s.ollamaModel);
        return p;
    case ExplainBackend::OpenAI: {
        p.backend = TranslationBackend::OpenAI;
        p.openAIBaseURL = orFallback(s.explainOpenAIBaseURL, s.openAIBaseURL);
        p.model = orFallback(s.explainOpenAIModel, s.openAIModel);
        const std::string inheritedKey =
            normalizedBaseURL(p.openAIBaseURL) == normalizedBaseURL(s.openAIBaseURL) ? s.openAIKey : "";
        p.openAIKey = orFallback(s.explainOpenAIKey, inheritedKey);
        return p;
    }
    }
    return std::nullopt;
}

std::string ExplainSystemPrompt(Language language, ExplainDetail detail, const std::wstring& text) {
    const std::string l = lang::PromptName(language);
    const std::string subject = text.size() > kExplainPassageThreshold
        ? "The user's text is a passage: identify its key terms and explain each in " + l + "."
        : "Explain the user's text in " + l + ".";
    if (detail == ExplainDetail::Detailed) {
        return "You are a thorough terminology explainer. " + subject +
               " Give: 1) a clear definition; 2) its meaning in common contexts; "
               "3) its origin or word formation, if known; 4) related or easily confused terms; "
               "5) two or three example sentences in the original language, each followed by its " + l +
               " translation. Use plain text with short numbered sections and no Markdown, under 300 words.";
    }
    return "You are a concise terminology explainer. " + subject +
           " Give: 1) a one- or two-sentence definition; 2) what it means in common contexts; "
           "3) one short example sentence in the original language followed by its " + l +
           " translation. Use plain text without Markdown, under 120 words.";
}

std::string ExplainPlainPrompt(const std::wstring& text, Language language, ExplainDetail detail) {
    return ExplainSystemPrompt(language, detail, text) + "\n\nText:\n" + util::Narrow(text);
}
```
（`util::Trim(std::string)` 已存在，见 `ParseOpenAISSELine`。`ResolveExplainProfile` 等定义在 `namespace translator` 的公开区。）

- [ ] **Step 9: 构建 + 自检**：`[explain contracts]` 与 `[explain settings]` 全部 `ok`，末行 `all tests passed`。
- [ ] **Step 10: Commit** `git commit -am "feat(windows): explain settings, credentials, profile resolver and prompts"`

## Task 6：Windows 流式链路按 task 分流

**Files:** Modify `windows/src/Translator.cpp`

- [ ] **Step 1: 用 `ModelProfile` 取代内部 `BackendConfig`**：删除 `struct BackendConfig {…}` 整段；全文件 `BackendConfig` → `ModelProfile`。
- [ ] **Step 2: `runOllama`**：`body["model"] = s.ollamaModel;` → `body["model"] = s.model;`；prompt 行改为
```cpp
        body["prompt"] = req.task == TranslationTask::Explain
            ? ExplainPlainPrompt(req.text, req.target, req.detail)
            : PlainPrompt(req.text, req.target, req.source, req.style);
```
- [ ] **Step 3: `runOpenAI`**：`s.openAIModel` → `s.model`（两处：空检查与 `body["model"]`）；system content 改为
```cpp
        sys["content"] = req.task == TranslationTask::Explain
            ? ExplainSystemPrompt(req.target, req.detail, req.text)
            : SystemPrompt(req.target, req.source, req.style);
```
空模型提示 `L"Missing cloud model name"` 保留。
- [ ] **Step 4: 缓存 key 区分任务**：`cacheKey` 中 `k += lang::StyleCode(req.style);` 改为
```cpp
    k += req.task == TranslationTask::Explain
        ? std::string("explain-") + lang::ExplainDetailCode(req.detail)
        : std::string(lang::StyleCode(req.style));
```
- [ ] **Step 5: `Stream()` 解析配置档 + 诊断名**。把 `BackendConfig cfg = BackendConfig::snapshot();` 替换为：
```cpp
    const bool explain = req.task == TranslationTask::Explain;
    const char* eventName = explain ? "explanation" : "translation";
    ModelProfile cfg;
    if (explain) {
        std::wstring error;
        auto resolved = ResolveExplainProfile(Settings::shared(), &error);
        if (!resolved) {
            onDone(id, false, error);
            diagnostics::Record(eventName, "failure", {}, {}, "configuration", -1, 0, (int)req.text.size());
            return id;
        }
        cfg = *resolved;
    } else {
        cfg = TranslationProfile(Settings::shared());
    }
```
  然后把函数内所有 `diagnostics::Record("translation", …)` 的首参改为 `eventName`；lambda 捕获列表加 `eventName`（`const char*` 指向字面量，安全）。
- [ ] **Step 6: 构建 + 自检**：`all tests passed`；再跑 `windows/build/TypeTide.exe --selftest-translate`（需本机已配好 Ollama 或 API）确认翻译回归正常。
- [ ] **Step 7: Commit** `git commit -am "feat(windows): route explain requests through resolved model profile"`

## Task 7：Windows 弹窗模式（Explain / Translation 切换）

**Files:** Modify `windows/src/PopupWindow.h`, `windows/src/PopupWindow.cpp`

- [ ] **Step 1: 头文件**
  - 类外加：`enum class PopupMode { Translation, Explanation };`
  - public 加：
```cpp
    /// 切换弹窗模式（标题、按钮随之变化；正文缓冲区共用）
    void setMode(PopupMode mode);
    PopupMode mode() const { return mode_; }
    /// 翻译模式点 Explain（解释原文）
    std::function<void()> onExplain;
    /// 解释模式点 Translation（回到译文）
    std::function<void()> onShowTranslation;
```
  - `Region` 加 `Switch`：`enum class Region { None, Close, Lang, Listen, Copy, Replace, Retry, Switch };`
  - private 加：`PopupMode mode_ = PopupMode::Translation;`、`bool showSwitch() const;`、`bool replaceVisible() const { return showReplace_ && mode_ == PopupMode::Translation; }`；`RECT` 列表加 `rcSwitch_{}`。
- [ ] **Step 2: 实现**
```cpp
void PopupWindow::setMode(PopupMode mode) {
    mode_ = mode;
    if (!hwnd_) return;
    layoutAndResize();
    InvalidateRect(hwnd_, nullptr, TRUE);
}

bool PopupWindow::showSwitch() const {
    if (!finished_ || translation_.empty() || !error_.empty()) return false;
    return mode_ == PopupMode::Translation ? static_cast<bool>(onExplain)
                                           : static_cast<bool>(onShowTranslation);
}
```
  `show()` 中 `showReplace_ = showReplace;` 后加 `mode_ = PopupMode::Translation;`。
- [ ] **Step 3: 布局**：`layoutAndResize` 中所有 `showReplace_` → `replaceVisible()`；`rcListen_ = {};` 后加 `rcSwitch_ = {};`；在 `if (showListen()) rcListen_ = …;` 之后加：
```cpp
        const int switchW = px(96);
        const LONG switchRight = showListen() ? rcListen_.left - px(10) : rcCopy_.left - px(10);
        if (showSwitch())
            rcSwitch_ = {switchRight - switchW, btnY, switchRight, btnY + btnH};
```
- [ ] **Step 4: 绘制**：`paint()` 中
  - 品牌文字：`DrawTextW(dc, L"TypeTide", …)` 改为 `DrawTextW(dc, mode_ == PopupMode::Explanation ? L"TypeTide · Explain" : L"TypeTide", …)`；
  - reduced-motion 文案 `L"Translating"` → `mode_ == PopupMode::Explanation ? L"Explaining" : L"Translating"`；
  - 按钮区 `if (showReplace_) drawButton(rcReplace_ …)` → `if (replaceVisible())`；在 Listen 之前加：
```cpp
        if (showSwitch())
            drawButton(rcSwitch_, mode_ == PopupMode::Translation ? L"📖 Explain" : L"Translation",
                       false, hover_ == Region::Switch);
```
- [ ] **Step 5: 命中与点击**：`hitTest` 中 Replace 行改用 `replaceVisible()`，并加 `if (rcSwitch_.right > rcSwitch_.left && PtInRect(&rcSwitch_, pt)) return Region::Switch;`；`WM_LBUTTONDOWN` 加
```cpp
        case Region::Switch: {
            // 先拷贝再调用：回调内部会重设 onExplain / onShowTranslation，
            // 直接调用成员 std::function 会在执行中析构自身（use-after-free）。
            auto callback = mode_ == PopupMode::Translation ? onExplain : onShowTranslation;
            if (callback) callback();
            return 0;
        }
```
- [ ] **Step 6: 构建 + 自检** 通过。
- [ ] **Step 7: Commit** `git commit -am "feat(windows): popup explanation mode with explain/translation switch"`

## Task 8：Windows App 接线（Alt+E、弹窗切换）

**Files:** Modify `windows/src/App.h`, `windows/src/App.cpp`

- [ ] **Step 1: `App.h`**
  - 消息：`constexpr UINT WM_APP_EXPLAIN_CAPTURED = WM_APP + 12; // lParam=capture::Capture*（可空；接收方释放）`
  - 私有方法：
```cpp
    /// 解释快捷键：取词 → 解释弹窗
    void handleExplain();
    void presentExplain(const capture::Capture& cap);
    /// 读弹窗的翻译模式回调（Replace / 改目标语言 / Retry / Explain）
    void configureReadTranslation();
    /// 弹窗切到解释模式；backToTranslation 为空时不显示 Translation 按钮
    void configureExplanation(std::function<void()> backToTranslation);
    void startExplainStream(const std::wstring& text, Language language);
    void startRequest(const TranslationRequest& req);
```
  - 成员：`bool explainShortcutRegistered_ = false;`；`#include <functional>` 与 `#include "Translator.h"`。
- [ ] **Step 2: 热键注册**（`App.cpp`）
  - `constexpr int kExplainHotkeyId = 4;`
  - `applyEnabledState`：加 `UnregisterHotKey(hwnd_, kExplainHotkeyId);`、`explainShortcutRegistered_ = false;`；`slots[]` 末尾加 `{kExplainHotkeyId, s.explainShortcut, L"Explain term", explainShortcutRegistered_},`；重复提示文案改为 `L"Translate, rewrite, explain and read aloud must use different shortcuts. …"`。
  - `WM_HOTKEY`：加 `else if (wp == kExplainHotkeyId) handleExplain();`
- [ ] **Step 3: 流式请求公共化**：`startStream` 改为构造请求后调用 `startRequest`：
```cpp
void App::startStream(const std::wstring& text, std::optional<Language> from, Language to, RewriteStyle style) {
    startRequest({text, from, to, style});
}

void App::startExplainStream(const std::wstring& text, Language language) {
    TranslationRequest req{text, std::nullopt, language, RewriteStyle::Faithful};
    req.task = TranslationTask::Explain;
    req.detail = Settings::shared().explainDetail;  // 主线程读设置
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
        });
}
```
- [ ] **Step 4: 读弹窗回调抽取 + Explain 切换**。`presentRead` 中从 `popup.onReplace = …` 到 `popup.onClosed = …;`（不含 `startStream`）整段替换为 `configureReadTranslation();`，并新增：
```cpp
void App::configureReadTranslation() {
    PopupWindow& popup = PopupWindow::shared();
    popup.setMode(PopupMode::Translation);
    popup.onShowTranslation = nullptr;
    popup.onReplace = [this] {
        std::wstring t = PopupWindow::shared().translation();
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

void App::configureExplanation(std::function<void()> backToTranslation) {
    PopupWindow& popup = PopupWindow::shared();
    const Language language = Settings::shared().nativeLanguage;
    popup.setMode(PopupMode::Explanation);
    popup.setTarget(language);
    popup.resetForRetranslate();
    popup.onExplain = nullptr;
    popup.onReplace = nullptr;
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
    };
    startExplainStream(currentText_, language);
}
```
  `proceedRewrite` 的预览弹窗与 `showErrorPopup` 中补 `popup.onExplain = nullptr; popup.onShowTranslation = nullptr;`（预览不提供解释）。
- [ ] **Step 5: 解释快捷键入口**（放在 `handleSpeak` 之前）
```cpp
// ---------- 名词解释 ----------

void App::handleExplain() {
    const Settings& s = Settings::shared();
    if (!s.enabled || foregroundAppSkipped()) return;
    if (auto cap = capture::UIAReadSelection()) {
        diagnostics::Record("selectionCapture", "success", {}, "uia", {}, -1, -1, (int)cap->text.size());
        presentExplain(*cap);
        return;
    }
    HWND hwnd = hwnd_;
    std::thread([hwnd] {
        auto copied = capture::ClipboardFallbackCopy();
        capture::Capture* cap = nullptr;
        if (copied) {
            diagnostics::Record("selectionCapture", "success", {}, "clipboardFallback", {}, -1, -1,
                                (int)copied->size());
            cap = new capture::Capture;
            cap->text = *copied;
            cap->anchor = capture::CursorAnchor();
            cap->hasAnchor = true;
        } else {
            diagnostics::Record("selectionCapture", "failure");
        }
        if (!PostMessageW(hwnd, WM_APP_EXPLAIN_CAPTURED, 0, (LPARAM)cap)) delete cap;
    }).detach();
}

void App::presentExplain(const capture::Capture& cap) {
    if (rejectIfTooLong(cap)) return;
    RECT anchor = cap.hasAnchor ? cap.anchor : capture::CursorAnchor();
    currentText_ = cap.text;
    currentSource_ = std::nullopt;
    speech::Service::shared().stop();
    PopupWindow::shared().show(cap.text, Settings::shared().nativeLanguage, anchor, /*showReplace=*/false);
    configureExplanation(nullptr);
}
```
  `handle()` 加：
```cpp
    case WM_APP_EXPLAIN_CAPTURED: {
        auto* cap = (capture::Capture*)lp;
        if (cap) {
            presentExplain(*cap);
            delete cap;
        } else {
            showErrorPopup(L"No selection", Settings::shared().nativeLanguage, capture::CursorAnchor(),
                           L"Couldn't read selected text. Select a word or phrase, then press the explain shortcut again.");
        }
        return 0;
    }
```
- [ ] **Step 6: 完成消息按模式处理**：`WM_APP_TR_DONE` 中
```cpp
            else if (util::Trim(PopupWindow::shared().translation()).empty())
                PopupWindow::shared().setError(PopupWindow::shared().mode() == PopupMode::Explanation
                                                   ? L"No explanation returned" : L"No translation returned");
            else {
                PopupWindow::shared().finishTranslation();
                if (Settings::shared().autoSpeakTranslation &&
                    PopupWindow::shared().mode() == PopupMode::Translation)
                    speakPopupTranslation(false);
            }
```
- [ ] **Step 7: 构建 + 自检** 通过。
- [ ] **Step 8: 手动验证**（Windows，后端设为 Ollama 或 API）：
  1. 选中 `idempotent` → Alt+E → 标题 `TypeTide · Explain`，流式中文解释，无 Replace；语言 chip 改英文 → 英文解释。
  2. Alt+D 翻译 → 完成后出现 `📖 Explain` → 点击切到解释 → 出现 `Translation` → 点击瞬时回到译文且 Replace 恢复。
  3. 翻译后端=内置、解释=跟随 → Alt+E 弹出错误"The built-in model can only translate…"，Retry 可见。
  4. 什么都不选按 Alt+E → "Couldn't read selected text…" 提示。
- [ ] **Step 9: Commit** `git commit -am "feat(windows): Alt+E explain shortcut and popup explain/translation switch"`

## Task 9：Windows 设置页（Explain 页 + 快捷键行）

**Files:** Modify `windows/src/SettingsWindow.cpp`, `windows/src/SettingsWindow.h`（注释加 Explain）

- [ ] **Step 1: 页枚举化**（`CtrlId` 之前）
```cpp
enum Page : int {
    kPageGeneral, kPageBackend, kPageExplain, kPageLanguage, kPageShortcuts,
    kPageBehavior, kPageSkipApps, kPageDiagnostics, kPageAbout, kPageCount
};
```
  替换所有字面页号：`buildPages` 中 `g.pages[0..7]` → `g.pages[kPageGeneral]`、`[kPageBackend]`、`[kPageLanguage]`、`[kPageShortcuts]`、`[kPageBehavior]`、`[kPageSkipApps]`、`[kPageDiagnostics]`、`[kPageAbout]`（原 2→Language、3→Shortcuts、4→Behavior、5→SkipApps、6→Diagnostics、7→About）；`g.pages.assign(kPageCount, {})`；标题循环 `page < kPageCount`；`pageTitles` 在 `L"Translation backend"` 后插入 `L"Explain terms"`；`createTabImages` 的 `ImageList_Create(..., kPageCount, 0)`、循环 `icon < kPageCount`、`case 0..7` 改为对应 `kPage*`，并新增：
```cpp
        case kPageExplain: // Explain: open book
            Rectangle(dc, p(1), p(3), p(8), p(13));
            Rectangle(dc, p(8), p(3), p(15), p(13));
            MoveToEx(dc, p(3), p(6), nullptr); LineTo(dc, p(6), p(6));
            MoveToEx(dc, p(10), p(6), nullptr); LineTo(dc, p(13), p(6));
            break;
```
  `names[]` 在 `L"Translation"` 后插入 `L"Explain"`，循环 `i < kPageCount`；`WM_DRAWITEM` 中 `item->itemID < 8` → `< kPageCount`；`CtrlId` 页标题加 `kPageTitle8`，`layoutForClientSize` 中 `id <= kPageTitle7` → `id <= kPageTitle8`。
  验证：`grep -n "pages\[[0-9]\]\|< 8\|kPageTitle7" windows/src/SettingsWindow.cpp` 应无输出。
- [ ] **Step 2: 控件 ID**（`CtrlId` 中 Backend 段之后）
```cpp
    // Explain
    kExplainFollow, kExplainFollowHint, kExplainOllama, kExplainOllamaModelLabel, kExplainOllamaModel,
    kExplainOpenAI, kExplainOaiUrlLabel, kExplainOaiUrl, kExplainOaiKeyLabel, kExplainOaiKey,
    kExplainOaiModelLabel, kExplainOaiModel, kExplainOaiHint,
    kExplainDetailLabel, kExplainDetail, kExplainDetailHint,
```
  Shortcuts 段加：`kHkExplainLabel, kHkExplain, kExplainWin, kHkExplainClear,`
- [ ] **Step 3: 状态刷新函数**（放在 `updateBackendEnabled` 之后）
```cpp
void updateExplainControls() {
    const Settings& s = Settings::shared();
    const bool ollama = s.explainBackend == ExplainBackend::Ollama;
    const bool cloud = s.explainBackend == ExplainBackend::OpenAI;
    EnableWindow(ctrl(kExplainOllamaModel), ollama);
    EnableWindow(ctrl(kExplainOaiUrl), cloud);
    EnableWindow(ctrl(kExplainOaiKey), cloud);
    EnableWindow(ctrl(kExplainOaiModel), cloud);
    SetWindowTextW(ctrl(kExplainFollowHint), s.backend == TranslationBackend::BuiltIn
        ? L"⚠ The built-in model can only translate — choose Ollama or an API below to explain terms."
        : L"Uses the translation backend and model.");
}
```
- [ ] **Step 4: 构建 Explain 页**（`buildPages` 中 Backend 页之后）
```cpp
    // --- Explain ---
    y = 82;
    {
    std::vector<HWND> controls = {
        makeLabel(L"EXPLANATION MODEL", x, y, w, -1, true),
        make(L"BUTTON", L"Same as translation", WS_TABSTOP | WS_GROUP | BS_AUTORADIOBUTTON,
             x, y + 26, 300, 22, kExplainFollow),
        makeLabel(L"", x + 20, y + 50, w - 20, kExplainFollowHint),
        make(L"BUTTON", L"Local (Ollama)", WS_TABSTOP | BS_AUTORADIOBUTTON, x, y + 80, 300, 22, kExplainOllama),
        makeLabel(L"Ollama model", x + 20, y + 110, 90, kExplainOllamaModelLabel),
        make(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, x + 120, y + 106, 250, 30, kExplainOllamaModel),
        make(L"BUTTON", L"OpenAI-compatible API", WS_TABSTOP | BS_AUTORADIOBUTTON, x, y + 146, 300, 22, kExplainOpenAI),
        makeLabel(L"Base URL", x + 20, y + 176, 90, kExplainOaiUrlLabel),
        make(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, x + 120, y + 172, 400, 30, kExplainOaiUrl),
        makeLabel(L"API key", x + 20, y + 210, 90, kExplainOaiKeyLabel),
        make(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL | ES_PASSWORD, x + 120, y + 206, 400, 30, kExplainOaiKey),
        makeLabel(L"API model", x + 20, y + 244, 90, kExplainOaiModelLabel),
        make(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, x + 120, y + 240, 280, 30, kExplainOaiModel),
        makeLabel(L"Empty fields reuse the translation settings. The translation API key is reused only "
                  L"when the base URL is the same. Explained text is sent to this endpoint.",
                  x + 20, y + 276, w - 20, kExplainOaiHint),
        makeLabel(L"DETAIL", x, y + 326, w, -1, true),
        makeLabel(L"Explanation detail:", x, y + 355, 130, kExplainDetailLabel),
        make(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, x + 150, y + 352, 230, 200, kExplainDetail),
        makeLabel(L"Concise: definition, meaning in context, one example. "
                  L"Detailed: adds word origin, related terms and more examples.",
                  x, y + 388, w, kExplainDetailHint),
    };
    g.pages[kPageExplain].insert(g.pages[kPageExplain].end(), controls.begin(), controls.end());
    }
    CheckDlgButton(g.hwnd, s.explainBackend == ExplainBackend::Ollama ? kExplainOllama
                        : s.explainBackend == ExplainBackend::OpenAI ? kExplainOpenAI : kExplainFollow, BST_CHECKED);
    SetWindowTextW(ctrl(kExplainOllamaModel), util::Widen(s.explainOllamaModel).c_str());
    SetWindowTextW(ctrl(kExplainOaiUrl), util::Widen(s.explainOpenAIBaseURL).c_str());
    SetWindowTextW(ctrl(kExplainOaiKey), util::Widen(s.explainOpenAIKey).c_str());
    SetWindowTextW(ctrl(kExplainOaiModel), util::Widen(s.explainOpenAIModel).c_str());
    SendMessageW(ctrl(kExplainOllamaModel), EM_SETCUEBANNER, TRUE, (LPARAM)L"Empty = translation model");
    SendMessageW(ctrl(kExplainOaiUrl), EM_SETCUEBANNER, TRUE, (LPARAM)L"Empty = translation base URL");
    SendMessageW(ctrl(kExplainOaiModel), EM_SETCUEBANNER, TRUE, (LPARAM)L"Empty = translation model");
    {
        HWND detail = ctrl(kExplainDetail);
        SendMessageW(detail, CB_ADDSTRING, 0, (LPARAM)L"Concise");
        SendMessageW(detail, CB_ADDSTRING, 0, (LPARAM)L"Detailed");
        SendMessageW(detail, CB_SETCURSEL, s.explainDetail == ExplainDetail::Detailed ? 1 : 0, 0);
    }
    updateExplainControls();
    SetWindowPos(ctrl(kExplainOaiHint), nullptr, px(x + 20), px(y + 276), px(w - 20), px(40), SWP_NOZORDER);
    SetWindowPos(ctrl(kExplainDetailHint), nullptr, px(x), px(y + 388), px(w), px(40), SWP_NOZORDER);
```
- [ ] **Step 5: 快捷键页加一行**：Speak 行之后插入
```cpp
        makeLabel(L"Explain term:", x, y + 106, 180, kHkExplainLabel),
        make(HOTKEY_CLASSW, L"", WS_TABSTOP, x + 195, y + 102, 155, 24, kHkExplain),
        make(L"BUTTON", L"Win key", WS_TABSTOP | BS_AUTOCHECKBOX, x + 365, y + 103, 80, 22, kExplainWin),
        make(L"BUTTON", L"Clear", WS_TABSTOP | BS_PUSHBUTTON, x + 455, y + 102, 64, 24, kHkExplainClear),
```
  其后控件纵坐标整体 +34：Translate action `y+110/106 → y+144/140`；Rewrite action `y+144/140 → y+178/174`；Restore/Verify `y+184 → y+218`；`kHkNote` 与其 `SetWindowPos` `y+224 → y+258`。初始化处加：
```cpp
    SendMessageW(ctrl(kHkExplain), HKM_SETHOTKEY, hotkeyToControl(s.explainShortcut), 0);
    CheckDlgButton(g.hwnd, kExplainWin, s.explainShortcut.modifiers & MOD_WIN ? BST_CHECKED : BST_UNCHECKED);
```
  `kShortcutRows` 加 `{kHkExplain, kExplainWin, kHkExplainClear, &Settings::explainShortcut},`；`warnDuplicate` 文案改为 `L"Translate, rewrite, explain and read aloud must use different shortcuts."`。
- [ ] **Step 6: 命令处理**（`onCommand`）
  - `kBackendBuiltIn/Ollama/OpenAI` 分支末尾加 `updateExplainControls();`
  - 新增：
```cpp
    case kExplainFollow:
    case kExplainOllama:
    case kExplainOpenAI:
        s.explainBackend = id == kExplainFollow ? ExplainBackend::Follow
                         : id == kExplainOllama ? ExplainBackend::Ollama : ExplainBackend::OpenAI;
        updateExplainControls();
        break;
    case kExplainOllamaModel:
        if (code != EN_CHANGE) return;
        s.explainOllamaModel = util::Narrow(editText(ctrl(kExplainOllamaModel)));
        break;
    case kExplainOaiUrl:
        if (code != EN_CHANGE) return;
        s.explainOpenAIBaseURL = util::Narrow(editText(ctrl(kExplainOaiUrl)));
        break;
    case kExplainOaiKey:
        if (code != EN_KILLFOCUS) return;
        s.explainOpenAIKey = util::Narrow(editText(ctrl(kExplainOaiKey)));
        break;
    case kExplainOaiModel:
        if (code != EN_CHANGE) return;
        s.explainOpenAIModel = util::Narrow(editText(ctrl(kExplainOaiModel)));
        break;
    case kExplainDetail:
        if (code != CBN_SELCHANGE) return;
        s.explainDetail = SendMessageW(ctrl(kExplainDetail), CB_GETCURSEL, 0, 0) == 1
            ? ExplainDetail::Detailed : ExplainDetail::Concise;
        break;
```
  - `kHkRestoreDefaults` 加 `s.explainShortcut = {MOD_ALT, 'E'};`、`SendMessageW(ctrl(kHkExplain), HKM_SETHOTKEY, hotkeyToControl(s.explainShortcut), 0);`、`CheckDlgButton(g.hwnd, kExplainWin, BST_UNCHECKED);`
  - `kHkVerify` 的"至少一个快捷键"判断加 `&& !s.explainShortcut.isConfigured()`。
- [ ] **Step 7: 构建 + 自检** 通过。
- [ ] **Step 8: 手动验证**：设置窗口左栏出现 Explain（书本图标）且各页内容与标题对应正确；切换三种解释后端时对应输入框启用/禁用；翻译后端切内置时 Explain 页提示变为警告；改字段后重开设置值保留；API Key 出现在"凭据管理器 → Windows 凭据 → TypeTide/ExplainApiKey"；快捷键页 Alt+E 行可改/清除，与其他快捷键重复会被拒绝；窗口缩放布局不乱。
- [ ] **Step 9: Commit** `git commit -am "feat(windows): explain settings page and shortcut row"`

## Task 10：macOS 解释核心（枚举/设置/凭据/解析器/提示词，TDD）

**Files:** Create `macos/TypeTide/Translation/ModelProfile.swift`, `macos/TypeTide/Translation/ExplainPrompt.swift`, `macos/TypeTideTests/ExplainTests.swift`; Modify `macos/TypeTideTests/SharedContractTests.swift`, `macos/TypeTide/Config/AppSettings.swift`, `macos/TypeTide/Services/Credentials.swift`

- [ ] **Step 1: 写失败测试** —— `SharedContractTests` 末尾（`testSharedSpeechContracts` 之后）加：
```swift
    private struct ExplainContracts: Decodable {
        struct PromptCase: Decodable {
            let language: String
            let detail: String
            let text: String
            let required: [String]
            let forbidden: [String]
        }
        struct Settings: Decodable {
            let backend: String
            let ollamaModel: String
            let openAIBaseURL: String
            let openAIKey: String
            let openAIModel: String
        }
        struct Profile: Decodable {
            let backend: String
            let model: String
            let openAIBaseURL: String
            let openAIKey: String
        }
        struct ProfileCase: Decodable {
            let name: String
            let translation: Settings
            let explain: Settings
            let expected: Profile?
            let errorContains: String?
        }
        let explainPromptCases: [PromptCase]
        let explainProfileCases: [ProfileCase]
    }

    private struct UnknownBackend: Error { let code: String }

    private func translationBackend(_ code: String) throws -> TranslationBackend {
        switch code {
        case "builtin": return .builtIn
        case "ollama": return .ollama
        case "openai": return .openai
        default: throw UnknownBackend(code: code)
        }
    }

    func testSharedExplainContracts() throws {
        let testFile = URL(fileURLWithPath: #filePath)
        let root = testFile.deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
        let data = try Data(contentsOf: root.appendingPathComponent("contracts/translation-contracts.json"))
        let contracts = try JSONDecoder().decode(ExplainContracts.self, from: data)

        for item in contracts.explainPromptCases {
            let language = try XCTUnwrap(Language(rawValue: item.language))
            let detail = try XCTUnwrap(ExplainDetail(rawValue: item.detail))
            let prompt = ExplainPrompt.system(language: language, detail: detail, text: item.text)
            for marker in item.required { XCTAssertTrue(prompt.contains(marker), "\(marker) ∉ \(prompt)") }
            for marker in item.forbidden { XCTAssertFalse(prompt.contains(marker), "\(marker) ∈ \(prompt)") }
        }
        for item in contracts.explainProfileCases {
            let t = item.translation, e = item.explain
            let translation = BackendSettings(backend: try translationBackend(t.backend),
                                              ollamaModel: t.ollamaModel, openAIBaseURL: t.openAIBaseURL,
                                              openAIKey: t.openAIKey, openAIModel: t.openAIModel)
            let explain = ExplainSettings(backend: try XCTUnwrap(ExplainBackend(rawValue: e.backend)),
                                          ollamaModel: e.ollamaModel, openAIBaseURL: e.openAIBaseURL,
                                          openAIKey: e.openAIKey, openAIModel: e.openAIModel)
            do {
                let profile = try ModelProfileResolver.explain(explain, translation: translation)
                let expected = try XCTUnwrap(item.expected, "\(item.name): expected an error")
                XCTAssertEqual(profile, ModelProfile(backend: try translationBackend(expected.backend),
                                                     model: expected.model,
                                                     openAIBaseURL: expected.openAIBaseURL,
                                                     openAIKey: expected.openAIKey), item.name)
            } catch let error as TranslationError {
                let marker = try XCTUnwrap(item.errorContains, "\(item.name): unexpected \(error)")
                XCTAssertTrue((error.errorDescription ?? "").contains(marker), item.name)
            }
        }
    }
```
  新建 `macos/TypeTideTests/ExplainTests.swift`：
```swift
import XCTest
@testable import TypeTide

private struct RecordingProvider: TranslationProvider {
    let id = "recording-test-provider"
    let onRequest: (TranslationRequest) -> Void

    func stream(_ request: TranslationRequest) -> AsyncThrowingStream<String, Error> {
        onRequest(request)
        return AsyncThrowingStream { continuation in
            continuation.yield("definition")
            continuation.finish()
        }
    }
}

@MainActor
final class ExplainTests: XCTestCase {
    override func tearDown() {
        TranslationService.shared.providerOverride = nil
        super.tearDown()
    }

    func testExplainSendsExplainTaskInRequestedLanguage() async throws {
        var captured: TranslationRequest?
        TranslationService.shared.providerOverride = RecordingProvider { captured = $0 }

        var output = ""
        for try await delta in TranslationService.shared.explain(text: "idempotent-\(UUID())", in: .chinese, detail: .detailed) {
            output += delta
        }

        XCTAssertEqual(output, "definition")
        XCTAssertEqual(captured?.task, .explain(.detailed))
        XCTAssertEqual(captured?.target, .chinese)
        XCTAssertNil(captured?.source)
    }

    func testPromptForRequestSwitchesOnTask() {
        let translate = TranslationRequest(text: "hi", source: .english, target: .chinese)
        let explain = TranslationRequest(text: "hi", source: nil, target: .chinese, task: .explain(.concise))

        XCTAssertTrue(TranslationPrompt.system(for: translate).contains("Output ONLY the translation"))
        XCTAssertTrue(TranslationPrompt.system(for: explain).contains("Explain the user's text in Chinese."))
        XCTAssertTrue(TranslationPrompt.plain(for: explain).hasSuffix("Text:\nhi"))
    }

    func testBuiltInPromptRejectsExplainTask() async {
        let request = TranslationRequest(text: "idempotent", source: .english, target: .chinese, task: .explain(.concise))
        XCTAssertThrowsError(try LocalTranslationPrompt.make(request))
    }
}
```
- [ ] **Step 2: Mac 上跑测试确认失败**（编译错误：`ExplainDetail`/`ModelProfileResolver` 等未定义）。

- [ ] **Step 3: `AppSettings.swift` 枚举与设置**（`RewriteStyle` 之后加枚举；`Keys` 内加键；末尾加访问器）
```swift
/// 名词解释用哪个后端：follow = 跟随翻译后端
enum ExplainBackend: String, CaseIterable, Identifiable {
    case follow
    case ollama
    case openai

    var id: String { rawValue }
    var displayName: String {
        switch self {
        case .follow: return "Same as translation"
        case .ollama: return "Ollama"
        case .openai: return "OpenAI-compatible"
        }
    }
}

/// 名词解释详略
enum ExplainDetail: String, CaseIterable, Identifiable {
    case concise
    case detailed

    var id: String { rawValue }
    var displayName: String { self == .concise ? "Concise" : "Detailed" }
}
```
```swift
        // 名词解释（空字段 = 沿用翻译设置）
        static let explainBackend = "explainBackend"
        static let explainOllamaModel = "explainOllamaModel"
        static let explainOpenAIBaseURL = "explainOpenAIBaseURL"
        static let explainOpenAIModel = "explainOpenAIModel"
        static let explainDetail = "explainDetail"
        static let explainShortcut = "explainShortcut"
```
  `defaultSpeakShortcut` 下一行：`static let defaultExplainShortcut = KeyboardShortcutPreference(keyCode: 14, modifiers: [.option])  // ⌥E`
```swift
    // MARK: 名词解释
    static var explainBackend: ExplainBackend {
        get { ExplainBackend(rawValue: d.string(forKey: Keys.explainBackend) ?? "") ?? .follow }
        set { d.set(newValue.rawValue, forKey: Keys.explainBackend) }
    }
    static var explainOllamaModel: String {
        get { d.string(forKey: Keys.explainOllamaModel) ?? "" }
        set { d.set(newValue, forKey: Keys.explainOllamaModel) }
    }
    static var explainOpenAIBaseURL: String {
        get { d.string(forKey: Keys.explainOpenAIBaseURL) ?? "" }
        set { d.set(newValue, forKey: Keys.explainOpenAIBaseURL) }
    }
    static var explainOpenAIModel: String {
        get { d.string(forKey: Keys.explainOpenAIModel) ?? "" }
        set { d.set(newValue, forKey: Keys.explainOpenAIModel) }
    }
    static var explainOpenAIKey: String {
        get { Credentials.explainAPIKey() }
        set { Credentials.saveExplainAPIKey(newValue) }
    }
    static var explainDetail: ExplainDetail {
        get { ExplainDetail(rawValue: d.string(forKey: Keys.explainDetail) ?? "") ?? .concise }
        set { d.set(newValue.rawValue, forKey: Keys.explainDetail) }
    }
    static var explainShortcut: KeyboardShortcutPreference? {
        get { shortcut(forKey: Keys.explainShortcut, defaultValue: defaultExplainShortcut) }  // ⌥E
        set { saveShortcut(newValue, forKey: Keys.explainShortcut) }
    }
```
- [ ] **Step 4: `Credentials.swift` 按账户读写**：两个现有函数体改为调用私有 `read(account:)` / `save(_:account:)`（原代码平移、把 `cloudAPIKeyAccount` 换成参数），并新增：
```swift
    private static let explainAPIKeyAccount = "explain-api-key"

    static func cloudAPIKey() -> String { read(account: cloudAPIKeyAccount) }
    @discardableResult
    static func saveCloudAPIKey(_ value: String) -> Bool { save(value, account: cloudAPIKeyAccount) }
    static func explainAPIKey() -> String { read(account: explainAPIKeyAccount) }
    @discardableResult
    static func saveExplainAPIKey(_ value: String) -> Bool { save(value, account: explainAPIKeyAccount) }
```
- [ ] **Step 5: `ModelProfile.swift`**
```swift
//
//  ModelProfile.swift
//  TypeTide
//
//  一次请求实际使用的后端配置。翻译用当前翻译后端；解释由 ModelProfileResolver
//  从"解释设置 + 翻译设置"解析（与 Windows translator::ResolveExplainProfile 一致，contracts 守护）。
//

import Foundation

struct ModelProfile: Equatable {
    let backend: TranslationBackend
    /// Ollama / OpenAI 模型名；内置为空
    let model: String
    let openAIBaseURL: String
    let openAIKey: String
}

/// 翻译后端设置快照
struct BackendSettings: Equatable {
    let backend: TranslationBackend
    let ollamaModel: String
    let openAIBaseURL: String
    let openAIKey: String
    let openAIModel: String

    static var current: BackendSettings {
        BackendSettings(backend: AppSettings.backend, ollamaModel: AppSettings.ollamaModel,
                        openAIBaseURL: AppSettings.openAIBaseURL, openAIKey: AppSettings.openAIKey,
                        openAIModel: AppSettings.openAIModel)
    }
}

/// 解释设置快照（空字段 = 沿用翻译设置）
struct ExplainSettings: Equatable {
    let backend: ExplainBackend
    let ollamaModel: String
    let openAIBaseURL: String
    let openAIKey: String
    let openAIModel: String

    static var current: ExplainSettings {
        ExplainSettings(backend: AppSettings.explainBackend, ollamaModel: AppSettings.explainOllamaModel,
                        openAIBaseURL: AppSettings.explainOpenAIBaseURL, openAIKey: AppSettings.explainOpenAIKey,
                        openAIModel: AppSettings.explainOpenAIModel)
    }
}

enum ModelProfileResolver {
    static let builtInCannotExplain =
        "The built-in model can only translate. Choose Ollama or an OpenAI-compatible API in Explain settings."

    static func translation(_ s: BackendSettings) -> ModelProfile {
        switch s.backend {
        case .builtIn: return ModelProfile(backend: .builtIn, model: "", openAIBaseURL: "", openAIKey: "")
        case .ollama: return ModelProfile(backend: .ollama, model: s.ollamaModel, openAIBaseURL: "", openAIKey: "")
        case .openai: return ModelProfile(backend: .openai, model: s.openAIModel,
                                          openAIBaseURL: s.openAIBaseURL, openAIKey: s.openAIKey)
        }
    }

    /// 翻译 Key 只在 base URL 相同时沿用，避免把一个服务商的 Key 发给另一个。
    static func explain(_ e: ExplainSettings, translation t: BackendSettings) throws -> ModelProfile {
        switch e.backend {
        case .follow:
            guard t.backend != .builtIn else { throw TranslationError.notConfigured(builtInCannotExplain) }
            return Self.translation(t)
        case .ollama:
            return ModelProfile(backend: .ollama, model: e.ollamaModel.trimmed(or: t.ollamaModel),
                                openAIBaseURL: "", openAIKey: "")
        case .openai:
            let base = e.openAIBaseURL.trimmed(or: t.openAIBaseURL)
            let inheritedKey = normalized(base) == normalized(t.openAIBaseURL) ? t.openAIKey : ""
            return ModelProfile(backend: .openai, model: e.openAIModel.trimmed(or: t.openAIModel),
                                openAIBaseURL: base, openAIKey: e.openAIKey.trimmed(or: inheritedKey))
        }
    }

    private static func normalized(_ url: String) -> String {
        var s = url.trimmingCharacters(in: .whitespacesAndNewlines)
        while s.hasSuffix("/") { s.removeLast() }
        return s.lowercased()
    }
}

private extension String {
    func trimmed(or fallback: String) -> String {
        let value = trimmingCharacters(in: .whitespacesAndNewlines)
        return value.isEmpty ? fallback : value
    }
}
```
- [ ] **Step 6: `ExplainPrompt.swift`**
```swift
//
//  ExplainPrompt.swift
//  TypeTide
//
//  名词解释提示词（与 Windows translator::ExplainSystemPrompt 逐字一致，contracts 守护）。
//

import Foundation

enum ExplainPrompt {
    /// 超过该字符数按"段落"解释（提取关键术语）
    static let passageThreshold = 120

    static func system(language: Language, detail: ExplainDetail, text: String) -> String {
        let l = language.promptName
        let subject = text.count > passageThreshold
            ? "The user's text is a passage: identify its key terms and explain each in \(l)."
            : "Explain the user's text in \(l)."
        switch detail {
        case .detailed:
            return "You are a thorough terminology explainer. \(subject) Give: 1) a clear definition; "
                + "2) its meaning in common contexts; 3) its origin or word formation, if known; "
                + "4) related or easily confused terms; 5) two or three example sentences in the original "
                + "language, each followed by its \(l) translation. Use plain text with short numbered "
                + "sections and no Markdown, under 300 words."
        case .concise:
            return "You are a concise terminology explainer. \(subject) Give: 1) a one- or two-sentence "
                + "definition; 2) what it means in common contexts; 3) one short example sentence in the "
                + "original language followed by its \(l) translation. Use plain text without Markdown, "
                + "under 120 words."
        }
    }

    static func plain(_ text: String, language: Language, detail: ExplainDetail) -> String {
        system(language: language, detail: detail, text: text) + "\n\nText:\n" + text
    }
}
```
- [ ] **Step 7: Mac 上跑 `SharedContractTests`**：`testSharedExplainContracts` 通过（`ExplainTests` 仍失败，Task 11 修复）。
- [ ] **Step 8: Commit** `git commit -am "feat(macos): explain settings, credentials, profile resolver and prompts"`

## Task 11：macOS 流式链路按 task 分流

**Files:** Modify `macos/TypeTide/Translation/TranslationProvider.swift`, `OllamaProvider.swift`, `OpenAIProvider.swift`, `LocalTranslationProvider.swift`, `TranslationService.swift`, `macos/TypeTide/Services/LocalDiagnostics.swift`

- [ ] **Step 1: `TranslationProvider.swift`**：`TranslationRequest` 之前加
```swift
/// 请求要做的事：翻译 / 名词解释（解释时 target = 解释所用语言）
enum TranslationTask: Equatable {
    case translate
    case explain(ExplainDetail)
}
```
  `TranslationRequest` 末尾加 `var task: TranslationTask = .translate`；`TranslationPrompt` 内加：
```swift
    /// 按请求任务选择 system 提示词（OpenAI 兼容）
    static func system(for request: TranslationRequest) -> String {
        switch request.task {
        case .translate: return system(target: request.target, source: request.source, style: request.style)
        case .explain(let detail): return ExplainPrompt.system(language: request.target, detail: detail, text: request.text)
        }
    }

    /// 按请求任务选择纯 generate 提示词（Ollama）
    static func plain(for request: TranslationRequest) -> String {
        switch request.task {
        case .translate: return plain(request.text, target: request.target, source: request.source, style: request.style)
        case .explain(let detail): return ExplainPrompt.plain(request.text, language: request.target, detail: detail)
        }
    }
```
- [ ] **Step 2: Provider**
  - `OllamaProvider.stream`：`let prompt = TranslationPrompt.plain(request.text, …)` → `let prompt = TranslationPrompt.plain(for: request)`；文件末尾加
```swift
extension OllamaProvider {
    init(profile: ModelProfile) { self.init(model: profile.model) }
}
```
  - `OpenAIProvider.stream`：system content → `TranslationPrompt.system(for: request)`；文件末尾加
```swift
extension OpenAIProvider {
    init(profile: ModelProfile) {
        self.init(baseURL: profile.openAIBaseURL, apiKey: profile.openAIKey, model: profile.model)
    }
}
```
  - `LocalTranslationPrompt.make` 开头加：
```swift
        guard request.task == .translate else {
            throw TranslationError.notConfigured(ModelProfileResolver.builtInCannotExplain)
        }
```
- [ ] **Step 3: 诊断事件**：`DiagnosticEventName` 加 `case explanation`。
- [ ] **Step 4: `TranslationService` 重构**（`currentProvider` 与 `stream` 整体替换为下列代码，`translateFully` / `recordTranslation` / `errorCategory` 保持；`recordTranslation` 增加首参 `name: DiagnosticEventName` 并用于 `DiagnosticEvent(name:)`）
```swift
    private func provider(for profile: ModelProfile) -> TranslationProvider {
#if DEBUG
        if let providerOverride { return providerOverride }
#endif
        switch profile.backend {
        case .builtIn: return LocalTranslationProvider()
        case .ollama: return OllamaProvider(profile: profile)
        case .openai: return OpenAIProvider(profile: profile)
        }
    }

    /// 流式翻译。命中缓存时一次性 yield 全文；否则边流边累积，结束后写缓存。
    func stream(text: String, from: Language?, to: Language, style: RewriteStyle = .faithful) -> AsyncThrowingStream<String, Error> {
        let request = TranslationRequest(text: text, source: from, target: to, style: style)
        return run(request, provider: provider(for: ModelProfileResolver.translation(.current)), event: .translation)
    }

    /// 流式名词解释：用解释配置档（可与翻译后端不同），解释语言 = language。
    func explain(text: String, in language: Language, detail: ExplainDetail) -> AsyncThrowingStream<String, Error> {
        let request = TranslationRequest(text: text, source: nil, target: language, task: .explain(detail))
        let provider: TranslationProvider
        do {
            provider = self.provider(for: try ModelProfileResolver.explain(.current, translation: .current))
        } catch {
            return AsyncThrowingStream { $0.finish(throwing: error) }
        }
        return run(request, provider: provider, event: .explanation)
    }

    private func run(_ request: TranslationRequest, provider: TranslationProvider,
                     event: DiagnosticEventName) -> AsyncThrowingStream<String, Error> {
        let tag: String
        switch request.task {
        case .translate: tag = request.style.rawValue
        case .explain(let detail): tag = "explain-\(detail.rawValue)"
        }
        let cacheKey = TranslationCache.shared.key(backend: provider.id, from: request.source,
                                                   to: request.target, text: "\(tag)|\(request.text)")
        let characterCount = request.text.count

        return AsyncThrowingStream { continuation in
            let start = ContinuousClock.now
            if let cached = TranslationCache.shared.value(for: cacheKey) {
                continuation.yield(cached)
                continuation.finish()
                Self.recordTranslation(name: event, outcome: "cacheHit", provider: provider.id, start: start,
                                       firstToken: start, characterCount: characterCount)
                return
            }
            let task = Task {
                var full = ""
                var firstToken: ContinuousClock.Instant?
                do {
                    for try await delta in provider.stream(request) {
                        if firstToken == nil { firstToken = .now }
                        full += delta
                        continuation.yield(delta)
                    }
                    let cleaned = full.trimmingCharacters(in: .whitespacesAndNewlines)
                    guard !cleaned.isEmpty else { throw TranslationError.empty }
                    TranslationCache.shared.set(cleaned, for: cacheKey)
                    continuation.finish()
                    Self.recordTranslation(name: event, outcome: "success", provider: provider.id, start: start,
                                           firstToken: firstToken, characterCount: characterCount)
                } catch is CancellationError {
                    continuation.finish(throwing: CancellationError())
                    Self.recordTranslation(name: event, outcome: "cancelled", provider: provider.id, start: start,
                                           firstToken: firstToken, characterCount: characterCount)
                } catch {
                    continuation.finish(throwing: error)
                    Self.recordTranslation(name: event, outcome: "failure", provider: provider.id, start: start,
                                           firstToken: firstToken, characterCount: characterCount,
                                           errorCategory: Self.errorCategory(error))
                }
            }
            continuation.onTermination = { _ in task.cancel() }
        }
    }
```
  （原翻译缓存 key 为 `"\(style.rawValue)|\(text)"`，现 `tag` 在翻译时相同，缓存语义不变。）
- [ ] **Step 5: Mac 上跑全部测试**：含 `ExplainTests`、`TranslationServiceEmptyResponseTests`、`SharedContractTests` 全通过。
- [ ] **Step 6: Commit** `git commit -am "feat(macos): route explain requests through resolved model profile"`

## Task 12：macOS 弹窗模式 + TriggerController（⌥E、切换）

**Files:** Modify `macos/TypeTide/UI/TranslationPopupView.swift`, `macos/TypeTide/Core/TriggerController.swift`

- [ ] **Step 1: 弹窗 model**（`TranslationPopupModel`）
```swift
    enum Mode: Equatable {
        case translation
        case explanation
    }

    /// 弹窗模式：翻译 / 名词解释（正文缓冲区共用 translation）
    @Published var mode: Mode = .translation
    /// 翻译模式点 Explain（解释原文；为 nil 时不显示）
    var onExplain: (() -> Void)?
    /// 解释模式点 Translation（回到译文；为 nil 时不显示）
    var onShowTranslation: (() -> Void)?
```
- [ ] **Step 2: 弹窗视图**
  - 标题：`Text("TypeTide")` → `Text(model.mode == .explanation ? "TypeTide · Explain" : "TypeTide")`
  - 按钮 HStack 中 `Spacer()` 之后、Listen 之前插入：
```swift
                    if model.mode == .translation, model.onExplain != nil, canSpeak {
                        Button {
                            model.onExplain?()
                        } label: {
                            Label("Explain", systemImage: "book")
                                .font(.system(size: 12))
                        }
                        .buttonStyle(.bordered)
                        .controlSize(.small)
                        .accessibilityHint("Explains the original text with the explanation model")
                    }
                    if model.mode == .explanation, model.onShowTranslation != nil {
                        Button {
                            model.onShowTranslation?()
                        } label: {
                            Label("Translation", systemImage: "character.bubble")
                                .font(.system(size: 12))
                        }
                        .buttonStyle(.bordered)
                        .controlSize(.small)
                    }
```
  - `TideTranslationText` 无障碍文案：
```swift
        .accessibilityLabel(model.translation.isEmpty
            ? (model.mode == .explanation ? "Explaining" : "Translating")
            : (model.mode == .explanation ? "Explanation" : "Translation"))
```
- [ ] **Step 3: TriggerController 注册 ⌥E**
  - `private let explainHotkeyID: UInt32 = 4`；`private(set) var explainShortcutStatus: ShortcutRegistrationStatus = .inactive`
  - `shortcutsReady` 数组加 `(AppSettings.explainShortcut, explainShortcutStatus)`。
  - `applyEnabledState`：复位 `explainShortcutStatus = .inactive`；`let explainShortcut = AppSettings.explainShortcut`；重复检查数组加 `explainShortcut`，重复时 `explainShortcutStatus = .duplicate`；`speakShortcut` 注册块之后加：
```swift
        if let explainShortcut {
            explainShortcutStatus = GlobalShortcutCenter.shared.register(id: explainHotkeyID, shortcut: explainShortcut) { [weak self] in
                Task { @MainActor in self?.handleExplain() }
            }
        } else {
            explainShortcutStatus = .notConfigured
        }
```
- [ ] **Step 4: 公共流式 + 两个包装**（替换现有 `runTranslationStream`）
```swift
    /// 共用的流式输出（翻译 / 解释），把结果写入弹窗 model。
    private func runPopupStream(into model: TranslationPopupModel, emptyMessage: String, autoSpeak: Bool,
                                retry: @escaping () -> Void,
                                makeStream: @escaping () -> AsyncThrowingStream<String, Error>) {
        streamTask?.cancel()
        model.onRetry = retry
        model.resetTranslation()
        streamTask = Task { @MainActor in
            do {
                for try await delta in makeStream() {
                    if Task.isCancelled { return }
                    model.appendTranslation(delta)
                }
                model.finishTranslation()
                if model.translation.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty {
                    model.failTranslation(emptyMessage)
                } else {
                    if autoSpeak && AppSettings.autoSpeakTranslation { speakPopupTranslation(model, toggle: false) }
                    try? await Task.sleep(for: .milliseconds(420))
                    if !Task.isCancelled { model.finishTide() }
                }
            } catch {
                model.failTranslation((error as? TranslationError)?.errorDescription ?? error.localizedDescription)
            }
        }
    }

    /// 共用的流式翻译（读 / 改写预览 / 弹窗重定向复用）。
    private func runTranslationStream(text: String, from: Language?, to: Language,
                                      style: RewriteStyle, into model: TranslationPopupModel) {
        runPopupStream(into: model, emptyMessage: "No translation returned", autoSpeak: true,
                       retry: { [weak self, weak model] in
                           guard let self, let model else { return }
                           self.runTranslationStream(text: text, from: from, to: to, style: style, into: model)
                       },
                       makeStream: { TranslationService.shared.stream(text: text, from: from, to: to, style: style) })
    }

    private func runExplanationStream(text: String, language: Language, into model: TranslationPopupModel) {
        let detail = AppSettings.explainDetail
        runPopupStream(into: model, emptyMessage: "No explanation returned", autoSpeak: false,
                       retry: { [weak self, weak model] in
                           guard let self, let model else { return }
                           self.runExplanationStream(text: text, language: language, into: model)
                       },
                       makeStream: { TranslationService.shared.explain(text: text, in: language, detail: detail) })
    }
```
- [ ] **Step 5: 读弹窗配置抽取 + 解释入口**。`presentRead` 中从 `model.onReplace = …` 到末尾 `runTranslationStream(...)` 替换为 `configureReadTranslation(model, text: text, dir: dir)`，并新增：
```swift
    /// 读弹窗的翻译模式：Replace / 改目标语言 / Explain 切换。
    private func configureReadTranslation(_ model: TranslationPopupModel, text: String,
                                          dir: (from: Language?, to: Language)) {
        model.mode = .translation
        model.onShowTranslation = nil
        model.onReplace = { [weak model] in
            guard let model, !model.translation.isEmpty else { return }
            Task { @MainActor in
                PopupController.shared.close()
                await TextReplacer.replace(with: model.translation, selectAll: false)
            }
        }
        model.onRetarget = { [weak self, weak model] newTarget in
            guard let self, let model else { return }
            self.stopPopupSpeech()
            model.targetLanguage = newTarget
            self.runTranslationStream(text: text, from: dir.from, to: newTarget, style: .faithful, into: model)
        }
        model.onExplain = { [weak self, weak model] in
            guard let self, let model else { return }
            let translatedTo = model.targetLanguage
            self.configureExplanation(model, text: text) { [weak self, weak model] in
                guard let self, let model else { return }
                self.stopPopupSpeech()
                model.targetLanguage = translatedTo
                // 命中缓存，瞬时回到译文
                self.configureReadTranslation(model, text: text, dir: (dir.from, translatedTo))
            }
        }
        runTranslationStream(text: text, from: dir.from, to: dir.to, style: .faithful, into: model)
    }

    /// 弹窗切到解释模式；back 为 nil（快捷键直接进入）时不显示 Translation 按钮。
    private func configureExplanation(_ model: TranslationPopupModel, text: String, back: (() -> Void)?) {
        stopPopupSpeech()
        model.mode = .explanation
        model.targetLanguage = nativeLanguage
        model.onReplace = nil
        model.onExplain = nil
        model.onShowTranslation = back
        model.onRetarget = { [weak self, weak model] newLanguage in
            guard let self, let model else { return }
            self.stopPopupSpeech()
            model.targetLanguage = newLanguage
            self.runExplanationStream(text: text, language: newLanguage, into: model)
        }
        runExplanationStream(text: text, language: nativeLanguage, into: model)
    }

    // MARK: - 名词解释

    func handleExplain() {
        guard AppSettings.isEnabled else { return }
        guard AccessibilityPermission.isGranted else {
            AccessibilityPermission.request()
            return
        }
        guard !AppSettings.shouldSkipFrontmostApplication() else { return }
        Task { @MainActor in
            guard let cap = await SelectionCapture.readSelection() else {
                presentCaptureFailure("Couldn’t read selected text. Select a word or phrase, then press the explain shortcut again.")
                return
            }
            guard cap.text.count <= maximumInputCharacters else {
                presentCaptureFailure("The selection is too long (\(cap.text.count) characters; maximum \(maximumInputCharacters)).")
                return
            }
            presentExplain(text: cap.text, element: cap.element, range: cap.range)
        }
    }

    func presentExplain(text: String, element: AXUIElement?, range: CFRange?) {
        let anchor = PopupPositioner.anchorRect(element: element, range: range)
        SpeechService.shared.stop()
        let model = PopupController.shared.show(original: text, target: nativeLanguage, anchor: anchor, onReplace: nil)
        model.onDismiss = { [weak self] in
            self?.streamTask?.cancel()
            self?.stopPopupSpeech()
        }
        model.onSpeak = { [weak self, weak model] in
            guard let self, let model else { return }
            self.speakPopupTranslation(model, toggle: true)
        }
        configureExplanation(model, text: text, back: nil)
    }
```
- [ ] **Step 5b**：文件头注释加一行 `//  - 解释：快捷键 / 翻译弹窗 Explain → 用解释模型流式解释原文。`
- [ ] **Step 6: Mac 上构建 + 全部测试** 通过。
- [ ] **Step 7: Commit** `git commit -am "feat(macos): ⌥E explain shortcut and popup explain/translation switch"`

## Task 13：macOS 设置 UI（Explain 页 + 快捷键行）

**Files:** Create `macos/TypeTide/Views/SettingsView/ExplainSettingsView.swift`; Modify `PreferencesSection.swift`, `SettingsView.swift`, `ShortcutsSettingsView.swift`

- [ ] **Step 1: 侧栏项**：`PreferencesSection` 在 `backend` 后加 `case explain = "Explain"`；`icon` 加 `case .explain: return "book.fill"`；`tint` 加 `case .explain: return .orange`。`SettingsView` 的 switch 加 `case .explain: ExplainSettingsView()`。
- [ ] **Step 2: `ExplainSettingsView.swift`**
```swift
//
//  ExplainSettingsView.swift
//  TypeTide
//
//  名词解释设置：解释模型（可与翻译后端不同）+ 详略。
//

import SwiftUI

struct ExplainSettingsView: View {
    @AppStorage(AppSettings.Keys.explainBackend) private var backendRaw = ExplainBackend.follow.rawValue
    @AppStorage(AppSettings.Keys.explainDetail) private var detailRaw = ExplainDetail.concise.rawValue
    @AppStorage(AppSettings.Keys.explainOllamaModel) private var ollamaModel = ""
    @AppStorage(AppSettings.Keys.explainOpenAIBaseURL) private var openAIBaseURL = ""
    @AppStorage(AppSettings.Keys.explainOpenAIModel) private var openAIModel = ""
    @AppStorage(AppSettings.Keys.backend) private var translationBackendRaw = TranslationBackend.builtIn.rawValue
    @State private var openAIKey = AppSettings.explainOpenAIKey

    var body: some View {
        Form {
            Section {
                Picker("Explanation model", selection: $backendRaw) {
                    ForEach(ExplainBackend.allCases) { backend in
                        Text(backend.displayName).tag(backend.rawValue)
                    }
                }
                .pickerStyle(.segmented)
                if backendRaw == ExplainBackend.follow.rawValue {
                    if translationBackendRaw == TranslationBackend.builtIn.rawValue {
                        SettingsNote(text: "The built-in model can only translate. Choose Ollama or an OpenAI-compatible API to explain terms.",
                                     symbol: "exclamationmark.triangle.fill", tint: .orange)
                    } else {
                        SettingsNote(text: "Uses the same backend and model as translation.")
                    }
                }
            } header: {
                SettingsSectionHeader(symbol: "book.fill", color: .orange,
                                      title: "Explanation model", subtitle: "Separate from the translation backend")
            }

            if backendRaw == ExplainBackend.ollama.rawValue {
                Section {
                    TextField("Ollama model", text: $ollamaModel, prompt: Text(AppSettings.ollamaModel))
                        .textFieldStyle(.roundedBorder)
                    SettingsNote(text: "Leave empty to use the translation model. Larger instruction models (e.g. qwen2.5:7b) explain better than small ones.")
                } header: {
                    SettingsSectionHeader(symbol: "desktopcomputer", color: .green, title: "Ollama", subtitle: "Local and private")
                }
            } else if backendRaw == ExplainBackend.openai.rawValue {
                Section {
                    TextField("Base URL", text: $openAIBaseURL, prompt: Text(AppSettings.openAIBaseURL))
                        .textFieldStyle(.roundedBorder)
                    SecureField("API Key", text: $openAIKey)
                        .textFieldStyle(.roundedBorder)
                        .onChange(of: openAIKey) { _, value in AppSettings.explainOpenAIKey = value }
                    TextField("Model", text: $openAIModel, prompt: Text(AppSettings.openAIModel))
                        .textFieldStyle(.roundedBorder)
                    SettingsNote(text: "Empty fields reuse the translation API settings. The translation API key is reused only when the base URL is the same.")
                    SettingsNote(text: "Text you explain is sent to this endpoint. Avoid cloud backends for sensitive text.",
                                 symbol: "exclamationmark.shield.fill", tint: .orange)
                } header: {
                    SettingsSectionHeader(symbol: "cloud.fill", color: .indigo, title: "OpenAI-compatible")
                }
            }

            Section {
                Picker("Detail", selection: $detailRaw) {
                    ForEach(ExplainDetail.allCases) { detail in
                        Text(detail.displayName).tag(detail.rawValue)
                    }
                }
                .pickerStyle(.segmented)
                SettingsNote(text: "Concise: definition, meaning in context, one example. Detailed: adds word origin, related terms and more examples.")
            } header: {
                SettingsSectionHeader(symbol: "text.alignleft", color: .blue, title: "Explanation detail")
            }
        }
        .settingsPage("Explain")
    }
}
```
- [ ] **Step 3: 快捷键行**（`ShortcutsSettingsView`）
  - 状态：`@State private var explainShortcut = AppSettings.explainShortcut`、`@State private var explainStatus = TriggerController.shared.explainShortcutStatus`；`Slot` 加 `explain`。
  - Speak 行与其 note 之后加：
```swift
                ShortcutRecorderRow(icon: "book.fill", color: .orange,
                                    title: "Explain selection", shortcut: $explainShortcut,
                                    status: explainStatus) { new in
                    apply(new, to: .explain)
                }
```
  - `apply`：`others` 分支各自加入 `explainShortcut`，并新增 `case .explain: others = [readShortcut, rewriteShortcut, speakShortcut]`；重复提示改为 "Translate, rewrite, explain and read aloud must use different shortcuts. The previous shortcut was kept."；回滚与保存 switch 各加 `.explain` 分支（`AppSettings.explainShortcut`）。
  - `verifyRegistration` 加 `explainStatus = TriggerController.shared.explainShortcutStatus`；"至少一个"判断加 `&& explainShortcut == nil`。
  - `restoreDefaults` 加 `explainShortcut = AppSettings.defaultExplainShortcut`、`AppSettings.explainShortcut = explainShortcut`。
  - 文件头注释改为"读·划词翻译 / 写·输入改写 / 解释 / 朗读"。
- [ ] **Step 4: Mac 上构建 + 全部测试** 通过。
- [ ] **Step 5: 手动验证**（Mac）：Windows Task 8/9 的手动清单在 Mac 上各跑一遍（⌥E 代替 Alt+E）；Keychain 中出现 `com.xnu.typetide / explain-api-key`；侧栏 Explain 页随翻译后端切换给出警告；切到 Explain 页再回来设置值保留。
- [ ] **Step 6: Commit** `git commit -am "feat(macos): explain settings page and shortcut row"`

## Task 14：文档与收尾

**Files:** Modify `AGENTS.md`, `README.md`, `README.zh-CN.md`, `docs/overview/module-intro.md`, `windows/TESTING.md`; Create `docs/requirements/term-explain/summary-term-explain.md`

- [ ] **Step 1: AGENTS.md**：顶部能力列表加 `- **Explain**: select a term → ⌥E / Alt+E, or Explain in the translation popup → streamed explanation in your native language from a separately configured model (Ollama / OpenAI-compatible; built-in TranslateGemma cannot explain).`；macOS `Translation/` 加 `ModelProfile` (+ `ModelProfileResolver`)、`ExplainPrompt`；Windows `Translator.*` 说明加 "task-aware (translate / explain), `ResolveExplainProfile`"；Conventions 加 "Popup is draggable by its header; after a drag it keeps its position for its lifetime."；Windows 测试位置说明 `windows/tests/`（并入 `--selftest`）。
- [ ] **Step 2: README（中英）**：功能列表加"名词解释"与"弹窗可拖动"，说明解释模型独立配置、内置模型不能解释。
- [ ] **Step 3: `docs/overview/module-intro.md`** 表格加一行：`| 解释 | Translation/ModelProfile.swift + ExplainPrompt.swift | src/Translator.cpp（ResolveExplainProfile / ExplainSystemPrompt） |`。
- [ ] **Step 4: `windows/TESTING.md`**：`--selftest` 覆盖项补"explain contracts / explain settings / popup placement"。
- [ ] **Step 5: 全量验证**：Windows `--selftest` 全过、`--selftest-translate` 全过；Mac `xcodebuild test` 全过；两端手动清单全过。
- [ ] **Step 6: 执行总结** `summary-term-explain.md`：选择方案 A、背景、执行中的问题及解决方案（重点）。
- [ ] **Step 7: Commit** `git commit -am "docs: explain feature, draggable popup, tests layout"`

---

## 风险与说明

- **⌥E / Alt+E 冲突**：macOS ⌥E 是重音死键（输入 é），Windows Alt+E 在部分经典菜单应用打开"编辑"菜单。项目现有 ⌥D/⌥R/⌥S 已有同类取舍；用户可在快捷键设置中改键或清除。
- **macOS 无法在本机验证**：Task 3、10–13 的代码在 Windows 上只能编写，必须在 Mac 上跑 `xcodebuild test` 和手动清单后才算完成。
- **Key 防泄露**：解释走不同 base URL 时绝不沿用翻译 Key（contracts 第 7 例守护）。
