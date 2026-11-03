# 方案 A：权限检测提示 + 按需提权重启 + 文件日志 + 崩溃证据采集

> 编写时间：2026-11-03
> Plan Type: 推荐

## 方案描述

分三部分，按顺序交付。第一部分先做，用来拿到堆损坏的根因证据。

### 1. 日志（新增 `src/Logger.*`）

- 路径：`<exe 目录>\log\`，不存在就创建。写不进去时回退到 `%LOCALAPPDATA%\TypeTide\log\`。
- 文件名：`typetide-YYYYMMDD-HHMMSS.log`，时间取**第一条记录**的本地时间，精确到秒。每次启动一个文件；单个文件超过 5MB 时新开一个，命名规则相同。
- 保留最近 20 个文件，启动时清理更早的。
- 级别：INFO / WARN / ERROR 始终写入。DEBUG 只在设置了 `TYPETIDE_DEBUG` 时写入。现有 20 处 `util::Log` 都改为 DEBUG 级别输出到这个日志文件，原来的 `debug.log` 取消。
- 格式：`2026-11-03 09:32:39.291 [tid] LEVEL module: message`。用 `CreateFile` 持有句柄，每行 `WriteFile` 写入，加 mutex 保证线程安全，不经过 CRT 缓冲，这样崩溃前的最后几行不会丢。
- 记录内容：启动（版本、exe 路径、系统版本、自身是否已提权和完整性级别、日志路径）；快捷键注册结果；每次取词的结果，包括方式（uia / clipboard）、耗时、失败原因、前台进程名、前台进程是否提权；替换结果；provider 错误（HTTP 状态和错误类别）；朗读错误；钩子安装和移除；单实例冲突；提权重启；正常退出。
- **隐私**：不记录选中的文字、译文或 API Key，只记录字符数（与 AGENTS.md 的"不收集用户文本"一致）。
- 崩溃：`unhandledFilter` 在写 minidump 之前，先往日志写一行 `FATAL code=... at module+offset`，这条路径不做堆分配。另外注册一个 VEH，遇到 `0xC0000374` / `0xC0000409` 时尽力写一行。

### 2. 崩溃证据（开发和排查用）

- 新增 `windows/scripts/enable-crash-dumps.ps1`：需要管理员，一次性把 `HKLM\...\Windows Error Reporting\LocalDumps\TypeTide.exe` 设为 `DumpType=2`（完整 dump），dump 写到 `%LOCALAPPDATA%\CrashDumps`。堆损坏这类 fail-fast 崩溃也能留下 dump。
- `windows/TESTING.md` 补充复现步骤：用 PageHeap（`gflags /p /enable TypeTide.exe /full`）让越界写在发生的那一刻就崩溃，直接定位到写坏堆的代码。
- 拿到 dump 并确认根因后，再单独修复（另开 Bug 议题），不和本方案混在一起。

### 3. 管理员目标的检测、提示和提权重启

- 新增 `src/Elevation.*`：
  - `SelfIsElevated()`：读自身的 `TokenElevation`。
  - `ForegroundElevation()`：前台窗口 → pid → `OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION)` → `OpenProcessToken`。读到 `TokenElevation` 就直接用；`OpenProcessToken` 返回 ACCESS_DENIED 且自身未提权时，判定为"可能是更高权限"。按 pid 缓存，调用很快，不会阻塞主线程。
- 取词和替换的入口（`handleRead` / `handleRewrite` / `handleExplain` / `handleSpeak`）：如果前台进程已提权而自身没有，**跳过 UIA 和剪贴板兜底**（结果注定失败，而且可能卡住主线程），直接显示专门的提示："目标程序以管理员身份运行，Windows 不允许普通权限程序读取或输入文字。"弹窗上有一个按钮"以管理员身份重启 TypeTide"。
- 自动触发（选中图标、自动翻译）遇到管理员目标时**不弹窗**，只写日志。
- 托盘菜单：未提权时显示"以管理员身份重启"。已提权时，托盘提示文字加上"（管理员）"。
- 重启流程：`ShellExecuteExW(verb="runas", 自身 exe, "--elevated-restart")`。成功后当前实例正常退出；用户在 UAC 里点了取消，就保留当前实例并写日志。新实例看到 `--elevated-restart` 参数时，最多等 10 秒拿到单实例互斥量。
- 单实例修复：`CreateMutexW` 返回 `ERROR_ACCESS_DENIED` 时，同样视为"已有（管理员）实例在运行"，写日志后退出。
- 中英文案都走 `i18n::Text`。

## 优点

- 第一部分就能拿到堆损坏的根因证据，避免盲改。
- 提权由用户主动选择，默认仍以普通权限运行，安全面不扩大。
- 跳过注定失败的兜底，减少会引发崩溃的并发失败路径。
- 改动集中在新增模块和几个入口，和 macOS 侧没有冲突。

## 缺点

- 提权后的实例是临时的，下次开机仍以普通权限启动（要常驻管理员见方案 B）。
- "可能是更高权限"的判断在极少数受保护进程上会误报，所以文案写成"可能"。
- 堆损坏本身要等拿到 dump 后的下一步才能修好，本方案只负责定位，并减少诱发它的路径。

## 实现步骤

1. `Logger.*` + 把 `util::Log` 接入 + 加启动和退出日志 + 自检（文件名格式、回退目录、轮转、保留清理），放在 `tests/LoggerSelfTests.cpp`。
2. 在 `CrashDump` 里加 FATAL 日志行和 VEH；新增 `enable-crash-dumps.ps1`，更新 TESTING.md。
3. 在取词、替换、朗读、provider、钩子、快捷键这些关键点补日志。
4. `Elevation.*` + 自检（判定逻辑用可注入的 token 查询结果来测）。
5. 入口处的检测、专用提示弹窗和按钮；托盘菜单项；`runas` 重启和互斥量交接；修复 `ERROR_ACCESS_DENIED`。
6. `build-dev.ps1` 构建并跑自检。手动验证：用管理员记事本测试取词、替换、提示、重启，以及 UAC 取消的情况；普通程序的行为保持不变；日志的文件名和内容正确。
7. 更新 AGENTS.md（Windows 模块列表）、README 的 FAQ，写执行总结。

## 预估工作量

约 1.5～2 天。日志和崩溃证据约 0.5 天，权限检测、提示和重启约 1 天，验证和文档约 0.5 天。
