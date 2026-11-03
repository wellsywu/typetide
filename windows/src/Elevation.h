//
//  Elevation.h — 权限（完整性级别）判断与以管理员身份重启。
//  UIPI：普通权限进程向更高完整性级别的窗口（"以管理员身份运行"的程序）合成按键会被静默丢弃，
//  UIA 也读不到它的文字。取词 / 替换前先判断，给出明确提示，而不是空等后报"未选中文字"。
//
#pragma once
#include <windows.h>
#include <optional>
#include <string>

namespace elevation {

enum class TargetAccess {
    Allowed,          // 同级或更低：正常取词 / 替换
    Blocked,          // 读到目标完整性级别，确实高于自身
    BlockedPresumed,  // 读不到目标令牌（拒绝访问），按"更高权限"处理
};

/// 纯判定：targetRid 为空表示读不到目标令牌，openError 为失败的错误码
TargetAccess Classify(DWORD selfRid, std::optional<DWORD> targetRid, DWORD openError);
/// 完整性级别名：low / medium / high / system / ...
const char* RidName(DWORD rid);

/// 自身完整性级别 RID（SECURITY_MANDATORY_*_RID）；读不到返回 MEDIUM
DWORD SelfIntegrityRid();
/// 自身是否已提权（TokenElevation）
bool SelfIsElevated();

struct Target {
    DWORD pid = 0;
    std::wstring exe;                // 进程文件名（无路径）；读不到为空
    std::optional<DWORD> rid;        // 目标完整性级别
    DWORD error = 0;                 // 读目标令牌失败的错误码
    TargetAccess access = TargetAccess::Allowed;
};
/// 前台窗口所属进程（只做几个快速的系统调用，可在主线程调用）
Target ForegroundTarget();

/// 以管理员身份启动自身（ShellExecuteEx "runas"）。会阻塞到 UAC 结束 —— 只能在工作线程调用。
/// 返回 0 = 已启动；ERROR_CANCELLED = 用户在 UAC 中取消；其他为 Win32 错误码。
DWORD LaunchSelfElevated(const std::wstring& args);

/// 新实例接手的命令行参数
constexpr wchar_t kRestartArg[] = L"--elevated-restart";

} // namespace elevation
