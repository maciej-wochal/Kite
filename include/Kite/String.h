// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Containers.h"
#include <stdexcept>
#include <string>
#include <cstddef>
#include <string_view>
#include <algorithm>
#include <cctype>
#include <utility>
#include <charconv>
#include <cerrno>
#include <cstdlib>
#include <istream>
#include <limits>
#include <optional>
#include <ostream>
#include <sstream>
#include <locale>
#include <iomanip>
#include <cmath>
#include <ranges>
#include <span>
#include <type_traits>
#include <vector>

namespace Kite
{
    class Locale;

#ifndef KITE_SORT_ORDER_DEFINED
#define KITE_SORT_ORDER_DEFINED
    enum SortOrder
    {
        AscendingOrder = 0,
        DescendingOrder = 1
    };
#endif

    inline constexpr SortOrder Ascending = AscendingOrder;
    inline constexpr SortOrder Descending = DescendingOrder;

    namespace StringDetail
    {
        struct Utf8Step
        {
            uint32 cp = 0;
            sizetype len = 1;
        };

        inline constexpr Utf8Step decodeUtf8(std::string_view s, sizetype pos) noexcept
        {
            const auto b0 = static_cast<uint8>(s[pos]);
            if (b0 < 0x80u)
                return {b0, 1};
            if ((b0 & 0xE0u) == 0xC0u && pos + 1 < s.size())
            {
                const auto b1 = static_cast<uint8>(s[pos + 1]);
                if ((b1 & 0xC0u) == 0x80u)
                {
                    const uint32 cp = ((uint32(b0 & 0x1Fu) << 6) | uint32(b1 & 0x3Fu));
                    if (cp >= 0x80u)
                        return {cp, 2};
                }
            }
            else if ((b0 & 0xF0u) == 0xE0u && pos + 2 < s.size())
            {
                const auto b1 = static_cast<uint8>(s[pos + 1]);
                const auto b2 = static_cast<uint8>(s[pos + 2]);
                if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u)
                {
                    const uint32 cp =
                        (uint32(b0 & 0x0Fu) << 12) | (uint32(b1 & 0x3Fu) << 6) | uint32(b2 & 0x3Fu);
                    if (cp >= 0x800u && !(cp >= 0xD800u && cp <= 0xDFFFu))
                        return {cp, 3};
                }
            }
            else if ((b0 & 0xF8u) == 0xF0u && pos + 3 < s.size())
            {
                const auto b1 = static_cast<uint8>(s[pos + 1]);
                const auto b2 = static_cast<uint8>(s[pos + 2]);
                const auto b3 = static_cast<uint8>(s[pos + 3]);
                if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u && (b3 & 0xC0u) == 0x80u)
                {
                    const uint32 cp = (uint32(b0 & 0x07u) << 18) | (uint32(b1 & 0x3Fu) << 12) |
                                      (uint32(b2 & 0x3Fu) << 6) | uint32(b3 & 0x3Fu);
                    if (cp >= 0x10000u && cp <= 0x10FFFFu)
                        return {cp, 4};
                }
            }
            return {uint32(0x100u) + b0, 1};
        }

        inline void appendUtf8(std::string& out, uint32 cp)
        {
            if (cp < 0x80u)
            {
                out.push_back(static_cast<char>(cp));
            }
            else if (cp < 0x800u)
            {
                out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
                out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
            }
            else if (cp < 0x10000u)
            {
                out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
                out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
            }
            else
            {
                out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
                out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
                out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
            }
        }

        inline constexpr uint32 toLowerCodePoint(uint32 cp) noexcept
        {
            if (cp >= 'A' && cp <= 'Z')
                return cp + 32u;
            if (cp < 0xC0u)
                return cp;
            if (cp >= 0x00C0u && cp <= 0x00DEu && cp != 0x00D7u)
                return cp + 32u;
            if (cp == 0x1E9Eu)
                return 0x00DFu;
            if (cp == 0x0130u)
                return 'i';
            if (cp == 0x0131u)
                return cp;
            if (cp >= 0x0100u && cp <= 0x0137u)
                return ((cp & 1u) == 0u) ? (cp + 1u) : cp;
            if (cp >= 0x0139u && cp <= 0x0148u)
                return ((cp & 1u) == 1u) ? (cp + 1u) : cp;
            if (cp >= 0x014Au && cp <= 0x0177u)
                return ((cp & 1u) == 0u) ? (cp + 1u) : cp;
            if (cp == 0x0178u)
                return 0x00FFu;
            if (cp >= 0x0179u && cp <= 0x017Eu)
                return ((cp & 1u) == 1u) ? (cp + 1u) : cp;
            if (cp >= 0x01CDu && cp <= 0x01DCu)
                return ((cp & 1u) == 1u) ? (cp + 1u) : cp;
            if (cp >= 0x01DEu && cp <= 0x01EFu)
                return ((cp & 1u) == 0u) ? (cp + 1u) : cp;
            if (cp >= 0x01F8u && cp <= 0x021Fu)
                return ((cp & 1u) == 0u) ? (cp + 1u) : cp;
            if (cp >= 0x0222u && cp <= 0x0233u)
                return ((cp & 1u) == 0u) ? (cp + 1u) : cp;
            switch (cp)
            {
                case 0x018Fu: return 0x0259u;
                case 0x01A0u: return 0x01A1u;
                case 0x01AFu: return 0x01B0u;
                case 0x01F4u: return 0x01F5u;
                case 0x0386u: return 0x03ACu;
                case 0x0388u: return 0x03ADu;
                case 0x0389u: return 0x03AEu;
                case 0x038Au: return 0x03AFu;
                case 0x038Cu: return 0x03CCu;
                case 0x038Eu: return 0x03CDu;
                case 0x038Fu: return 0x03CEu;
                default: break;
            }
            if (cp >= 0x0391u && cp <= 0x03ABu && cp != 0x03A2u)
                return cp + 32u;
            if (cp >= 0x0400u && cp <= 0x040Fu)
                return cp + 80u;
            if (cp >= 0x0410u && cp <= 0x042Fu)
                return cp + 32u;
            if (cp >= 0x0460u && cp <= 0x0481u)
                return ((cp & 1u) == 0u) ? (cp + 1u) : cp;
            if (cp >= 0x048Au && cp <= 0x04BFu)
                return ((cp & 1u) == 0u) ? (cp + 1u) : cp;
            if (cp >= 0x04C1u && cp <= 0x04CEu)
                return ((cp & 1u) == 1u) ? (cp + 1u) : cp;
            if (cp >= 0x04D0u && cp <= 0x04FFu)
                return ((cp & 1u) == 0u) ? (cp + 1u) : cp;
            return cp;
        }

        inline constexpr uint32 toUpperCodePoint(uint32 cp) noexcept
        {
            if (cp >= 'a' && cp <= 'z')
                return cp - 32u;
            if (cp < 0xC0u)
                return cp;
            if (cp >= 0x00E0u && cp <= 0x00FEu && cp != 0x00F7u)
                return cp - 32u;
            if (cp == 0x00FFu)
                return 0x0178u;
            if (cp == 0x0131u)
                return 'I';
            if (cp == 0x0130u)
                return cp;
            if (cp >= 0x0100u && cp <= 0x0137u)
                return ((cp & 1u) == 1u) ? (cp - 1u) : cp;
            if (cp >= 0x0139u && cp <= 0x0148u)
                return ((cp & 1u) == 0u) ? (cp - 1u) : cp;
            if (cp >= 0x014Au && cp <= 0x0177u)
                return ((cp & 1u) == 1u) ? (cp - 1u) : cp;
            if (cp >= 0x0179u && cp <= 0x017Eu)
                return ((cp & 1u) == 0u) ? (cp - 1u) : cp;
            if (cp == 0x017Fu)
                return 'S';
            if (cp >= 0x01CDu && cp <= 0x01DCu)
                return ((cp & 1u) == 0u) ? (cp - 1u) : cp;
            if (cp >= 0x01DEu && cp <= 0x01EFu)
                return ((cp & 1u) == 1u) ? (cp - 1u) : cp;
            if (cp >= 0x01F8u && cp <= 0x021Fu)
                return ((cp & 1u) == 1u) ? (cp - 1u) : cp;
            if (cp >= 0x0222u && cp <= 0x0233u)
                return ((cp & 1u) == 1u) ? (cp - 1u) : cp;
            switch (cp)
            {
                case 0x0259u: return 0x018Fu;
                case 0x01A1u: return 0x01A0u;
                case 0x01B0u: return 0x01AFu;
                case 0x01F5u: return 0x01F4u;
                case 0x03ACu: return 0x0386u;
                case 0x03ADu: return 0x0388u;
                case 0x03AEu: return 0x0389u;
                case 0x03AFu: return 0x038Au;
                case 0x03C2u: return 0x03A3u;
                case 0x03CCu: return 0x038Cu;
                case 0x03CDu: return 0x038Eu;
                case 0x03CEu: return 0x038Fu;
                default: break;
            }
            if (cp >= 0x03B1u && cp <= 0x03CBu)
                return cp - 32u;
            if (cp >= 0x0450u && cp <= 0x045Fu)
                return cp - 80u;
            if (cp >= 0x0430u && cp <= 0x044Fu)
                return cp - 32u;
            if (cp >= 0x0460u && cp <= 0x0481u)
                return ((cp & 1u) == 1u) ? (cp - 1u) : cp;
            if (cp >= 0x048Au && cp <= 0x04BFu)
                return ((cp & 1u) == 1u) ? (cp - 1u) : cp;
            if (cp >= 0x04C1u && cp <= 0x04CEu)
                return ((cp & 1u) == 0u) ? (cp - 1u) : cp;
            if (cp >= 0x04D0u && cp <= 0x04FFu)
                return ((cp & 1u) == 1u) ? (cp - 1u) : cp;
            return cp;
        }

        inline constexpr uint32 foldCodePoint(uint32 cp) noexcept
        {
            if (cp == 0x03C2u)
                return 0x03C3u;
            return toLowerCodePoint(cp);
        }

        inline std::string toLowerUtf8(std::string_view s)
        {
            std::string out;
            out.reserve(s.size());
            sizetype i = 0;
            while (i < s.size())
            {
                const auto b = static_cast<uint8>(s[i]);
                if (b < 0x80u)
                {
                    out.push_back(static_cast<char>((b >= 'A' && b <= 'Z') ? (b + 32u) : b));
                    ++i;
                    continue;
                }
                const Utf8Step st = decodeUtf8(s, i);
                if (st.cp >= 0x100u && st.len == 1)
                    out.push_back(s[i]);
                else
                    appendUtf8(out, toLowerCodePoint(st.cp));
                i += st.len;
            }
            return out;
        }

        inline std::string toCaseFoldedUtf8(std::string_view s)
        {
            std::string out;
            out.reserve(s.size());
            sizetype i = 0;
            while (i < s.size())
            {
                const auto b = static_cast<uint8>(s[i]);
                if (b < 0x80u)
                {
                    out.push_back(static_cast<char>((b >= 'A' && b <= 'Z') ? (b + 32u) : b));
                    ++i;
                    continue;
                }
                const Utf8Step st = decodeUtf8(s, i);
                if (st.cp >= 0x100u && st.len == 1)
                    out.push_back(s[i]);
                else
                    appendUtf8(out, foldCodePoint(st.cp));
                i += st.len;
            }
            return out;
        }

        inline std::string toUpperUtf8(std::string_view s)
        {
            std::string out;
            out.reserve(s.size());
            sizetype i = 0;
            while (i < s.size())
            {
                const auto b = static_cast<uint8>(s[i]);
                if (b < 0x80u)
                {
                    out.push_back(static_cast<char>((b >= 'a' && b <= 'z') ? (b - 32u) : b));
                    ++i;
                    continue;
                }
                const Utf8Step st = decodeUtf8(s, i);
                if (st.cp == 0x00DFu) // ß -> SS
                {
                    out.append("SS", 2);
                }
                else if (st.cp >= 0x100u && st.len == 1)
                {
                    out.push_back(s[i]);
                }
                else
                {
                    appendUtf8(out, toUpperCodePoint(st.cp));
                }
                i += st.len;
            }
            return out;
        }

        inline constexpr int compareIgnoreCaseUtf8(std::string_view a, std::string_view b) noexcept
        {
            sizetype ia = 0;
            sizetype ib = 0;
            while (ia < a.size() && ib < b.size())
            {
                const auto ba = static_cast<uint8>(a[ia]);
                const auto bb = static_cast<uint8>(b[ib]);
                if (ba < 0x80u && bb < 0x80u)
                {
                    const uint32 fa = (ba >= 'A' && ba <= 'Z') ? (ba + 32u) : ba;
                    const uint32 fb = (bb >= 'A' && bb <= 'Z') ? (bb + 32u) : bb;
                    if (fa != fb)
                        return (fa < fb) ? -1 : 1;
                    ++ia;
                    ++ib;
                    continue;
                }
                const Utf8Step sa = decodeUtf8(a, ia);
                const Utf8Step sb = decodeUtf8(b, ib);
                const uint32 fa = foldCodePoint(sa.cp);
                const uint32 fb = foldCodePoint(sb.cp);
                if (fa != fb)
                    return (fa < fb) ? -1 : 1;
                ia += sa.len;
                ib += sb.len;
            }
            if (ia == a.size() && ib == b.size())
                return 0;
            return (ia == a.size()) ? -1 : 1;
        }

        inline constexpr bool startsWithIgnoreCaseUtf8(std::string_view text, std::string_view prefix) noexcept
        {
            if (prefix.empty())
                return true;
            sizetype it = 0;
            sizetype ip = 0;
            while (it < text.size() && ip < prefix.size())
            {
                const auto bt = static_cast<uint8>(text[it]);
                const auto bp = static_cast<uint8>(prefix[ip]);
                if (bt < 0x80u && bp < 0x80u)
                {
                    const uint32 ft = (bt >= 'A' && bt <= 'Z') ? (bt + 32u) : bt;
                    const uint32 fp = (bp >= 'A' && bp <= 'Z') ? (bp + 32u) : bp;
                    if (ft != fp)
                        return false;
                    ++it;
                    ++ip;
                    continue;
                }
                const Utf8Step st = decodeUtf8(text, it);
                const Utf8Step sp = decodeUtf8(prefix, ip);
                if (foldCodePoint(st.cp) != foldCodePoint(sp.cp))
                    return false;
                it += st.len;
                ip += sp.len;
            }
            return ip == prefix.size();
        }

        inline constexpr bool endsWithIgnoreCaseUtf8(std::string_view text, std::string_view suffix) noexcept
        {
            if (suffix.empty())
                return true;
            for (sizetype pos = 0; pos < text.size();)
            {
                const auto lead = static_cast<uint8>(text[pos]);
                if ((lead & 0xC0u) == 0x80u)
                {
                    ++pos;
                    continue;
                }
                if (compareIgnoreCaseUtf8(text.substr(pos), suffix) == 0)
                    return true;
                pos += decodeUtf8(text, pos).len;
            }
            return false;
        }

        inline constexpr sizetype findIgnoreCaseUtf8(
            std::string_view text, std::string_view needle, sizetype from, sizetype* matchedLen = nullptr
        ) noexcept
        {
            if (from > text.size())
                return std::string_view::npos;
            if (needle.empty())
            {
                if (matchedLen)
                    *matchedLen = 0;
                return from;
            }
            for (sizetype pos = from; pos < text.size();)
            {
                const auto lead = static_cast<uint8>(text[pos]);
                if ((lead & 0xC0u) == 0x80u)
                {
                    ++pos;
                    continue;
                }
                sizetype it = pos;
                sizetype in = 0;
                bool matched = true;
                while (in < needle.size())
                {
                    if (it >= text.size())
                    {
                        matched = false;
                        break;
                    }
                    const Utf8Step st = decodeUtf8(text, it);
                    const Utf8Step sn = decodeUtf8(needle, in);
                    if (foldCodePoint(st.cp) != foldCodePoint(sn.cp))
                    {
                        matched = false;
                        break;
                    }
                    it += st.len;
                    in += sn.len;
                }
                if (matched)
                {
                    if (matchedLen)
                        *matchedLen = it - pos;
                    return pos;
                }
                pos += decodeUtf8(text, pos).len;
            }
            return std::string_view::npos;
        }

        inline constexpr sizetype rfindIgnoreCaseUtf8(
            std::string_view text, std::string_view needle, sizetype from
        ) noexcept
        {
            if (needle.empty())
                return std::min(from, text.size());
            if (text.empty())
                return std::string_view::npos;
            const sizetype limit = std::min(from, text.size() - 1);
            sizetype lastMatch = std::string_view::npos;
            for (sizetype pos = 0; pos <= limit;)
            {
                const auto lead = static_cast<uint8>(text[pos]);
                if ((lead & 0xC0u) == 0x80u)
                {
                    ++pos;
                    continue;
                }
                sizetype matchedLen = 0;
                if (findIgnoreCaseUtf8(text, needle, pos, &matchedLen) == pos)
                    lastMatch = pos;
                pos += decodeUtf8(text, pos).len;
            }
            return lastMatch;
        }

        inline constexpr uint32 collationWeightUtf8(uint32 cp) noexcept
        {
            const uint32 low = foldCodePoint(cp);
            if (low >= 'a' && low <= 'z')
                return (low - 'a' + 1u) * 16u;
            switch (low)
            {
                case 0x00E0u: case 0x00E1u: case 0x00E2u: case 0x00E3u: case 0x00E4u: case 0x00E5u: case 0x0101u: case 0x0103u:
                    return ('a' - 'a' + 1u) * 16u + 1u;
                case 0x0105u: // ą
                    return ('a' - 'a' + 1u) * 16u + 2u;
                case 0x00E7u: case 0x010Du: case 0x0109u: case 0x010Bu:
                    return ('c' - 'a' + 1u) * 16u + 1u;
                case 0x0107u: // ć
                    return ('c' - 'a' + 1u) * 16u + 2u;
                case 0x010Fu: case 0x0111u:
                    return ('d' - 'a' + 1u) * 16u + 1u;
                case 0x00E8u: case 0x00E9u: case 0x00EAu: case 0x00EBu: case 0x0113u: case 0x0115u: case 0x0117u: case 0x011Bu:
                    return ('e' - 'a' + 1u) * 16u + 1u;
                case 0x0119u: // ę
                    return ('e' - 'a' + 1u) * 16u + 2u;
                case 0x011Fu: case 0x0121u: case 0x0123u:
                    return ('g' - 'a' + 1u) * 16u + 1u;
                case 0x0125u: case 0x0127u:
                    return ('h' - 'a' + 1u) * 16u + 1u;
                case 0x0131u: // ı
                    return ('i' - 'a' + 1u) * 16u + 1u;
                case 0x00ECu: case 0x00EDu: case 0x00EEu: case 0x00EFu: case 0x0129u: case 0x012Bu: case 0x012Fu:
                    return ('i' - 'a' + 1u) * 16u + 2u;
                case 0x0135u:
                    return ('j' - 'a' + 1u) * 16u + 1u;
                case 0x0137u:
                    return ('k' - 'a' + 1u) * 16u + 1u;
                case 0x013Au: case 0x013Cu: case 0x013Eu: case 0x0140u:
                    return ('l' - 'a' + 1u) * 16u + 1u;
                case 0x0142u: // ł
                    return ('l' - 'a' + 1u) * 16u + 2u;
                case 0x00F1u: case 0x0146u: case 0x0148u:
                    return ('n' - 'a' + 1u) * 16u + 1u;
                case 0x0144u: // ń
                    return ('n' - 'a' + 1u) * 16u + 2u;
                case 0x00F2u: case 0x00F4u: case 0x00F5u: case 0x00F6u: case 0x00F8u: case 0x014Du: case 0x014Fu: case 0x0151u:
                    return ('o' - 'a' + 1u) * 16u + 1u;
                case 0x00F3u: // ó
                    return ('o' - 'a' + 1u) * 16u + 2u;
                case 0x0155u: case 0x0157u: case 0x0159u:
                    return ('r' - 'a' + 1u) * 16u + 1u;
                case 0x015Bu: // ś
                    return ('s' - 'a' + 1u) * 16u + 1u;
                case 0x015Du: case 0x015Fu: case 0x0161u: case 0x0219u: case 0x00DFu:
                    return ('s' - 'a' + 1u) * 16u + 2u;
                case 0x0163u: case 0x0165u: case 0x0167u: case 0x021Bu:
                    return ('t' - 'a' + 1u) * 16u + 1u;
                case 0x00F9u: case 0x00FAu: case 0x00FBu: case 0x00FCu: case 0x0169u: case 0x016Bu: case 0x016Du: case 0x016Fu: case 0x0171u: case 0x0173u:
                    return ('u' - 'a' + 1u) * 16u + 1u;
                case 0x0175u:
                    return ('w' - 'a' + 1u) * 16u + 1u;
                case 0x00FDu: case 0x00FFu: case 0x0177u:
                    return ('y' - 'a' + 1u) * 16u + 1u;
                case 0x017Au: // ź
                    return ('z' - 'a' + 1u) * 16u + 1u;
                case 0x017Cu: // ż
                    return ('z' - 'a' + 1u) * 16u + 2u;
                case 0x017Eu: // ž
                    return ('z' - 'a' + 1u) * 16u + 3u;
                default:
                    return (low < 0x80u) ? low : (0x1000u + low);
            }
        }

        inline constexpr int compareCollationUtf8(std::string_view a, std::string_view b) noexcept
        {
            sizetype ia = 0;
            sizetype ib = 0;
            int tieBreaker = 0;
            while (ia < a.size() && ib < b.size())
            {
                const Utf8Step sa = decodeUtf8(a, ia);
                const Utf8Step sb = decodeUtf8(b, ib);
                const uint32 wa = collationWeightUtf8(sa.cp);
                const uint32 wb = collationWeightUtf8(sb.cp);
                if (wa != wb)
                    return (wa < wb) ? -1 : 1;
                if (tieBreaker == 0 && sa.cp != sb.cp)
                    tieBreaker = (sa.cp < sb.cp) ? -1 : 1;
                ia += sa.len;
                ib += sb.len;
            }
            if (ia < a.size())
                return 1;
            if (ib < b.size())
                return -1;
            return tieBreaker;
        }

        inline constexpr sizetype codePointCountUtf8(std::string_view s) noexcept
        {
            sizetype count = 0;
            for (sizetype i = 0; i < s.size();)
            {
                const auto b = static_cast<uint8>(s[i]);
                if (b < 0x80u)
                {
                    ++count;
                    ++i;
                }
                else
                {
                    const Utf8Step st = decodeUtf8(s, i);
                    ++count;
                    i += st.len;
                }
            }
            return count;
        }

        inline constexpr bool isValidUtf8(std::string_view s) noexcept
        {
            for (sizetype i = 0; i < s.size();)
            {
                const auto b = static_cast<uint8>(s[i]);
                if (b < 0x80u)
                {
                    ++i;
                    continue;
                }
                const Utf8Step st = decodeUtf8(s, i);
                if (st.len == 1 && st.cp >= 0x100u)
                    return false;
                i += st.len;
            }
            return true;
        }

        inline constexpr std::string_view leftCodePointsUtf8(std::string_view s, sizetype maxCodePoints) noexcept
        {
            sizetype count = 0;
            sizetype i = 0;
            while (i < s.size() && count < maxCodePoints)
            {
                const auto b = static_cast<uint8>(s[i]);
                i += (b < 0x80u) ? 1 : decodeUtf8(s, i).len;
                ++count;
            }
            return s.substr(0, i);
        }

        inline std::string reverseUtf8(std::string_view s)
        {
            std::string out(s.size(), '\0');
            sizetype dst = s.size();
            for (sizetype i = 0; i < s.size();)
            {
                const auto b = static_cast<uint8>(s[i]);
                const sizetype len = (b < 0x80u) ? 1 : decodeUtf8(s, i).len;
                dst -= len;
                for (sizetype k = 0; k < len; ++k)
                    out[dst + k] = s[i + k];
                i += len;
            }
            return out;
        }

        inline constexpr std::string_view trimUtf8(std::string_view s) noexcept
        {
            sizetype start = 0;
            while (start < s.size())
            {
                const auto b = static_cast<uint8>(s[start]);
                if (b < 0x80u)
                {
                    if (b == ' ' || b == '\t' || b == '\n' || b == '\r' || b == '\f' || b == '\v')
                    {
                        ++start;
                        continue;
                    }
                    break;
                }
                if (b == 0xC2u && start + 1 < s.size() && s[start + 1] == '\xA0') // NBSP (U+00A0)
                {
                    start += 2;
                    continue;
                }
                break;
            }

            sizetype end = s.size();
            while (end > start)
            {
                const auto b = static_cast<uint8>(s[end - 1]);
                if (b < 0x80u)
                {
                    if (b == ' ' || b == '\t' || b == '\n' || b == '\r' || b == '\f' || b == '\v')
                    {
                        --end;
                        continue;
                    }
                    break;
                }
                if (end >= start + 2 && static_cast<uint8>(s[end - 2]) == 0xC2u && b == 0xA0u)
                {
                    end -= 2;
                    continue;
                }
                break;
            }
            return s.substr(start, end - start);
        }
    } // namespace StringDetail

    class ByteArray;
    class ByteArrayView;
    class StringList;
    class StringView;
    class StringViewList;

    /// @brief Owning UTF-8 string with Qt-inspired ergonomics and C++20 value semantics.
    ///
    /// @code
    /// String url = String("http://localhost:") + 8080 + "/api";
    /// StringList parts = url.split('/', String::SkipEmptyParts);
    /// String clean = String("  Hello, World!  ").trimmed().toLower();
    /// @endcode
    class String
    {
    private:
        std::string m_data;

    public:
        enum SplitBehavior
        {
            KeepEmptyParts,
            SkipEmptyParts
        };

        String() = default;

        String(const char* value) : m_data(value ? value : "") {}

        String(const char* value, sizetype count) : m_data(value ? value : "", value ? count : 0) {}

        explicit String(char ch) : m_data(1, ch) {}

        String(sizetype count, char ch) : m_data(count, ch) {}

        String(std::string value) : m_data(std::move(value)) {}

        String(std::string_view value) : m_data(value) {}

        String(StringView value);

        String& operator=(char ch)
        {
            return assign(ch);
        }

        String& operator=(const char* value)
        {
            m_data.assign(value ? value : "");
            return *this;
        }

        String& operator=(std::string_view value)
        {
            return assign(value);
        }

        String& operator=(StringView value);

        String& assign(char ch)
        {
            m_data.assign(1, ch);
            return *this;
        }

        String& assign(std::string_view value)
        {
            m_data.assign(value.data(), value.size());
            return *this;
        }

        String& assign(StringView value);

        static String fromByteArray(ByteArrayView bytes);

        sizetype size() const noexcept
        {
            return m_data.size();
        }

        sizetype length() const noexcept
        {
            return m_data.size();
        }

        sizetype charCount() const noexcept
        {
            return StringDetail::codePointCountUtf8(m_data);
        }

        bool isValidUtf8() const noexcept
        {
            return StringDetail::isValidUtf8(m_data);
        }

        int count() const noexcept
        {
            return static_cast<int>(m_data.size());
        }

        bool isEmpty() const noexcept
        {
            return m_data.empty();
        }

        void clear() noexcept
        {
            m_data.clear();
        }

        void reserve(sizetype capacity)
        {
            m_data.reserve(capacity);
        }

        void resize(sizetype newSize, char ch = '\0')
        {
            m_data.resize(newSize, ch);
        }

        sizetype capacity() const noexcept
        {
            return m_data.capacity();
        }

        using value_type = char;
        using iterator = std::string::iterator;
        using const_iterator = std::string::const_iterator;
        using reverse_iterator = std::string::reverse_iterator;
        using const_reverse_iterator = std::string::const_reverse_iterator;

        iterator begin() noexcept
        {
            return m_data.begin();
        }

        iterator end() noexcept
        {
            return m_data.end();
        }

        const_iterator begin() const noexcept
        {
            return m_data.begin();
        }

        const_iterator end() const noexcept
        {
            return m_data.end();
        }

        reverse_iterator rbegin() noexcept
        {
            return m_data.rbegin();
        }

        reverse_iterator rend() noexcept
        {
            return m_data.rend();
        }

        const_reverse_iterator rbegin() const noexcept
        {
            return m_data.rbegin();
        }

        const_reverse_iterator rend() const noexcept
        {
            return m_data.rend();
        }

        char& at(sizetype index)
        {
            return m_data.at(index);
        }

        const char& at(sizetype index) const
        {
            return m_data.at(index);
        }

        char& first()
        {
            return m_data.front();
        }

        const char& first() const
        {
            return m_data.front();
        }

        char& last()
        {
            return m_data.back();
        }

        const char& last() const
        {
            return m_data.back();
        }

        StringView charAt(sizetype charIndex) const;

        StringView charAtByte(sizetype bytePos) const;

        StringView firstChar() const noexcept;

        StringView lastChar() const noexcept;

        auto chars() const noexcept;

        ByteArrayView toByteArrayView() const noexcept;

        StringView leftChars(sizetype count) const noexcept;

        StringView rightChars(sizetype count) const noexcept;

        StringView slicedChars(sizetype charPos, sizetype count = npos) const noexcept;

        String capitalized() const;

        String reversed() const
        {
            return String(StringDetail::reverseUtf8(m_data));
        }

        struct ReverseView
        {
            using iterator = std::string_view::const_reverse_iterator;
            iterator first{};
            iterator last{};

            constexpr iterator begin() const noexcept { return first; }
            constexpr iterator end() const noexcept { return last; }
            constexpr bool empty() const noexcept { return first == last; }
            constexpr std::size_t size() const noexcept { return static_cast<std::size_t>(last - first); }
            constexpr char operator[](std::size_t index) const noexcept
            {
                return first[static_cast<std::ptrdiff_t>(index)];
            }
        };

        ReverseView reversedView() const noexcept
        {
            const std::string_view sv(m_data);
            return ReverseView{sv.rbegin(), sv.rend()};
        }

        String& append(std::string_view value)
        {
            if (!value.empty())
                m_data.append(value.data(), value.size());

            return *this;
        }

        String& append(StringView value);

        String& append(const String& value)
        {
            return append(value.toStdStringView());
        }

        String& append(const char* value)
        {
            return append(value ? std::string_view(value) : std::string_view{});
        }

        String& append(const char* value, sizetype count)
        {
            return append((value && count > 0) ? std::string_view(value, count) : std::string_view{});
        }

        String& append(char ch)
        {
            m_data.push_back(ch);
            return *this;
        }

        void push_back(char ch)
        {
            m_data.push_back(ch);
        }

        String& prepend(std::string_view value)
        {
            if (!value.empty())
                m_data.insert(0, value);
            return *this;
        }

        String& prepend(StringView value);

        String& prepend(const String& value)
        {
            return prepend(value.toStdStringView());
        }

        String& prepend(const char* value)
        {
            return prepend(value ? std::string_view(value) : std::string_view{});
        }

        String& prepend(char ch)
        {
            m_data.insert(m_data.begin(), ch);
            return *this;
        }

        char* data() noexcept
        {
            return m_data.data();
        }

        const char* data() const noexcept
        {
            return m_data.data();
        }

        const char* constData() const noexcept
        {
            return m_data.data();
        }

        const char* c_str() const noexcept
        {
            return m_data.c_str();
        }

        const std::string& toStdString() const noexcept
        {
            return m_data;
        }

        std::string_view toStdStringView() const noexcept
        {
            return m_data;
        }

        inline StringView view() const noexcept;

        explicit operator std::string() const
        {
            return m_data;
        }

        explicit operator std::string_view() const noexcept
        {
            return m_data;
        }

        inline ByteArray toByteArray() const;
        static inline String fromByteArray(const ByteArray& bytes);

        char& operator[](sizetype index)
        {
            return m_data[index];
        }

        const char& operator[](sizetype index) const
        {
            return m_data[index];
        }

        String& operator+=(const String& other)
        {
            m_data += other.m_data;
            return *this;
        }

        String& operator+=(char ch)
        {
            m_data.push_back(ch);
            return *this;
        }

        template <typename T>

        requires(std::is_arithmetic_v<std::remove_cvref_t<T>> && !std::is_same_v<std::remove_cvref_t<T>, char> && !std::is_same_v<std::remove_cvref_t<T>, bool>)
            String&
            operator+=(T value)
        {
            m_data += String::number(value).m_data;
            return *this;
        }

        String operator+(const String& other) const
        {
            String result(*this);
            result += other;
            return result;
        }

        String operator+(char ch) const
        {
            String result(*this);
            result += ch;
            return result;
        }

        template <typename T>

        requires(std::is_arithmetic_v<std::remove_cvref_t<T>> && !std::is_same_v<std::remove_cvref_t<T>, char> && !std::is_same_v<std::remove_cvref_t<T>, bool>)
            String
            operator+(T value) const
        {
            String result(*this);
            result += value;
            return result;
        }

        bool operator==(const String& other) const noexcept
        {
            return m_data == other.m_data;
        }

        bool operator!=(const String& other) const noexcept
        {
            return !(*this == other);
        }

        bool contains(char ch, bool caseSensitive = true) const
        {
            if (caseSensitive)
                return m_data.find(ch) != std::string::npos;

            const auto target = std::tolower(static_cast<unsigned char>(ch));
            return std::any_of(
                m_data.begin(), m_data.end(), [target](unsigned char c) { return std::tolower(c) == target; }
            );
        }

        bool contains(std::string_view value, bool caseSensitive = true) const
        {
            if (caseSensitive)
                return m_data.find(value) != std::string::npos;
            return StringDetail::findIgnoreCaseUtf8(m_data, value, 0) != std::string_view::npos;
        }

        bool contains(StringView value, bool caseSensitive = true) const;

        bool contains(const String& value, bool caseSensitive = true) const
        {
            return contains(value.toStdStringView(), caseSensitive);
        }

        bool contains(const char* value, bool caseSensitive = true) const
        {
            return contains(value ? std::string_view(value) : std::string_view{}, caseSensitive);
        }

        bool contains(char ch, CaseSensitivity cs) const
        {
            return contains(ch, cs == CaseSensitive);
        }

        bool contains(std::string_view value, CaseSensitivity cs) const
        {
            return contains(value, cs == CaseSensitive);
        }

        bool contains(StringView value, CaseSensitivity cs) const;

        bool contains(const String& value, CaseSensitivity cs) const
        {
            return contains(value.toStdStringView(), cs == CaseSensitive);
        }

        bool contains(const char* value, CaseSensitivity cs) const
        {
            return contains(value, cs == CaseSensitive);
        }

        bool startsWith(char ch, bool caseSensitive = true) const noexcept
        {
            if (m_data.empty())
                return false;
            if (caseSensitive)
                return m_data.front() == ch;
            return std::tolower(static_cast<unsigned char>(m_data.front())) ==
                   std::tolower(static_cast<unsigned char>(ch));
        }

        bool startsWith(std::string_view value, bool caseSensitive = true) const
        {
            if (caseSensitive)
                return m_data.starts_with(value);
            return StringDetail::startsWithIgnoreCaseUtf8(m_data, value);
        }

        bool startsWith(StringView value, bool caseSensitive = true) const;

        bool startsWith(const String& value, bool caseSensitive = true) const
        {
            return startsWith(value.toStdStringView(), caseSensitive);
        }

        bool startsWith(const char* value, bool caseSensitive = true) const
        {
            return startsWith(value ? std::string_view(value) : std::string_view{}, caseSensitive);
        }

        bool startsWith(char ch, CaseSensitivity cs) const noexcept
        {
            return startsWith(ch, cs == CaseSensitive);
        }

        bool startsWith(std::string_view value, CaseSensitivity cs) const
        {
            return startsWith(value, cs == CaseSensitive);
        }

        bool startsWith(StringView value, CaseSensitivity cs) const;

        bool startsWith(const String& value, CaseSensitivity cs) const
        {
            return startsWith(value.toStdStringView(), cs == CaseSensitive);
        }

        bool startsWith(const char* value, CaseSensitivity cs) const
        {
            return startsWith(value, cs == CaseSensitive);
        }

        bool endsWith(char ch, bool caseSensitive = true) const noexcept
        {
            if (m_data.empty())
                return false;
            if (caseSensitive)
                return m_data.back() == ch;
            return std::tolower(static_cast<unsigned char>(m_data.back())) ==
                   std::tolower(static_cast<unsigned char>(ch));
        }

        bool endsWith(std::string_view value, bool caseSensitive = true) const
        {
            if (caseSensitive)
                return m_data.ends_with(value);
            return StringDetail::endsWithIgnoreCaseUtf8(m_data, value);
        }

        bool endsWith(StringView value, bool caseSensitive = true) const;

        bool endsWith(const String& value, bool caseSensitive = true) const
        {
            return endsWith(value.toStdStringView(), caseSensitive);
        }

        bool endsWith(const char* value, bool caseSensitive = true) const
        {
            return endsWith(value ? std::string_view(value) : std::string_view{}, caseSensitive);
        }

        bool endsWith(char ch, CaseSensitivity cs) const noexcept
        {
            return endsWith(ch, cs == CaseSensitive);
        }

        bool endsWith(std::string_view value, CaseSensitivity cs) const
        {
            return endsWith(value, cs == CaseSensitive);
        }

        bool endsWith(StringView value, CaseSensitivity cs) const;

        bool endsWith(const String& value, CaseSensitivity cs) const
        {
            return endsWith(value.toStdStringView(), cs == CaseSensitive);
        }

        bool endsWith(const char* value, CaseSensitivity cs) const
        {
            return endsWith(value, cs == CaseSensitive);
        }

        bool matchesWildcard(StringView pattern, CaseSensitivity cs = CaseSensitive) const noexcept;

        int compare(std::string_view other, CaseSensitivity cs = CaseSensitive) const noexcept
        {
            return compare(std::string_view(m_data), other, cs);
        }

        static int compare(std::string_view a, std::string_view b, CaseSensitivity cs = CaseSensitive) noexcept
        {
            if (cs == CaseSensitive)
            {
                const int cmp = a.compare(b);
                return (cmp < 0) ? -1 : ((cmp > 0) ? 1 : 0);
            }
            return StringDetail::compareIgnoreCaseUtf8(a, b);
        }

        int localeAwareCompare(StringView other) const noexcept;
        static int localeAwareCompare(StringView a, StringView b) noexcept;

        String section(char sep, int start, int end = -1, CaseSensitivity cs = CaseSensitive) const
        {
            return section(std::string_view(&sep, 1), start, end, cs);
        }

        String section(std::string_view sep, int start, int end = -1, CaseSensitivity cs = CaseSensitive) const;

        StringViewList splitView(char separator, SplitBehavior behavior = KeepEmptyParts) const;
        StringViewList splitLinesView(SplitBehavior behavior = KeepEmptyParts) const;

        static bool equalsIgnoreCase(std::string_view a, std::string_view b) noexcept
        {
            return StringDetail::compareIgnoreCaseUtf8(a, b) == 0;
        }

        String left(size_t count) const
        {
            return m_data.substr(0, count);
        }

        String right(size_t count) const
        {
            return m_data.substr(m_data.size() > count ? m_data.size() - count : 0);
        }

        String first(size_t count) const
        {
            return left(count);
        }

        String last(size_t count) const
        {
            return right(count);
        }

        String mid(size_t pos, size_t count = std::string::npos) const
        {
            if (pos >= m_data.size())
                return {};

            return m_data.substr(pos, count);
        }

        String sliced(size_t pos, size_t count = std::string::npos) const
        {
            return mid(pos, count);
        }

        String chopped(size_t n) const
        {
            if (n >= m_data.size())
                return {};
            return m_data.substr(0, m_data.size() - n);
        }

        String& chop(size_t n) noexcept
        {
            if (n >= m_data.size())
                m_data.clear();
            else
                m_data.resize(m_data.size() - n);

            return *this;
        }

        String& truncate(size_t pos) noexcept
        {
            if (pos < m_data.size())
                m_data.resize(pos);

            return *this;
        }

        String& fill(char ch, size_t count = npos)
        {
            if (count != npos)
                m_data.resize(count);
            std::fill(m_data.begin(), m_data.end(), ch);
            return *this;
        }

        String repeated(size_t times) const
        {
            if (times == 0 || m_data.empty())
                return {};

            if (times > m_data.max_size() / m_data.size())
                return {};

            String result;
            result.reserve(m_data.size() * times);

            for (size_t i = 0; i < times; ++i)
                result.m_data.append(m_data);

            return result;
        }

        String leftJustified(size_t width, char fill = ' ', bool truncateText = false) const
        {
            const sizetype chars = StringDetail::codePointCountUtf8(m_data);
            if (chars >= width)
                return truncateText ? String(StringDetail::leftCodePointsUtf8(m_data, width)) : *this;

            String result(*this);
            result.m_data.append(width - chars, fill);
            return result;
        }

        String rightJustified(size_t width, char fill = ' ', bool truncateText = false) const
        {
            const sizetype chars = StringDetail::codePointCountUtf8(m_data);
            if (chars >= width)
                return truncateText ? String(StringDetail::leftCodePointsUtf8(m_data, width)) : *this;

            const sizetype pad = width - chars;
            String result;
            result.reserve(m_data.size() + pad);
            result.m_data.append(pad, fill);
            result.m_data.append(m_data);
            return result;
        }

        String arg(std::string_view value) const
        {
            int lowestMarker = -1;
            size_t markerLen = 0;

            for (size_t i = 0; i + 1 < m_data.size(); ++i)
            {
                if (m_data[i] == '%' && std::isdigit(static_cast<unsigned char>(m_data[i + 1])))
                {
                    int num = m_data[i + 1] - '0';
                    size_t len = 2;

                    if (i + 2 < m_data.size() && std::isdigit(static_cast<unsigned char>(m_data[i + 2])))
                    {
                        num = num * 10 + (m_data[i + 2] - '0');
                        len = 3;
                    }

                    if (num >= 1 && (lowestMarker == -1 || num < lowestMarker))
                    {
                        lowestMarker = num;
                        markerLen = len;
                    }
                }
            }

            if (lowestMarker < 0)
                return *this;

            std::string marker = "%" + std::to_string(lowestMarker);
            if (markerLen == 3 && lowestMarker < 10)
                marker = "%0" + std::to_string(lowestMarker);

            String result(*this);
            result.replace(marker, value);
            return result;
        }

        String arg(const String& value) const
        {
            return arg(value.toStdStringView());
        }

        String arg(StringView value) const;

        String arg(const char* value) const
        {
            return arg(std::string_view(value ? value : ""));
        }

        template <typename T, typename = std::enable_if_t<std::is_arithmetic_v<T>>> String arg(T value) const
        {
            return arg(String::number(value).toStdStringView());
        }

        String trimmed() const
        {
            return String(StringDetail::trimUtf8(m_data));
        }

        StringView trimmedView() const noexcept;

        String simplified() const
        {
            String result;
            result.reserve(m_data.size());
            bool inSpace = true;
            for (unsigned char ch : m_data)
            {
                if (std::isspace(ch))
                {
                    if (!inSpace)
                    {
                        result.m_data.push_back(' ');
                        inSpace = true;
                    }
                }
                else
                {
                    result.m_data.push_back(static_cast<char>(ch));
                    inSpace = false;
                }
            }
            if (!result.m_data.empty() && result.m_data.back() == ' ')
                result.m_data.pop_back();
            return result;
        }

        String toLower() const
        {
            return String(StringDetail::toLowerUtf8(m_data));
        }

        String toUpper() const
        {
            return String(StringDetail::toUpperUtf8(m_data));
        }

        String toCaseFolded() const
        {
            return String(StringDetail::toCaseFoldedUtf8(m_data));
        }

        String toHtmlEscaped() const
        {
            std::string out;
            out.reserve(m_data.size());
            for (char ch : m_data)
            {
                switch (ch)
                {
                    case '&': out.append("&amp;", 5); break;
                    case '<': out.append("&lt;", 4); break;
                    case '>': out.append("&gt;", 4); break;
                    case '"': out.append("&quot;", 6); break;
                    case '\'': out.append("&#39;", 5); break;
                    default: out.push_back(ch); break;
                }
            }
            return String(std::move(out));
        }

        // Searching

        static constexpr sizetype npos = std::string::npos;

        sizetype indexOf(char ch, sizetype from = 0, CaseSensitivity cs = CaseSensitive) const noexcept
        {
            if (cs == CaseSensitive)
                return m_data.find(ch, from);
            if (from >= m_data.size())
                return npos;
            const int target = std::tolower(static_cast<unsigned char>(ch));
            for (sizetype i = from; i < m_data.size(); ++i)
            {
                if (std::tolower(static_cast<unsigned char>(m_data[i])) == target)
                    return i;
            }
            return npos;
        }

        sizetype indexOf(std::string_view value, sizetype from = 0, CaseSensitivity cs = CaseSensitive) const
        {
            if (cs == CaseSensitive)
                return m_data.find(value, from);
            return StringDetail::findIgnoreCaseUtf8(m_data, value, from);
        }

        sizetype lastIndexOf(char ch, sizetype from = npos, CaseSensitivity cs = CaseSensitive) const noexcept
        {
            if (cs == CaseSensitive)
                return m_data.rfind(ch, from);
            if (m_data.empty())
                return npos;
            const sizetype start = std::min(from, m_data.size() - 1);
            const int target = std::tolower(static_cast<unsigned char>(ch));
            for (sizetype i = start + 1; i > 0; --i)
            {
                if (std::tolower(static_cast<unsigned char>(m_data[i - 1])) == target)
                    return i - 1;
            }
            return npos;
        }

        sizetype lastIndexOf(std::string_view value, sizetype from = npos, CaseSensitivity cs = CaseSensitive) const
        {
            if (cs == CaseSensitive)
                return m_data.rfind(value, from);
            return StringDetail::rfindIgnoreCaseUtf8(m_data, value, from);
        }

        // Modifying

        String& replace(char before, char after, CaseSensitivity cs = CaseSensitive) noexcept
        {
            if (cs == CaseSensitive)
            {
                if (before == after)
                    return *this;
                for (char& ch : m_data)
                {
                    if (ch == before)
                        ch = after;
                }
                return *this;
            }
            const int target = std::tolower(static_cast<unsigned char>(before));
            for (char& ch : m_data)
            {
                if (std::tolower(static_cast<unsigned char>(ch)) == target)
                    ch = after;
            }
            return *this;
        }

        String& replace(std::string_view before, std::string_view after, CaseSensitivity cs = CaseSensitive)
        {
            if (before.empty())
                return *this;

            if (cs == CaseSensitive)
            {
                size_t pos = 0;
                while ((pos = m_data.find(before, pos)) != npos)
                {
                    m_data.replace(pos, before.size(), after);
                    pos += after.size();
                }
                return *this;
            }

            sizetype pos = 0;
            sizetype matchedLen = 0;
            while ((pos = StringDetail::findIgnoreCaseUtf8(m_data, before, pos, &matchedLen)) != npos)
            {
                m_data.replace(pos, matchedLen, after);
                pos += after.size();
            }

            return *this;
        }

        String& remove(char ch, CaseSensitivity cs = CaseSensitive)
        {
            if (cs == CaseSensitive)
            {
                std::erase(m_data, ch);
                return *this;
            }
            const int target = std::tolower(static_cast<unsigned char>(ch));
            std::erase_if(m_data, [target](unsigned char c) { return std::tolower(c) == target; });
            return *this;
        }

        String& remove(std::string_view value, CaseSensitivity cs = CaseSensitive)
        {
            return replace(value, {}, cs);
        }

        String& insert(sizetype pos, std::string_view value)
        {
            if (pos > m_data.size())
                pos = m_data.size();

            m_data.insert(pos, value);
            return *this;
        }

        // Numeric conversion

        template <typename IntT> bool parseIntegral(IntT& result, int base = 10) const
        {
            if (base < 2 || base > 36)
                return false;

            String text = trimmed();
            if (text.isEmpty())
                return false;

            IntT value = 0;
            auto conversion = std::from_chars(text.m_data.data(), text.m_data.data() + text.m_data.size(), value, base);

            if (conversion.ec != std::errc{} || conversion.ptr != text.m_data.data() + text.m_data.size())
                return false;

            result = value;
            return true;
        }

        short toShort(bool* ok = nullptr, int base = 10) const
        {
            short result = 0;
            const bool valid = parseIntegral(result, base);
            if (ok)
                *ok = valid;
            return valid ? result : static_cast<short>(0);
        }

        unsigned short toUShort(bool* ok = nullptr, int base = 10) const
        {
            unsigned short result = 0;
            const bool valid = parseIntegral(result, base);
            if (ok)
                *ok = valid;
            return valid ? result : static_cast<unsigned short>(0);
        }

        int toInt(bool* ok = nullptr, int base = 10) const
        {
            int result = 0;
            const bool valid = parseIntegral(result, base);
            if (ok)
                *ok = valid;
            return valid ? result : 0;
        }

        unsigned int toUInt(bool* ok = nullptr, int base = 10) const
        {
            unsigned int result = 0;
            const bool valid = parseIntegral(result, base);
            if (ok)
                *ok = valid;
            return valid ? result : 0u;
        }

        long long toLongLong(bool* ok = nullptr, int base = 10) const
        {
            long long result = 0;
            const bool valid = parseIntegral(result, base);
            if (ok)
                *ok = valid;
            return valid ? result : 0LL;
        }

        unsigned long long toULongLong(bool* ok = nullptr, int base = 10) const
        {
            unsigned long long result = 0;
            const bool valid = parseIntegral(result, base);
            if (ok)
                *ok = valid;
            return valid ? result : 0ULL;
        }

        bool toDouble(double& result) const
        {
            String text = trimmed();

            if (text.isEmpty())
                return false;

            if (std::isspace(static_cast<unsigned char>(text[0])))
                return false;

            std::istringstream stream(text.toStdString());
            stream.imbue(std::locale::classic());

            double value = 0.0;
            stream >> value;

            if (stream.fail() || !stream.eof() || !std::isfinite(value))
                return false;

            result = value;
            return true;
        }

        double toDouble() const
        {
            double result = 0;
            toDouble(result);
            return result;
        }

        double toDouble(bool* ok) const
        {
            double result = 0.0;
            const bool valid = toDouble(result);
            if (ok)
                *ok = valid;
            return valid ? result : 0.0;
        }

        bool toFloat(float& result) const
        {
            double value;

            if (!toDouble(value) || value > std::numeric_limits<float>::max() ||
                value < -std::numeric_limits<float>::max())
                return false;

            result = static_cast<float>(value);
            return true;
        }

        float toFloat() const
        {
            float result = 0.0f;
            toFloat(result);
            return result;
        }

        float toFloat(bool* ok) const
        {
            float result = 0.0f;
            const bool valid = toFloat(result);
            if (ok)
                *ok = valid;
            return valid ? result : 0.0f;
        }

        bool isNumber() const
        {
            double result;
            return toDouble(result);
        }

        // Number formatting

        template <typename T> static String number(T value, int base = 10)
        {
            static_assert(std::is_integral_v<T>, "String::number requires an integral type");

            if (base < 2 || base > 36)
                return {};

            if constexpr (std::is_same_v<std::remove_cv_t<T>, bool>)
            {
                return value ? String("1") : String("0");
            }
            else
            {
                char buffer[std::numeric_limits<T>::digits + 2];

                auto conversion = std::to_chars(buffer, buffer + sizeof(buffer), value, base);

                if (conversion.ec != std::errc{})
                    return {};

                return String(std::string(buffer, conversion.ptr));
            }
        }

        static String number(double value, int precision = 6)
        {
            if (!std::isfinite(value) || precision < 0)
                return {};

            std::ostringstream stream;
            stream.imbue(std::locale::classic());
            stream << std::setprecision(precision) << value;

            return String(stream.str());
        }

        StringList
        split(std::string_view separator, SplitBehavior behavior = KeepEmptyParts, bool caseSensitive = true) const;

        StringList split(char separator, SplitBehavior behavior = KeepEmptyParts, bool caseSensitive = true) const;

        StringList
        split(std::string_view separator, Kite::SplitBehavior behavior, CaseSensitivity cs = CaseSensitive) const;

        StringList split(char separator, Kite::SplitBehavior behavior, CaseSensitivity cs = CaseSensitive) const;

        bool operator==(char ch) const noexcept
        {
            return m_data.size() == 1 && m_data[0] == ch;
        }

        bool operator!=(char ch) const noexcept
        {
            return !(*this == ch);
        }

        bool operator==(char8_t ch) const noexcept
        {
            return m_data.size() == 1 && m_data[0] == static_cast<char>(ch);
        }

        bool operator!=(char8_t ch) const noexcept
        {
            return !(*this == ch);
        }

        bool operator<(const String& other) const noexcept
        {
            return m_data < other.m_data;
        }

        bool operator<=(const String& other) const noexcept
        {
            return m_data <= other.m_data;
        }

        bool operator>(const String& other) const noexcept
        {
            return m_data > other.m_data;
        }

        bool operator>=(const String& other) const noexcept
        {
            return m_data >= other.m_data;
        }
    };

    inline std::ostream& operator<<(std::ostream& os, const String& s)
    {
        return os << s.toStdStringView();
    }

    inline std::istream& getline(std::istream& is, String& s, char delim = '\n')
    {
        s.clear();
        char ch = '\0';
        bool readAny = false;
        while (is.get(ch))
        {
            readAny = true;
            if (ch == delim)
                break;
            s.append(ch);
        }
        if (!readAny && is.eof())
            is.setstate(std::ios::failbit);
        return is;
    }

    inline bool operator==(char lhs, const String& rhs) noexcept
    {
        return rhs == lhs;
    }

    inline bool operator!=(char lhs, const String& rhs) noexcept
    {
        return !(rhs == lhs);
    }

    inline bool operator==(char8_t lhs, const String& rhs) noexcept
    {
        return rhs == lhs;
    }

    inline bool operator!=(char8_t lhs, const String& rhs) noexcept
    {
        return !(rhs == lhs);
    }

    inline String operator+(char lhs, const String& rhs)
    {
        String out(1, lhs);
        out.append(rhs.toStdStringView());
        return out;
    }

    inline String operator+(const char* lhs, const String& rhs)
    {
        String out(lhs ? lhs : "");
        out.append(rhs.toStdStringView());
        return out;
    }

    inline String operator+(std::string_view lhs, const String& rhs)
    {
        String out(lhs);
        out.append(rhs.toStdStringView());
        return out;
    }

    /// @brief Non-owning zero-copy UTF-8 string view for read-only function parameters.
    ///
    /// @code
    /// void logMessage(StringView msg) { println("[LOG] {}", msg.trimmed()); }
    /// logMessage("  ready  "); // zero heap allocations
    /// @endcode
    class StringView
    {
    public:
        using value_type = char;
        using const_iterator = std::string_view::const_iterator;
        static constexpr sizetype npos = std::string_view::npos;

        constexpr StringView() noexcept = default;

        constexpr StringView(std::string_view sv) noexcept : sv(sv) {}

        StringView(const std::string& str) noexcept : sv(str) {}

        constexpr StringView(const char* str) noexcept : sv(str ? str : "") {}

        constexpr StringView(const char* ptr, sizetype len) noexcept : sv(ptr ? ptr : "", ptr ? len : 0) {}

        StringView(const String& str) noexcept : sv(str.toStdStringView()) {}

        constexpr operator std::string_view() const noexcept
        {
            return sv;
        }

        constexpr std::string_view toStdStringView() const noexcept
        {
            return sv;
        }

        constexpr std::string_view view() const noexcept
        {
            return sv;
        }

        constexpr sizetype size() const noexcept
        {
            return sv.size();
        }

        constexpr sizetype length() const noexcept
        {
            return sv.size();
        }

        constexpr sizetype charCount() const noexcept
        {
            return StringDetail::codePointCountUtf8(sv);
        }

        constexpr bool isValidUtf8() const noexcept
        {
            return StringDetail::isValidUtf8(sv);
        }

        constexpr int count() const noexcept
        {
            return static_cast<int>(sv.size());
        }

        constexpr bool isEmpty() const noexcept
        {
            return sv.empty();
        }

        constexpr bool isBlank() const noexcept
        {
            return trimmed().isEmpty();
        }

        constexpr const char* data() const noexcept
        {
            return sv.data();
        }

        constexpr char operator[](sizetype index) const noexcept
        {
            return sv[index];
        }

        constexpr char at(sizetype index) const
        {
            return sv.at(index);
        }

        constexpr StringView charAtByte(sizetype bytePos) const
        {
            if (bytePos >= sv.size())
                throw std::out_of_range("StringView::charAtByte: byte index out of range");
            const auto b = static_cast<uint8>(sv[bytePos]);
            const sizetype len = (b < 0x80u) ? 1 : StringDetail::decodeUtf8(sv, bytePos).len;
            return StringView(sv.data() + bytePos, len);
        }

        constexpr StringView charAt(sizetype charIndex) const
        {
            sizetype idx = 0;
            for (sizetype pos = 0; pos < sv.size();)
            {
                const auto b = static_cast<uint8>(sv[pos]);
                const sizetype len = (b < 0x80u) ? 1 : StringDetail::decodeUtf8(sv, pos).len;
                if (idx == charIndex)
                    return StringView(sv.data() + pos, len);
                ++idx;
                pos += len;
            }
            throw std::out_of_range("StringView::charAt: character index out of range");
        }

        constexpr StringView firstChar() const noexcept
        {
            if (sv.empty())
                return {};
            const auto b = static_cast<uint8>(sv.front());
            const sizetype len = (b < 0x80u) ? 1 : StringDetail::decodeUtf8(sv, 0).len;
            return StringView(sv.data(), len);
        }

        constexpr StringView lastChar() const noexcept
        {
            if (sv.empty())
                return {};
            sizetype pos = sv.size() - 1;
            while (pos > 0 && (static_cast<uint8>(sv[pos]) & 0xC0u) == 0x80u)
                --pos;
            const auto b = static_cast<uint8>(sv[pos]);
            const sizetype len = (b < 0x80u) ? 1 : StringDetail::decodeUtf8(sv, pos).len;
            return (pos + len == sv.size()) ? StringView(sv.data() + pos, len)
                                             : StringView(sv.data() + sv.size() - 1, 1);
        }

        struct Utf8CharView
        {
            std::string_view sv;

            struct Iterator
            {
                std::string_view sv;
                sizetype pos = 0;

                constexpr StringView operator*() const noexcept
                {
                    if (pos >= sv.size())
                        return {};
                    const auto b = static_cast<uint8>(sv[pos]);
                    const sizetype len = (b < 0x80u) ? 1 : StringDetail::decodeUtf8(sv, pos).len;
                    return StringView(sv.data() + pos, len);
                }

                constexpr Iterator& operator++() noexcept
                {
                    if (pos < sv.size())
                    {
                        const auto b = static_cast<uint8>(sv[pos]);
                        pos += (b < 0x80u) ? 1 : StringDetail::decodeUtf8(sv, pos).len;
                    }
                    return *this;
                }

                constexpr bool operator!=(const Iterator& other) const noexcept
                {
                    return pos != other.pos;
                }

                constexpr bool operator==(const Iterator& other) const noexcept
                {
                    return pos == other.pos;
                }
            };

            constexpr Iterator begin() const noexcept { return Iterator{sv, 0}; }
            constexpr Iterator end() const noexcept { return Iterator{sv, sv.size()}; }
            constexpr bool empty() const noexcept { return sv.empty(); }
            constexpr bool isEmpty() const noexcept { return sv.empty(); }
            constexpr sizetype count() const noexcept { return StringDetail::codePointCountUtf8(sv); }
            template <typename CheckPred>
                requires std::predicate<CheckPred, StringView>
            constexpr sizetype count(CheckPred checkPred) const
            {
                sizetype total = 0;
                for (StringView ch : *this)
                    if (checkPred(ch))
                        ++total;
                return total;
            }
            constexpr sizetype size() const noexcept { return count(); }
            constexpr StringView at(sizetype charIndex) const { return StringView(sv).charAt(charIndex); }
            constexpr StringView operator[](sizetype charIndex) const { return at(charIndex); }
            constexpr StringView atByte(sizetype bytePos) const { return StringView(sv).charAtByte(bytePos); }
            constexpr StringView first() const noexcept { return StringView(sv).firstChar(); }
            constexpr StringView last() const noexcept { return StringView(sv).lastChar(); }

            template <typename Pred>
                requires std::predicate<Pred, StringView>
            auto where(Pred pred) const;
            auto trimmed() const;
            auto skip(sizetype countToSkip) const;
            auto limit(sizetype maxCount) const;
            template <typename WhilePred>
                requires std::predicate<WhilePred, StringView>
            auto takeWhile(WhilePred whilePred) const;
            template <typename SkipPred>
                requires std::predicate<SkipPred, StringView>
            auto skipWhile(SkipPred skipPred) const;
            template <typename InspectFn>
                requires std::invocable<InspectFn, StringView>
            auto inspect(InspectFn fn) const;
            auto inspect(StringView tag = {}) const;
            template <typename... Projs>
                requires(sizeof...(Projs) >= 1)
            auto select(Projs... projs) const;
            template <typename CheckPred>
                requires std::predicate<CheckPred, StringView>
            bool any(CheckPred checkPred) const;
            template <typename CheckPred>
                requires std::predicate<CheckPred, StringView>
            bool all(CheckPred checkPred) const;
            String join(StringView separator = {}) const;
            StringList toList() const;

            constexpr StringView left(sizetype charCount) const noexcept
            {
                return StringView(StringDetail::leftCodePointsUtf8(sv, charCount));
            }

            constexpr StringView right(sizetype charCount) const noexcept
            {
                const sizetype total = count();
                if (charCount >= total)
                    return StringView(sv);
                const StringView prefix = left(total - charCount);
                return StringView(sv.substr(prefix.size()));
            }

            constexpr StringView first(sizetype charCount) const noexcept
            {
                return left(charCount);
            }

            constexpr StringView last(sizetype charCount) const noexcept
            {
                return right(charCount);
            }

            constexpr StringView sliced(sizetype charPos, sizetype charCount = npos) const noexcept
            {
                const sizetype total = count();
                if (charPos >= total || charCount == 0)
                    return {};
                const StringView prefix = left(charPos);
                const std::string_view rest = sv.substr(prefix.size());
                return (charCount == npos) ? StringView(rest)
                                           : StringView(StringDetail::leftCodePointsUtf8(rest, charCount));
            }

            constexpr sizetype indexOf(
                StringView needle, sizetype fromChar = 0, CaseSensitivity cs = CaseSensitive
            ) const noexcept
            {
                const sizetype total = count();
                if (fromChar > total)
                    return npos;
                if (needle.isEmpty())
                    return fromChar;
                const sizetype byteStart = left(fromChar).size();
                const sizetype foundByte = (cs == CaseSensitive)
                                               ? sv.find(needle.sv, byteStart)
                                               : StringDetail::findIgnoreCaseUtf8(sv, needle.sv, byteStart);
                if (foundByte == std::string_view::npos)
                    return npos;
                return StringDetail::codePointCountUtf8(sv.substr(0, foundByte));
            }

            constexpr sizetype indexOf(StringView needle, CaseSensitivity cs) const noexcept
            {
                return indexOf(needle, 0, cs);
            }

            constexpr sizetype lastIndexOf(
                StringView needle, sizetype fromChar = npos, CaseSensitivity cs = CaseSensitive
            ) const noexcept
            {
                const sizetype total = count();
                if (needle.isEmpty())
                    return std::min(fromChar, total);
                if (sv.empty())
                    return npos;
                const sizetype byteLimit =
                    (fromChar >= total) ? (sv.size() - 1) : left(fromChar).size();
                const sizetype foundByte = (cs == CaseSensitive)
                                               ? sv.rfind(needle.sv, byteLimit)
                                               : StringDetail::rfindIgnoreCaseUtf8(sv, needle.sv, byteLimit);
                if (foundByte == std::string_view::npos)
                    return npos;
                return StringDetail::codePointCountUtf8(sv.substr(0, foundByte));
            }

            constexpr sizetype lastIndexOf(StringView needle, CaseSensitivity cs) const noexcept
            {
                return lastIndexOf(needle, npos, cs);
            }
        };

        constexpr Utf8CharView chars() const noexcept
        {
            return Utf8CharView{sv};
        }

        constexpr char first() const noexcept
        {
            return sv.front();
        }

        constexpr char last() const noexcept
        {
            return sv.back();
        }

        constexpr const_iterator begin() const noexcept
        {
            return sv.begin();
        }

        constexpr const_iterator end() const noexcept
        {
            return sv.end();
        }

        constexpr StringView sliced(sizetype pos, sizetype len = std::string_view::npos) const noexcept
        {
            return (pos >= sv.size()) ? StringView{} : StringView(sv.substr(pos, len));
        }

        constexpr StringView mid(sizetype pos, sizetype len = std::string_view::npos) const noexcept
        {
            return sliced(pos, len);
        }

        constexpr StringView left(sizetype n) const noexcept
        {
            return StringView(sv.substr(0, n));
        }

        constexpr StringView right(sizetype n) const noexcept
        {
            return (n >= sv.size()) ? *this : StringView(sv.substr(sv.size() - n));
        }

        constexpr StringView first(sizetype n) const noexcept
        {
            return left(n);
        }

        constexpr StringView last(sizetype n) const noexcept
        {
            return right(n);
        }

        constexpr StringView chopped(sizetype n) const noexcept
        {
            return (n >= sv.size()) ? StringView{} : StringView(sv.substr(0, sv.size() - n));
        }

        constexpr void chop(sizetype n) noexcept
        {
            sv = (n >= sv.size()) ? std::string_view{} : sv.substr(0, sv.size() - n);
        }

        String toLower() const;
        String toUpper() const;

        constexpr uint32 firstCodePoint() const noexcept
        {
            if (sv.empty())
                return 0;
            const StringDetail::Utf8Step st = StringDetail::decodeUtf8(sv, 0);
            return (st.len == 1 && st.cp >= 0x100u) ? 0u : st.cp;
        }

        constexpr bool isDigit() const noexcept
        {
            const uint32 cp = firstCodePoint();
            return cp >= '0' && cp <= '9';
        }

        constexpr bool isSpace() const noexcept
        {
            const uint32 cp = firstCodePoint();
            return cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r' || cp == '\v' || cp == '\f' || cp == 0x00A0u;
        }

        constexpr bool isLetter() const noexcept
        {
            const uint32 cp = firstCodePoint();
            if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z'))
                return true;
            if (cp >= 0x00C0u && cp <= 0x024Fu && cp != 0x00D7u && cp != 0x00F7u)
                return true;
            if (cp >= 0x0386u && cp <= 0x03CEu && cp != 0x03A2u)
                return true;
            if (cp >= 0x0400u && cp <= 0x04FFu)
                return true;
            if (cp >= 0x0590u && cp <= 0x05FFu) // Hebrew
                return true;
            if ((cp >= 0x0600u && cp <= 0x06FFu) || (cp >= 0x0750u && cp <= 0x077Fu) || (cp >= 0x08A0u && cp <= 0x08FFu)) // Arabic / Persian
                return true;
            return false;
        }

        constexpr bool isAlphaNumeric() const noexcept
        {
            return isLetter() || isDigit();
        }

        constexpr void truncate(sizetype n) noexcept
        {
            if (n < sv.size())
                sv = sv.substr(0, n);
        }

        constexpr StringView trimmed() const noexcept
        {
            sizetype start = 0;
            while (start < sv.size() && (sv[start] == ' ' || sv[start] == '\t' || sv[start] == '\n' ||
                                         sv[start] == '\r' || sv[start] == '\v' || sv[start] == '\f'))
                ++start;
            sizetype endPos = sv.size();
            while (endPos > start && (sv[endPos - 1] == ' ' || sv[endPos - 1] == '\t' || sv[endPos - 1] == '\n' ||
                                      sv[endPos - 1] == '\r' || sv[endPos - 1] == '\v' || sv[endPos - 1] == '\f'))
                --endPos;
            return StringView(sv.substr(start, endPos - start));
        }

        String simplified() const
        {
            return String(sv).simplified();
        }

        constexpr bool startsWith(char ch) const noexcept
        {
            return !sv.empty() && sv.front() == ch;
        }

        constexpr bool endsWith(char ch) const noexcept
        {
            return !sv.empty() && sv.back() == ch;
        }

        constexpr bool startsWith(StringView prefix) const noexcept
        {
            return sv.starts_with(prefix.sv);
        }

        constexpr bool endsWith(StringView suffix) const noexcept
        {
            return sv.ends_with(suffix.sv);
        }

        constexpr sizetype indexOf(char ch, sizetype from = 0) const noexcept
        {
            return sv.find(ch, from);
        }

        constexpr sizetype indexOf(StringView needle, sizetype from = 0) const noexcept
        {
            return sv.find(needle.sv, from);
        }

        constexpr sizetype lastIndexOf(char ch, sizetype from = npos) const noexcept
        {
            return sv.rfind(ch, from);
        }

        constexpr sizetype lastIndexOf(StringView needle, sizetype from = npos) const noexcept
        {
            return sv.rfind(needle.sv, from);
        }

        constexpr bool contains(StringView needle) const noexcept
        {
            return sv.find(needle.sv) != std::string_view::npos;
        }

        constexpr bool contains(char ch) const noexcept
        {
            return sv.find(ch) != std::string_view::npos;
        }

        bool startsWith(char ch, CaseSensitivity cs) const noexcept
        {
            if (cs == CaseSensitive)
                return startsWith(ch);
            return !sv.empty() &&
                   std::tolower(static_cast<unsigned char>(sv.front())) == std::tolower(static_cast<unsigned char>(ch));
        }

        bool startsWith(StringView prefix, CaseSensitivity cs) const noexcept
        {
            if (cs == CaseSensitive)
                return startsWith(prefix);
            return StringDetail::startsWithIgnoreCaseUtf8(sv, prefix.sv);
        }

        bool endsWith(char ch, CaseSensitivity cs) const noexcept
        {
            if (cs == CaseSensitive)
                return endsWith(ch);
            return !sv.empty() &&
                   std::tolower(static_cast<unsigned char>(sv.back())) == std::tolower(static_cast<unsigned char>(ch));
        }

        bool endsWith(StringView suffix, CaseSensitivity cs) const noexcept
        {
            if (cs == CaseSensitive)
                return endsWith(suffix);
            return StringDetail::endsWithIgnoreCaseUtf8(sv, suffix.sv);
        }

        bool contains(StringView needle, CaseSensitivity cs) const noexcept
        {
            if (cs == CaseSensitive)
                return contains(needle);
            return StringDetail::findIgnoreCaseUtf8(sv, needle.sv, 0) != std::string_view::npos;
        }

        bool contains(char ch, CaseSensitivity cs) const noexcept
        {
            if (cs == CaseSensitive)
                return contains(ch);
            const int target = std::tolower(static_cast<unsigned char>(ch));
            return std::any_of(sv.begin(), sv.end(), [target](unsigned char c) { return std::tolower(c) == target; });
        }

        constexpr sizetype indexOf(char ch, sizetype from, CaseSensitivity cs) const noexcept
        {
            if (cs == CaseSensitive)
                return sv.find(ch, from);
            if (from >= sv.size())
                return npos;
            const auto target = static_cast<uint8>(ch);
            const uint32 foldedTarget = (target >= 'A' && target <= 'Z') ? (target + 32u) : target;
            for (sizetype i = from; i < sv.size(); ++i)
            {
                const auto b = static_cast<uint8>(sv[i]);
                const uint32 fb = (b >= 'A' && b <= 'Z') ? (b + 32u) : b;
                if (fb == foldedTarget)
                    return i;
            }
            return npos;
        }

        constexpr sizetype indexOf(char ch, CaseSensitivity cs) const noexcept
        {
            return indexOf(ch, 0, cs);
        }

        constexpr sizetype indexOf(StringView value, sizetype from, CaseSensitivity cs) const noexcept
        {
            if (cs == CaseSensitive)
                return sv.find(value.sv, from);
            return StringDetail::findIgnoreCaseUtf8(sv, value.sv, from);
        }

        constexpr sizetype indexOf(StringView value, CaseSensitivity cs) const noexcept
        {
            return indexOf(value, 0, cs);
        }

        constexpr sizetype lastIndexOf(char ch, sizetype from, CaseSensitivity cs) const noexcept
        {
            if (cs == CaseSensitive)
                return sv.rfind(ch, from);
            if (sv.empty())
                return npos;
            const sizetype start = std::min(from, sv.size() - 1);
            const auto target = static_cast<uint8>(ch);
            const uint32 foldedTarget = (target >= 'A' && target <= 'Z') ? (target + 32u) : target;
            for (sizetype i = start + 1; i > 0; --i)
            {
                const auto b = static_cast<uint8>(sv[i - 1]);
                const uint32 fb = (b >= 'A' && b <= 'Z') ? (b + 32u) : b;
                if (fb == foldedTarget)
                    return i - 1;
            }
            return npos;
        }

        constexpr sizetype lastIndexOf(char ch, CaseSensitivity cs) const noexcept
        {
            return lastIndexOf(ch, npos, cs);
        }

        constexpr sizetype lastIndexOf(StringView value, sizetype from, CaseSensitivity cs) const noexcept
        {
            if (cs == CaseSensitive)
                return sv.rfind(value.sv, from);
            return StringDetail::rfindIgnoreCaseUtf8(sv, value.sv, from);
        }

        constexpr sizetype lastIndexOf(StringView value, CaseSensitivity cs) const noexcept
        {
            return lastIndexOf(value, npos, cs);
        }

        int compare(StringView other, CaseSensitivity cs = CaseSensitive) const noexcept
        {
            return String::compare(sv, other.sv, cs);
        }

        bool equalsIgnoreCase(StringView other) const noexcept
        {
            return String::equalsIgnoreCase(sv, other.sv);
        }

        bool matchesWildcard(StringView pattern, CaseSensitivity cs = CaseSensitive) const noexcept
        {
            const std::string_view pat = pattern.sv;
            sizetype ti = 0;
            sizetype pi = 0;
            sizetype starIdx = npos;
            sizetype matchIdx = 0;

            while (ti < sv.size())
            {
                const StringDetail::Utf8Step ts = StringDetail::decodeUtf8(sv, ti);
                if (pi < pat.size())
                {
                    if (pat[pi] == '?')
                    {
                        ti += ts.len;
                        ++pi;
                        continue;
                    }
                    if (pat[pi] != '*')
                    {
                        const StringDetail::Utf8Step ps = StringDetail::decodeUtf8(pat, pi);
                        const bool eq = (cs == CaseSensitive)
                                            ? (ts.cp == ps.cp && ts.len == ps.len)
                                            : (StringDetail::foldCodePoint(ts.cp) == StringDetail::foldCodePoint(ps.cp));
                        if (eq)
                        {
                            ti += ts.len;
                            pi += ps.len;
                            continue;
                        }
                    }
                }
                if (pi < pat.size() && pat[pi] == '*')
                {
                    starIdx = pi++;
                    matchIdx = ti;
                }
                else if (starIdx != npos)
                {
                    pi = starIdx + 1;
                    matchIdx += StringDetail::decodeUtf8(sv, matchIdx).len;
                    ti = matchIdx;
                }
                else
                {
                    return false;
                }
            }

            while (pi < pat.size() && pat[pi] == '*')
                ++pi;

            return pi == pat.size();
        }

        String toString() const
        {
            return String(sv);
        }

        inline ByteArray toByteArray() const;
        inline ByteArrayView toByteArrayView() const noexcept;

        int toInt(bool* ok = nullptr, int base = 10) const noexcept
        {
            const StringView t = trimmed();
            int result = 0;
            if (t.isEmpty() || base < 2 || base > 36)
            {
                if (ok)
                    *ok = false;
                return 0;
            }
            const auto [ptr, ec] = std::from_chars(t.data(), t.data() + t.size(), result, base);
            const bool valid = (ec == std::errc{} && ptr == t.data() + t.size());
            if (ok)
                *ok = valid;
            return valid ? result : 0;
        }

        unsigned int toUInt(bool* ok = nullptr, int base = 10) const noexcept
        {
            const StringView t = trimmed();
            unsigned int result = 0;
            if (t.isEmpty() || t.startsWith('-') || base < 2 || base > 36)
            {
                if (ok)
                    *ok = false;
                return 0u;
            }
            const auto [ptr, ec] = std::from_chars(t.data(), t.data() + t.size(), result, base);
            const bool valid = (ec == std::errc{} && ptr == t.data() + t.size());
            if (ok)
                *ok = valid;
            return valid ? result : 0u;
        }

        long long toLongLong(bool* ok = nullptr, int base = 10) const noexcept
        {
            const StringView t = trimmed();
            long long result = 0;
            if (t.isEmpty() || base < 2 || base > 36)
            {
                if (ok)
                    *ok = false;
                return 0;
            }
            const auto [ptr, ec] = std::from_chars(t.data(), t.data() + t.size(), result, base);
            const bool valid = (ec == std::errc{} && ptr == t.data() + t.size());
            if (ok)
                *ok = valid;
            return valid ? result : 0;
        }

        unsigned long long toULongLong(bool* ok = nullptr, int base = 10) const noexcept
        {
            const StringView t = trimmed();
            unsigned long long result = 0;
            if (t.isEmpty() || t.startsWith('-') || base < 2 || base > 36)
            {
                if (ok)
                    *ok = false;
                return 0ull;
            }
            const auto [ptr, ec] = std::from_chars(t.data(), t.data() + t.size(), result, base);
            const bool valid = (ec == std::errc{} && ptr == t.data() + t.size());
            if (ok)
                *ok = valid;
            return valid ? result : 0ull;
        }

        double toDouble(bool* ok = nullptr) const
        {
            const StringView t = trimmed();
            double result = 0.0;
            if (t.isEmpty())
            {
                if (ok)
                    *ok = false;
                return 0.0;
            }
            const auto [ptr, ec] = std::from_chars(t.data(), t.data() + t.size(), result);
            const bool valid = (ec == std::errc{} && ptr == t.data() + t.size());
            if (ok)
                *ok = valid;
            return valid ? result : 0.0;
        }

        StringViewList split(char separator, String::SplitBehavior behavior = String::KeepEmptyParts) const;
        StringViewList splitLines(String::SplitBehavior behavior = String::KeepEmptyParts) const;

        constexpr SplitPair<StringView> splitOnce(char separator) const noexcept
        {
            const sizetype pos = sv.find(separator);
            if (pos == std::string_view::npos)
                return SplitPair<StringView>{StringView(sv), StringView{}, false};
            return SplitPair<StringView>{StringView(sv.substr(0, pos)), StringView(sv.substr(pos + 1)), true};
        }

        constexpr SplitPair<StringView> splitOnce(StringView separator) const noexcept
        {
            if (separator.isEmpty())
                return SplitPair<StringView>{StringView(sv), StringView{}, false};
            const sizetype pos = sv.find(separator.sv);
            if (pos == std::string_view::npos)
                return SplitPair<StringView>{StringView(sv), StringView{}, false};
            return SplitPair<StringView>{StringView(sv.substr(0, pos)), StringView(sv.substr(pos + separator.size())), true};
        }

        constexpr SplitPair<StringView> splitOnceAny(StringView chars) const noexcept
        {
            if (chars.isEmpty())
                return SplitPair<StringView>{StringView(sv), StringView{}, false};
            const sizetype pos = sv.find_first_of(chars.sv);
            if (pos == std::string_view::npos)
                return SplitPair<StringView>{StringView(sv), StringView{}, false};
            return SplitPair<StringView>{StringView(sv.substr(0, pos)), StringView(sv.substr(pos + 1)), true};
        }

        class SplitViewRange;
        class SplitAnyViewRange;
        class LineViewRange;
        /// @brief Lazily splits this view into non-owning `StringView` tokens without heap allocations.
        /// @note Supports `.where(...)`, `.trimmed()`, `.skip(n)`, `.limit(n)`, `.select(...)`, `.first()`, and `.toList()`.
        /// Place `.where(...)` before `.select(...)` when filtering on the raw token text or `Item.index`.
        SplitViewRange splitView(char separator, String::SplitBehavior behavior = String::KeepEmptyParts) const noexcept;
        /// @overload
        SplitViewRange splitView(StringView separator, String::SplitBehavior behavior = String::KeepEmptyParts) const noexcept;
        /// @brief Lazily splits this view on any character from `separators` without heap allocations.
        SplitAnyViewRange splitViewAny(StringView separators, String::SplitBehavior behavior = String::KeepEmptyParts) const noexcept;
        /// @brief Lazily iterates over lines (`\n` or `\r\n`) in this view without heap allocations.
        LineViewRange lineViews(String::SplitBehavior behavior = String::KeepEmptyParts) const noexcept;

        constexpr std::strong_ordering operator<=>(StringView other) const noexcept
        {
            return sv <=> other.sv;
        }

        constexpr bool operator==(StringView other) const noexcept
        {
            return sv == other.sv;
        }

        constexpr bool operator!=(StringView other) const noexcept
        {
            return sv != other.sv;
        }

        bool operator==(const String& other) const noexcept
        {
            return sv == other.toStdStringView();
        }

        bool operator!=(const String& other) const noexcept
        {
            return sv != other.toStdStringView();
        }

        constexpr bool operator==(const char* other) const noexcept
        {
            return sv == (other ? std::string_view(other) : std::string_view{});
        }

        constexpr bool operator!=(const char* other) const noexcept
        {
            return !(*this == other);
        }

        constexpr bool operator==(char ch) const noexcept
        {
            return sv.size() == 1 && sv[0] == ch;
        }

        constexpr bool operator!=(char ch) const noexcept
        {
            return !(*this == ch);
        }

        constexpr bool operator==(char8_t ch) const noexcept
        {
            return sv.size() == 1 && sv[0] == static_cast<char>(ch);
        }

        constexpr bool operator!=(char8_t ch) const noexcept
        {
            return !(*this == ch);
        }

    private:
        std::string_view sv;
    };

    constexpr bool operator==(char lhs, StringView rhs) noexcept
    {
        return rhs == lhs;
    }

    constexpr bool operator!=(char lhs, StringView rhs) noexcept
    {
        return !(rhs == lhs);
    }

    constexpr bool operator==(char8_t lhs, StringView rhs) noexcept
    {
        return rhs == lhs;
    }

    constexpr bool operator!=(char8_t lhs, StringView rhs) noexcept
    {
        return !(rhs == lhs);
    }

    inline String String::arg(StringView value) const
    {
        return arg(value.toStdStringView());
    }

    /// @brief Zero-copy list of StringView slices produced by String::splitView().
    ///
    /// @code
    /// String line = "alpha,beta,gamma";
    /// for (StringView token : line.splitView(','))
    ///     println("Token: {}", token);
    /// @endcode
    class StringViewList
    {
    public:
        using value_type = StringView;
        using const_iterator = std::vector<StringView>::const_iterator;
        using iterator = std::vector<StringView>::iterator;

        StringViewList() = default;

        void reserve(sizetype n)
        {
            items.reserve(n);
        }

        void append(StringView item)
        {
            items.push_back(item);
        }

        void clear() noexcept
        {
            items.clear();
        }

        sizetype size() const noexcept
        {
            return items.size();
        }

        int count() const noexcept
        {
            return static_cast<int>(items.size());
        }

        bool isEmpty() const noexcept
        {
            return items.empty();
        }

        StringView operator[](sizetype index) const noexcept
        {
            return items[index];
        }

        StringView at(sizetype index) const
        {
            return items.at(index);
        }

        StringView first() const noexcept
        {
            return items.front();
        }

        StringView last() const noexcept
        {
            return items.back();
        }

        const_iterator begin() const noexcept
        {
            return items.begin();
        }

        const_iterator end() const noexcept
        {
            return items.end();
        }

        iterator begin() noexcept
        {
            return items.begin();
        }

        iterator end() noexcept
        {
            return items.end();
        }

        template <typename Pred>
            requires std::predicate<Pred, StringView>
        StringViewList where(Pred pred) const
        {
            StringViewList out;
            Detail::QueryIndexScope idxScope(0);
            for (sizetype i = 0; i < items.size(); ++i)
            {
                Detail::currentQueryIndexSlot() = i;
                if (pred(items[i]))
                    out.append(items[i]);
            }
            return out;
        }

        StringViewList limit(sizetype maxCount) const
        {
            StringViewList out;
            const sizetype n = maxCount < items.size() ? maxCount : items.size();
            out.reserve(n);
            for (sizetype i = 0; i < n; ++i)
                out.append(items[i]);
            return out;
        }

        StringList toStringList() const;
        StringList toList() const;

    private:
        std::vector<StringView> items;
    };

    inline StringView String::view() const noexcept
    {
        return StringView(std::string_view(m_data));
    }

    inline StringView String::trimmedView() const noexcept
    {
        return view().trimmed();
    }

    inline StringView String::charAt(sizetype charIndex) const
    {
        return view().charAt(charIndex);
    }

    inline StringView String::charAtByte(sizetype bytePos) const
    {
        return view().charAtByte(bytePos);
    }

    inline StringView String::firstChar() const noexcept
    {
        return view().firstChar();
    }

    inline StringView String::lastChar() const noexcept
    {
        return view().lastChar();
    }

    inline auto String::chars() const noexcept
    {
        return view().chars();
    }

    inline StringView String::leftChars(sizetype count) const noexcept
    {
        return view().chars().left(count);
    }

    inline StringView String::rightChars(sizetype count) const noexcept
    {
        return view().chars().right(count);
    }

    inline StringView String::slicedChars(sizetype charPos, sizetype count) const noexcept
    {
        return view().chars().sliced(charPos, count);
    }

    inline String String::capitalized() const
    {
        if (isEmpty())
            return {};
        const StringView first = firstChar();
        return first.toUpper() + String(std::string_view(m_data).substr(first.size()));
    }

    inline String StringView::toLower() const
    {
        return String(StringDetail::toLowerUtf8(sv));
    }

    inline String StringView::toUpper() const
    {
        return String(StringDetail::toUpperUtf8(sv));
    }

    inline String::String(StringView value) : m_data(value.toStdStringView()) {}

    inline String& String::operator=(StringView value)
    {
        return assign(value.toStdStringView());
    }

    inline String& String::assign(StringView value)
    {
        return assign(value.toStdStringView());
    }

    inline String& String::append(StringView value)
    {
        return append(value.view());
    }

    inline String& String::prepend(StringView value)
    {
        return prepend(value.view());
    }

    inline bool String::contains(StringView value, bool caseSensitive) const
    {
        return contains(value.view(), caseSensitive);
    }

    inline bool String::contains(StringView value, CaseSensitivity cs) const
    {
        return contains(value.view(), cs);
    }

    inline bool String::startsWith(StringView value, bool caseSensitive) const
    {
        return startsWith(value.view(), caseSensitive);
    }

    inline bool String::startsWith(StringView value, CaseSensitivity cs) const
    {
        return startsWith(value.view(), cs);
    }

    inline bool String::endsWith(StringView value, bool caseSensitive) const
    {
        return endsWith(value.view(), caseSensitive);
    }

    inline bool String::endsWith(StringView value, CaseSensitivity cs) const
    {
        return endsWith(value.view(), cs);
    }

    inline bool String::matchesWildcard(StringView pattern, CaseSensitivity cs) const noexcept
    {
        return view().matchesWildcard(pattern, cs);
    }

    inline int String::localeAwareCompare(StringView other) const noexcept
    {
        return StringDetail::compareCollationUtf8(m_data, other.view());
    }

    inline int String::localeAwareCompare(StringView a, StringView b) noexcept
    {
        return StringDetail::compareCollationUtf8(a.view(), b.view());
    }

    inline StringViewList StringView::split(char separator, String::SplitBehavior behavior) const
    {
        StringViewList result;
        if (sv.empty())
        {
            if (behavior == String::KeepEmptyParts)
                result.append(StringView{});
            return result;
        }
        sizetype start = 0;
        while (start <= sv.size())
        {
            const sizetype pos = sv.find(separator, start);
            const std::string_view part = (pos == std::string_view::npos) ? sv.substr(start)
                                                                          : sv.substr(start, pos - start);
            if (behavior == String::KeepEmptyParts || !part.empty())
                result.append(StringView(part));
            if (pos == std::string_view::npos)
                break;
            start = pos + 1;
        }
        return result;
    }

    inline StringViewList StringView::splitLines(String::SplitBehavior behavior) const
    {
        StringViewList result;
        if (sv.empty())
            return result;
        result.reserve(1 + std::count(sv.begin(), sv.end(), '\n'));
        sizetype start = 0;
        while (start < sv.size())
        {
            const sizetype nl = sv.find('\n', start);
            std::string_view line = (nl == std::string_view::npos) ? sv.substr(start) : sv.substr(start, nl - start);
            if (!line.empty() && line.back() == '\r')
                line.remove_suffix(1);
            if (behavior == String::KeepEmptyParts || !line.empty())
                result.append(StringView(line));
            if (nl == std::string_view::npos)
                break;
            start = nl + 1;
        }
        return result;
    }

    inline StringViewList String::splitView(char separator, SplitBehavior behavior) const
    {
        return StringView(*this).split(separator, behavior);
    }

    inline StringViewList String::splitLinesView(SplitBehavior behavior) const
    {
        return StringView(*this).splitLines(behavior);
    }

    class StringListView
    {
    public:
        class const_iterator
        {
        public:
            using iterator_category = std::random_access_iterator_tag;
            using value_type = String;
            using difference_type = std::ptrdiff_t;
            using pointer = const String*;
            using reference = const String&;

            constexpr const_iterator() noexcept = default;

            constexpr const_iterator(const String* ptr, bool rev) noexcept : m_ptr(ptr), m_rev(rev) {}

            constexpr reference operator*() const noexcept
            {
                return *m_ptr;
            }

            constexpr pointer operator->() const noexcept
            {
                return m_ptr;
            }

            constexpr const_iterator& operator++() noexcept
            {
                m_ptr += m_rev ? -1 : 1;
                return *this;
            }

            constexpr const_iterator operator++(int) noexcept
            {
                const_iterator t = *this;
                ++(*this);
                return t;
            }

            constexpr const_iterator& operator--() noexcept
            {
                m_ptr += m_rev ? 1 : -1;
                return *this;
            }

            constexpr const_iterator operator--(int) noexcept
            {
                const_iterator t = *this;
                --(*this);
                return t;
            }

            constexpr const_iterator& operator+=(difference_type n) noexcept
            {
                m_ptr += m_rev ? -n : n;
                return *this;
            }

            constexpr const_iterator& operator-=(difference_type n) noexcept
            {
                m_ptr += m_rev ? n : -n;
                return *this;
            }

            constexpr const_iterator operator+(difference_type n) const noexcept
            {
                const_iterator t = *this;
                t += n;
                return t;
            }

            constexpr const_iterator operator-(difference_type n) const noexcept
            {
                const_iterator t = *this;
                t -= n;
                return t;
            }

            constexpr difference_type operator-(const const_iterator& o) const noexcept
            {
                return m_rev ? (o.m_ptr - m_ptr) : (m_ptr - o.m_ptr);
            }

            constexpr reference operator[](difference_type n) const noexcept
            {
                return *(*this + n);
            }

            constexpr bool operator==(const const_iterator& o) const noexcept
            {
                return m_ptr == o.m_ptr;
            }

            constexpr bool operator!=(const const_iterator& o) const noexcept
            {
                return m_ptr != o.m_ptr;
            }

            constexpr bool operator<(const const_iterator& o) const noexcept
            {
                return m_rev ? (m_ptr > o.m_ptr) : (m_ptr < o.m_ptr);
            }

            constexpr bool operator>(const const_iterator& o) const noexcept
            {
                return o < *this;
            }

            constexpr bool operator<=(const const_iterator& o) const noexcept
            {
                return !(o < *this);
            }

            constexpr bool operator>=(const const_iterator& o) const noexcept
            {
                return !(*this < o);
            }

        private:
            const String* m_ptr = nullptr;
            bool m_rev = false;
        };

        constexpr StringListView() noexcept = default;

        constexpr StringListView(const String* data, size_t len, bool rev = false) noexcept
            : m_data(len > 0 ? data : nullptr), m_len(data ? len : 0), m_rev(rev)
        {
        }

        constexpr size_t size() const noexcept
        {
            return m_len;
        }

        constexpr int count() const noexcept
        {
            return static_cast<int>(m_len);
        }

        constexpr bool isEmpty() const noexcept
        {
            return m_len == 0;
        }

        constexpr bool isReversed() const noexcept
        {
            return m_rev;
        }

        constexpr const String& operator[](size_t index) const noexcept
        {
            return m_rev ? m_data[m_len - 1 - index] : m_data[index];
        }

        const String& at(size_t index) const
        {
            if (index >= m_len)
                throw std::out_of_range("StringListView index out of range");
            return (*this)[index];
        }

        constexpr const String& first() const noexcept
        {
            return (*this)[0];
        }

        constexpr const String& last() const noexcept
        {
            return (*this)[m_len - 1];
        }

        constexpr StringListView first(size_t n) const noexcept
        {
            if (n >= m_len)
                return *this;
            if (n == 0)
                return {};
            return m_rev ? StringListView(m_data + (m_len - n), n, true) : StringListView(m_data, n, false);
        }

        constexpr StringListView last(size_t n) const noexcept
        {
            if (n >= m_len)
                return *this;
            if (n == 0)
                return {};
            return m_rev ? StringListView(m_data, n, true) : StringListView(m_data + (m_len - n), n, false);
        }

        constexpr StringListView skipFirst(size_t n) const noexcept
        {
            return (n >= m_len) ? StringListView{} : last(m_len - n);
        }

        constexpr StringListView skipLast(size_t n) const noexcept
        {
            return (n >= m_len) ? StringListView{} : first(m_len - n);
        }

        constexpr StringListView sliced(size_t pos) const noexcept
        {
            return skipFirst(pos);
        }

        constexpr StringListView sliced(size_t pos, size_t n) const noexcept
        {
            return skipFirst(pos).first(n);
        }

        constexpr StringListView chopped(size_t n) const noexcept
        {
            return skipLast(n);
        }

        constexpr StringListView reversed() const noexcept
        {
            return StringListView(m_data, m_len, !m_rev);
        }

        constexpr const_iterator begin() const noexcept
        {
            return (m_len == 0) ? const_iterator{}
                                : (m_rev ? const_iterator(m_data + m_len - 1, true) : const_iterator(m_data, false));
        }

        constexpr const_iterator end() const noexcept
        {
            return (m_len == 0) ? const_iterator{}
                                : (m_rev ? const_iterator(m_data - 1, true) : const_iterator(m_data + m_len, false));
        }

        inline StringList toList() const;
        inline String join(std::string_view separator) const;

    private:
        const String* m_data = nullptr;
        size_t m_len = 0;
        bool m_rev = false;
    };

    class StringList : public List<String>
    {
    public:
        using List<String>::List;
        using List<String>::count;

        StringList() = default;

        StringList(const List<String>& other) : List<String>(other) {}

        StringList(List<String>&& other) noexcept : List<String>(std::move(other)) {}

        StringList(const StringViewList& views)
        {
            reserve(views.size());
            for (StringView sv : views)
                append(String(sv));
        }

        using List<String>::contains;
        using List<String>::indexOf;
        using List<String>::lastIndexOf;

        bool contains(std::string_view value, CaseSensitivity cs) const
        {
            for (const auto& item : *this)
            {
                if (String::compare(item.view(), value, cs) == 0)
                    return true;
            }
            return false;
        }

        size_type indexOf(std::string_view value, size_type from, CaseSensitivity cs) const
        {
            for (size_type i = from; i < size(); ++i)
            {
                if (String::compare(at(i).view(), value, cs) == 0)
                    return i;
            }
            return npos;
        }

        size_type indexOf(std::string_view value, CaseSensitivity cs) const
        {
            return indexOf(value, 0, cs);
        }

        size_type lastIndexOf(std::string_view value, size_type from, CaseSensitivity cs) const
        {
            if (isEmpty())
                return npos;
            const size_type start = std::min(from, size() - 1);
            for (size_type i = start + 1; i > 0; --i)
            {
                if (String::compare(at(i - 1).view(), value, cs) == 0)
                    return i - 1;
            }
            return npos;
        }

        size_type lastIndexOf(std::string_view value, CaseSensitivity cs) const
        {
            return lastIndexOf(value, npos, cs);
        }

        size_t count(StringView value) const noexcept
        {
            return static_cast<size_t>(std::count_if(begin(), end(), [value](const String& item) noexcept {
                return item.view() == value;
            }));
        }

        void swap(StringList& other) noexcept
        {
            List<String> tmp = std::move(*this);
            *this = std::move(other);
            other = std::move(tmp);
        }

        StringList filter(std::string_view substring, bool caseSensitive = true) const
        {
            StringList result;
            for (const auto& item : *this)
                if (item.contains(substring, caseSensitive))
                    result.append(item);
            return result;
        }

        StringList filter(std::string_view substring, CaseSensitivity cs) const
        {
            return filter(substring, cs == CaseSensitive);
        }

        StringList& replaceInStrings(StringView before, StringView after, CaseSensitivity cs = CaseSensitive)
        {
            for (auto& item : *this)
                item.replace(before.view(), after.view(), cs);
            return *this;
        }

        void sort(bool caseSensitive = true)
        {
            if (caseSensitive)
                std::sort(begin(), end(), [](const String& a, const String& b) { return a.view() < b.view(); });
            else
                std::sort(
                    begin(),
                    end(),
                    [](const String& a, const String& b) { return a.toLower().view() < b.toLower().view(); }
                );
        }

        void sort(CaseSensitivity cs)
        {
            sort(cs == CaseSensitive);
        }

        void sort(SortOrder order)
        {
            if (order == AscendingOrder)
                std::sort(begin(), end(), [](const String& a, const String& b) { return a.view() < b.view(); });
            else
                std::sort(begin(), end(), [](const String& a, const String& b) { return a.view() > b.view(); });
        }

        inline void sort(const Locale& locale, SortOrder order = AscendingOrder);
        inline StringList sorted(const Locale& locale, SortOrder order = AscendingOrder) const;

        size_t removeDuplicates()
        {
            const size_t oldSize = size();
            StringList unique;
            unique.reserve(oldSize);
            for (auto& item : *this)
                if (!unique.contains(item))
                    unique.append(std::move(item));
            *this = std::move(unique);
            return oldSize - size();
        }

        StringList& operator<<(String value)
        {
            append(std::move(value));
            return *this;
        }

        StringList& operator+=(const String& value)
        {
            append(value);
            return *this;
        }

        StringList& operator+=(String&& value)
        {
            append(std::move(value));
            return *this;
        }

        StringList& operator+=(const StringList& other)
        {
            List<String>::append(other);
            return *this;
        }

        StringList operator+(const StringList& other) const
        {
            StringList r(*this);
            r += other;
            return r;
        }

        StringList reversed() const
        {
            StringList result;
            result.reserve(size());
            for (auto it = rbegin(); it != rend(); ++it)
                result.append(*it);
            return result;
        }

        StringListView view() const noexcept
        {
            return StringListView(data(), size(), false);
        }

        StringListView reversedView() const noexcept
        {
            return StringListView(data(), size(), true);
        }

        String join(std::string_view separator) const
        {
            size_t totalSize = 0;
            for (const auto& item : *this)
                totalSize += item.size();
            if (size() > 1)
                totalSize += (size() - 1) * separator.size();

            String result;
            result.reserve(totalSize);
            for (size_t i = 0; i < size(); ++i)
            {
                if (i != 0)
                    result.append(separator);
                result += (*this)[i];
            }
            return result;
        }
    };

    inline StringList StringViewList::toStringList() const
    {
        return StringList(*this);
    }

    inline StringList StringViewList::toList() const
    {
        return toStringList();
    }

    inline StringList StringListView::toList() const
    {
        StringList result;
        result.reserve(m_len);
        for (const auto& item : *this)
            result.append(item);
        return result;
    }

    inline String StringListView::join(std::string_view separator) const
    {
        if (m_len == 0)
            return {};
        size_t totalSize = (m_len - 1) * separator.size();
        for (const auto& item : *this)
            totalSize += item.size();

        String result;
        result.reserve(totalSize);
        bool firstItem = true;
        for (const auto& item : *this)
        {
            if (!firstItem)
                result.append(separator);
            firstItem = false;
            result += item;
        }
        return result;
    }

    inline StringList String::split(std::string_view separator, SplitBehavior behavior, bool caseSensitive) const
    {
        StringList result;
        auto pushPart = [&](std::string_view part)
        {
            if (behavior == KeepEmptyParts || !part.empty())
                result.append(String(part));
        };
        if (separator.empty())
        {
            pushPart(m_data);
            return result;
        }

        const std::string_view source(m_data);
        size_t start = 0;
        while (start <= source.size())
        {
            size_t pos = std::string_view::npos;
            sizetype matchedLen = separator.size();
            if (caseSensitive)
                pos = source.find(separator, start);
            else
                pos = StringDetail::findIgnoreCaseUtf8(source, separator, start, &matchedLen);
            if (pos == std::string_view::npos)
            {
                pushPart(source.substr(start));
                break;
            }
            pushPart(source.substr(start, pos - start));
            start = pos + matchedLen;
        }
        return result;
    }

    inline StringList String::split(char separator, SplitBehavior behavior, bool caseSensitive) const
    {
        return split(std::string_view(&separator, 1), behavior, caseSensitive);
    }

    inline StringList String::split(std::string_view separator, Kite::SplitBehavior behavior, CaseSensitivity cs) const
    {
        return split(
            separator, behavior == Kite::KeepEmptyParts ? KeepEmptyParts : SkipEmptyParts, cs == CaseSensitive
        );
    }

    inline StringList String::split(char separator, Kite::SplitBehavior behavior, CaseSensitivity cs) const
    {
        return split(
            std::string_view(&separator, 1),
            behavior == Kite::KeepEmptyParts ? KeepEmptyParts : SkipEmptyParts,
            cs == CaseSensitive
        );
    }

    inline String String::section(std::string_view sep, int start, int end, CaseSensitivity cs) const
    {
        if (sep.empty())
            return {};
        const StringList parts = split(sep, KeepEmptyParts, cs);
        const int total = parts.count();
        if (total == 0)
            return {};

        int firstIdx = (start < 0) ? (total + start) : start;
        int lastIdx = (end < 0) ? (total + end) : end;

        if (firstIdx < 0)
            firstIdx = 0;
        if (lastIdx >= total)
            lastIdx = total - 1;
        if (firstIdx > lastIdx || firstIdx >= total || lastIdx < 0)
            return {};

        String out;
        for (int i = firstIdx; i <= lastIdx; ++i)
        {
            if (i > firstIdx)
                out.append(sep);
            out.append(parts.at(static_cast<size_t>(i)));
        }
        return out;
    }

    inline constexpr uint64 KiB = 1024ULL;
    inline constexpr uint64 MiB = 1024ULL * KiB;
    inline constexpr uint64 GiB = 1024ULL * MiB;
    inline constexpr uint64 TiB = 1024ULL * GiB;

    inline constexpr uint64 KB = 1000ULL;
    inline constexpr uint64 kB = 1000ULL;
    inline constexpr uint64 MB = 1000ULL * KB;
    inline constexpr uint64 GB = 1000ULL * MB;
    inline constexpr uint64 TB = 1000ULL * GB;

    namespace Literals
    {
        constexpr uint64 operator""_KiB(unsigned long long v) noexcept
        {
            return static_cast<uint64>(v) * KiB;
        }

        constexpr uint64 operator""_MiB(unsigned long long v) noexcept
        {
            return static_cast<uint64>(v) * MiB;
        }

        constexpr uint64 operator""_GiB(unsigned long long v) noexcept
        {
            return static_cast<uint64>(v) * GiB;
        }

        constexpr uint64 operator""_TiB(unsigned long long v) noexcept
        {
            return static_cast<uint64>(v) * TiB;
        }

        constexpr uint64 operator""_KB(unsigned long long v) noexcept
        {
            return static_cast<uint64>(v) * KB;
        }

        constexpr uint64 operator""_kB(unsigned long long v) noexcept
        {
            return static_cast<uint64>(v) * kB;
        }

        constexpr uint64 operator""_MB(unsigned long long v) noexcept
        {
            return static_cast<uint64>(v) * MB;
        }

        constexpr uint64 operator""_GB(unsigned long long v) noexcept
        {
            return static_cast<uint64>(v) * GB;
        }

        constexpr uint64 operator""_TB(unsigned long long v) noexcept
        {
            return static_cast<uint64>(v) * TB;
        }
    } // namespace Literals

    inline uint64 parseByteSize(StringView text, bool* ok = nullptr)
    {
        auto setOk = [ok](bool v)
        {
            if (ok)
                *ok = v;
        };

        const String trimmed = text.toString().trimmed();
        if (trimmed.isEmpty())
        {
            setOk(false);
            return 0;
        }

        sizetype numEnd = 0;
        bool hasDot = false;
        while (numEnd < trimmed.size())
        {
            const char c = trimmed[numEnd];
            if (std::isdigit(static_cast<unsigned char>(c)))
            {
                ++numEnd;
            }
            else if (c == '.' && !hasDot)
            {
                hasDot = true;
                ++numEnd;
            }
            else
            {
                break;
            }
        }

        if (numEnd == 0)
        {
            setOk(false);
            return 0;
        }

        const String numPart = trimmed.left(numEnd);
        const String unitPart = trimmed.mid(numEnd).trimmed().toLower();

        uint64 multiplier = 1ULL;
        if (unitPart.isEmpty() || unitPart == "b")
            multiplier = 1ULL;
        else if (unitPart == "kib" || unitPart == "k")
            multiplier = KiB;
        else if (unitPart == "mib" || unitPart == "m")
            multiplier = MiB;
        else if (unitPart == "gib" || unitPart == "g")
            multiplier = GiB;
        else if (unitPart == "tib" || unitPart == "t")
            multiplier = TiB;
        else if (unitPart == "kb")
            multiplier = KB;
        else if (unitPart == "mb")
            multiplier = MB;
        else if (unitPart == "gb")
            multiplier = GB;
        else if (unitPart == "tb")
            multiplier = TB;
        else
        {
            setOk(false);
            return 0;
        }

        if (!hasDot)
        {
            bool numOk = false;
            const uint64 base = numPart.toULongLong(&numOk);
            if (!numOk)
            {
                setOk(false);
                return 0;
            }
            setOk(true);
            return base * multiplier;
        }

        bool dblOk = false;
        const double baseDbl = numPart.toDouble(&dblOk);
        if (!dblOk || baseDbl < 0.0)
        {
            setOk(false);
            return 0;
        }
        setOk(true);
        return static_cast<uint64>(baseDbl * static_cast<double>(multiplier) + 0.5);
    }
} // namespace Kite

