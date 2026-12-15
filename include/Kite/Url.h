// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "String.h"

#include <cctype>
#include <cstdint>
#include <utility>

namespace Kite
{
    /// @brief RFC 3986 URL parser, builder, and query parameter manipulator.
    ///
    /// @code
    /// Url url("http://localhost:8080/api/items");
    /// url.addQueryItem("limit", "25");
    /// @endcode
    class Url
    {
    public:
        enum FormattingOption : unsigned int
        {
            None = 0x0,
            RemoveFilename = 0x1,
            StripTrailingSlash = 0x2,
            NormalizePathSegments = 0x4
        };

        using FormattingOptions = unsigned int;
        using QueryItem = Pair<String, String>;
        using QueryList = List<QueryItem>;

        Url() = default;

        Url(std::nullptr_t) = delete;

        template <typename T>
            requires(!std::same_as<std::remove_cvref_t<T>, Url> &&
                     !std::same_as<std::remove_cvref_t<T>, std::nullptr_t> &&
                     std::convertible_to<T, StringView>)
        Url(T&& url)
        {
            parse(StringView(std::forward<T>(url)));
        }

        bool isEmpty() const noexcept
        {
            return m_scheme.isEmpty() && m_host.isEmpty() && m_path.isEmpty() && m_queryItems.empty() &&
                   m_fragment.isEmpty();
        }

        bool isValid() const noexcept
        {
            return m_valid && !isEmpty();
        }

        bool isLocalFile() const noexcept
        {
            return m_scheme == "file";
        }

        bool isRelative() const noexcept
        {
            return m_scheme.isEmpty();
        }

        bool hasQuery() const noexcept
        {
            return !m_queryItems.empty();
        }

        bool hasFragment() const noexcept
        {
            return !m_fragment.isEmpty();
        }

        String fileName() const
        {
            if (m_path.isEmpty())
                return {};
            const auto slash = m_path.lastIndexOf('/');
            return (slash == String::npos) ? m_path : m_path.mid(slash + 1);
        }

        static Url fromLocalFile(StringView localFile)
        {
            Url u;
            if (localFile.isEmpty() || hasControlOrNul(localFile))
                return u;

            String normalized(localFile);
            normalized.replace('\\', '/');

            u.m_scheme = "file";
            u.m_valid = true;

            if (normalized.startsWith("//"))
            {
                const StringView rest = StringView(normalized).mid(2);
                const auto slashPos = rest.indexOf('/');
                if (slashPos == StringView::npos)
                {
                    u.m_host = String(rest);
                    u.m_path = "/";
                }
                else
                {
                    u.m_host = String(rest.left(slashPos));
                    u.m_path = String(rest.mid(slashPos));
                }
                return u;
            }

            if (normalized.size() >= 2 && std::isalpha(static_cast<unsigned char>(normalized[0])) &&
                normalized[1] == ':')
            {
                normalized.prepend('/');
            }

            u.m_path = std::move(normalized);
            return u;
        }

