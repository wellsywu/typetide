# 方案 A：自动 + 手动尺寸、可配置关闭方式

> 编写时间：2026-10-27
> Plan Type: 已选定（用户回复"选择方案A"）

## 方案描述

### 新增设置（两端同名同义）

| 键 | 取值 | 默认 | 说明 |
|----|------|------|------|
| `popupDismiss` | `clickOutside` / `manual` | `clickOutside` | 关闭方式 |
| `popupMaxWidth` | 360–1200 逻辑像素 | 520 | 弹窗宽度上限（自动与手动都受限） |
| `popupMaxHeight` | 200–1200 逻辑像素 | 440 | 弹窗高度上限（自动与手动都受限） |
| `popupSize` | 宽×高，0 表示自动 | 自动 | 手动拖过后记住的尺寸 |

设置位置：**Behavior / 行为** 页新增"弹窗"一组：关闭方式下拉、最大宽度、最大高度、"恢复自动大小"按钮。

### 尺寸规则

- **自动**（未手动调整过）：宽度同现状（工作区 1/3，下限 360，上限改为 `popupMaxWidth`）；高度随内容增长到 `popupMaxHeight`，之后正文在框内滚动。上一轮的"顶边固定、流式只增不减"保留。
- **手动**：拖左、右、下边及左下/右下角调整（上边是标题栏拖动区，不做缩放）。松开后保存为 `popupSize`，之后所有弹窗用该尺寸，内容在框内滚动；仍受最大宽高与屏幕工作区限制，下限 360×200。设置里"恢复自动大小"清除。

### 关闭规则

- `clickOutside`：同现状——点外部或 Esc 关闭。
- `manual`：点 ✕ 或按 **Esc** 关闭（用户确认 Esc 也要能关）；点外部、失去焦点都不关闭。不装全局点击钩子，Esc 处理与现状相同（Windows 全局键盘钩子，macOS 增加全局 Esc 监视器，因为 nonactivating 面板拿不到键盘焦点）。
- 新的翻译/解释：`manual` 模式下若弹窗还开着，复用它，只换内容，位置和尺寸不变；`clickOutside` 模式同现状（关掉重建、贴近新选区）。

### 实现要点

- **Windows**
  - 缩放用自绘方式，与现有标题栏拖动一致：边缘命中检测 + `WM_SETCURSOR` 显示缩放光标 + `SetCapture`，越界时由全局钩子转发鼠标事件。不用系统 `WS_THICKFRAME` 缩放循环，因为它会激活窗口、抢走焦点。
  - 尺寸夹取写成纯函数（`popupplacement::ClampSize`）并加自检。
  - `show()` 在 manual 模式下复用现有窗口。旧请求的增量已由 `currentReq_` 过滤，无需额外取消。
  - 设置只在主线程读写。
- **macOS**
  - `NSPanel` 增加 `.resizable`，边缘可拖。用 `contentMinSize` / `contentMaxSize` 承载上下限。
  - 自动模式下 `NSHostingView.sizingOptions` 跟随内容；手动模式下关闭跟随，使用记住的尺寸。监听 `windowDidEndLiveResize` 保存 `popupSize`。
  - SwiftUI 弹窗宽度从固定 `popupWidth` 改为可伸缩，正文限高改为读取设置。
  - `show()` 在 manual 模式下复用 panel，换 model；需确认 `TriggerController` 旧流不会写入新 model。
- **共用**：设置键与默认值写进两端；README / AGENTS.md 更新。

## 优点
- 默认行为不变，老用户无感；
- 自动尺寸与手动尺寸互不打架（手动后以手动为准，可一键恢复）；
- 常驻模式下 Esc 仍能关闭弹窗；只在弹窗打开期间拦截 Esc，关闭后不影响其他程序。

## 缺点
- Windows 自绘缩放需要处理越界拖动、DPI 变化，代码量中等；
- macOS 无法在本机编译验证，需要你在 Mac 上跑 `xcodebuild test`。

## 实现步骤
1. Windows：设置项与读写、`ClampSize` 纯函数 + 自检；
2. Windows：边缘缩放、尺寸保存、manual 模式复用与不装钩子 + 自检；
3. Windows：Behavior 页"弹窗"组；
4. macOS：设置项、`PopupController` 可缩放与复用、`TranslationPopupView` 伸缩、Behavior 设置 + 单元测试；
5. 文档与执行总结。

## 预估工作量
1 天左右（Windows 约 60%，macOS 约 40%）。
