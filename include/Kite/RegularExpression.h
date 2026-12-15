// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Containers.h"
#include "String.h"

#include <cstddef>
#include <iterator>
#include <regex>
#include <string>
#include <utility>

namespace Kite
{
    class RegularExpressionMatch
    {
    public:
        RegularExpressionMatch() = default;

        bool hasMatch() const noexcept
        {
            return m_hasMatch;
        }

        explicit operator bool() const noexcept
        {
            return m_hasMatch;
        }

        int lastCapturedIndex() const noexcept
        {
            return m_hasMatch ? static_cast<int>(m_groups.size()) - 1 : -1;
        }

        String captured(int nth = 0) const
        {
            if (!m_hasMatch || nth < 0 || static_cast<std::size_t>(nth) >= m_groups.size())
                return {};
            return m_groups[static_cast<std::size_t>(nth)].text;
        }

        StringList capturedTexts() const
        {
            StringList list;
            for (const auto& g : m_groups)
                list.append(g.text);
            return list;
        }

        std::size_t capturedStart(int nth = 0) const noexcept
        {
            if (!m_hasMatch || nth < 0 || static_cast<std::size_t>(nth) >= m_groups.size())
                return String::npos;
            return m_groups[static_cast<std::size_t>(nth)].start;
        }

        sizetype capturedLength(int nth = 0) const noexcept
        {
            if (!m_hasMatch || nth < 0 || static_cast<sizetype>(nth) >= m_groups.size())
                return 0;
            return m_groups[static_cast<sizetype>(nth)].text.size();
        }

        sizetype capturedEnd(int nth = 0) const noexcept
        {
            const sizetype s = capturedStart(nth);
            if (s == String::npos)
                return String::npos;
            return s + capturedLength(nth);
        }

        bool hasCaptured(int nth = 0) const noexcept
        {
            return m_hasMatch && nth >= 0 && static_cast<std::size_t>(nth) < m_groups.size()
                   && m_groups[static_cast<std::size_t>(nth)].start != String::npos;
        }

        int groupIndex(StringView name) const noexcept
        {
            if (!m_hasMatch || name.isEmpty())
                return -1;
            for (sizetype i = 0; i < m_groupNames.size(); ++i)
            {
                if (m_groupNames[i] == name)
                    return static_cast<int>(i);
            }
            return -1;
        }

        bool hasCaptured(StringView name) const noexcept
        {
            const int idx = groupIndex(name);
            return idx >= 0 && hasCaptured(idx);
        }

        String captured(StringView name, StringView defaultValue = {}) const
        {
            const int idx = groupIndex(name);
            return hasCaptured(idx) ? captured(idx) : String(defaultValue);
        }

        std::size_t capturedStart(StringView name) const noexcept
        {
            const int idx = groupIndex(name);
            return idx >= 0 ? capturedStart(idx) : String::npos;
        }

        sizetype capturedLength(StringView name) const noexcept
        {
            const int idx = groupIndex(name);
            return idx >= 0 ? capturedLength(idx) : 0;
        }

        sizetype capturedEnd(StringView name) const noexcept
        {
            const int idx = groupIndex(name);
            return idx >= 0 ? capturedEnd(idx) : String::npos;
        }

        Map<String, String> capturedMap() const
        {
            Map<String, String> result;
            if (!m_hasMatch)
                return result;
            const sizetype count = m_groups.size() < m_groupNames.size() ? m_groups.size() : m_groupNames.size();
            for (sizetype i = 1; i < count; ++i)
            {
                if (!m_groupNames[i].isEmpty() && m_groups[i].start != String::npos)
                    result.insert(m_groupNames[i], m_groups[i].text);
            }
            return result;
        }

    private:
        friend class RegularExpression;

        struct Group
        {
            String text;
            std::size_t start = String::npos;
        };

        bool m_hasMatch = false;
        List<Group> m_groups;
        StringList m_groupNames;
    };

    /// @brief Regular expression matcher with named capture groups and global replacement.
    ///
    /// @code
    /// RegularExpression re(R"((\w+)=(\d+))");
    /// auto m = re.match("port=8080");
    /// if (m.hasMatch())
    ///     println("{} -> {}", m.captured(1), m.captured(2));
    /// @endcode
    class RegularExpression
    {
    public:
        enum PatternOption : unsigned int
        {
            NoPatternOption = 0x0,
            CaseInsensitiveOption = 0x1,
            MultilineOption = 0x2
        };

        RegularExpression() = default;

        explicit RegularExpression(StringView pattern, unsigned int options = NoPatternOption)
            : m_pattern(pattern), m_options(options)
        {
            compile();
        }

        explicit RegularExpression(const char* pattern, unsigned int options = NoPatternOption)
            : m_pattern(pattern ? pattern : ""), m_options(options)
        {
            compile();
        }

        const String& pattern() const noexcept
        {
            return m_pattern;
        }

        void setPattern(StringView pattern)
        {
            m_pattern = pattern;
            compile();
        }