        static Url fromUserInput(StringView userInput, StringView workingDirectory = {})
        {
            if (hasControlOrNul(userInput))
                return {};

            const StringView sv = userInput.trimmed();
            if (sv.isEmpty())
                return {};
            if (sv.indexOf("://") != StringView::npos)
                return Url(sv);

            const bool isWinDrive =
                sv.size() >= 2 && std::isalpha(static_cast<unsigned char>(sv[0])) && sv[1] == ':' &&
                (sv.size() == 2 || sv[2] == '/' || sv[2] == '\\');
            const bool isExplicitRelPath =
                sv == "." || sv == ".." || sv.startsWith("./") || sv.startsWith("../") ||
                sv.startsWith(".\\") || sv.startsWith("..\\");
            const bool isAbsPath = sv.startsWith('/') || sv.startsWith('\\') || isWinDrive;

            if (isAbsPath || isExplicitRelPath)
            {
                if (isAbsPath || workingDirectory.isEmpty())
                    return fromLocalFile(sv);

                String base(workingDirectory);
                base.replace('\\', '/');
                while (base.size() > 1 && base.endsWith('/'))
                    base.chop(1);
                String rel(sv);
                rel.replace('\\', '/');
                if (!base.endsWith('/'))
                    base.append('/');
                base.append(rel);
                return fromLocalFile(base);
            }

            // Check whether this is a scheme without '//' (e.g., mailto:user@example.com), distinguishing from host:port
            const auto colonPos = sv.indexOf(':');
            const auto slashPos = sv.indexOf('/');
            const auto dotPos = sv.indexOf('.');
            if (colonPos != StringView::npos && colonPos > 0 &&
                (slashPos == StringView::npos || colonPos < slashPos) &&
                (dotPos == StringView::npos || colonPos < dotPos))
            {
                const StringView afterColon = sv.mid(colonPos + 1);
                if (parseStrictPort(afterColon) <= 0)
                {
                    bool validScheme = std::isalpha(static_cast<unsigned char>(sv[0])) != 0;
                    for (sizetype i = 1; i < colonPos && validScheme; ++i)
                    {
                        const auto ch = static_cast<unsigned char>(sv[i]);
                        validScheme = std::isalnum(ch) != 0 || ch == '+' || ch == '-' || ch == '.';
                    }
                    if (validScheme)
                    {
                        Url u;
                        u.m_scheme = String(sv.left(colonPos)).toLower();
                        u.m_path = String(afterColon);
                        u.m_valid = !u.m_path.isEmpty();
                        return u;
                    }
                }
            }

            String withScheme("http://");
            withScheme.append(sv);
            return Url(withScheme);
        }

        String toLocalFile() const
        {
            if (!isLocalFile())
                return {};

            if (!m_host.isEmpty())
            {
                String unc("//");
                unc.append(m_host);
                if (!m_path.isEmpty())
                {
                    if (!m_path.startsWith('/'))
                        unc.append('/');
                    unc.append(m_path);
                }
                return unc;
            }

            if (m_path.size() >= 3 && m_path[0] == '/' && std::isalpha(static_cast<unsigned char>(m_path[1])) &&
                m_path[2] == ':')
            {
                return m_path.mid(1);
            }

            return m_path;
        }

        const String& scheme() const noexcept
        {
            return m_scheme;
        }

        void setScheme(StringView scheme)
        {
            if (hasControlOrNul(scheme))
            {
                m_valid = false;
                return;
            }
            m_scheme = String(scheme).toLower();
            m_valid = true;
        }

        const String& userName() const noexcept
        {
            return m_userName;
        }

        void setUserName(StringView user)
        {
            m_userName = user;
            m_valid = true;
        }

        const String& password() const noexcept
        {
            return m_password;
        }

        void setPassword(StringView pass)
        {
            m_password = pass;
            m_valid = true;
        }

        const String& host() const noexcept
        {
            return m_host;
        }

        String topLevelDomain() const
        {
            if (m_host.isEmpty() || m_host.contains(':'))
                return {};

            StringView h = m_host;
            while (h.endsWith('.'))
                h = h.left(h.size() - 1);

            const auto lastDot = h.lastIndexOf('.');
            if (lastDot == StringView::npos || lastDot + 1 >= h.size())
                return {};

            // IPv4 addresses do not have a top-level domain
            bool allDigitsOrDots = true;
            for (char c : h)
            {
                if ((c < '0' || c > '9') && c != '.')
                {
                    allDigitsOrDots = false;
                    break;
                }
            }
            if (allDigitsOrDots)
                return {};

            return String(h.mid(lastDot)).toLower();
        }

        void setHost(StringView host)
        {
            if (hasControlOrNul(host))
            {
                m_valid = false;
                return;
            }
            m_host = host;
            m_valid = true;
        }

        int port(int defaultPort = -1) const noexcept
        {
            return m_port > 0 ? m_port : defaultPort;
        }

        void setPort(int port) noexcept
        {
            m_port = (port > 0 && port <= 65535) ? port : -1;
            m_valid = true;
        }

        const String& path() const noexcept
        {
            return m_path;
        }

        void setPath(StringView path)
        {
            if (hasControlOrNul(path))
            {
                m_valid = false;
                return;
            }
            m_path = path;
            m_valid = true;
        }

        const QueryList& queryItems() const noexcept
        {
            return m_queryItems;
        }

        void clearQuery() noexcept
        {
            m_queryItems.clear();
        }

        void addQueryItem(StringView key, StringView value)
        {
            m_queryItems.emplace_back(String(key), String(value));
            m_valid = true;
        }

