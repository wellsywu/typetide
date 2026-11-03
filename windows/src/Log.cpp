#include "Util.h"
#include "Logger.h"
#include <cstdarg>

namespace util {

void Log(const char* fmt, ...) {
    if (!applog::DebugEnabled()) return;
    va_list args;
    va_start(args, fmt);
    applog::VWrite(applog::Level::Debug, "debug", fmt, args);
    va_end(args);
}

} // namespace util
