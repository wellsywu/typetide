# 朗读功能 — 执行总结

> 编写时间：2026-10-23

## 选择与背景

- 方案：**Plan A 系统 TTS**，接口按 **Plan B 可切换 Provider** 设计（见 `tech-design.md` §0）。
- 背景：TypeTide 已有"读 / 写"两条链路，这次补上"听"——听外语发音、听译文；朗读要完全离线、不加依赖、文本不离开本机。
- 已确认的决策：默认快捷键 Alt+S / ⌥S；Windows 测试沿用 `SelfTest.cpp`；本期包含"翻译完成后自动朗读"（默认关闭）；不建 Plane 议题。

## 交付内容

| 能力 | macOS | Windows |
|------|-------|---------|
| 弹窗 Listen / Stop（译文完整后才出现） | ✅ | ✅ |
| 朗读快捷键（再按一次停止） | ⌥S | Alt+S |
| 翻译完成后自动朗读 | ✅ | ✅ |
| 语速、母语 / 外语音色、试听 | Behavior 页 | Behavior 页 |
| 没有音色时给出安装提示 | ✅ | ✅ |
| 诊断事件 `speech`（不含文本） | ✅ | ✅ |
| 引擎 | AVSpeechSynthesizer | SAPI 5（Desktop + OneCore 音色） |

共享用例：`contracts/translation-contracts.json` 新增 `speechLocales`、`voiceSelection`，两端测试读同一份文件。

## 验证结果

- **Windows**：MSVC /W4 全量重编译，0 警告；`--selftest` 全部通过（新增 speech、settings 往返和清洗、三键查重、两组 speech 共享用例）；`--selftest-speech` 在本机实际朗读了英文和中文示例句，都播放完成，枚举到 OneCore 中文音色，首音延迟约 110–140 ms。
- **macOS**：**这台机器没法编译和测试**。代码已经逐段人工复查（复查时还修了一处 `@ViewBuilder` 放错位置的问题），需要在 Mac 上跑 `xcodebuild build` 和 `xcodebuild test` 确认。
- **还没手动验证**：Windows 的弹窗按钮、设置页、Alt+S 实际操作，以及 `scripts/test-e2e*.ps1`。原因是本机正在运行的 TypeTide 占用了单实例锁和 `build\TypeTide.exe`。

## 问题及解决方案（重点）

| # | 问题 | 解决 |
|---|------|------|
| 1 | 本机正在运行的 `windows\build\TypeTide.exe` 被锁，链接失败（LNK1104） | 没有结束用户的进程，改在 scratchpad 里单独建构建目录 |
| 2 | 被打断（purge）的 SAPI 流不一定会发 END 事件，状态可能一直停在"正在朗读" | 打断由 Service 自己记成 cancelled；Provider 维护"流编号 → 请求 id"的映射，旧流的事件一律丢弃 |
| 3 | SAPI 的 `START_INPUT_STREAM` 在出声前就触发，首音延迟恒为 0 | 两端都改成以第一个词边界事件作为首音时间 |
| 4 | 选中的文字可能被当成 SAPI XML/SSML 解析（标签注入） | `Speak` 一律加 `SPF_IS_NOT_XML` |
| 5 | `sphelper.h` 依赖 ATL，和零依赖的约定冲突 | 自己实现 `SPEVENT` 的清理（CoTaskMemFree / Release） |
| 6 | macOS 工程默认 MainActor 隔离，AVSpeechSynthesizer 的委托回调线程不确定 | 委托方法标为 `nonisolated`，只把 Sendable 的值（ObjectIdentifier + 回调枚举）转回主线程处理 |
| 7 | 用 `shortName` 拼提示时，孟加拉语会显示成 "No বাংলা voice"（英文界面里夹着本地文字） | 两端改用英文名（`promptName`） |
| 8 | Windows 设置页的快捷键处理会从 2 份重复代码变成 3 份 | 改成表驱动的 `ShortcutRow` 和 `handleShortcutRow`，查重统一用 `Settings::hasDuplicateShortcuts()` |
| 9 | Bash heredoc 里放大段补丁时被截断 | 补丁脚本写成 scratchpad 里的文件再执行 |