namespace Kite::Detail
{
    template <>
    struct TextViewExtractor<Kite::String>
    {
        static constexpr bool supported = true;
        static std::string_view view(const Kite::String& v) noexcept { return v.view(); }
    };

    template <>
    struct TextViewExtractor<Kite::StringView>
    {
        static constexpr bool supported = true;
        static constexpr std::string_view view(Kite::StringView v) noexcept { return v.view(); }
    };
} // namespace Kite::Detail

namespace Kite
{
    struct TextLine : String
    {
        bool valid = false;

        TextLine() = default;
        TextLine(String text, bool isValid = true) noexcept : String(std::move(text)), valid(isValid) {}

        explicit operator bool() const noexcept { return valid; }
    };
} // namespace Kite

namespace Kite::Detail
{
    template <>
    struct TextViewExtractor<Kite::TextLine>
    {
        static constexpr bool supported = true;
        static std::string_view view(const Kite::TextLine& v) noexcept { return v.view(); }
    };

    template <typename Fn>
    struct TextQueryProj;

    inline constexpr StringView splitTokenAt(StringView src,
                                             char sep,
                                             sizetype targetIndex,
                                             Kite::String::SplitBehavior behavior) noexcept
    {
        sizetype start = 0;
        sizetype idx = 0;
        const sizetype n = src.size();
        for (sizetype i = 0; i <= n; ++i)
        {
            if (i == n || src[i] == sep)
            {
                const StringView part = src.sliced(start, i - start);
                if (behavior == Kite::String::KeepEmptyParts || !part.isEmpty())
                {
                    if (idx == targetIndex)
                        return part;
                    ++idx;
                }
                start = i + 1;
            }
        }
        return {};
    }

