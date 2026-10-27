# macOS interface localization delivery & Windows crash fix

> 编写时间：2026-10-27

## 选择方案

`plan-b-macos.md`：可观察的 `L10n`（主线程 UI 文案）+ `L10n.backgroundText`（后台错误文案，直接读 UserDefaults），`uiLanguage` 与翻译语言对相互独立，提示词和服务商取值不变。

## 完成内容

- 设置、菜单栏、弹窗、状态和错误文案已经用 `L10n.text` / `L10n.backgroundText` 覆盖（35 个文件）。静态扫描后剩下的只有品牌名、提示词、日志和诊断 schema，这些按设计保持英文。
- 本次补上最后一处：`OllamaProvider` 的 HTTP 错误兜底文案。
- 静态检查后台线程的调用：后台代码（`nonisolated` 的下载/安装和 `LocalizedError`）用的都是 `backgroundText`；`L10n.text` 只在 `@MainActor` 上下文中调用，没有发现在主线程以外访问主线程状态的问题。

## 问题及解决方案（重点）

**现象**：Windows 版运行时闪退。转储 `crash-20261027-142808/142831.dmp`：`c0000005`，崩溃地址 `TypeTide.exe+0x1917`，读取地址 0x10。

**是否和 macOS 多语言有关**：无关。Swift 代码不会编进 Windows 的 exe，闪退的是 14:27 构建的 Windows 版。

**根因**：`windows/build` 中缓存的 `/showIncludes` 前缀是乱码（`娉ㄦ剰: 鍖呭惈鏂囦欢:`，即 UTF-8 输出被当成 GBK 读取后的结果），和 cl 实际输出的 `注意: 包含文件:` 不一致，所以 Ninja 对所有 .obj 都记录了 `#deps 0`。14:14 修改了 `Settings.h` / `PopupWindow.h`（弹窗尺寸设置）之后，`App.cpp.obj` 和 `SelectionMonitor.cpp.obj` 仍然是 14:08 的旧对象。exe 里混着新旧两种类布局，所以闪退。14:27 那次构建没有经过 `build-dev.ps1`，脚本的前缀检测没有运行。

**解决**：运行 `windows\scripts\build-dev.ps1`。脚本检测到前缀不一致，从头重新配置并全量重建（36/36），`--selftest` 全部通过。验证结果：`App.cpp.obj` 记录到 18 个头文件依赖；touch `Settings.h` 后有 16 个 .obj 被正确重编。重建后的应用启动后持续运行，没有产生新的崩溃转储。

**教训**：Windows 端只能通过 `build-dev.ps1` 构建，不要直接运行 `cmake --build` / `ninja`。

## 未验证

- 当前 Windows 环境没有 Xcode/Swift 工具链。macOS 的签名构建和 XCTest（`interface-localization-tests.swift`）需要在 Mac 上执行：`cd macos && xcodebuild -scheme TypeTide -configuration Debug build test`。
- Windows 端只做了启动冒烟测试和完整的自测，没有手动走一遍划词翻译。
