// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "String.h"

#define KITE_VERSION_MAJOR 0
#define KITE_VERSION_MINOR 1
#define KITE_VERSION_PATCH 0
#define KITE_VERSION_STR "0.1.0"

#define KITE_VERSION_CHECK(major, minor, patch) \
    (((major) * 10000) + ((minor) * 100) + (patch))

namespace Kite
{
    constexpr int versionMajor() noexcept
    {
        return KITE_VERSION_MAJOR;
    }

    constexpr int versionMinor() noexcept
    {
        return KITE_VERSION_MINOR;
    }

    constexpr int versionPatch() noexcept
    {
        return KITE_VERSION_PATCH;
    }

    constexpr bool versionCheck(int major, int minor, int patch) noexcept
    {
        return KITE_VERSION_CHECK(KITE_VERSION_MAJOR, KITE_VERSION_MINOR, KITE_VERSION_PATCH) >=
               KITE_VERSION_CHECK(major, minor, patch);
    }

    constexpr StringView version() noexcept
    {
        return StringView(KITE_VERSION_STR);
    }
} // namespace Kite