    inline constexpr StringView splitTokenLast(StringView src,
                                               char sep,
                                               Kite::String::SplitBehavior behavior) noexcept
    {
        StringView lastFound{};
        sizetype start = 0;
        const sizetype n = src.size();
        for (sizetype i = 0; i <= n; ++i)
        {
            if (i == n || src[i] == sep)
            {
                const StringView part = src.sliced(start, i - start);
                if (behavior == Kite::String::KeepEmptyParts || !part.isEmpty())
                    lastFound = part;
                start = i + 1;
            }
        }
        return lastFound;
    }

    inline constexpr sizetype splitTokenCount(StringView src,
                                              char sep,
                                              Kite::String::SplitBehavior behavior) noexcept
    {
        sizetype count = 0;
        sizetype start = 0;
        const sizetype n = src.size();
        for (sizetype i = 0; i <= n; ++i)
        {
            if (i == n || src[i] == sep)
            {
                if (behavior == Kite::String::KeepEmptyParts || i > start)
                    ++count;
                start = i + 1;
            }
        }
        return count;
    }

    inline constexpr StringView splitTokenAt(StringView src,
                                             StringView sep,
                                             sizetype targetIndex,
                                             Kite::String::SplitBehavior behavior) noexcept
    {
        if (sep.isEmpty())
            return (targetIndex == 0 && (behavior == Kite::String::KeepEmptyParts || !src.isEmpty())) ? src : StringView{};
        if (sep.size() == 1)
            return splitTokenAt(src, sep[0], targetIndex, behavior);
        sizetype pos = 0;
        sizetype idx = 0;
        while (pos <= src.size())
        {
            const sizetype nextSep = src.indexOf(sep, pos);
            const StringView part = (nextSep == StringView::npos) ? src.sliced(pos) : src.sliced(pos, nextSep - pos);
            if (behavior == Kite::String::KeepEmptyParts || !part.isEmpty())
            {
                if (idx == targetIndex)
                    return part;
                ++idx;
            }
            if (nextSep == StringView::npos)
                break;
            pos = nextSep + sep.size();
        }
        return {};
    }

