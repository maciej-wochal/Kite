// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Date.h"
#include "DateTime.h"
#include "String.h"
#include "Time.h"
#include "Url.h"
#include "Uuid.h"

#if __has_include(<format>)
#include <format>

namespace Kite::FormatDetail
{
    using StdCharView = decltype(Kite::StringView().toStdStringView());

    template <typename T>
    struct StringViewFormatter : std::formatter<StdCharView, char>
    {
        template <typename FormatContext>
        auto format(const T& value, FormatContext& ctx) const
        {
            const std::formatter<StdCharView, char>& base = *this;
            if constexpr (std::is_same_v<T, String> || std::is_same_v<T, StringView> ||
                          std::is_same_v<T, ByteArray> || std::is_same_v<T, ByteArrayView>)
                return base.format(value.toStdStringView(), ctx);
            else
                return base.format(value.toString().toStdStringView(), ctx);
        }
    };
} // namespace Kite::FormatDetail

template <> struct std::formatter<Kite::String, char> : Kite::FormatDetail::StringViewFormatter<Kite::String> {};
template <> struct std::formatter<Kite::StringView, char> : Kite::FormatDetail::StringViewFormatter<Kite::StringView> {};
template <> struct std::formatter<Kite::ByteArray, char> : Kite::FormatDetail::StringViewFormatter<Kite::ByteArray> {};
template <> struct std::formatter<Kite::ByteArrayView, char> : Kite::FormatDetail::StringViewFormatter<Kite::ByteArrayView> {};
template <> struct std::formatter<Kite::Date, char> : Kite::FormatDetail::StringViewFormatter<Kite::Date> {};
template <> struct std::formatter<Kite::Time, char> : Kite::FormatDetail::StringViewFormatter<Kite::Time> {};
template <> struct std::formatter<Kite::DateTime, char> : Kite::FormatDetail::StringViewFormatter<Kite::DateTime> {};
template <> struct std::formatter<Kite::Url, char> : Kite::FormatDetail::StringViewFormatter<Kite::Url> {};
template <> struct std::formatter<Kite::Uuid, char> : Kite::FormatDetail::StringViewFormatter<Kite::Uuid> {};
#endif
