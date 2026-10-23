# 名词解释 + 弹窗拖动 执行总结

> 编写时间：2026-10-23

## 选择与背景

- 需求：在翻译/改写/朗读之外新增"名词解释"，解释模型与翻译模型分开配置；附带让弹窗可拖动。背景见 `background.md`。
- 用户选择：**方案 A**（任务化请求 + 模型配置档）。触发 = 独立快捷键（⌥E / Alt+E）+ 翻译弹窗 Explain 按钮；解释后端 = 跟随翻译 / Ollama / OpenAI 兼容；详略可配；双平台同步。
- 执行方式：两个子 agent 并行（Windows / macOS），同一分支 `feature/term-explain`，各自只提交自己的目录；共享的 contracts 先由主会话提交，文档最后统一更新。

## 结果

| 平台 | 状态 | 验证 |
|------|------|------|
| Windows | 任务 1、2、5–9 完成 | 干净构建 /W4 零警告；`--selftest` 全过（新增 `[popup placement]` 5、`[explain contracts]` 37、`[explain settings]` 8 项） |
| macOS | 任务 3、10–13 完成 | **未编译**（本机为 Windows）；已逐个核对符号与 `switch` 穷尽性，需在 Mac 上跑 `xcodebuild test` |
| 文档 | AGENTS.md、README（中英）、module-intro、windows/TESTING.md 已更新 | — |

## 问题及解决方案（重点）

1. **计划中的 Windows 弹窗回调会自毁（use-after-free）**
   切换按钮的回调内部会重设 `onExplain` / `onShowTranslation`，直接调用成员 `std::function` 会在执行中析构自身，"回到译文"闭包随后还要读捕获变量。
   → 先拷贝回调到局部变量再调用（计划自审阶段发现并修正）。

2. **解释可能把翻译 API Key 发给别的服务商**
   "空字段沿用翻译设置"若无条件沿用 Key，解释改用 DeepSeek 时会把 OpenAI Key 发过去。
   → 翻译 Key 仅在 base URL 规范化后（去空白、去尾 `/`、小写）相同时沿用；contracts 中专门用例守护，两端同测。

3. **macOS 测试替身被解释设置挡住**
   计划里 `explain()` 先解析解释设置再看 `providerOverride`，默认设置（内置 + 跟随）下测试必然失败。
   → 新增 `explainProvider()`，DEBUG 下测试替身优先。

4. **macOS 每次翻译都读 Keychain**
   `BackendSettings.current` 无条件读 Key，内置/Ollama 用户重签名后可能弹钥匙串授权。
   → 只在确实需要 Key 的后端组合下读取（`current(includingOpenAIKey:)`、`currentExplain()`）；解析器纯函数不变，contracts 照常覆盖。

5. **Windows 弹窗按钮行在窄屏放不下**
   Explain + Listen + Copy + Replace 约需 364 逻辑像素，最窄弹窗内宽仅 328（1366@125%、1920@200% 会出现），按钮画出左边界。
   → `layoutAndResize()` 把宽度下限提升到按钮行宽度。

6. **解释失败后无法回到译文（两端不一致）**
   Windows 只在解释成功时显示 Translation 按钮，跟随内置模型报错时只能关窗重来；macOS 子 agent 已在错误态保留该按钮。
   → Windows 错误态也在 Retry 左侧显示 Translation，与 macOS 一致。

7. **构建产物被占用**
   本机正在运行的 TypeTide.exe 锁住 `windows/build/TypeTide.exe`（LNK1104），未擅自结束进程。
   → 改在仓库外临时目录构建并跑自检；`windows/build` 需关闭运行中的 TypeTide 后重新构建。

8. **shell heredoc 吞反斜杠**
   bash heredoc 把 `\\` 折叠成 `\`，测试数据路径变成 `L"\selftest-explain"`（C4129 警告，且在 `%APPDATA%` 下写出错误目录）。
   → 修正源码、删除误建目录，后续编辑改用 Edit 工具 / 脚本文件，并全量复查反斜杠。

9. **Explain 设置页提示文字溢出**
   内置模型警告约 90 字符挤在单行 18px 中。
   → 提示改两行高，下方控件整体下移 12px。

## 偏离计划的其他调整

- macOS 额外在菜单栏、状态菜单、通用页"使用方式"、首启摘要中列出解释快捷键；OpenAI/跟随云端时加隐私提示。
- macOS 新增测试 `testExplainAndTranslationDoNotShareCacheEntries`。
- macOS 解释配置失败时记录 `configuration` 诊断事件，与 Windows 一致。

## 待办（需人工）

1. Mac：`cd macos && xcodebuild -project TypeTide.xcodeproj -scheme TypeTide -configuration Debug -destination 'platform=macOS' CODE_SIGNING_ALLOWED=NO CODE_SIGN_IDENTITY= test`。优先看：`ModelProfile.swift` 中 `static var current` 与 `current(includingOpenAIKey:)` 同名、`TriggerController.swift` 中 `@MainActor` 闭包、`ExplainTests.swift` 闭包捕获可变变量。
2. 两端手动验证：拖动（移动、流式不跳回、出屏夹回、按钮/Esc/点外关闭）；解释（⌥E/Alt+E、Explain ⇄ Translation、内置+跟随报错、无选区提示、设置页与凭据、快捷键重复拒绝）。清单见 `implementation-plan.md` 各任务。
3. Windows：关闭运行中的 TypeTide 后重建 `windows/build`，并用真实后端跑 `--selftest-translate` 回归。
