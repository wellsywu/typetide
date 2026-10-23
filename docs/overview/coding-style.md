# 编码风格

> 编写时间：2026-10-23

## 内容

- 文件头注释用中文说明职责，Windows 文件注明"对应 macOS 的 XXX"，用来保持两端对齐。
- 设置统一入口：macOS `AppSettings`（`@AppStorage(AppSettings.Keys.*)`）；Windows `Settings::shared()`（JSON，原子保存）。
- 改了行为类设置之后要调用 `applyEnabledState()`，重新装配触发。
- Windows：工作线程不读 `Settings::shared()`，在主线程拍快照后传进去；主线程不能 sleep。
- 枚举两端同名同义：`ShortcutAction`、`TranslationDirection`、`RewriteStyle`、`Language`（序列化用短代码 `en/zh/...`）。
- 弹窗通过回调解耦：`onCopy / onReplace / onRetarget / onRetry / onDismiss(onClosed)`。
- 隐私：本地诊断（`LocalDiagnostics`）只记事件和耗时，不记用户文本。