        void setQueryItems(QueryList items)
        {
            m_queryItems = std::move(items);
            m_valid = true;
        }

        bool hasQueryItem(StringView key) const noexcept
        {
            for (const auto& item : m_queryItems)
            {
                if (item.first == key)
                    return true;
            }
            return false;
        }

        String queryItemValue(StringView key, const String& defaultValue = {}) const
        {
            for (const auto& item : m_queryItems)
            {
                if (item.first == key)
                    return item.second;
            }
            return defaultValue;
        }

        String query(bool encoded = true) const
        {
            if (m_queryItems.empty())
                return {};

            String out;
            for (std::size_t i = 0; i < m_queryItems.size(); ++i)
            {
                if (i > 0)
                    out.append('&');
                if (encoded)
                {
                    out.append(percentEncode(m_queryItems[i].first, true));
                    out.append('=');
                    out.append(percentEncode(m_queryItems[i].second, true));
                }
                else
                {
                    out.append(m_queryItems[i].first);
                    out.append('=');
                    out.append(m_queryItems[i].second);
                }
            }
            return out;
        }

        const String& fragment() const noexcept
        {
            return m_fragment;
        }

        void setFragment(StringView fragment)
        {
            m_fragment = fragment;
            m_valid = true;
        }

        String pathWithQuery() const
        {
            String res = m_path.isEmpty() ? String("/") : m_path;
            const String q = query(true);
            if (!q.isEmpty())
            {
                res.append('?');
                res.append(q);
            }
            return res;
        }

        String toString(bool hidePassword = false) const
        {
            if (!isValid())
                return {};

            String out;
            if (!m_scheme.isEmpty())
            {
                out.append(m_scheme);
                out.append("://");
            }

            if (!m_userName.isEmpty() || !m_password.isEmpty())
            {
                out.append(percentEncode(m_userName, false));
                if (!m_password.isEmpty())
                {
                    out.append(':');
                    if (hidePassword)
                        out.append("***");
                    else
                        out.append(percentEncode(m_password, false));
                }
                out.append('@');
            }

            if (!m_host.isEmpty())
            {
                const bool isIpv6 = m_host.contains(":") && !m_host.startsWith("[");
                if (isIpv6)
                    out.append('[');
                out.append(m_host);
                if (isIpv6)
                    out.append(']');
            }

            if (m_port > 0)
            {
                out.append(':');
                out.append(String::number(m_port));
            }

            if (!m_path.isEmpty())
            {
                if (!m_host.isEmpty() && !m_path.startsWith("/"))
                    out.append('/');
                out.append(m_path);
            }

            const String q = query(true);
            if (!q.isEmpty())
            {
                out.append('?');
                out.append(q);
            }

            if (!m_fragment.isEmpty())
            {
                out.append('#');
                out.append(percentEncode(m_fragment, false));
            }

            return out;
        }

        Url adjusted(FormattingOptions options) const
        {
            Url res = *this;
            if (options == None)
                return res;

            if ((options & NormalizePathSegments) != 0 && !res.m_path.isEmpty())
                res.m_path = normalizePathSegments(res.m_path);

            if ((options & RemoveFilename) != 0 && !res.m_path.isEmpty())
            {
                const auto slash = res.m_path.lastIndexOf('/');
                if (slash == String::npos)
                    res.m_path.clear();
                else
                    res.m_path = res.m_path.left(slash + 1);
            }

            if ((options & StripTrailingSlash) != 0 && res.m_path.size() > 1 && res.m_path.endsWith('/'))
            {
                while (res.m_path.size() > 1 && res.m_path.endsWith('/'))
                    res.m_path.chop(1);
            }

            return res;
        }

        bool isParentOf(const Url& childUrl) const
        {
            if (!isValid() || !childUrl.isValid())
                return false;

            if (m_scheme != childUrl.m_scheme || m_host != childUrl.m_host || m_port != childUrl.m_port ||
                m_userName != childUrl.m_userName || m_password != childUrl.m_password)
            {
                return false;
            }

            String parentPath = m_path.isEmpty() ? String("/") : m_path;
            String childPath = childUrl.m_path.isEmpty() ? String("/") : childUrl.m_path;

            if (!parentPath.startsWith('/'))
                parentPath.prepend('/');
            if (!childPath.startsWith('/'))
                childPath.prepend('/');

            if (!parentPath.endsWith('/'))
                parentPath.append('/');

            if (childPath.size() <= parentPath.size())
                return false;

            return childPath.startsWith(parentPath);
        }