    inline constexpr sizetype splitTokenCount(StringView src,
                                              StringView sep,
                                              Kite::String::SplitBehavior behavior) noexcept
    {
        if (sep.isEmpty())
            return (behavior == Kite::String::KeepEmptyParts || !src.isEmpty()) ? 1 : 0;
        if (sep.size() == 1)
            return splitTokenCount(src, sep[0], behavior);
        sizetype count = 0;
        sizetype pos = 0;
        while (pos <= src.size())
        {
            const sizetype nextSep = src.indexOf(sep, pos);
            const sizetype partLen = (nextSep == StringView::npos) ? (src.size() - pos) : (nextSep - pos);
            if (behavior == Kite::String::KeepEmptyParts || partLen > 0)
                ++count;
            if (nextSep == StringView::npos)
                break;
            pos = nextSep + sep.size();
        }
        return count;
    }

    template <typename Fn>
    struct TextSplitQueryProj
    {
        Fn fn;
        char sep = ',';
        Kite::String::SplitBehavior behavior = Kite::String::KeepEmptyParts;

        constexpr auto first() const
        {
            return at(0);
        }

        constexpr auto last() const
        {
            auto next = [fn = fn, sep = sep, behavior = behavior](const auto& item) -> StringView
            {
                return splitTokenLast(StringView(extractTextView(fn(item))), sep, behavior);
            };
            return TextQueryProj<decltype(next)>{std::move(next)};
        }

