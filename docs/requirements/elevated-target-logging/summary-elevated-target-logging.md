# 执行总结：管理员权限目标程序与运行日志

> 编写时间：2026-11-03

## 选择的方案

**方案 A**（`plan-a-detect-prompt-restart.md`）：权限检测与提示、按需提权重启、文件日志、崩溃证据采集。背景和现场证据见 `background.md`。

## 完成内容

| 部分 | 改动 |
|------|------|
| 日志 | 新增 `src/Logger.*`：写到 `<exe 目录>\log\typetide-YYYYMMDD-HHMMSS.log`，以第一条记录的时间命名；写不进时退回 `%LOCALAPPDATA%\TypeTide\log`；单文件 5MB 滚动，保留 20 个；`TYPETIDE_LOG_DIR` 可覆盖目录。`util::Log` 改为 DEBUG 级别（需要 `TYPETIDE_DEBUG`），原来的 `debug.log` 取消 |
| 日志内容 | 启动（版本、路径、系统版本、是否提权、完整性级别、日志路径）、单实例结果、快捷键注册失败、钩子安装失败、每次取词（方式、长度、前台程序）、剪贴板兜底失败、SendInput 未全部发送、替换结果、翻译和改写失败（错误截断到 200 字）、朗读失败、提权重启、退出。不记录任何选中文字、译文或密钥 |
| 崩溃 | `CrashDump`：未处理异常先写一行 FATAL 日志（不加锁、不分配堆），再写 dump。新增 VEH，遇到 `0xC0000374` / `0xC0000409` 时尽力写日志和 dump。新增 `scripts/enable-crash-dumps.ps1`，用于开启 WER 完整 dump。`TESTING.md` 补充了 PageHeap 和 WinDbg 的排查步骤 |
| 权限 | 新增 `src/Elevation.*`：比较前台进程和自身的完整性级别。读、改写、解释、朗读四个入口在调用 UIA 之前先检查；遇到管理员目标时直接弹出专门提示，**不再空等 400ms 的剪贴板兜底**。弹窗按钮"以管理员身份重启"在工作线程里调用 `ShellExecuteEx runas`；托盘菜单有同名项，已提权时托盘提示显示"（管理员）" |
| 单实例 | 新实例带 `--elevated-restart` 参数时，最多等 15 秒接手旧实例的互斥量；`ERROR_ACCESS_DENIED` 视为已在运行；管理员主窗口放行托盘回调、`TaskbarCreated` 和"打开设置"消息 |
| 弹窗 | `PopupWindow::setRetryLabel`：错误态主按钮的文字可以自定义，宽度随文字变化；点击时先拷贝回调再调用 |
| 测试 | `tests/LoggerSelfTests.cpp`（14 项）、`tests/ElevationSelfTests.cpp`（12 项）。`--selftest` 全部通过，无编译警告 |
| 文档 | AGENTS.md（模块列表和注意事项）、README 中英文排障、TESTING.md（手动用例和崩溃排查） |

## 问题及解决方案（重点）

1. **崩溃根因拿不到 dump**
   - 问题：今天 09:32 的崩溃是堆损坏 `0xc0000374`，走 fail-fast 路径，原有的 `SetUnhandledExceptionFilter` 抓不到，WER 也只留下了 `Report.wer`。
   - 解决：本次不盲改，先补齐证据采集——FATAL 日志行、VEH、WER LocalDumps 脚本、PageHeap 步骤。根因修复等拿到 dump 后单独处理。

2. **"拒绝访问导致双实例"的假设与实测不符**
   - 问题：分析阶段推测普通权限进程打开管理员实例的互斥量会得到 `ERROR_ACCESS_DENIED`。实测（普通权限的新构建 vs 已提权的 PID 100064）拿到的是 `ERROR_ALREADY_EXISTS`。
   - 解决：保留对 `ERROR_ACCESS_DENIED` 的防御处理。实际的问题是"打开设置"消息被 UIPI 丢弃，通过 `ChangeWindowMessageFilterEx` 放行解决。`background.md` 已更正。

3. **能否读到管理员进程的令牌**
   - 问题：不确定普通权限进程能不能读管理员进程的令牌，所以设计了"读不到就按更高权限处理"的兜底。
   - 解决：实测 `OpenProcess(QUERY_LIMITED)` + `OpenProcessToken(TOKEN_QUERY)` 能读到 `TokenIsElevated=1`。正常情况下会判为确定的"管理员程序"，兜底只在真正读不到时才生效。

4. **构建时 exe 被占用**
   - 问题：`build\TypeTide.exe` 正被一个**以管理员身份运行**的实例占用，普通权限的 Claude 无法结束它，链接时报 LNK1104。
   - 解决：先用 `build-dev.ps1 -BuildDir <scratch>` 在临时目录完成构建、自检和启动验证。`windows\build` 需要用户退出该实例后再构建。

5. **Bash heredoc 吞掉反斜杠**
   - 问题：在 heredoc 里写的 Python 补丁中，`\\` 被处理成了 `\`，`\t`、`\b` 变成了控制字符，导致 `main.cpp` 的互斥量名和几处文档路径出错。
   - 解决：含反斜杠的补丁改为先写成 `.py` 文件再执行；修正所有受影响的位置，并扫描 diff，确认没有残留控制字符。

## 需要人工验证（涉及 UAC，无法自动化）

见 `windows/TESTING.md` 的 "Administrator target" 和 "Run log" 两条：在管理员记事本里使用四个快捷键看提示；测试"以管理员身份重启"、在 UAC 中取消、管理员实例运行时再次启动、重启 Explorer 后的托盘图标、日志文件名和内容。

## 后续

- 用 `enable-crash-dumps.ps1` 或 PageHeap 复现并拿到堆损坏的 dump，定位根因后单独修复（建议另开 Bug 议题）。
- macOS 侧暂不涉及：沙盒外的辅助功能权限没有 UIPI 这类限制。