        Url resolved(const Url& relative) const
        {
            if (!relative.scheme().isEmpty())
                return relative;

            Url res = *this;
            res.m_fragment = relative.m_fragment;

            if (!relative.host().isEmpty())
            {
                res.m_userName = relative.m_userName;
                res.m_password = relative.m_password;
                res.m_host = relative.m_host;
                res.m_port = relative.m_port;
                res.m_path = relative.m_path;
                res.m_queryItems = relative.m_queryItems;
                return res;
            }

            if (relative.m_path.isEmpty())
            {
                if (!relative.m_queryItems.empty())
                    res.m_queryItems = relative.m_queryItems;
                return res;
            }

            res.m_queryItems = relative.m_queryItems;
            if (relative.m_path.startsWith("/"))
            {
                res.m_path = relative.m_path;
            }
            else
            {
                const auto slash = m_path.lastIndexOf('/');
                if (slash == String::npos)
                    res.m_path = "/" + relative.m_path;
                else
                    res.m_path = m_path.left(slash + 1) + relative.m_path;
            }
            return res;
        }

        static String percentEncode(StringView input, bool spaceAsPlus = false)
        {
            static constexpr char hex[] = "0123456789ABCDEF";
            String out;
            out.reserve(input.size() * 3 / 2);
            for (char ch : input)
            {
                const auto c = static_cast<unsigned char>(ch);
                const bool unreserved = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                                        c == '-' || c == '_' || c == '.' || c == '~';
                if (unreserved)
                {
                    out.append(ch);
                }
                else if (c == ' ' && spaceAsPlus)
                {
                    out.append('+');
                }
                else
                {
                    out.append('%');
                    out.append(hex[(c >> 4) & 0x0Fu]);
                    out.append(hex[c & 0x0Fu]);
                }
            }
            return out;
        }

        static String percentDecode(StringView input, bool plusAsSpace = true)
        {
            auto hexVal = [](char h) noexcept -> int
            {
                if (h >= '0' && h <= '9')
                    return h - '0';
                if (h >= 'a' && h <= 'f')
                    return 10 + (h - 'a');
                if (h >= 'A' && h <= 'F')
                    return 10 + (h - 'A');
                return -1;
            };

            String out;
            out.reserve(input.size());
            for (std::size_t i = 0; i < input.size(); ++i)
            {
                const char c = input[i];
                if (c == '+' && plusAsSpace)
                {
                    out.append(' ');
                }
                else if (c == '%' && i + 2 < input.size())
                {
                    const int hi = hexVal(input[i + 1]);
                    const int lo = hexVal(input[i + 2]);
                    if (hi >= 0 && lo >= 0)
                    {
                        out.append(static_cast<char>((hi << 4) | lo));
                        i += 2;
                        continue;
                    }
                    out.append(c);
                }
                else
                {
                    out.append(c);
                }
            }
            return out;
        }

        bool operator==(const Url& other) const
        {
            return toString() == other.toString();
        }

        bool operator!=(const Url& other) const
        {
            return !(*this == other);
        }

    private:
        static String normalizePathSegments(StringView rawPath)
        {
            const bool leadingSlash = rawPath.startsWith('/');
            const bool trailingSlash =
                rawPath.endsWith('/') || rawPath == "." || rawPath == ".." ||
                rawPath.endsWith("/.") || rawPath.endsWith("/..");

            List<StringView> stack;
            StringView rest = rawPath;
            while (!rest.isEmpty())
            {
                const auto slash = rest.indexOf('/');
                const StringView seg = (slash == StringView::npos) ? rest : rest.left(slash);
                if (!seg.isEmpty() && seg != ".")
                {
                    if (seg == "..")
                    {
                        if (!stack.empty() && stack.back() != "..")
                            stack.pop_back();
                        else if (!leadingSlash)
                            stack.push_back(seg);
                    }
                    else
                    {
                        stack.push_back(seg);
                    }
                }
                if (slash == StringView::npos)
                    break;
                rest = rest.mid(slash + 1);
            }

            String out;
            if (leadingSlash)
                out.append('/');
            for (std::size_t i = 0; i < stack.size(); ++i)
            {
                if (i > 0)
                    out.append('/');
                out.append(stack[i]);
            }
            if (trailingSlash && !out.endsWith('/'))
                out.append('/');
            return out;
        }