        constexpr auto at(sizetype index) const
        {
            auto next = [fn = fn, sep = sep, behavior = behavior, index](const auto& item) -> StringView
            {
                return splitTokenAt(StringView(extractTextView(fn(item))), sep, index, behavior);
            };
            return TextQueryProj<decltype(next)>{std::move(next)};
        }

        constexpr auto operator[](sizetype index) const
        {
            return at(index);
        }

        constexpr auto size() const
        {
            return makeQueryProj([fn = fn, sep = sep, behavior = behavior](const auto& item) -> sizetype
                                 { return splitTokenCount(StringView(extractTextView(fn(item))), sep, behavior); });
        }

        constexpr auto isEmpty() const
        {
            return makeQueryPred([fn = fn, sep = sep, behavior = behavior](const auto& item) -> bool
                                 { return splitTokenCount(StringView(extractTextView(fn(item))), sep, behavior) == 0; });
        }
    };

    template <typename Fn>
    struct TextQueryProj
    {
        Fn fn;

        template <typename T>
            requires std::invocable<const Fn&, const T&>
        StringView operator()(const T& item) const
        {
            if constexpr (std::is_same_v<std::remove_cvref_t<std::invoke_result_t<const Fn&, const T&>>, StringView>)
                return fn(item);
            else
                return StringView(extractTextView(fn(item)));
        }

