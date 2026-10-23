//
//  TestSupport.h — windows/tests 下自检共用的断言与计数（并入 --selftest 总结果）。
//
#pragma once
#include <cstdio>
#include <string>

namespace selftest {

inline int& Failures() {
    static int failures = 0;
    return failures;
}

inline void Check(bool cond, const char* name, const std::string& detail = {}) {
    if (cond) {
        printf("  ok   %s\n", name);
    } else {
        ++Failures();
        printf("  FAIL %s%s%s\n", name, detail.empty() ? "" : " — ", detail.c_str());
    }
}

} // namespace selftest