## 试用反馈：Alt+S 提示 "Couldn't read selected text"（2026-10-23）

- 本地诊断：13:14 的 4 次 Alt+S 都成功（`uia` → `speech success`）；13:15 的两次是 `selectionCapture failure`。另外 Alt+D 早先也有过同样的失败，重试后成功。所以这是**取词环节原有的问题，不是朗读引入的**，朗读和 Alt+D 走的是同一条取词路径。
- 失败条件：UIA 读不到选区，**并且**模拟 Ctrl+C 后约 400 ms 内剪贴板没有变化。常见原因：没有真正选中文字；目标程序以管理员身份运行（UIPI 会拦截）；终端、Vim、远程桌面等环境里 Ctrl+C 不是"复制"；应用复制太慢。
- 已补文档：`windows/README.md` Known limitations、两份 README 的 Troubleshooting。
- **实测定位（UIA 探测 + 诊断）**：用户读的是 Windows Terminal 里的 Claude Code 命令行。Claude Code 开启了终端鼠标模式，普通拖动的高亮是它自己画的，终端本身没有选区，所以 UIA 读到的选区长度为 0、Ctrl+C 也复制不出来；按住 Shift 拖动时是终端原生选区，剪贴板兜底成功（13:31:08）。Codex 命令行不接管鼠标，因此能读到。另外，Windows Terminal 复制后会清掉选区，所以对同一段文字再按 Alt+S 会失败。
- **已处理（用户选择"只给提示"）**：前台是 Windows Terminal 或控制台时，朗读取词失败会提示"按住 Shift 拖动"，诊断记为 `errorCategory=terminal`（`App.cpp` 的 `foregroundIsTerminal`）。改为发 Ctrl+Shift+C 避免误发中断、朗读剪贴板这两项暂不做。

## 遗留 / 后续

- 老用户升级后会默认注册 Alt+S / ⌥S；如果组合键已被其他应用占用，会弹出现有的"快捷键不可用"提示，可以在设置里清空或换一个。
- 二期：边译边读（按句入队，`SpeechRequest`/事件接口已预留）、逐词高亮（`wordRange` 事件已经打通）、Plan B 云端 Provider。
- **macOS 还没编译验证**（用户决定暂缓）。上线 macOS 前必须先跑 `xcodebuild build` 和 `test`。

### 优化清单（2026-10-23 评估，用户决定暂不处理）

| # | 类别 | 内容 |
|---|------|------|
| 1 | 问题 | Windows 上 Alt+D / Alt+R 取词失败时没有任何提示（macOS 有），应沿用朗读的终端提示 |
| 2 | 问题 | macOS：正在朗读时换一个已卸载的音色再朗读会报错，但旧的声音继续播放，状态对不上（报错前应先 stop） |
| 3 | 风险 | 终端里选区为空时补发的 Ctrl+C 会成为中断键；可以在终端里改发 Ctrl+Shift+C |
| 4 | 体验 | 弹窗里增加"听原文"（学外语发音的场景） |
| 5 | 体验 | 快捷键朗读没有任何反馈：托盘显示朗读中的状态，或者按 Esc 停止 |
| 6 | 体验 | 语言检测失败时退回系统默认音色，应改为按字符类型退回母语或外语的音色 |
| 7 | 体验 | macOS 语速是线性换算，2× 可能远快于实际 2 倍，需要试听后校准 |
| 8 | 代码 | `App.cpp` 里三段取词代码（读 / 改写 / 朗读）重复，可以合并 |
| 9 | 性能 | 首次朗读在 UI 线程上创建 SpVoice 并枚举音色，可以在启动空闲时预热 |
| 10 | 待实测 | Windows Terminal 原生选区通过 UIA 也读到长度 0，需要专门探测；如果能读到，就不必依赖 Ctrl+C |
| 11 | 待实测 | macOS 终端（Terminal.app、iTerm2）的鼠标模式提示 |