        constexpr auto trimmed() const
        {
            auto next = [fn = fn](const auto& item) -> StringView
            {
                return StringView(extractTextView(fn(item))).trimmed();
            };
            return TextQueryProj<decltype(next)>{std::move(next)};
        }

        constexpr auto split(char sep, Kite::String::SplitBehavior behavior = Kite::String::KeepEmptyParts) const
        {
            return TextSplitQueryProj<Fn>{fn, sep, behavior};
        }

        constexpr auto toInt(int base = 10) const
        {
            return makeQueryProj([fn = fn, base](const auto& item) -> int
                                 { return StringView(extractTextView(fn(item))).toInt(nullptr, base); });
        }

        constexpr auto toDouble() const
        {
            return makeQueryProj([fn = fn](const auto& item) -> double
                                 { return StringView(extractTextView(fn(item))).toDouble(); });
        }

        constexpr auto toDateTime() const;
        constexpr auto toDateTime(StringView format) const;
        constexpr auto toDate() const;
        constexpr auto toDate(StringView format) const;
        constexpr auto toTime() const;
        constexpr auto toTime(StringView format) const;

        constexpr auto size() const
        {
            return makeQueryProj([fn = fn](const auto& item) -> sizetype
                                 { return StringView(extractTextView(fn(item))).size(); });
        }