        unsigned int patternOptions() const noexcept
        {
            return m_options;
        }

        void setPatternOptions(unsigned int options)
        {
            m_options = options;
            compile();
        }

        bool isValid() const noexcept
        {
            return m_valid;
        }

        const String& errorString() const noexcept
        {
            return m_error;
        }

        int captureCount() const noexcept
        {
            return m_valid ? static_cast<int>(m_regex.mark_count()) : -1;
        }

        StringList namedCaptureGroups() const
        {
            if (!m_valid)
                return {};

            StringList names;
            names.append(String());

            bool inCharClass = false;
            for (sizetype i = 0; i < m_pattern.size(); ++i)
            {
                const char c = m_pattern[i];
                if (c == '\\')
                {
                    ++i;
                    continue;
                }
                if (inCharClass)
                {
                    if (c == ']')
                        inCharClass = false;
                    continue;
                }
                if (c == '[')
                {
                    inCharClass = true;
                    continue;
                }
                if (c == '(')
                {
                    if (i + 1 < m_pattern.size() && m_pattern[i + 1] == '?')
                    {
                        if (i + 3 < m_pattern.size() && m_pattern[i + 2] == '<'
                            && m_pattern[i + 3] != '=' && m_pattern[i + 3] != '!')
                        {
                            const sizetype nameStart = i + 3;
                            sizetype nameEnd = nameStart;
                            while (nameEnd < m_pattern.size() && m_pattern[nameEnd] != '>')
                                ++nameEnd;
                            if (nameEnd < m_pattern.size() && nameEnd > nameStart)
                            {
                                names.append(String(m_pattern.data() + nameStart, nameEnd - nameStart));
                                i = nameEnd;
                            }
                        }
                    }
                    else
                    {
                        names.append(String());
                    }
                }
            }
            return names;
        }

        RegularExpressionMatch match(StringView subject, sizetype offset = 0) const
        {
            RegularExpressionMatch res;
            if (!m_valid || offset > subject.size())
                return res;

            std::match_results<StringView::const_iterator> m;
            const auto flags = (offset > 0) ? std::regex_constants::match_prev_avail
                                            : std::regex_constants::match_default;
            if (!std::regex_search(
                    subject.begin() + static_cast<std::ptrdiff_t>(offset), subject.end(), m, m_regex, flags
                ))
                return res;

            res.m_hasMatch = true;
            res.m_groupNames = m_groupNames;
            res.m_groups.reserve(m.size());
            for (sizetype i = 0; i < m.size(); ++i)
            {
                if (m[i].matched)
                {
                    const sizetype startPos = offset + static_cast<sizetype>(m.position(i));
                    const sizetype matchLen = static_cast<sizetype>(m[i].length());
                    res.m_groups.append(RegularExpressionMatch::Group{
                        matchLen > 0 ? String(&(*m[i].first), matchLen) : String(), startPos});
                }
                else
                {
                    res.m_groups.append(RegularExpressionMatch::Group{String(), String::npos});
                }
            }
            return res;
        }

        RegularExpressionMatch match(const char* subject, sizetype offset = 0) const
        {
            return subject ? match(StringView(subject), offset) : RegularExpressionMatch();
        }

        List<RegularExpressionMatch> globalMatch(StringView subject, sizetype offset = 0) const
        {
            List<RegularExpressionMatch> matches;
            if (!m_valid || offset > subject.size())
                return matches;

            sizetype pos = offset;
            while (pos <= subject.size())
            {
                RegularExpressionMatch m = match(subject, pos);
                if (!m.hasMatch())
                    break;

                const sizetype start = m.capturedStart(0);
                const sizetype len = m.capturedLength(0);
                matches.append(std::move(m));

                if (len == 0)
                {
                    if (start >= subject.size())
                        break;
                    pos = start + 1;
                }
                else
                {
                    pos = start + len;
                }
            }
            return matches;
        }

        List<RegularExpressionMatch> globalMatch(const char* subject, sizetype offset = 0) const
        {
            return subject ? globalMatch(StringView(subject), offset) : List<RegularExpressionMatch>{};
        }

        String replaceIn(StringView subject, StringView replacement) const
        {
            if (!m_valid)
                return String(subject);
            const String rep(replacement);
            String out;
            out.reserve(subject.size());
            std::regex_replace(std::back_inserter(out), subject.begin(), subject.end(), m_regex, rep.c_str());
            return out;
        }

        String replaceIn(const char* subject, const char* replacement) const
        {
            return replaceIn(
                subject ? StringView(subject) : StringView(), replacement ? StringView(replacement) : StringView()
            );
        }

        bool isMatch(StringView subject, sizetype offset = 0) const
        {
            return match(subject, offset).hasMatch();
        }

        bool isMatch(const char* subject, sizetype offset = 0) const
        {
            return subject ? isMatch(StringView(subject), offset) : false;
        }

        bool containsMatch(StringView subject, sizetype offset = 0) const
        {
            return isMatch(subject, offset);
        }

