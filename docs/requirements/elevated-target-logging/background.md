# 管理员权限目标程序与运行日志：需求背景

> 编写时间：2026-11-03

## 需求

1. 在以管理员身份运行的程序里使用 TypeTide 时，取词、替换会失败，用了一段时间后 TypeTide 会自己退出。如果原因是权限，要给出明确提示，并提供提权的办法。
2. 增加运行日志，记录错误和关键运行信息。日志写到 exe 所在目录的 `log\` 下，目录不存在就自动创建；文件名用第一条记录的时间，精确到秒。

## 现场证据（2026-11-03）

| 来源 | 内容 |
|------|------|
| 事件查看器 Application Error 1000 | 09:32:39 `TypeTide.exe` 0.1.16.0 崩溃，异常码 `0xc0000374`（STATUS_HEAP_CORRUPTION，堆损坏），模块 ntdll |
| WER ReportArchive | 只留下 `Report.wer`，没有 dump；加载的模块包括 uiautomationcore、sapi、sapi_onecore、winhttp |
| `%APPDATA%\TypeTide\crashes` | 没有这次崩溃的 dump。堆损坏走 fail-fast 路径，不会进入 `SetUnhandledExceptionFilter`，所以 `CrashDump.cpp` 抓不到 |
| `diagnostics.json` | 09:30:58–09:32:39 共 13 次 `selectionCapture: failure`。最后一次失败的时间 **1793669559291 = 09:32:39**，和崩溃时间一致。有几组失败几乎同时发生（16ms 内 2 次，19ms 内 3 次） |

## 分析

### 1. 为什么在管理员程序里会失败（已确认的机制）

Windows 的 UIPI 会阻止普通权限进程操作管理员进程，具体表现为：

- `SendInput` 合成的 Ctrl+C / Ctrl+V 被丢弃，返回值和 `GetLastError` 都不会报错（MSDN 有说明）。所以剪贴板兜底每次都空等 400ms，然后判定失败。
- UIA 读不到高完整性进程的 TextPattern，结果是 `selectionCapture` 失败。
- 低级键盘钩子看不到发往管理员窗口的按键（Esc 已经改成用 `RegisterHotKey` 规避）。

代码目前不区分"没选中文字"和"被权限挡住"，统一提示"未选中文字"，用户无从知道原因。

### 2. 为什么会退出（根因还没确认）

- 退出的直接原因是**进程内堆损坏**，并不是"权限不足导致系统关闭了应用"。权限问题只是诱因：它让失败路径被频繁、并发地触发。
- "多次失败几乎同时完成"说明多个剪贴板兜底线程是同时启动的。对此的推测（**未验证**）是：主线程在对管理员窗口调用 UIA 时被阻塞，期间 WM_HOTKEY 在队列里堆积，解除阻塞后连续派发，一次性起了好几个线程。同时还有朗读（SAPI）和弹窗复用（`popupDismiss=manual`）在交叉进行。
- 代码审读中发现的可疑点（**未确认**）：`showErrorPopup` 会把 `popup.onXxx` 回调置空。如果这时恰好在某个回调内部执行（比如点按钮时触发了错误弹窗），正在运行的 `std::function` 会被析构，可能破坏堆。
- 没有 dump，就无法定位是哪段代码写坏了堆。**第一步必须先补齐证据采集**（日志 + 完整 dump），不能凭猜测改代码。

### 3. 附带发现的问题

- 单实例互斥量：最初推测，如果先启动的是管理员实例，普通权限实例的 `CreateMutexW` 会返回 `ERROR_ACCESS_DENIED`，导致同时跑起两个实例。**实测结果（2026-11-03）**：本机拿到的是 `ERROR_ALREADY_EXISTS`，所以不会出现两个实例。真正的问题在另一处：普通实例随后用 `PostMessage` 让已有实例"打开设置"，这条消息被 UIPI 静默丢弃，表现为"再次启动没有反应"。现在的做法是：`ERROR_ACCESS_DENIED` 保留为防御分支；管理员实例用 `ChangeWindowMessageFilterEx` 放行这条消息。
- 现有 `util::Log` 只在设置了 `TYPETIDE_DEBUG` 时才写 `%APPDATA%\TypeTide\debug.log`，平时没有任何日志。

### 4. 日志目录的限制

如果安装器选了"为所有用户安装"（`{autopf}` = Program Files），普通权限进程无法写 exe 所在目录。所以需要一个回退目录：`%LOCALAPPDATA%\TypeTide\log`，并在日志第一行写明实际使用的路径。默认的按用户安装（`%LOCALAPPDATA%\Programs\TypeTide`）和开发构建（`windows\build`）都可以写。

## 不采用的路线

- **manifest 设置 `uiAccess=true`**：可以不提权就绕过 UIPI，但 exe 必须有受信任的签名，并且安装在 Program Files 这类安全位置。当前安装器是 `PrivilegesRequired=lowest`，开发构建也不满足条件，近期没法落地。
- **直接 `requireAdministrator`**：每次启动都弹 UAC，而 HKCU Run 开机自启会直接跳过需要提权的程序。