        constexpr auto startsWith(StringView prefix, CaseSensitivity cs = CaseSensitive) const
        {
            return makeQueryPred([fn = fn, prefix, cs](const auto& item)
                                 requires is_text_lookup_arg_v<decltype(fn(item))>
                                 { return StringView(extractTextView(fn(item))).startsWith(prefix, cs); });
        }

        constexpr auto endsWith(StringView suffix, CaseSensitivity cs = CaseSensitive) const
        {
            return makeQueryPred([fn = fn, suffix, cs](const auto& item)
                                 requires is_text_lookup_arg_v<decltype(fn(item))>
                                 { return StringView(extractTextView(fn(item))).endsWith(suffix, cs); });
        }

        constexpr auto contains(StringView needle, CaseSensitivity cs = CaseSensitive) const
        {
            return makeQueryPred([fn = fn, needle, cs](const auto& item)
                                 requires is_text_lookup_arg_v<decltype(fn(item))>
                                 { return StringView(extractTextView(fn(item))).contains(needle, cs); });
        }

        constexpr auto matchesWildcard(StringView pattern, CaseSensitivity cs = CaseSensitive) const
        {
            return makeQueryPred([fn = fn, pattern, cs](const auto& item)
                                 requires is_text_lookup_arg_v<decltype(fn(item))>
                                 { return StringView(extractTextView(fn(item))).matchesWildcard(pattern, cs); });
        }

        constexpr auto isEmpty() const
        {
            return makeQueryPred([fn = fn](const auto& item)
                                 requires is_text_lookup_arg_v<decltype(fn(item))>
                                 { return StringView(extractTextView(fn(item))).isEmpty(); });
        }

        constexpr auto isBlank() const
        {
            return makeQueryPred([fn = fn](const auto& item)
                                 requires is_text_lookup_arg_v<decltype(fn(item))>
                                 { return StringView(extractTextView(fn(item))).trimmed().isEmpty(); });
        }

        constexpr auto operator==(StringView rhs) const
        {
            return makeQueryPred([fn = fn, rhs](const auto& item)
                                 requires is_text_lookup_arg_v<decltype(fn(item))>
                                 { return StringView(extractTextView(fn(item))) == rhs; });
        }

        constexpr auto operator!=(StringView rhs) const
        {
            return makeQueryPred([fn = fn, rhs](const auto& item)
                                 requires is_text_lookup_arg_v<decltype(fn(item))>
                                 { return StringView(extractTextView(fn(item))) != rhs; });
        }
    };

    struct AllTextPassPred
    {
        constexpr bool operator()(StringView) const noexcept { return true; }
    };

    template <typename Range, typename Pred = AllTextPassPred, bool TrimOutput = false>
    class TextViewPipe
    {
    public:
        struct EndSentinel
        {
        };

        class Iterator
        {
        public:
            using value_type = StringView;
            using difference_type = int64;
            using BaseIt = decltype(std::declval<Range&>().begin());
            using BaseEnd = decltype(std::declval<Range&>().end());

            Iterator() = default;

            Iterator(BaseIt first, BaseEnd last, const Pred* predPtr, sizetype maxItems, sizetype skipItems = 0)
                : it(std::move(first)), endIt(std::move(last)), pred(predPtr), toSkip(skipItems), remaining(maxItems)
            {
                satisfy();
            }

            StringView operator*() const noexcept
            {
                return current;
            }

            Iterator& operator++()
            {
                if (remaining > 0)
                    --remaining;
                ++it;
                ++rawIndex;
                satisfy();
                return *this;
            }

            void operator++(int)
            {
                ++(*this);
            }

            bool operator!=(EndSentinel) const
            {
                return !done;
            }

            bool operator==(EndSentinel) const
            {
                return done;
            }

        private:
            void satisfy()
            {
                if (remaining == 0)
                {
                    done = true;
                    return;
                }
                Detail::QueryIndexScope idxScope(rawIndex);
                while (it != endIt)
                {
                    Detail::currentQueryIndexSlot() = rawIndex;
                    StringView sv(*it);
                    if ((*pred)(sv))
                    {
                        if (toSkip > 0)
                        {
                            --toSkip;
                            ++it;
                            ++rawIndex;
                            continue;
                        }
                        current = TrimOutput ? sv.trimmed() : sv;
                        done = false;
                        return;
                    }
                    ++it;
                    ++rawIndex;
                }
                done = true;
            }

            BaseIt it{};
            BaseEnd endIt{};
            const Pred* pred = nullptr;
            StringView current{};
            sizetype rawIndex = 0;
            sizetype toSkip = 0;
            sizetype remaining = static_cast<sizetype>(-1);
            bool done = true;
        };

        TextViewPipe(Range src, Pred p, sizetype maxItems = static_cast<sizetype>(-1), sizetype skipItems = 0)
            : range(std::move(src)), pred(std::move(p)), limitCount(maxItems), skipCount(skipItems)
        {
        }

        Iterator begin()
        {
            return Iterator(range.begin(), range.end(), &pred, limitCount, skipCount);
        }

        EndSentinel end() const noexcept
        {
            return {};
        }

        template <typename NextPred>
            requires std::predicate<NextPred, StringView>
        auto where(NextPred nextPred) &&
        {
            auto combined = [prev = std::move(pred), next = std::move(nextPred)](StringView sv) -> bool
            {
                if (!prev(sv))
                    return false;
                const StringView tested = TrimOutput ? sv.trimmed() : sv;
                return next(tested);
            };
            return TextViewPipe<Range, decltype(combined), TrimOutput>(
                std::move(range), std::move(combined), limitCount, skipCount
            );
        }

        auto trimmed() &&
        {
            return TextViewPipe<Range, Pred, true>(std::move(range), std::move(pred), limitCount, skipCount);
        }

        auto skip(sizetype countToSkip) &&
        {
            return TextViewPipe<Range, Pred, TrimOutput>(
                std::move(range), std::move(pred), limitCount, skipCount + countToSkip
            );
        }

        auto limit(sizetype maxCount) &&
        {
            const sizetype nextLimit = maxCount < limitCount ? maxCount : limitCount;
            return TextViewPipe<Range, Pred, TrimOutput>(std::move(range), std::move(pred), nextLimit, skipCount);
        }

        template <typename WhilePred>
            requires std::predicate<WhilePred, StringView>
        auto takeWhile(WhilePred whilePred) &&
        {
            return makeTakeWhilePipe(std::move(*this), std::move(whilePred));
        }

        template <typename SkipPred>
            requires std::predicate<SkipPred, StringView>
        auto skipWhile(SkipPred skipPred) &&
        {
            return makeSkipWhilePipe(std::move(*this), std::move(skipPred));
        }

        template <typename InspectFn>
            requires std::invocable<InspectFn, StringView>
        auto inspect(InspectFn fn) &&
        {
            auto tapPred = [fn = std::move(fn)](StringView sv) -> bool
            {
                fn(sv);
                return true;
            };
            return makeTextViewPipe(std::move(*this), std::move(tapPred));
        }

        auto inspect(StringView tag = {}) &&
        {
            return std::move(*this).inspect([t = String(tag)](StringView sv) {
                if (t.isEmpty())
                {
                    std::fwrite(sv.data(), 1, sv.size(), stdout);
                    std::fputc('\n', stdout);
                }
                else
                {
                    std::fprintf(stdout, "[%.*s] %.*s\n", static_cast<int>(t.size()), t.data(), static_cast<int>(sv.size()), sv.data());
                }
            });
        }

        auto first()
        {
            auto it = begin();
            if constexpr (requires { it.currentLine; } || requires { typename Range::OwnsLineBuffer; })
                return (it != end()) ? String(*it) : String{};
            else
                return (it != end()) ? *it : StringView{};
        }

        sizetype count()
        {
            sizetype total = 0;
            for ([[maybe_unused]] StringView sv : *this)
                ++total;
            return total;
        }

        bool any() { return begin() != end(); }

        template <typename CheckPred>
            requires std::predicate<CheckPred, StringView>
        bool any(CheckPred checkPred)
        {
            for (StringView sv : *this)
                if (checkPred(sv))
                    return true;
            return false;
        }

        template <typename CheckPred>
            requires std::predicate<CheckPred, StringView>
        bool all(CheckPred checkPred)
        {
            for (StringView sv : *this)
                if (!checkPred(sv))
                    return false;
            return true;
        }

        String join(StringView separator = {})
        {
            String out;
            bool firstItem = true;
            for (StringView sv : *this)
            {
                if (!firstItem && !separator.isEmpty())
                    out.append(separator);
                out.append(sv);
                firstItem = false;
            }
            return out;
        }

        template <typename... Projs>
            requires(sizeof...(Projs) >= 1)
        auto select(Projs... projs) &&;

        StringList toList()
        {
            StringList out;
            for (StringView sv : *this)
                out.append(String(sv));
            return out;
        }

    private:
        Range range;
        Pred pred;
        sizetype limitCount = static_cast<sizetype>(-1);
        sizetype skipCount = 0;
    };

    template <typename Range, typename Pred>
    auto makeTextViewPipe(Range&& range, Pred&& pred)
    {
        using R = std::decay_t<Range>;
        using P = std::decay_t<Pred>;
        return TextViewPipe<R, P, false>(std::forward<Range>(range), std::forward<Pred>(pred));
    }

    template <typename Range, typename WhilePred>
    class TakeWhileTextRange
    {
    public:
        struct EndSentinel {};

        class Iterator
        {
        public:
            using value_type = StringView;
            using difference_type = int64;
            using BaseIt = decltype(std::declval<Range&>().begin());
            using BaseEnd = decltype(std::declval<Range&>().end());

            Iterator() = default;
            Iterator(BaseIt first, BaseEnd last, const WhilePred* wp)
                : it(std::move(first)), endIt(std::move(last)), pred(wp)
            {
                satisfy();
            }

            StringView operator*() const noexcept { return current; }
            Iterator& operator++() { ++it; ++idx; satisfy(); return *this; }
            void operator++(int) { ++(*this); }
            bool operator==(EndSentinel) const noexcept { return done; }
            bool operator!=(EndSentinel) const noexcept { return !done; }

        private:
            void satisfy()
            {
                if (it == endIt) { done = true; return; }
                Detail::QueryIndexScope idxScope(idx);
                Detail::currentQueryIndexSlot() = idx;
                const StringView sv(*it);
                if (!(*pred)(sv)) { done = true; return; }
                current = sv;
                done = false;
            }

            BaseIt it{};
            BaseEnd endIt{};
            const WhilePred* pred = nullptr;
            StringView current{};
            sizetype idx = 0;
            bool done = true;
        };

        TakeWhileTextRange(Range src, WhilePred p) : range(std::move(src)), pred(std::move(p)) {}
        Iterator begin() { return Iterator(range.begin(), range.end(), &pred); }
        EndSentinel end() const noexcept { return {}; }

    private:
        Range range;
        WhilePred pred;
    };

    template <typename Range, typename SkipPred>
    class SkipWhileTextRange
    {
    public:
        struct EndSentinel {};

        class Iterator
        {
        public:
            using value_type = StringView;
            using difference_type = int64;
            using BaseIt = decltype(std::declval<Range&>().begin());
            using BaseEnd = decltype(std::declval<Range&>().end());

            Iterator() = default;
            Iterator(BaseIt first, BaseEnd last, const SkipPred* sp)
                : it(std::move(first)), endIt(std::move(last)), pred(sp)
            {
                satisfy();
            }

            StringView operator*() const noexcept { return current; }
            Iterator& operator++() { ++it; ++idx; satisfy(); return *this; }
            void operator++(int) { ++(*this); }
            bool operator==(EndSentinel) const noexcept { return done; }
            bool operator!=(EndSentinel) const noexcept { return !done; }

        private:
            void satisfy()
            {
                Detail::QueryIndexScope idxScope(idx);
                while (it != endIt)
                {
                    Detail::currentQueryIndexSlot() = idx;
                    const StringView sv(*it);
                    if (skipping)
                    {
                        if ((*pred)(sv)) { ++it; ++idx; continue; }
                        skipping = false;
                    }
                    current = sv;
                    done = false;
                    return;
                }
                done = true;
            }

            BaseIt it{};
            BaseEnd endIt{};
            const SkipPred* pred = nullptr;
            StringView current{};
            sizetype idx = 0;
            bool skipping = true;
            bool done = true;
        };

        SkipWhileTextRange(Range src, SkipPred p) : range(std::move(src)), pred(std::move(p)) {}
        Iterator begin() { return Iterator(range.begin(), range.end(), &pred); }
        EndSentinel end() const noexcept { return {}; }

    private:
        Range range;
        SkipPred pred;
    };

    template <typename Range, typename WhilePred>
    auto makeTakeWhilePipe(Range&& range, WhilePred&& pred)
    {
        using R = std::decay_t<Range>;
        using P = std::decay_t<WhilePred>;
        return makeTextViewPipe(TakeWhileTextRange<R, P>(std::forward<Range>(range), std::forward<WhilePred>(pred)), AllTextPassPred{});
    }

    template <typename Range, typename SkipPred>
    auto makeSkipWhilePipe(Range&& range, SkipPred&& pred)
    {
        using R = std::decay_t<Range>;
        using P = std::decay_t<SkipPred>;
        return makeTextViewPipe(SkipWhileTextRange<R, P>(std::forward<Range>(range), std::forward<SkipPred>(pred)), AllTextPassPred{});
    }

    template <typename Range, typename ProjFn>
    class ProjectedViewPipe
    {
    public:
        struct EndSentinel {};

        class Iterator
        {
        public:
            using BaseIt = decltype(std::declval<Range&>().begin());
            using BaseEnd = decltype(std::declval<Range&>().end());
            using BaseVal = std::remove_cvref_t<decltype(*std::declval<BaseIt&>())>;
            using value_type = std::remove_cvref_t<std::invoke_result_t<const ProjFn&, const BaseVal&>>;
            using difference_type = int64;

            Iterator() = default;
            Iterator(BaseIt firstIt, BaseEnd lastIt, const ProjFn* projPtr, sizetype maxItems, sizetype skipItems)
                : it(std::move(firstIt)), endIt(std::move(lastIt)), proj(projPtr), toSkip(skipItems), remaining(maxItems)
            {
                satisfy();
            }

            value_type operator*() const { return (*proj)(*it); }
            Iterator& operator++() { if (remaining > 0) --remaining; ++it; satisfy(); return *this; }
            void operator++(int) { ++(*this); }
            bool operator!=(EndSentinel) const { return !done; }
            bool operator==(EndSentinel) const { return done; }

        private:
            void satisfy()
            {
                if (remaining == 0) { done = true; return; }
                while (it != endIt)
                {
                    if (toSkip > 0) { --toSkip; ++it; continue; }
                    done = false;
                    return;
                }
                done = true;
            }

            BaseIt it{};
            BaseEnd endIt{};
            const ProjFn* proj = nullptr;
            sizetype toSkip = 0;
            sizetype remaining = static_cast<sizetype>(-1);
            bool done = true;
        };

        using value_type = typename Iterator::value_type;

        ProjectedViewPipe(Range src, ProjFn fn, sizetype maxItems = static_cast<sizetype>(-1), sizetype skipItems = 0)
            : range(std::move(src)), proj(std::move(fn)), limitCount(maxItems), skipCount(skipItems) {}

        Iterator begin() { return Iterator(range.begin(), range.end(), &proj, limitCount, skipCount); }
        EndSentinel end() const noexcept { return {}; }

        auto skip(sizetype countToSkip) &&
        {
            return ProjectedViewPipe<Range, ProjFn>(std::move(range), std::move(proj), limitCount, skipCount + countToSkip);
        }

        auto limit(sizetype maxCount) &&
        {
            const sizetype nextLimit = maxCount < limitCount ? maxCount : limitCount;
            return ProjectedViewPipe<Range, ProjFn>(std::move(range), std::move(proj), nextLimit, skipCount);
        }

        sizetype count()
        {
            sizetype total = 0;
            for ([[maybe_unused]] auto&& v : *this) ++total;
            return total;
        }

        bool any() { return begin() != end(); }

        double sum() requires std::is_arithmetic_v<value_type>
        {
            double total = 0.0;
            for (const auto& v : *this) total += static_cast<double>(v);
            return total;
        }

        double avg() requires std::is_arithmetic_v<value_type>
        {
            double total = 0.0;
            sizetype n = 0;
            for (const auto& v : *this) { total += static_cast<double>(v); ++n; }
            return (n > 0) ? (total / static_cast<double>(n)) : 0.0;
        }

        std::optional<value_type> min() requires std::totally_ordered<value_type>
        {
            std::optional<value_type> best;
            for (auto&& v : *this) if (!best || v < *best) best = std::move(v);
            return best;
        }

        std::optional<value_type> max() requires std::totally_ordered<value_type>
        {
            std::optional<value_type> best;
            for (auto&& v : *this) if (!best || v > *best) best = std::move(v);
            return best;
        }

        List<value_type> toList()
        {
            List<value_type> out;
            for (auto&& v : *this) out.append(std::move(v));
            return out;
        }

    private:
        Range range;
        ProjFn proj;
        sizetype limitCount = static_cast<sizetype>(-1);
        sizetype skipCount = 0;
    };

    template <typename Range, typename... Projs>
    auto makeProjectedViewPipe(Range&& range, Projs... projs)
    {
        using R = std::decay_t<Range>;
        if constexpr (sizeof...(Projs) == 1)
        {
            auto singleFn = [p = std::get<0>(std::make_tuple(std::move(projs)...))](const auto& elem) { return p(elem); };
            return ProjectedViewPipe<R, decltype(singleFn)>(std::forward<Range>(range), std::move(singleFn));
        }
        else
        {
            auto tupleFn = [tup = std::make_tuple(std::move(projs)...)](const auto& elem)
            {
                return std::apply([&elem](const auto&... ps) { return std::make_tuple(ps(elem)...); }, tup);
            };
            return ProjectedViewPipe<R, decltype(tupleFn)>(std::forward<Range>(range), std::move(tupleFn));
        }
    }