        static bool hasControlOrNul(StringView sv) noexcept
        {
            for (char ch : sv)
            {
                const auto c = static_cast<unsigned char>(ch);
                if (c < 0x20u || c == 0x7Fu)
                    return true;
            }
            return false;
        }

        static int parseStrictPort(StringView sv) noexcept
        {
            if (sv.isEmpty() || sv.size() > 5)
                return -1;
            int val = 0;
            for (char c : sv)
            {
                if (c < '0' || c > '9')
                    return -1;
                val = val * 10 + (c - '0');
            }
            return (val > 0 && val <= 65535) ? val : -1;
        }

        void parse(StringView raw)
        {
            m_valid = false;
            m_scheme.clear();
            m_userName.clear();
            m_password.clear();
            m_host.clear();
            m_port = -1;
            m_path.clear();
            m_queryItems.clear();
            m_fragment.clear();

            if (hasControlOrNul(raw))
                return;

            StringView sv = raw.trimmed();
            if (sv.isEmpty())
                return;

            if (const auto hashCut = sv.splitOnce('#'))
            {
                m_fragment = percentDecode(hashCut.second, false);
                sv = hashCut.first;
            }

            if (const auto queryCut = sv.splitOnce('?'))
            {
                parseQuery(queryCut.second);
                sv = queryCut.first;
            }

            if (const auto schemeCut = sv.splitOnce("://"))
            {
                if (schemeCut.first.isEmpty())
                    return;
                m_scheme = schemeCut.first.toString().toLower();
                sv = schemeCut.second;

                const auto slashCut = sv.splitOnce('/');
                const StringView authority = slashCut.first;
                if (authority.isEmpty())
                {
                    if (m_scheme != "file" || !slashCut)
                        return;
                }
                else if (!parseAuthority(authority))
                {
                    return;
                }

                m_path = slashCut ? ("/" + slashCut.second) : String();
                m_valid = true;
                return;
            }

            m_path = String(sv);
            m_valid = !m_path.isEmpty() || !m_queryItems.empty() || !m_fragment.isEmpty();
        }

        bool parseAuthority(StringView authority)
        {
            StringView hostPort = authority;
            const auto atPos = authority.lastIndexOf('@');
            if (atPos != StringView::npos)
            {
                const StringView userInfo = authority.left(atPos);
                hostPort = authority.mid(atPos + 1);
                const auto [uName, uPass] = userInfo.splitOnce(':');
                m_userName = percentDecode(uName, false);
                if (!uPass.isEmpty())
                    m_password = percentDecode(uPass, false);
            }

            if (hostPort.isEmpty())
                return false;

            if (hostPort.startsWith('['))
            {
                const auto close = hostPort.indexOf(']');
                if (close == StringView::npos)
                    return false;
                m_host = String(hostPort.mid(1, close - 1));
                if (close + 1 < hostPort.size())
                {
                    if (hostPort[close + 1] != ':')
                        return false;
                    const int p = parseStrictPort(hostPort.mid(close + 2));
                    if (p <= 0)
                        return false;
                    m_port = p;
                }
                return !m_host.isEmpty();
            }

            if (const auto colonCut = hostPort.splitOnce(':'))
            {
                m_host = colonCut.first.toString();
                const int p = parseStrictPort(colonCut.second);
                if (p <= 0)
                    return false;
                m_port = p;
            }
            else
            {
                m_host = hostPort.toString();
            }
            return !m_host.isEmpty();
        }

        void parseQuery(StringView q)
        {
            for (StringView pair : q.splitView('&', String::SkipEmptyParts))
            {
                const auto [keyView, valView] = pair.splitOnce('=');
                m_queryItems.emplace_back(percentDecode(keyView, true), percentDecode(valView, true));
            }
        }

        bool m_valid = false;
        String m_scheme;
        String m_userName;
        String m_password;
        String m_host;
        int m_port = -1;
        String m_path;
        QueryList m_queryItems;
        String m_fragment;
    };
} // namespace Kite
