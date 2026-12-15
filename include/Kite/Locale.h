// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Environment.h"
#include "String.h"

#include <clocale>
#include <cstring>
#include <ostream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#ifdef max
#undef max
#endif
#ifdef min
#undef min
#endif
#endif

namespace Kite
{
    enum class TextDirection
    {
        LeftToRight,
        RightToLeft
    };

    inline constexpr TextDirection LeftToRight = TextDirection::LeftToRight;
    inline constexpr TextDirection RightToLeft = TextDirection::RightToLeft;

    class Locale
    {
    public:
        Locale() : Locale(system().name()) {}

        explicit Locale(StringView name)
        {
            parseName(name);
        }

        static Locale fromString(StringView name)
        {
            return Locale(name);
        }

        static Locale fromBcp47(StringView tag)
        {
            return Locale(tag);
        }

        static Locale c()
        {
            return Locale("C");
        }

        static Locale system()
        {
            const char* vars[] = {"LC_ALL", "LC_MESSAGES", "LANG"};
            for (const char* v : vars)
            {
                const String candidate = Env::get(v);
                if (!candidate.isEmpty())
                    return Locale(candidate);
            }
#ifdef _WIN32
            wchar_t buf[LOCALE_NAME_MAX_LENGTH]{};
            if (GetUserDefaultLocaleName(buf, LOCALE_NAME_MAX_LENGTH) > 0)
            {
                String utf8;
                for (const wchar_t* p = buf; *p != L'\0'; ++p)
                {
                    if (*p < 0x80)
                        utf8.append(static_cast<char>(*p));
                }
                if (!utf8.isEmpty())
                    return Locale(utf8);
            }
#endif
            return Locale("C");
        }

        String name() const
        {
            if (m_language == "C")
                return "C";
            if (m_country.isEmpty())
                return m_language;
            return m_language + "_" + m_country;
        }

        String code() const
        {
            if (m_language == "C")
                return "en";
            if (m_country.isEmpty())
                return m_language;
            return m_language + "-" + m_country;
        }

        String bcp47Name() const
        {
            return code();
        }

        String toString() const
        {
            return name();
        }

        TextDirection textDirection() const noexcept
        {
            if (m_language == "ar" || m_language == "fa" || m_language == "he" || m_language == "iw" ||
                m_language == "ur" || m_language == "ps" || m_language == "yi")
                return TextDirection::RightToLeft;
            return TextDirection::LeftToRight;
        }

        bool isRightToLeft() const noexcept
        {
            return textDirection() == TextDirection::RightToLeft;
        }

        bool isLeftToRight() const noexcept
        {
            return textDirection() == TextDirection::LeftToRight;
        }

        StringView htmlDirection() const noexcept
        {
            return isRightToLeft() ? StringView("rtl") : StringView("ltr");
        }

        String toUpper(StringView text) const
        {
            if (m_language == "tr" || m_language == "az")
            {
                String mapped;
                mapped.reserve(text.size() + 8);
                for (sizetype i = 0; i < text.size();)
                {
                    const auto b = static_cast<uint8>(text[i]);
                    if (b == 'i')
                    {
                        mapped.append("\xC4\xB0"); // İ (U+0130)
                        ++i;
                        continue;
                    }
                    const StringDetail::Utf8Step st = StringDetail::decodeUtf8(text.toStdStringView(), i);
                    mapped.append(text.sliced(i, st.len));
                    i += st.len;
                }
                return mapped.toUpper();
            }
            return text.toUpper();
        }

        String toLower(StringView text) const
        {
            if (m_language == "tr" || m_language == "az")
            {
                String mapped;
                mapped.reserve(text.size() + 8);
                for (sizetype i = 0; i < text.size();)
                {
                    const auto b = static_cast<uint8>(text[i]);
                    if (b == 'I')
                    {
                        mapped.append("\xC4\xB1"); // ı (U+0131)
                        ++i;
                        continue;
                    }
                    const StringDetail::Utf8Step st = StringDetail::decodeUtf8(text.toStdStringView(), i);
                    mapped.append(text.sliced(i, st.len));
                    i += st.len;
                }
                return mapped.toLower();
            }
            return text.toLower();
        }

        int compare(StringView a, StringView b) const
        {
            if (m_language == "C")
                return a.compare(b);

#if !defined(_WIN32) && !defined(__APPLE__)
            const String posixTag = name() + ".UTF-8";
            locale_t loc = ::newlocale(LC_COLLATE_MASK, posixTag.c_str(), nullptr);
            if (loc != nullptr)
            {
                const String sa(a);
                const String sb(b);
                const int rc = ::strcoll_l(sa.c_str(), sb.c_str(), loc);
                ::freelocale(loc);
                if (rc != 0)
                    return (rc < 0) ? -1 : 1;
            }
#endif
            return StringDetail::compareCollationUtf8(a.toStdStringView(), b.toStdStringView());
        }

        bool equals(StringView a, StringView b) const
        {
            return compare(a, b) == 0;
        }

        bool equalsIgnoreCase(StringView a, StringView b) const
        {
            return toLower(a) == toLower(b);
        }

        String languageCode() const noexcept
        {
            return m_language;
        }

        String countryCode() const noexcept
        {
            return m_country;
        }

        String territoryCode() const noexcept
        {
            return m_country;
        }

        char decimalPoint() const noexcept
        {
            if (m_language == "C" || m_language == "en" || m_language == "ja" || m_language == "ko" ||
                m_language == "zh")
                return '.';
            return ',';
        }

        char groupSeparator() const noexcept
        {
            return decimalPoint() == ',' ? ' ' : ',';
        }

        bool operator==(const Locale& other) const noexcept
        {
            return m_language == other.m_language && m_country == other.m_country;
        }

        bool operator!=(const Locale& other) const noexcept
        {
            return !(*this == other);
        }

    private:
        void parseName(StringView raw)
        {
            String cleaned(raw.trimmed());
            if (cleaned.isEmpty() || cleaned == "C" || cleaned == "POSIX")
            {
                m_language = "C";
                m_country.clear();
                return;
            }

            // Strip encoding (.UTF-8) and modifier (@euro)
            if (const auto dotPos = cleaned.indexOf("."); dotPos != String::npos)
                cleaned = cleaned.left(dotPos);
            if (const auto atPos = cleaned.indexOf("@"); atPos != String::npos)
                cleaned = cleaned.left(atPos);

            cleaned = cleaned.replace("-", "_");
            const StringList parts = cleaned.split('_', String::SkipEmptyParts);
            if (parts.isEmpty())
            {
                m_language = "C";
                return;
            }

            m_language = parts.at(0).toLower();
            if (parts.size() >= 2)
                m_country = parts.at(parts.size() - 1).toUpper();
        }

        String m_language = "C";
        String m_country;
    };

    inline void StringList::sort(const Locale& locale, SortOrder order)
    {
        if (order == AscendingOrder)
            std::sort(begin(), end(), [&locale](const String& a, const String& b) { return locale.compare(a, b) < 0; });
        else
            std::sort(begin(), end(), [&locale](const String& a, const String& b) { return locale.compare(a, b) > 0; });
    }

    inline StringList StringList::sorted(const Locale& locale, SortOrder order) const
    {
        StringList copy(*this);
        copy.sort(locale, order);
        return copy;
    }

    inline std::ostream& operator<<(std::ostream& os, const Locale& locale)
    {
        return os << "Locale(\"" << locale.name().toStdStringView() << "\")";
    }
} // namespace Kite
