// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdio>
#include <cstdlib>

namespace KiteTestDetail
{
    [[noreturn]] inline void failAssertion(const char* expr, const char* file, int line) noexcept
    {
#ifdef _WIN32
        ::_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
        std::fprintf(stderr, "Assertion failed: (%s), file %s, line %d\n", expr, file, line);
        std::fflush(stderr);
        std::abort();
    }
} // namespace KiteTestDetail

#undef assert
#define assert(expr) \
    (static_cast<bool>(expr) ? static_cast<void>(0) : ::KiteTestDetail::failAssertion(#expr, __FILE__, __LINE__))
