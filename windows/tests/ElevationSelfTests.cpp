#include "SelfTests.h"
#include "Elevation.h"
#include "TestSupport.h"
#include <cstdio>
#include <cstring>

using selftest::Check;
using elevation::TargetAccess;

void RunElevationSelfTests() {
    printf("[elevation]\n");

    constexpr DWORD medium = SECURITY_MANDATORY_MEDIUM_RID;
    constexpr DWORD high = SECURITY_MANDATORY_HIGH_RID;
    constexpr DWORD system = SECURITY_MANDATORY_SYSTEM_RID;

    Check(elevation::Classify(medium, high, 0) == TargetAccess::Blocked, "normal app → administrator target is blocked");
    Check(elevation::Classify(medium, medium, 0) == TargetAccess::Allowed, "same integrity level is allowed");
    Check(elevation::Classify(high, medium, 0) == TargetAccess::Allowed, "administrator → normal target is allowed");
    Check(elevation::Classify(high, high, 0) == TargetAccess::Allowed, "administrator → administrator target is allowed");
    Check(elevation::Classify(medium, SECURITY_MANDATORY_LOW_RID, 0) == TargetAccess::Allowed,
          "lower integrity target is allowed");
    Check(elevation::Classify(medium, std::nullopt, ERROR_ACCESS_DENIED) == TargetAccess::BlockedPresumed,
          "unreadable token (access denied) is presumed higher");
    Check(elevation::Classify(system, std::nullopt, ERROR_ACCESS_DENIED) == TargetAccess::Allowed,
          "a SYSTEM process is never blocked by access denied");
    Check(elevation::Classify(medium, std::nullopt, ERROR_INVALID_PARAMETER) == TargetAccess::Allowed,
          "other read failures (process gone) don't block");

    Check(strcmp(elevation::RidName(medium), "medium") == 0 && strcmp(elevation::RidName(high), "high") == 0 &&
              strcmp(elevation::RidName(system), "system") == 0,
          "integrity level names");

    const DWORD self = elevation::SelfIntegrityRid();
    Check(self >= SECURITY_MANDATORY_LOW_RID, "own integrity level is readable", elevation::RidName(self));
    Check(!elevation::SelfIsElevated() || self >= high, "elevated token implies high integrity");

    // 前台进程（可能是任何窗口）：只要求不崩溃、结果自洽
    const elevation::Target fg = elevation::ForegroundTarget();
    Check(fg.access == elevation::Classify(self, fg.rid, fg.error) || fg.pid == 0 || fg.pid == GetCurrentProcessId(),
          "foreground classification is consistent");
}
