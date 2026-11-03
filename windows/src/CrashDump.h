//
//  CrashDump.h — 未处理异常时写 minidump 到 %APPDATA%\TypeTide\crashes\。
//
#pragma once

namespace crashdump {

/// 安装未处理异常过滤器 + 堆损坏 VEH（进程启动时调一次）。
/// 两者都先往运行日志写一行 FATAL（Logger.h），再写 minidump。
void Install();

} // namespace crashdump