        String extract(StringView subject, int nth = 0, StringView defaultValue = {}) const
        {
            const RegularExpressionMatch m = match(subject);
            return m.hasCaptured(nth) ? m.captured(nth) : String(defaultValue);
        }

        String extract(StringView subject, StringView groupName, StringView defaultValue = {}) const
        {
            const RegularExpressionMatch m = match(subject);
            return m.captured(groupName, defaultValue);
        }

        StringList split(StringView subject, SplitBehavior behavior = KeepEmptyParts) const
        {
            StringList parts;
            if (!m_valid)
            {
                if (behavior == KeepEmptyParts || !subject.isEmpty())
                    parts.append(String(subject));
                return parts;
            }

            sizetype cursor = 0;
            for (const auto& m : globalMatch(subject))
            {
                const sizetype start = m.capturedStart(0);
                const sizetype len = m.capturedLength(0);
                if (len == 0)
                    continue;
                const StringView piece = subject.sliced(cursor, start - cursor);
                if (behavior == KeepEmptyParts || !piece.isEmpty())
                    parts.append(String(piece));
                cursor = start + len;
            }
            const StringView tail = subject.sliced(cursor);
            if (behavior == KeepEmptyParts || !tail.isEmpty())
                parts.append(String(tail));
            return parts;
        }

        static String escape(StringView str)
        {
            String out;
            out.reserve(str.size() * 2);
            for (char c : str)
            {
                switch (c)
                {
                    case '\\':
                    case '^':
                    case '$':
                    case '.':
                    case '|':
                    case '?':
                    case '*':
                    case '+':
                    case '(':
                    case ')':
                    case '[':
                    case ']':
                    case '{':
                    case '}':
                        out.append('\\');
                        out.append(c);
                        break;
                    default: out.append(c); break;
                }
            }
            return out;
        }

        static String anchoredPattern(StringView expression)
        {
            String out;
            out.reserve(expression.size() + 6);
            out.append("^(?:");
            out.append(expression);
            out.append(")$");
            return out;
        }

        static String wildcardToRegularExpression(StringView pattern)
        {
            String rx;
            rx.reserve(pattern.size() * 2);
            for (char c : pattern)
            {
                if (c == '*')
                    rx.append(".*");
                else if (c == '?')
                    rx.append('.');
                else
                    rx.append(escape(StringView(&c, 1)));
            }
            return anchoredPattern(rx);
        }

        static RegularExpression fromWildcard(StringView pattern, CaseSensitivity cs = CaseInsensitive)
        {
            const unsigned int opts = (cs == CaseInsensitive) ? CaseInsensitiveOption : NoPatternOption;
            return RegularExpression(wildcardToRegularExpression(pattern), opts);
        }

    private:
        void compile()
        {
            m_valid = false;
            m_error.clear();

            auto syntax = std::regex_constants::ECMAScript;
            if ((m_options & CaseInsensitiveOption) != 0)
                syntax |= std::regex_constants::icase;
            if ((m_options & MultilineOption) != 0)
                syntax |= std::regex_constants::multiline;

            String compiledPattern;
            compiledPattern.reserve(m_pattern.size());
            bool inCharClass = false;
            for (sizetype i = 0; i < m_pattern.size(); ++i)
            {
                const char c = m_pattern[i];
                if (c == '\\')
                {
                    compiledPattern.append(c);
                    if (i + 1 < m_pattern.size())
                        compiledPattern.append(m_pattern[++i]);
                    continue;
                }
                if (inCharClass)
                {
                    if (c == ']')
                        inCharClass = false;
                    compiledPattern.append(c);
                    continue;
                }
                if (c == '[')
                {
                    inCharClass = true;
                    compiledPattern.append(c);
                    continue;
                }
                if (c == '(' && i + 3 < m_pattern.size() && m_pattern[i + 1] == '?'
                    && m_pattern[i + 2] == '<' && m_pattern[i + 3] != '=' && m_pattern[i + 3] != '!')
                {
                    const sizetype nameStart = i + 3;
                    sizetype nameEnd = nameStart;
                    while (nameEnd < m_pattern.size() && m_pattern[nameEnd] != '>')
                        ++nameEnd;
                    if (nameEnd < m_pattern.size() && nameEnd > nameStart)
                    {
                        compiledPattern.append('(');
                        i = nameEnd;
                        continue;
                    }
                }
                compiledPattern.append(c);
            }

            try
            {
                m_regex = std::regex(compiledPattern.data(), compiledPattern.size(), syntax);
                m_valid = true;
                m_groupNames = namedCaptureGroups();
            }
            catch (const std::regex_error& ex)
            {
                m_error = ex.what();
                m_valid = false;
                m_groupNames.clear();
            }
        }

        String m_pattern;
        unsigned int m_options = NoPatternOption;
        std::regex m_regex;
        bool m_valid = false;
        String m_error;
        StringList m_groupNames;
    };
} // namespace Kite