    template <typename Range, typename Pred, bool TrimOutput>
    template <typename... Projs>
        requires(sizeof...(Projs) >= 1)
    auto TextViewPipe<Range, Pred, TrimOutput>::select(Projs... projs) &&
    {
        return makeProjectedViewPipe(std::move(*this), std::move(projs)...);
    }

    template <typename Derived>
    class TextViewRangeBase
    {
        constexpr const Derived& self() const noexcept
        {
            return static_cast<const Derived&>(*this);
        }

    public:
        template <typename Pred>
            requires std::predicate<Pred, StringView>
        auto where(Pred pred) const
        {
            return makeTextViewPipe(self(), std::move(pred));
        }

        auto trimmed() const
        {
            return TextViewPipe<Derived, AllTextPassPred, true>(self(), AllTextPassPred{});
        }

        auto skip(sizetype countToSkip) const
        {
            return TextViewPipe<Derived, AllTextPassPred, false>(
                self(), AllTextPassPred{}, static_cast<sizetype>(-1), countToSkip
            );
        }

        auto limit(sizetype maxCount) const
        {
            return TextViewPipe<Derived, AllTextPassPred, false>(self(), AllTextPassPred{}, maxCount);
        }

        template <typename WhilePred>
            requires std::predicate<WhilePred, StringView>
        auto takeWhile(WhilePred whilePred) const
        {
            return makeTakeWhilePipe(self(), std::move(whilePred));
        }

        template <typename SkipPred>
            requires std::predicate<SkipPred, StringView>
        auto skipWhile(SkipPred skipPred) const
        {
            return makeSkipWhilePipe(self(), std::move(skipPred));
        }

        template <typename InspectFn>
            requires std::invocable<InspectFn, StringView>
        auto inspect(InspectFn fn) const
        {
            return makeTextViewPipe(self(), AllTextPassPred{}).inspect(std::move(fn));
        }

        auto inspect(StringView tag = {}) const
        {
            return makeTextViewPipe(self(), AllTextPassPred{}).inspect(tag);
        }

        template <typename... Projs>
            requires(sizeof...(Projs) >= 1)
        auto select(Projs... projs) const
        {
            return makeProjectedViewPipe(self(), std::move(projs)...);
        }

        StringView first() const noexcept
        {
            auto it = self().begin();
            return (it != self().end()) ? *it : StringView{};
        }

        StringView last() const noexcept
        {
            StringView result;
            for (StringView sv : self())
                result = sv;
            return result;
        }

        StringView at(sizetype idx) const noexcept
        {
            sizetype i = 0;
            for (StringView sv : self())
            {
                if (i == idx)
                    return sv;
                ++i;
            }
            return {};
        }

        sizetype count() const noexcept
        {
            sizetype total = 0;
            for ([[maybe_unused]] StringView sv : self())
                ++total;
            return total;
        }

        template <typename CheckPred>
            requires std::predicate<CheckPred, StringView>
        sizetype count(CheckPred checkPred) const
        {
            sizetype total = 0;
            for (StringView sv : self())
                if (checkPred(sv))
                    ++total;
            return total;
        }

        bool any() const noexcept
        {
            return self().begin() != self().end();
        }

        template <typename CheckPred>
            requires std::predicate<CheckPred, StringView>
        bool any(CheckPred checkPred) const
        {
            for (StringView sv : self())
                if (checkPred(sv))
                    return true;
            return false;
        }

        template <typename CheckPred>
            requires std::predicate<CheckPred, StringView>
        bool all(CheckPred checkPred) const
        {
            for (StringView sv : self())
                if (!checkPred(sv))
                    return false;
            return true;
        }

        String join(StringView separator = {}) const
        {
            String out;
            bool firstItem = true;
            for (StringView sv : self())
            {
                if (!firstItem && !separator.isEmpty())
                    out.append(separator);
                out.append(sv);
                firstItem = false;
            }
            return out;
        }

        StringList toList() const
        {
            StringList out;
            for (StringView sv : self())
                out.append(String(sv));
            return out;
        }
    };
} // namespace Kite::Detail

namespace Kite
{
    class StringView::SplitViewRange : public Detail::TextViewRangeBase<StringView::SplitViewRange>
    {
    public:
        struct EndSentinel
        {
        };

        class Iterator
        {
        public:
            using value_type = StringView;
            using difference_type = int64;

            Iterator() = default;

            Iterator(std::string_view src, std::string_view sep, String::SplitBehavior beh) noexcept
                : text(src), separator(sep), behavior(beh)
            {
                advance();
            }

            StringView operator*() const noexcept
            {
                return current;
            }

            Iterator& operator++() noexcept
            {
                advance();
                return *this;
            }

            void operator++(int) noexcept
            {
                ++(*this);
            }

            bool operator==(EndSentinel) const noexcept
            {
                return done;
            }

            bool operator!=(EndSentinel) const noexcept
            {
                return !done;
            }

        private:
            void advance() noexcept
            {
                while (!finishedSource)
                {
                    if (pos > text.size())
                    {
                        finishedSource = true;
                        done = true;
                        return;
                    }
                    if (separator.empty())
                    {
                        const StringView token(text);
                        pos = text.size() + 1;
                        finishedSource = true;
                        if (behavior == String::SkipEmptyParts && token.isEmpty())
                            continue;
                        current = token;
                        done = false;
                        return;
                    }
                    const sizetype nextSep = (separator.size() == 1)
                        ? text.find(separator[0], pos)
                        : text.find(separator, pos);
                    StringView token;
                    if (nextSep == std::string_view::npos)
                    {
                        token = StringView(text.substr(pos));
                        pos = text.size() + 1;
                        finishedSource = true;
                    }
                    else
                    {
                        token = StringView(text.substr(pos, nextSep - pos));
                        pos = nextSep + separator.size();
                    }
                    if (behavior == String::SkipEmptyParts && token.isEmpty())
                        continue;
                    current = token;
                    done = false;
                    return;
                }
                done = true;
            }

            std::string_view text{};
            StringView current{};
            sizetype pos = 0;
            std::string_view separator{","};
            String::SplitBehavior behavior = String::KeepEmptyParts;
            bool finishedSource = false;
            bool done = true;
        };

        constexpr SplitViewRange(std::string_view src, char sep, String::SplitBehavior beh) noexcept
            : text(src), singleSep(sep), hasMultiSep(false), behavior(beh)
        {
        }

        constexpr SplitViewRange(std::string_view src, std::string_view sep, String::SplitBehavior beh) noexcept
            : text(src), multiSep(sep), hasMultiSep(true), behavior(beh)
        {
        }

        Iterator begin() const noexcept
        {
            const std::string_view activeSep = hasMultiSep ? multiSep : std::string_view(&singleSep, 1);
            return Iterator(text, activeSep, behavior);
        }

        EndSentinel end() const noexcept
        {
            return {};
        }

        class ReversedSplitViewRange : public Detail::TextViewRangeBase<ReversedSplitViewRange>
        {
        public:
            struct EndSentinel {};

            class Iterator
            {
            public:
                using value_type = StringView;
                using difference_type = int64;

                Iterator() = default;

                Iterator(std::string_view src, std::string_view sep, String::SplitBehavior beh) noexcept
                    : text(src), separator(sep), behavior(beh), endPos(src.size()), finishedSource(false)
                {
                    advance();
                }

                StringView operator*() const noexcept { return current; }
                Iterator& operator++() noexcept { advance(); return *this; }
                void operator++(int) noexcept { ++(*this); }
                bool operator==(EndSentinel) const noexcept { return done; }
                bool operator!=(EndSentinel) const noexcept { return !done; }

            private:
                void advance() noexcept
                {
                    while (!finishedSource)
                    {
                        if (separator.empty())
                        {
                            const StringView token(text);
                            finishedSource = true;
                            if (behavior == String::SkipEmptyParts && token.isEmpty())
                                continue;
                            current = token;
                            done = false;
                            return;
                        }
                        if (endPos == 0)
                        {
                            const StringView token(text.substr(0, 0));
                            finishedSource = true;
                            if (behavior == String::SkipEmptyParts && token.isEmpty())
                                continue;
                            current = token;
                            done = false;
                            return;
                        }
                        const std::string_view prefix = text.substr(0, endPos);
                        const sizetype prevSep = prefix.rfind(separator);
                        StringView token;
                        if (prevSep == std::string_view::npos)
                        {
                            token = StringView(prefix);
                            finishedSource = true;
                        }
                        else
                        {
                            token = StringView(prefix.substr(prevSep + separator.size()));
                            endPos = prevSep;
                        }
                        if (behavior == String::SkipEmptyParts && token.isEmpty())
                            continue;
                        current = token;
                        done = false;
                        return;
                    }
                    done = true;
                }

                std::string_view text{};
                StringView current{};
                std::string_view separator{","};
                String::SplitBehavior behavior = String::KeepEmptyParts;
                sizetype endPos = 0;
                bool finishedSource = true;
                bool done = true;
            };

            constexpr ReversedSplitViewRange(std::string_view src, char sep, String::SplitBehavior beh) noexcept
                : text(src), singleSep(sep), hasMultiSep(false), behavior(beh) {}
            constexpr ReversedSplitViewRange(std::string_view src, std::string_view sep, String::SplitBehavior beh) noexcept
                : text(src), multiSep(sep), hasMultiSep(true), behavior(beh) {}

            Iterator begin() const noexcept
            {
                const std::string_view activeSep = hasMultiSep ? multiSep : std::string_view(&singleSep, 1);
                return Iterator(text, activeSep, behavior);
            }
            EndSentinel end() const noexcept { return {}; }

        private:
            std::string_view text{};
            char singleSep = ',';
            std::string_view multiSep{};
            bool hasMultiSep = false;
            String::SplitBehavior behavior = String::KeepEmptyParts;
        };

        constexpr ReversedSplitViewRange reversed() const noexcept
        {
            return hasMultiSep
                ? ReversedSplitViewRange(text, multiSep, behavior)
                : ReversedSplitViewRange(text, singleSep, behavior);
        }

    private:
        std::string_view text{};
        char singleSep = ',';
        std::string_view multiSep{};
        bool hasMultiSep = false;
        String::SplitBehavior behavior = String::KeepEmptyParts;
    };

    inline StringView::SplitViewRange StringView::splitView(char separator, String::SplitBehavior behavior) const noexcept
    {
        return SplitViewRange(sv, separator, behavior);
    }

    inline StringView::SplitViewRange StringView::splitView(StringView separator, String::SplitBehavior behavior) const noexcept
    {
        return SplitViewRange(sv, separator.toStdStringView(), behavior);
    }

    class StringView::SplitAnyViewRange : public Detail::TextViewRangeBase<StringView::SplitAnyViewRange>
    {
    public:
        struct EndSentinel {};

        class Iterator
        {
        public:
            using value_type = StringView;
            using difference_type = int64;

            Iterator() = default;

            Iterator(std::string_view src, std::string_view chars, String::SplitBehavior beh) noexcept
                : text(src), sepChars(chars), behavior(beh), finishedSource(false)
            {
                advance();
            }

            StringView operator*() const noexcept { return current; }
            Iterator& operator++() noexcept { advance(); return *this; }
            void operator++(int) noexcept { ++(*this); }
            bool operator==(EndSentinel) const noexcept { return done; }
            bool operator!=(EndSentinel) const noexcept { return !done; }

        private:
            void advance() noexcept
            {
                while (!finishedSource)
                {
                    if (pos > text.size())
                    {
                        finishedSource = true;
                        done = true;
                        return;
                    }
                    if (sepChars.empty())
                    {
                        const StringView token(text);
                        pos = text.size() + 1;
                        finishedSource = true;
                        if (behavior == String::SkipEmptyParts && token.isEmpty())
                            continue;
                        current = token;
                        done = false;
                        return;
                    }
                    const sizetype nextSep = text.find_first_of(sepChars, pos);
                    StringView token;
                    if (nextSep == std::string_view::npos)
                    {
                        token = StringView(text.substr(pos));
                        pos = text.size() + 1;
                        finishedSource = true;
                    }
                    else
                    {
                        token = StringView(text.substr(pos, nextSep - pos));
                        pos = nextSep + 1;
                    }
                    if (behavior == String::SkipEmptyParts && token.isEmpty())
                        continue;
                    current = token;
                    done = false;
                    return;
                }
                done = true;
            }

            std::string_view text{};
            StringView current{};
            sizetype pos = 0;
            std::string_view sepChars{};
            String::SplitBehavior behavior = String::KeepEmptyParts;
            bool finishedSource = false;
            bool done = true;
        };

        constexpr SplitAnyViewRange(std::string_view src, std::string_view chars, String::SplitBehavior beh) noexcept
            : text(src), sepChars(chars), behavior(beh)
        {
        }

        Iterator begin() const noexcept { return Iterator(text, sepChars, behavior); }
        EndSentinel end() const noexcept { return {}; }

    private:
        std::string_view text{};
        std::string_view sepChars{};
        String::SplitBehavior behavior = String::KeepEmptyParts;
    };

    class StringView::LineViewRange : public Detail::TextViewRangeBase<StringView::LineViewRange>
    {
    public:
        struct EndSentinel {};

        class Iterator
        {
        public:
            using value_type = StringView;
            using difference_type = int64;

            Iterator() = default;

            Iterator(std::string_view src, String::SplitBehavior beh) noexcept
                : text(src), behavior(beh), finishedSource(false)
            {
                advance();
            }

            StringView operator*() const noexcept { return current; }
            Iterator& operator++() noexcept { advance(); return *this; }
            void operator++(int) noexcept { ++(*this); }
            bool operator==(EndSentinel) const noexcept { return done; }
            bool operator!=(EndSentinel) const noexcept { return !done; }

        private:
            void advance() noexcept
            {
                while (!finishedSource)
                {
                    if (pos > text.size())
                    {
                        finishedSource = true;
                        done = true;
                        return;
                    }
                    const sizetype nl = text.find('\n', pos);
                    std::string_view rawLine;
                    if (nl == std::string_view::npos)
                    {
                        rawLine = text.substr(pos);
                        pos = text.size() + 1;
                        finishedSource = true;
                    }
                    else
                    {
                        rawLine = text.substr(pos, nl - pos);
                        pos = nl + 1;
                    }
                    if (!rawLine.empty() && rawLine.back() == '\r')
                        rawLine.remove_suffix(1);
                    const StringView line(rawLine);
                    if (behavior == String::SkipEmptyParts && line.isEmpty())
                        continue;
                    current = line;
                    done = false;
                    return;
                }
                done = true;
            }

            std::string_view text{};
            StringView current{};
            sizetype pos = 0;
            String::SplitBehavior behavior = String::KeepEmptyParts;
            bool finishedSource = false;
            bool done = true;
        };

        constexpr LineViewRange(std::string_view src, String::SplitBehavior beh) noexcept
            : text(src), behavior(beh)
        {
        }

        Iterator begin() const noexcept { return Iterator(text, behavior); }
        EndSentinel end() const noexcept { return {}; }

    private:
        std::string_view text{};
        String::SplitBehavior behavior = String::KeepEmptyParts;
    };

    inline StringView::SplitAnyViewRange StringView::splitViewAny(StringView separators, String::SplitBehavior behavior) const noexcept
    {
        return SplitAnyViewRange(sv, separators.toStdStringView(), behavior);
    }

    inline StringView::LineViewRange StringView::lineViews(String::SplitBehavior behavior) const noexcept
    {
        return LineViewRange(sv, behavior);
    }

    template <typename Pred>
        requires std::predicate<Pred, StringView>
    inline auto StringView::Utf8CharView::where(Pred pred) const
    {
        return Detail::makeTextViewPipe(*this, std::move(pred));
    }

    inline auto StringView::Utf8CharView::trimmed() const
    {
        return Detail::TextViewPipe<Utf8CharView, Detail::AllTextPassPred, true>(*this, Detail::AllTextPassPred{});
    }

    inline auto StringView::Utf8CharView::skip(sizetype countToSkip) const
    {
        return Detail::TextViewPipe<Utf8CharView, Detail::AllTextPassPred, false>(
            *this, Detail::AllTextPassPred{}, static_cast<sizetype>(-1), countToSkip
        );
    }

    inline auto StringView::Utf8CharView::limit(sizetype maxCount) const
    {
        return Detail::TextViewPipe<Utf8CharView, Detail::AllTextPassPred, false>(
            *this, Detail::AllTextPassPred{}, maxCount
        );
    }

    template <typename WhilePred>
        requires std::predicate<WhilePred, StringView>
    inline auto StringView::Utf8CharView::takeWhile(WhilePred whilePred) const
    {
        return Detail::makeTakeWhilePipe(*this, std::move(whilePred));
    }

    template <typename SkipPred>
        requires std::predicate<SkipPred, StringView>
    inline auto StringView::Utf8CharView::skipWhile(SkipPred skipPred) const
    {
        return Detail::makeSkipWhilePipe(*this, std::move(skipPred));
    }

    template <typename InspectFn>
        requires std::invocable<InspectFn, StringView>
    inline auto StringView::Utf8CharView::inspect(InspectFn fn) const
    {
        return Detail::makeTextViewPipe(*this, Detail::AllTextPassPred{}).inspect(std::move(fn));
    }

    inline auto StringView::Utf8CharView::inspect(StringView tag) const
    {
        return Detail::makeTextViewPipe(*this, Detail::AllTextPassPred{}).inspect(tag);
    }

    template <typename... Projs>
        requires(sizeof...(Projs) >= 1)
    inline auto StringView::Utf8CharView::select(Projs... projs) const
    {
        return Detail::makeProjectedViewPipe(*this, std::move(projs)...);
    }

    template <typename CheckPred>
        requires std::predicate<CheckPred, StringView>
    inline bool StringView::Utf8CharView::any(CheckPred checkPred) const
    {
        for (StringView ch : *this)
            if (checkPred(ch))
                return true;
        return false;
    }

    template <typename CheckPred>
        requires std::predicate<CheckPred, StringView>
    inline bool StringView::Utf8CharView::all(CheckPred checkPred) const
    {
        for (StringView ch : *this)
            if (!checkPred(ch))
                return false;
        return true;
    }

    inline String StringView::Utf8CharView::join(StringView separator) const
    {
        String out;
        bool firstItem = true;
        for (StringView ch : *this)
        {
            if (!firstItem && !separator.isEmpty())
                out.append(separator);
            out.append(ch);
            firstItem = false;
        }
        return out;
    }

    inline StringList StringView::Utf8CharView::toList() const
    {
        StringList out;
        for (StringView ch : *this)
            out.append(String(ch));
        return out;
    }
} // namespace Kite



namespace std
{
    template <> struct hash<Kite::String>
    {
        std::size_t operator()(const Kite::String& s) const noexcept
        {
            return std::hash<std::string_view>{}(s.view());
        }
    };

    template <> struct hash<Kite::StringView>
    {
        std::size_t operator()(Kite::StringView s) const noexcept
        {
            return std::hash<std::string_view>{}(s.view());
        }
    };
} // namespace std
