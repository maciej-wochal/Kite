// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Containers.h"
#include "DateTime.h"
#include "File.h"
#include "RandomGenerator.h"
#include "String.h"
#include "Thread.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace Kite
{
    struct XmlParseError
    {
        bool hasError = false;
        sizetype offset = 0;
        String message;

        explicit operator bool() const noexcept
        {
            return hasError;
        }
    };

    class XmlElement
    {
        struct PathStep
        {
            bool recursive = false;
            StringView tag;
            bool hasAttrFilter = false;
            bool checkAttrValue = false;
            StringView attrName;
            StringView attrValue;
            bool hasIndex = false;
            sizetype index = 0;
        };

    public:
        XmlElement() = default;

        explicit XmlElement(String name, String textValue = {})
            : fullName(std::move(name)), textContent(std::move(textValue))
        {
        }

        bool isNull() const noexcept
        {
            return fullName.isEmpty();
        }

        const String& tagName() const noexcept
        {
            return fullName;
        }

        void setTagName(String name)
        {
            fullName = std::move(name);
        }

        String prefix() const
        {
            const auto cut = fullName.view().splitOnce(':');
            return cut ? cut.first.toString() : String();
        }

        String localName() const
        {
            const auto cut = fullName.view().splitOnce(':');
            return cut ? cut.second.toString() : fullName;
        }

        bool matchesName(StringView query, bool matchLocalName = true) const noexcept
        {
            const StringView fn(fullName);
            if (fn == query)
                return true;
            if (!matchLocalName)
                return false;
            const auto fnCut = fn.splitOnce(':');
            const StringView loc = fnCut ? fnCut.second : fn;
            const auto qCut = query.splitOnce(':');
            const StringView qLoc = qCut ? qCut.second : query;
            return loc == qLoc;
        }

        const String& text() const noexcept
        {
            return textContent;
        }

        void setText(String value)
        {
            textContent = std::move(value);
        }

        void setAttribute(String name, String value)
        {
            attrs[std::move(name)] = std::move(value);
        }

        void removeAttribute(StringView name)
        {
            attrs.erase(String(name));
        }

        bool hasAttribute(StringView name) const
        {
            return attrs.find(String(name)) != attrs.end();
        }

        String attribute(StringView name, StringView defaultValue = {}) const
        {
            const auto it = attrs.find(String(name));
            return it != attrs.end() ? it->second : String(defaultValue);
        }

        const Map<String, String>& attributes() const noexcept
        {
            return attrs;
        }

        XmlElement& addChild(XmlElement child)
        {
            childNodes.push_back(std::move(child));
            return childNodes.back();
        }

        XmlElement& addChild(String name, String textValue = {})
        {
            childNodes.emplace_back(std::move(name), std::move(textValue));
            return childNodes.back();
        }

        const List<XmlElement>& children() const noexcept
        {
            return childNodes;
        }

        List<XmlElement>& children() noexcept
        {
            return childNodes;
        }

        const XmlElement* firstChild(StringView name = {}, bool matchLocalName = true) const noexcept
        {
            for (const auto& ch : childNodes)
            {
                if (name.isEmpty() || ch.matchesName(name, matchLocalName))
                    return &ch;
            }
            return nullptr;
        }

        XmlElement* firstChild(StringView name = {}, bool matchLocalName = true) noexcept
        {
            for (auto& ch : childNodes)
            {
                if (name.isEmpty() || ch.matchesName(name, matchLocalName))
                    return &ch;
            }
            return nullptr;
        }

        List<const XmlElement*> childElements(StringView name, bool matchLocalName = true) const
        {
            List<const XmlElement*> out;
            for (const auto& ch : childNodes)
            {
                if (ch.matchesName(name, matchLocalName))
                    out.append(&ch);
            }
            return out;
        }

        // Recursively find the first matching element across the entire subtree (ignoring namespace prefix)
        const XmlElement* findFirst(StringView name, bool matchLocalName = true) const noexcept
        {
            for (const auto& ch : childNodes)
            {
                if (ch.matchesName(name, matchLocalName))
                    return &ch;
                if (const XmlElement* nested = ch.findFirst(name, matchLocalName))
                    return nested;
            }
            return nullptr;
        }

        // Lightweight path queries: supports a/b/c, //b/c, a//c, wildcard *,
        // attribute predicates tag[@attr='val'], tag[@attr="val"], tag[@attr], and indices tag[0]
        List<const XmlElement*> select(StringView path, bool matchLocalName = true) const
        {
            List<const XmlElement*> out;
            const StringView trimmedPath = path.trimmed();
            if (trimmedPath.isEmpty())
                return out;

            List<PathStep> steps;
            if (!parseQueryPath(trimmedPath, steps) || steps.isEmpty())
                return out;

            List<const XmlElement*> current;
            current.append(this);

            for (const auto& step : steps)
            {
                if (step.tag.isEmpty() && !step.hasAttrFilter && !step.hasIndex)
                    continue;

                List<const XmlElement*> candidates;
                for (const XmlElement* node : current)
                {
                    if (!node)
                        continue;
                    if (step.recursive)
                        node->collectStepRecursive(step, matchLocalName, candidates);
                    else
                        node->collectStepDirect(step, matchLocalName, candidates);
                }

                if (step.hasIndex)
                {
                    current.clear();
                    if (step.index < candidates.size())
                        current.append(candidates.at(step.index));
                }
                else
                {
                    current = std::move(candidates);
                }

                if (current.isEmpty())
                    break;
            }

            return current;
        }

        const XmlElement* selectFirst(StringView path, bool matchLocalName = true) const
        {
            const List<const XmlElement*> matches = select(path, matchLocalName);
            return matches.isEmpty() ? nullptr : matches.first();
        }

        // Recursively find all matching elements or evaluate path queries (a/b/c, //b, tag[@attr='val'], tag[0])
        List<const XmlElement*> findAll(StringView name, bool matchLocalName = true) const
        {
            if (isPathQuery(name))
                return select(name, matchLocalName);
            List<const XmlElement*> out;
            collectMatching(name, matchLocalName, out);
            return out;
        }

        String childText(StringView name, const String& defaultValue = {}, bool matchLocalName = true) const
        {
            const XmlElement* ch = firstChild(name, matchLocalName);
            return ch ? ch->text() : defaultValue;
        }

        String findText(StringView name, const String& defaultValue = {}, bool matchLocalName = true) const
        {
            const XmlElement* el = findFirst(name, matchLocalName);
            return el ? el->text() : defaultValue;
        }

        int toInt(bool* ok = nullptr, int base = 10) const
        {
            return textContent.trimmed().toInt(ok, base);
        }

        long long toLongLong(bool* ok = nullptr, int base = 10) const
        {
            return textContent.trimmed().toLongLong(ok, base);
        }

        double toDouble(bool* ok = nullptr) const
        {
            return textContent.trimmed().toDouble(ok);
        }

        bool toBool(bool defaultValue = false) const
        {
            const String v = textContent.trimmed().toLower();
            if (v == "1" || v == "true" || v == "yes" || v == "on")
                return true;
            if (v == "0" || v == "false" || v == "no" || v == "off")
                return false;
            return defaultValue;
        }

    private:
        static bool isPathQuery(StringView query) noexcept
        {
            return query.indexOf('/') != StringView::npos || query.indexOf('[') != StringView::npos || query == "*";
        }

        static bool parseUnsignedIndex(StringView sv, sizetype& outIdx) noexcept
        {
            const StringView t = sv.trimmed();
            if (t.isEmpty())
                return false;
            sizetype val = 0;
            for (char c : t)
            {
                if (c < '0' || c > '9')
                    return false;
                const sizetype digit = static_cast<sizetype>(c - '0');
                if (val > (static_cast<sizetype>(-1) - digit) / 10)
                    return false;
                val = val * 10 + digit;
            }
            outIdx = val;
            return true;
        }

        static bool parsePathStep(StringView rawSegment, bool recursive, PathStep& step) noexcept
        {
            const StringView seg = rawSegment.trimmed();
            if (seg.isEmpty())
                return false;

            step.recursive = recursive;
            const auto bracketPos = seg.indexOf('[');
            if (bracketPos == StringView::npos)
            {
                step.tag = seg;
                return true;
            }

            step.tag = bracketPos == 0 ? StringView("*") : seg.left(bracketPos).trimmed();
            sizetype pos = bracketPos;
            while (pos < seg.size())
            {
                while (pos < seg.size() && (seg[pos] == ' ' || seg[pos] == '\t'))
                    ++pos;
                if (pos >= seg.size())
                    break;
                if (seg[pos] != '[')
                    return false;

                ++pos;
                const sizetype contentStart = pos;
                char quote = '\0';
                while (pos < seg.size())
                {
                    const char c = seg[pos];
                    if (quote != '\0')
                    {
                        if (c == quote)
                            quote = '\0';
                    }
                    else if (c == '\'' || c == '"')
                    {
                        quote = c;
                    }
                    else if (c == ']')
                    {
                        break;
                    }
                    ++pos;
                }

                if (pos >= seg.size() || seg[pos] != ']' || quote != '\0')
                    return false;

                const StringView pred = seg.sliced(contentStart, pos - contentStart).trimmed();
                ++pos;

                if (pred.isEmpty())
                    return false;

                if (pred.startsWith('@'))
                {
                    const StringView expr = pred.mid(1).trimmed();
                    if (expr.isEmpty())
                        return false;

                    const auto eqCut = expr.splitOnce('=');
                    if (!eqCut)
                    {
                        step.hasAttrFilter = true;
                        step.checkAttrValue = false;
                        step.attrName = expr;
                        step.attrValue = {};
                    }
                    else
                    {
                        const StringView lhs = eqCut.first.trimmed();
                        StringView rhs = eqCut.second.trimmed();
                        if (lhs.isEmpty())
                            return false;
                        if (rhs.size() >= 2 &&
                            ((rhs[0] == '\'' && rhs[rhs.size() - 1] == '\'') ||
                             (rhs[0] == '"' && rhs[rhs.size() - 1] == '"')))
                        {
                            rhs = rhs.sliced(1, rhs.size() - 2);
                        }
                        step.hasAttrFilter = true;
                        step.checkAttrValue = true;
                        step.attrName = lhs;
                        step.attrValue = rhs;
                    }
                }
                else
                {
                    sizetype idx = 0;
                    if (!parseUnsignedIndex(pred, idx))
                        return false;
                    step.hasIndex = true;
                    step.index = idx;
                }
            }

            return true;
        }

        static bool parseQueryPath(StringView path, List<PathStep>& steps)
        {
            static constexpr sizetype kMaxPathSteps = 128;
            sizetype pos = 0;
            bool nextRecursive = false;

            if (path.startsWith("//"))
            {
                nextRecursive = true;
                pos = 2;
            }
            else if (path.startsWith('/'))
            {
                pos = 1;
            }

            while (pos < path.size())
            {
                const sizetype segStart = pos;
                char quote = '\0';
                while (pos < path.size())
                {
                    const char c = path[pos];
                    if (quote != '\0')
                    {
                        if (c == quote)
                            quote = '\0';
                    }
                    else if (c == '\'' || c == '"')
                    {
                        quote = c;
                    }
                    else if (c == '/')
                    {
                        break;
                    }
                    ++pos;
                }

                if (quote != '\0')
                    return false;

                const StringView seg = path.sliced(segStart, pos - segStart);
                if (!seg.isEmpty())
                {
                    if (steps.size() >= kMaxPathSteps)
                        return false;
                    PathStep step;
                    if (!parsePathStep(seg, nextRecursive, step))
                        return false;
                    steps.append(step);
                    nextRecursive = false;
                }

                if (pos < path.size() && path[pos] == '/')
                {
                    if (pos + 1 < path.size() && path[pos + 1] == '/')
                    {
                        nextRecursive = true;
                        pos += 2;
                    }
                    else
                    {
                        ++pos;
                    }
                }
            }

            return !nextRecursive;
        }

        bool matchesStep(const PathStep& step, bool matchLocalName) const
        {
            if (!step.tag.isEmpty() && step.tag != "*" && !matchesName(step.tag, matchLocalName))
                return false;
            if (step.hasAttrFilter)
            {
                if (!hasAttribute(step.attrName))
                    return false;
                if (step.checkAttrValue && attribute(step.attrName) != step.attrValue)
                    return false;
            }
            return true;
        }

        void collectStepDirect(const PathStep& step, bool matchLocalName, List<const XmlElement*>& out) const
        {
            for (const auto& ch : childNodes)
            {
                if (ch.matchesStep(step, matchLocalName))
                    out.append(&ch);
            }
        }

        void collectStepRecursive(const PathStep& step, bool matchLocalName, List<const XmlElement*>& out) const
        {
            for (const auto& ch : childNodes)
            {
                if (ch.matchesStep(step, matchLocalName))
                    out.append(&ch);
                ch.collectStepRecursive(step, matchLocalName, out);
            }
        }

        void collectMatching(StringView name, bool matchLocalName, List<const XmlElement*>& out) const
        {
            for (const auto& ch : childNodes)
            {
                if (ch.matchesName(name, matchLocalName))
                    out.append(&ch);
                ch.collectMatching(name, matchLocalName, out);
            }
        }

        String fullName;
        String textContent;
        Map<String, String> attrs;
        List<XmlElement> childNodes;
    };

    namespace XmlDetail
    {
        inline bool isValidXmlName(StringView name) noexcept
        {
            if (name.isEmpty())
                return false;
            const char first = name[0];
            if (!((first >= 'a' && first <= 'z') || (first >= 'A' && first <= 'Z') || first == '_' || first == ':'))
                return false;
            for (char c : name)
            {
                if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
                      c == '-' || c == '.' || c == ':'))
                    return false;
            }
            return true;
        }

        inline void escapeXml(StringView text, String& out, bool isAttr = false)
        {
            for (char c : text)
            {
                switch (c)
                {
                    case '&': out.append("&amp;"); break;
                    case '<': out.append("&lt;"); break;
                    case '>': out.append("&gt;"); break;
                    case '"':
                        if (isAttr)
                            out.append("&quot;");
                        else
                            out.append('"');
                        break;
                    case '\'':
                        if (isAttr)
                            out.append("&apos;");
                        else
                            out.append('\'');
                        break;
                    default: out.append(c); break;
                }
            }
        }

        inline void appendUtf8(String& out, uint32 cp)
        {
            if (cp <= 0x7F)
                out.append(static_cast<char>(cp));
            else if (cp <= 0x7FF)
            {
                out.append(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
                out.append(static_cast<char>(0x80 | (cp & 0x3F)));
            }
            else if (cp <= 0xFFFF)
            {
                out.append(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
                out.append(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.append(static_cast<char>(0x80 | (cp & 0x3F)));
            }
            else if (cp <= 0x10FFFF)
            {
                out.append(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
                out.append(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
                out.append(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.append(static_cast<char>(0x80 | (cp & 0x3F)));
            }
        }

        inline String decodeEntities(StringView sv)
        {
            String out;
            out.reserve(sv.size());
            std::size_t i = 0;
            while (i < sv.size())
            {
                if (sv[i] == '&')
                {
                    const auto semi = sv.indexOf(';', i + 1);
                    if (semi != StringView::npos && semi - i <= 12)
                    {
                        const StringView ent = sv.sliced(i + 1, semi - i - 1);
                        if (ent == "amp")
                        {
                            out.append('&');
                            i = semi + 1;
                            continue;
                        }
                        if (ent == "lt")
                        {
                            out.append('<');
                            i = semi + 1;
                            continue;
                        }
                        if (ent == "gt")
                        {
                            out.append('>');
                            i = semi + 1;
                            continue;
                        }
                        if (ent == "quot")
                        {
                            out.append('"');
                            i = semi + 1;
                            continue;
                        }
                        if (ent == "apos")
                        {
                            out.append('\'');
                            i = semi + 1;
                            continue;
                        }
                        if (!ent.isEmpty() && ent[0] == '#')
                        {
                            uint32 cp = 0;
                            bool ok = false;
                            if (ent.size() > 2 && (ent[1] == 'x' || ent[1] == 'X'))
                            {
                                char* endPtr = nullptr;
                                const String hex(ent.sliced(2));
                                cp = static_cast<uint32>(std::strtoul(hex.c_str(), &endPtr, 16));
                                ok = (endPtr && *endPtr == '\0');
                            }
                            else if (ent.size() > 1)
                            {
                                char* endPtr = nullptr;
                                const String dec(ent.sliced(1));
                                cp = static_cast<uint32>(std::strtoul(dec.c_str(), &endPtr, 10));
                                ok = (endPtr && *endPtr == '\0');
                            }
                            if (ok && cp > 0 && cp <= 0x10FFFFu && !(cp >= 0xD800u && cp <= 0xDFFFu))
                            {
                                appendUtf8(out, cp);
                                i = semi + 1;
                                continue;
                            }
                        }
                    }
                }
                out.append(sv[i++]);
            }
            return out;
        }

        inline void serializeElement(const XmlElement& el, String& out, bool indented, int depth)
        {
            if (el.isNull() || depth > 256 || !isValidXmlName(el.tagName()))
                return;

            if (indented && depth > 0)
            {
                out.append('\n');
                out.append(String(static_cast<std::size_t>(depth) * 4, ' '));
            }

            out.append('<');
            out.append(el.tagName());
            for (const auto& kv : el.attributes())
            {
                if (!isValidXmlName(kv.first))
                    continue;
                out.append(' ');
                out.append(kv.first);
                out.append("=\"");
                escapeXml(kv.second, out, true);
                out.append('"');
            }

            const bool hasChildren = !el.children().empty();
            const bool hasText = !el.text().isEmpty();

            if (!hasChildren && !hasText)
            {
                out.append("/>");
                return;
            }

            out.append('>');
            if (hasText)
                escapeXml(el.text(), out, false);

            for (const auto& child : el.children())
                serializeElement(child, out, indented, depth + 1);

            if (indented && hasChildren)
            {
                out.append('\n');
                out.append(String(static_cast<std::size_t>(depth) * 4, ' '));
            }
            out.append("</");
            out.append(el.tagName());
            out.append('>');
        }

        class DomParser
        {
        public:
            DomParser(StringView xml, XmlParseError& err) noexcept : src(xml), error(err) {}

            XmlElement parseRoot()
            {
                // Skip optional UTF-8 BOM
                if (src.size() >= 3 && static_cast<unsigned char>(src.at(0)) == 0xEF &&
                    static_cast<unsigned char>(src.at(1)) == 0xBB && static_cast<unsigned char>(src.at(2)) == 0xBF)
                {
                    pos = 3;
                }

                skipProlog();
                if (error.hasError)
                    return {};
                if (pos >= src.size() || src.at(pos) != '<')
                {
                    fail("Missing root XML element");
                    return {};
                }
                XmlElement root = parseElement(0);
                if (error.hasError)
                    return {};
                skipTrailing();
                if (error.hasError)
                    return {};
                return root;
            }

        private:
            static bool isSpace(char c) noexcept
            {
                return c == ' ' || c == '\t' || c == '\n' || c == '\r';
            }

            static bool isNameChar(char c) noexcept
            {
                return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
                       c == '-' || c == '.' || c == ':';
            }

            void skipWs() noexcept
            {
                while (pos < src.size() && isSpace(src.at(pos)))
                    ++pos;
            }

            void fail(const char* msg)
            {
                if (!error.hasError)
                {
                    error.hasError = true;
                    error.offset = pos;
                    error.message = msg;
                }
            }

            void skipProlog()
            {
                while (pos < src.size())
                {
                    skipWs();
                    if (src.sliced(pos, 5) == "<?xml" || src.sliced(pos, 2) == "<?")
                    {
                        const auto end = src.indexOf("?>", pos + 2);
                        if (end == StringView::npos)
                        {
                            fail("Unterminated processing instruction");
                            return;
                        }
                        pos = end + 2;
                    }
                    else if (src.sliced(pos, 4) == "<!--")
                    {
                        const auto end = src.indexOf("-->", pos + 4);
                        if (end == StringView::npos)
                        {
                            fail("Unterminated XML comment");
                            return;
                        }
                        pos = end + 3;
                    }
                    else if (src.sliced(pos, 9) == "<!DOCTYPE")
                    {
                        pos += 9;
                        int bracketDepth = 0;
                        char quote = '\0';
                        bool closed = false;
                        while (pos < src.size())
                        {
                            const char c = src.at(pos++);
                            if (quote != '\0')
                            {
                                if (c == quote)
                                    quote = '\0';
                            }
                            else if (c == '"' || c == '\'')
                            {
                                quote = c;
                            }
                            else if (c == '[')
                            {
                                ++bracketDepth;
                            }
                            else if (c == ']' && bracketDepth > 0)
                            {
                                --bracketDepth;
                            }
                            else if (c == '>' && bracketDepth == 0)
                            {
                                closed = true;
                                break;
                            }
                        }
                        if (!closed)
                        {
                            fail("Unterminated DOCTYPE");
                            return;
                        }
                    }
                    else
                    {
                        break;
                    }
                }
            }

            void skipTrailing()
            {
                while (pos < src.size())
                {
                    skipWs();
                    if (pos >= src.size())
                        return;
                    if (src.sliced(pos, 4) == "<!--")
                    {
                        const auto end = src.indexOf("-->", pos + 4);
                        if (end == StringView::npos)
                        {
                            fail("Unterminated XML comment");
                            return;
                        }
                        pos = end + 3;
                    }
                    else
                    {
                        fail("Unexpected trailing content after root XML element");
                        return;
                    }
                }
            }

            StringView readName() noexcept
            {
                const std::size_t start = pos;
                while (pos < src.size() && isNameChar(src.at(pos)))
                    ++pos;
                return src.sliced(start, pos - start);
            }

            XmlElement parseElement(int depth)
            {
                if (depth > 256)
                {
                    fail("XML nested too deeply");
                    return {};
                }
                ++pos; // '<'
                const StringView tag = readName();
                if (tag.isEmpty())
                {
                    fail("Empty XML tag name");
                    return {};
                }

                XmlElement elem{String(tag)};

                while (pos < src.size())
                {
                    skipWs();
                    if (pos >= src.size())
                    {
                        fail("Unexpected end of XML inside tag");
                        return {};
                    }
                    if (src.sliced(pos, 2) == "/>")
                    {
                        pos += 2;
                        return elem;
                    }
                    if (src.at(pos) == '>')
                    {
                        ++pos;
                        break;
                    }

                    const StringView attrName = readName();
                    if (attrName.isEmpty())
                    {
                        fail("Invalid XML attribute name");
                        return {};
                    }
                    skipWs();
                    if (pos >= src.size() || src.at(pos) != '=')
                    {
                        fail("Expected '=' after attribute name");
                        return {};
                    }
                    ++pos;
                    skipWs();
                    if (pos >= src.size() || (src.at(pos) != '"' && src.at(pos) != '\''))
                    {
                        fail("Expected quote for attribute value");
                        return {};
                    }
                    const char quote = src.at(pos++);
                    const std::size_t valStart = pos;
                    while (pos < src.size() && src.at(pos) != quote)
                        ++pos;
                    if (pos >= src.size())
                    {
                        fail("Unterminated attribute value");
                        return {};
                    }
                    const StringView rawVal = src.sliced(valStart, pos - valStart);
                    ++pos;
                    elem.setAttribute(String(attrName), decodeEntities(rawVal));
                }

                String rawText;
                while (pos < src.size())
                {
                    if (src.sliced(pos, 9) == "<![CDATA[")
                    {
                        const auto endCdata = src.indexOf("]]>", pos + 9);
                        if (endCdata == StringView::npos)
                        {
                            fail("Unterminated CDATA section");
                            return {};
                        }
                        rawText.append(src.sliced(pos + 9, endCdata - (pos + 9)));
                        pos = endCdata + 3;
                    }
                    else if (src.sliced(pos, 4) == "<!--")
                    {
                        const auto endComment = src.indexOf("-->", pos + 4);
                        if (endComment == StringView::npos)
                        {
                            fail("Unterminated XML comment");
                            return {};
                        }
                        pos = endComment + 3;
                    }
                    else if (src.sliced(pos, 2) == "<?")
                    {
                        const auto endPi = src.indexOf("?>", pos + 2);
                        if (endPi == StringView::npos)
                        {
                            fail("Unterminated processing instruction");
                            return {};
                        }
                        pos = endPi + 2;
                    }
                    else if (src.sliced(pos, 2) == "</")
                    {
                        pos += 2;
                        const StringView closeTag = readName();
                        skipWs();
                        if (pos >= src.size() || src.at(pos) != '>')
                        {
                            fail("Expected '>' in closing tag");
                            return {};
                        }
                        ++pos;
                        if (closeTag != elem.tagName())
                        {
                            fail("Mismatched closing tag");
                            return {};
                        }
                        if (!rawText.isEmpty())
                        {
                            String decoded = decodeEntities(rawText);
                            if (elem.children().empty())
                                elem.setText(std::move(decoded));
                            else if (!decoded.trimmed().isEmpty())
                                elem.setText(decoded.trimmed());
                        }
                        return elem;
                    }
                    else if (src.at(pos) == '<')
                    {
                        XmlElement child = parseElement(depth + 1);
                        if (error.hasError)
                            return {};
                        elem.addChild(std::move(child));
                    }
                    else
                    {
                        const std::size_t textStart = pos;
                        while (pos < src.size() && src.at(pos) != '<')
                            ++pos;
                        rawText.append(src.sliced(textStart, pos - textStart));
                    }
                }

                fail("Unclosed XML element");
                return {};
            }

            StringView src;
            XmlParseError& error;
            std::size_t pos = 0;
        };

        inline ByteArray sha1Raw(ByteArrayView data)
        {
            uint32 h0 = 0x67452301u;
            uint32 h1 = 0xEFCDAB89u;
            uint32 h2 = 0x98BADCFEu;
            uint32 h3 = 0x10325476u;
            uint32 h4 = 0xC3D2E1F0u;

            const auto* rawPtr = data.bytesData();
            List<uint8> msg(rawPtr, rawPtr + data.size());
            const uint64 bitLen = static_cast<uint64>(msg.size()) * 8u;
            msg.append(0x80u);
            while ((msg.size() % 64u) != 56u)
                msg.append(0x00u);
            for (int i = 7; i >= 0; --i)
                msg.append(static_cast<uint8>((bitLen >> (i * 8)) & 0xFFu));

            auto rotl = [](uint32 x, int n) noexcept -> uint32
            {
                return (x << n) | (x >> (32 - n));
            };

            for (std::size_t offset = 0; offset < msg.size(); offset += 64u)
            {
                Array<uint32, 80> w{};
                for (std::size_t i = 0; i < 16u; ++i)
                {
                    w.at(i) = (static_cast<uint32>(msg.at(offset + i * 4u)) << 24) |
                              (static_cast<uint32>(msg.at(offset + i * 4u + 1u)) << 16) |
                              (static_cast<uint32>(msg.at(offset + i * 4u + 2u)) << 8) |
                              static_cast<uint32>(msg.at(offset + i * 4u + 3u));
                }
                for (std::size_t i = 16u; i < 80u; ++i)
                    w.at(i) = rotl(w.at(i - 3u) ^ w.at(i - 8u) ^ w.at(i - 14u) ^ w.at(i - 16u), 1);

                uint32 a = h0, b = h1, c = h2, d = h3, e = h4;
                for (std::size_t i = 0; i < 80u; ++i)
                {
                    uint32 f = 0;
                    uint32 k = 0;
                    if (i < 20u)
                    {
                        f = (b & c) | ((~b) & d);
                        k = 0x5A827999u;
                    }
                    else if (i < 40u)
                    {
                        f = b ^ c ^ d;
                        k = 0x6ED9EBA1u;
                    }
                    else if (i < 60u)
                    {
                        f = (b & c) | (b & d) | (c & d);
                        k = 0x8F1BBCDCu;
                    }
                    else
                    {
                        f = b ^ c ^ d;
                        k = 0xCA62C1D6u;
                    }

                    const uint32 temp = rotl(a, 5) + f + e + k + w.at(i);
                    e = d;
                    d = c;
                    c = rotl(b, 30);
                    b = a;
                    a = temp;
                }
                h0 += a;
                h1 += b;
                h2 += c;
                h3 += d;
                h4 += e;
            }

            Array<uint8, 20> out{};
            const Array<uint32, 5> hs{h0, h1, h2, h3, h4};
            for (std::size_t i = 0; i < 5u; ++i)
            {
                out.at(i * 4u) = static_cast<uint8>((hs.at(i) >> 24) & 0xFFu);
                out.at(i * 4u + 1u) = static_cast<uint8>((hs.at(i) >> 16) & 0xFFu);
                out.at(i * 4u + 2u) = static_cast<uint8>((hs.at(i) >> 8) & 0xFFu);
                out.at(i * 4u + 3u) = static_cast<uint8>(hs.at(i) & 0xFFu);
            }
            return ByteArray(out.data(), out.size());
        }
    } // namespace XmlDetail

    /// @brief DOM XML parser and serializer with XXE protection and namespace-aware lookups.
    ///
    /// @code
    /// auto doc = XmlDocument::fromXml("<device id=\"1\"><name>PLC-01</name></device>");
    /// String name = doc.root().firstChildElement("name").text();
    /// @endcode
    class XmlDocument
    {
    public:
        enum XmlFormat
        {
            Indented = 0,
            Compact
        };

        XmlDocument() = default;

        explicit XmlDocument(XmlElement root) : rootElement(std::move(root)) {}

        static constexpr sizetype kDefaultMaxXmlBytes = 64u * 1024u * 1024u;

        static void setDefaultMaxDocumentSize(sizetype maxBytes) noexcept
        {
            defaultMaxDocumentSizeStorage().store(maxBytes, std::memory_order_relaxed);
        }

        static sizetype defaultMaxDocumentSize() noexcept
        {
            return defaultMaxDocumentSizeStorage().load(std::memory_order_relaxed);
        }

        explicit XmlDocument(
            StringView xml, XmlParseError* error = nullptr, sizetype maxBytes = defaultMaxDocumentSize()
        )
            : XmlDocument(fromXml(xml, error, maxBytes))
        {
        }

        explicit XmlDocument(
            const char* xml, XmlParseError* error = nullptr, sizetype maxBytes = defaultMaxDocumentSize()
        )
            : XmlDocument(fromXml(xml, error, maxBytes))
        {
        }

        explicit XmlDocument(
            const String& xml, XmlParseError* error = nullptr, sizetype maxBytes = defaultMaxDocumentSize()
        )
            : XmlDocument(fromXml(StringView(xml), error, maxBytes))
        {
        }

        explicit XmlDocument(
            ByteArrayView xml, XmlParseError* error = nullptr, sizetype maxBytes = defaultMaxDocumentSize()
        )
            : XmlDocument(fromXml(xml, error, maxBytes))
        {
        }

        explicit XmlDocument(
            const ByteArray& xml, XmlParseError* error = nullptr, sizetype maxBytes = defaultMaxDocumentSize()
        )
            : XmlDocument(fromXml(ByteArrayView(xml), error, maxBytes))
        {
        }

        explicit XmlDocument(const File& file, XmlParseError* error = nullptr)
            : XmlDocument(fromFile(file.fileName(), error))
        {
        }

        static XmlDocument
        fromXml(StringView xml, XmlParseError* error = nullptr, sizetype maxBytes = defaultMaxDocumentSize())
        {
            XmlDocument doc;
            if (maxBytes > 0 && xml.size() > maxBytes)
            {
                doc.lastErr.hasError = true;
                doc.lastErr.offset = maxBytes;
                doc.lastErr.message = "XML document exceeds maximum allowed size";
                if (error)
                    *error = doc.lastErr;
                return doc;
            }
            XmlDetail::DomParser parser(xml, doc.lastErr);
            XmlElement parsed = parser.parseRoot();
            if (error)
                *error = doc.lastErr;
            if (doc.lastErr.hasError)
                return doc;
            doc.rootElement = std::move(parsed);
            return doc;
        }

        static XmlDocument fromXml(StringView xml, XmlParseError& error, sizetype maxBytes = defaultMaxDocumentSize())
        {
            return fromXml(xml, &error, maxBytes);
        }

        static XmlDocument
        fromXml(const char* xml, XmlParseError* error = nullptr, sizetype maxBytes = defaultMaxDocumentSize())
        {
            return fromXml(xml ? StringView(xml) : StringView{}, error, maxBytes);
        }

        static XmlDocument fromXml(const char* xml, XmlParseError& error, sizetype maxBytes = defaultMaxDocumentSize())
        {
            return fromXml(xml, &error, maxBytes);
        }

        static XmlDocument
        fromXml(const String& xml, XmlParseError* error = nullptr, sizetype maxBytes = defaultMaxDocumentSize())
        {
            return fromXml(StringView(xml), error, maxBytes);
        }

        static XmlDocument
        fromXml(const String& xml, XmlParseError& error, sizetype maxBytes = defaultMaxDocumentSize())
        {
            return fromXml(StringView(xml), &error, maxBytes);
        }

        static XmlDocument
        fromXml(ByteArrayView xml, XmlParseError* error = nullptr, sizetype maxBytes = defaultMaxDocumentSize())
        {
            return fromXml(xml.toStringView(), error, maxBytes);
        }

        static XmlDocument fromXml(ByteArrayView xml, XmlParseError& error, sizetype maxBytes = defaultMaxDocumentSize())
        {
            return fromXml(xml.toStringView(), &error, maxBytes);
        }

        static XmlDocument
        fromXml(const ByteArray& xml, XmlParseError* error = nullptr, sizetype maxBytes = defaultMaxDocumentSize())
        {
            return fromXml(ByteArrayView(xml), error, maxBytes);
        }

        static XmlDocument
        fromXml(const ByteArray& xml, XmlParseError& error, sizetype maxBytes = defaultMaxDocumentSize())
        {
            return fromXml(ByteArrayView(xml), &error, maxBytes);
        }

        bool isNull() const noexcept
        {
            return rootElement.isNull();
        }

        const XmlElement& root() const noexcept
        {
            return rootElement;
        }

        XmlElement& root() noexcept
        {
            return rootElement;
        }

        const XmlElement* findElement(StringView path) const
        {
            if (rootElement.isNull())
                return nullptr;
            return rootElement.selectFirst(path);
        }

        void setRoot(XmlElement root)
        {
            rootElement = std::move(root);
        }

        String toXml(XmlFormat format = Indented, bool includeDeclaration = true) const
        {
            if (rootElement.isNull())
                return {};
            String out;
            if (includeDeclaration)
            {
                out.append("<?xml version=\"1.0\" encoding=\"UTF-8\"?>");
                if (format == Indented)
                    out.append('\n');
            }
            XmlDetail::serializeElement(rootElement, out, format == Indented, 0);
            if (format == Indented)
                out.append('\n');
            return out;
        }

        ByteArray toXmlBytes(XmlFormat format = Indented, bool includeDeclaration = true) const
        {
            return ByteArray(toXml(format, includeDeclaration));
        }

        static XmlDocument fromFile(const String& path, XmlParseError* error = nullptr)
        {
            bool ok = false;
            const String content = File::readText(path, &ok);
            if (!ok)
            {
                XmlDocument doc;
                doc.lastErr.hasError = true;
                doc.lastErr.message = "Cannot open XML file: " + path;
                if (error)
                    *error = doc.lastErr;
                return doc;
            }
            return fromXml(content, error);
        }

        bool toFile(const String& path, XmlFormat format = Indented, bool includeDeclaration = true) const
        {
            return File::writeText(path, toXml(format, includeDeclaration));
        }

        bool isValid() const noexcept
        {
            return !lastErr.hasError && !rootElement.isNull();
        }

        explicit operator bool() const noexcept
        {
            return isValid();
        }

        const XmlParseError& parseError() const noexcept
        {
            return lastErr;
        }

        String errorString() const
        {
            return lastErr.message;
        }

    private:
        static AtomicSize& defaultMaxDocumentSizeStorage() noexcept
        {
            static AtomicSize limit{kDefaultMaxXmlBytes};
            return limit;
        }

        XmlElement rootElement;
        XmlParseError lastErr{};
    };

    /// @brief SOAP 1.1 / 1.2 envelope builder and parser with WS-Security digest authentication.
    ///
    /// @code
    /// SoapEnvelope env(SoapEnvelope::Soap12);
    /// env.setWsSecurity("admin", "secret");
    /// env.body().addChild("GetDeviceInformation", "http://onvif.org");
    /// @endcode
    class SoapEnvelope
    {
    public:
        enum SoapVersion
        {
            Soap12 = 0,
            Soap11
        };

        explicit SoapEnvelope(SoapVersion version = Soap12, String envPrefix = "s")
            : ver(version), prefixName(std::move(envPrefix))
        {
            const String rootTag = prefixName.isEmpty() ? String("Envelope") : (prefixName + ":Envelope");
            envelope = XmlElement(rootTag);
            const String xmlnsAttr = prefixName.isEmpty() ? String("xmlns") : (String("xmlns:") + prefixName);
            envelope.setAttribute(
                xmlnsAttr,
                ver == Soap12 ? (String("http://") + "www.w3.org/2003/05/soap-envelope")
                              : (String("http://") + "schemas.xmlsoap.org/soap/envelope/")
            );
            envelope.addChild(prefixName.isEmpty() ? String("Body") : (prefixName + ":Body"));
        }

        static SoapEnvelope fromXml(StringView xml, XmlParseError* error = nullptr)
        {
            XmlDocument doc = XmlDocument::fromXml(xml, error);
            SoapEnvelope env;
            env.envelope = doc.root();
            if (!env.envelope.isNull())
                env.prefixName = env.envelope.prefix();
            return env;
        }

        static SoapEnvelope fromXml(StringView xml, XmlParseError& error)
        {
            return fromXml(xml, &error);
        }

        static SoapEnvelope fromXml(const String& xml, XmlParseError& error)
        {
            return fromXml(StringView(xml), &error);
        }

        static SoapEnvelope fromXml(const String& xml, XmlParseError* error = nullptr)
        {
            return fromXml(StringView(xml), error);
        }

        bool isValid() const noexcept
        {
            return !envelope.isNull() && envelope.matchesName("Envelope", true) && body() != nullptr;
        }

        String contentType(const String& action = {}) const
        {
            if (ver == Soap11)
                return "text/xml; charset=utf-8";
            if (action.isEmpty())
                return "application/soap+xml; charset=utf-8";
            return String("application/soap+xml; charset=utf-8; action=\"") + action + "\"";
        }

        void addNamespace(const String& nsPrefix, const String& uri)
        {
            if (nsPrefix.isEmpty())
                envelope.setAttribute("xmlns", uri);
            else
                envelope.setAttribute(String("xmlns:") + nsPrefix, uri);
        }

        XmlElement& ensureHeader()
        {
            if (XmlElement* existing = envelope.firstChild("Header", true))
                return *existing;
            const String hdrTag = prefixName.isEmpty() ? String("Header") : (prefixName + ":Header");
            auto& children = envelope.children();
            children.insert(children.begin(), XmlElement(hdrTag));
            return children.front();
        }

        XmlElement* body() noexcept
        {
            return envelope.firstChild("Body", true);
        }

        const XmlElement* body() const noexcept
        {
            return envelope.firstChild("Body", true);
        }

        XmlElement& addBodyElement(XmlElement element)
        {
            XmlElement* b = body();
            if (!b)
            {
                const String bodyTag = prefixName.isEmpty() ? String("Body") : (prefixName + ":Body");
                b = &envelope.addChild(bodyTag);
            }
            return b->addChild(std::move(element));
        }

        XmlElement& addBodyElement(const String& name, const String& textValue = {})
        {
            return addBodyElement(XmlElement(name, textValue));
        }

        const XmlElement* firstBodyElement() const noexcept
        {
            const XmlElement* b = body();
            return b ? b->firstChild() : nullptr;
        }

        void
        addWsSecurity(const String& username, const String& password, bool useDigest = true, int64 clockOffsetSecs = 0)
        {
            XmlElement& hdr = ensureHeader();
            const String oasisWssBase = String("http://") + "docs.oasis-open.org/wss/2004/01/";
            XmlElement sec("wsse:Security");
            sec.setAttribute("xmlns:wsse", oasisWssBase + "oasis-200401-wss-wssecurity-secext-1.0.xsd");
            sec.setAttribute("xmlns:wsu", oasisWssBase + "oasis-200401-wss-wssecurity-utility-1.0.xsd");
            sec.setAttribute(prefixName.isEmpty() ? "mustUnderstand" : (prefixName + ":mustUnderstand"), "1");

            XmlElement token("wsse:UsernameToken");
            token.addChild("wsse:Username", username);

            if (useDigest)
            {
                Array<uint8, 16> rawNonce{};
                RandomGenerator::system()->fillBytes(rawNonce.data(), rawNonce.size());

                const ByteArray nonceBytes(rawNonce.data(), rawNonce.size());
                const DateTime createdDt = DateTime::fromUnixTimestamp(
                    DateTime::now().toUnixTimestamp() + clockOffsetSecs
                );
                const String createdStr = createdDt.toUtcString("%Y-%m-%dT%H:%M:%SZ");

                ByteArray digestInput = nonceBytes;
                digestInput.append(createdStr.view());
                digestInput.append(password.view());
                const String digestB64 = XmlDetail::sha1Raw(digestInput).toBase64();

                XmlElement passEl("wsse:Password", digestB64);
                passEl.setAttribute(
                    "Type", oasisWssBase + "oasis-200401-wss-username-token-profile-1.0#PasswordDigest"
                );
                token.addChild(std::move(passEl));

                XmlElement nonceEl("wsse:Nonce", nonceBytes.toBase64());
                nonceEl.setAttribute(
                    "EncodingType", oasisWssBase + "oasis-200401-wss-soap-message-security-1.0#Base64Binary"
                );
                token.addChild(std::move(nonceEl));

                token.addChild("wsu:Created", createdStr);
            }
            else
            {
                XmlElement passEl("wsse:Password", password);
                passEl.setAttribute("Type", oasisWssBase + "oasis-200401-wss-username-token-profile-1.0#PasswordText");
                token.addChild(std::move(passEl));
            }

            sec.addChild(std::move(token));
            hdr.addChild(std::move(sec));
        }

        bool hasFault() const noexcept
        {
            const XmlElement* b = body();
            return b && b->firstChild("Fault", true) != nullptr;
        }

        String faultCode() const
        {
            const XmlElement* b = body();
            const XmlElement* fault = b ? b->firstChild("Fault", true) : nullptr;
            if (!fault)
                return {};
            if (const XmlElement* code = fault->firstChild("Code", true))
            {
                if (const XmlElement* sub = code->firstChild("Subcode", true))
                {
                    const String subVal = sub->findText("Value");
                    if (!subVal.isEmpty())
                        return subVal;
                }
                return code->findText("Value");
            }
            return fault->findText("faultcode");
        }

        String faultReason() const
        {
            const XmlElement* b = body();
            const XmlElement* fault = b ? b->firstChild("Fault", true) : nullptr;
            if (!fault)
                return {};
            if (const XmlElement* reason = fault->firstChild("Reason", true))
            {
                const String txt = reason->findText("Text");
                if (!txt.isEmpty())
                    return txt;
            }
            return fault->findText("faultstring");
        }

        const XmlElement& root() const noexcept
        {
            return envelope;
        }

        XmlElement& root() noexcept
        {
            return envelope;
        }

        String toXml(XmlDocument::XmlFormat format = XmlDocument::Compact, bool includeDeclaration = true) const
        {
            return XmlDocument(envelope).toXml(format, includeDeclaration);
        }

    private:
        SoapVersion ver = Soap12;
        String prefixName = "s";
        XmlElement envelope;
    };

    /// @brief Forward-only streaming XML writer that automatically escapes text and attributes.
    ///
    /// @code
    /// XmlStreamWriter xml;
    /// xml.writeStartElement("config");
    /// xml.writeTextElement("host", "localhost");
    /// xml.writeEndElement();
    /// @endcode
    class XmlStreamWriter
    {
    public:
        XmlStreamWriter() = default;
        explicit XmlStreamWriter(String* target) noexcept : externalTarget(target) {}

        void setAutoFormatting(bool enable) noexcept { autoFormat = enable; }
        bool autoFormatting() const noexcept { return autoFormat; }
        void setAutoFormattingIndent(int spacesOrTabs) noexcept { indentSize = spacesOrTabs; }
        int autoFormattingIndent() const noexcept { return indentSize; }
        bool hasError() const noexcept { return errorFlag; }

        void clear()
        {
            buffer.clear();
            if (externalTarget)
                externalTarget->clear();
            stack.clear();
            pendingNamespaces.clear();
            startTagOpen = false;
            emptyTagPending = false;
            hasWrittenContent = false;
            errorFlag = false;
            autoPrefixCounter = 0;
        }

        void writeStartDocument() { writeStartDocument(StringView("1.0"), StringView("UTF-8")); }
        void writeStartDocument(StringView version) { writeStartDocument(version, StringView{}); }
        void writeStartDocument(StringView version, const char* encoding)
        {
            writeStartDocument(version, encoding ? StringView(encoding) : StringView{});
        }

        void writeStartDocument(StringView version, bool standalone)
        {
            finishPendingTag();
            if (autoFormat && hasWrittenContent)
                appendNewlineAndIndent(0);
            String& dst = targetBuffer();
            dst.append("<?xml version=\"");
            escapeAttr(version, dst);
            dst.append("\" standalone=\"");
            dst.append(standalone ? "yes" : "no");
            dst.append("\"?>");
            hasWrittenContent = true;
        }

        void writeStartDocument(StringView version, StringView encoding)
        {
            finishPendingTag();
            if (autoFormat && hasWrittenContent)
                appendNewlineAndIndent(0);
            String& dst = targetBuffer();
            dst.append("<?xml version=\"");
            escapeAttr(version, dst);
            dst.append("\"");
            if (!encoding.isEmpty())
            {
                dst.append(" encoding=\"");
                escapeAttr(encoding, dst);
                dst.append("\"");
            }
            dst.append("?>");
            hasWrittenContent = true;
        }

        void writeEndDocument()
        {
            while (!stack.isEmpty())
                writeEndElement();
            finishPendingTag();
        }

        void writeStartElement(StringView qualifiedName)
        {
            if (!XmlDetail::isValidXmlName(qualifiedName))
            {
                errorFlag = true;
                return;
            }
            finishPendingTag();
            const sizetype depth = stack.size();
            if (autoFormat && hasWrittenContent)
                appendNewlineAndIndent(depth);
            if (!stack.isEmpty())
                stack.back().hasChildElements = true;

            String& dst = targetBuffer();
            dst.append('<');
            dst.append(qualifiedName);

            ElementFrame frame;
            frame.qualifiedName = String(qualifiedName);
            if (!stack.isEmpty())
                frame.namespaces = stack.back().namespaces;
            stack.push_back(std::move(frame));

            startTagOpen = true;
            emptyTagPending = false;
            hasWrittenContent = true;
            flushPendingNamespaces();
        }

        void writeStartElement(StringView namespaceUri, StringView name)
        {
            if (!XmlDetail::isValidXmlName(name))
            {
                errorFlag = true;
                return;
            }
            String prefix = resolvePrefix(namespaceUri);
            bool needsDecl = false;
            if (!namespaceUri.isEmpty() && prefix.isEmpty() && !hasDefaultNamespace(namespaceUri))
            {
                ++autoPrefixCounter;
                prefix = "n" + String::number(autoPrefixCounter);
                needsDecl = true;
            }
            const String qName = prefix.isEmpty() ? String(name) : (prefix + ":" + String(name));
            writeStartElement(qName);
            if (needsDecl)
                writeNamespace(namespaceUri, prefix);
        }

        void writeEndElement()
        {
            if (emptyTagPending)
            {
                finishPendingTag();
                return;
            }
            if (stack.isEmpty())
            {
                errorFlag = true;
                return;
            }

            ElementFrame frame = std::move(stack.back());
            stack.pop_back();
            const sizetype depth = stack.size();

            if (startTagOpen)
            {
                targetBuffer().append("/>");
                startTagOpen = false;
                return;
            }

            if (autoFormat && frame.hasChildElements && !frame.hasText)
                appendNewlineAndIndent(depth);

            String& dst = targetBuffer();
            dst.append("</");
            dst.append(frame.qualifiedName);
            dst.append('>');
        }

        void writeEmptyElement(StringView qualifiedName)
        {
            if (!XmlDetail::isValidXmlName(qualifiedName))
            {
                errorFlag = true;
                return;
            }
            finishPendingTag();
            const sizetype depth = stack.size();
            if (autoFormat && hasWrittenContent)
                appendNewlineAndIndent(depth);
            if (!stack.isEmpty())
                stack.back().hasChildElements = true;

            String& dst = targetBuffer();
            dst.append('<');
            dst.append(qualifiedName);

            startTagOpen = true;
            emptyTagPending = true;
            hasWrittenContent = true;
            flushPendingNamespaces();
        }

        void writeEmptyElement(StringView namespaceUri, StringView name)
        {
            if (!XmlDetail::isValidXmlName(name))
            {
                errorFlag = true;
                return;
            }
            String prefix = resolvePrefix(namespaceUri);
            bool needsDecl = false;
            if (!namespaceUri.isEmpty() && prefix.isEmpty() && !hasDefaultNamespace(namespaceUri))
            {
                ++autoPrefixCounter;
                prefix = "n" + String::number(autoPrefixCounter);
                needsDecl = true;
            }
            const String qName = prefix.isEmpty() ? String(name) : (prefix + ":" + String(name));
            writeEmptyElement(qName);
            if (needsDecl)
                writeNamespace(namespaceUri, prefix);
        }

        void writeAttribute(StringView qualifiedName, StringView value)
        {
            if (!startTagOpen || !XmlDetail::isValidXmlName(qualifiedName))
            {
                errorFlag = true;
                return;
            }
            String& dst = targetBuffer();
            dst.append(' ');
            dst.append(qualifiedName);
            dst.append("=\"");
            escapeAttr(value, dst);
            dst.append('"');
        }

        void writeAttribute(StringView namespaceUri, StringView name, StringView value)
        {
            if (!startTagOpen || !XmlDetail::isValidXmlName(name))
            {
                errorFlag = true;
                return;
            }
            if (namespaceUri.isEmpty())
            {
                writeAttribute(name, value);
                return;
            }
            String prefix = resolvePrefix(namespaceUri);
            if (prefix.isEmpty())
            {
                ++autoPrefixCounter;
                prefix = "n" + String::number(autoPrefixCounter);
                writeNamespace(namespaceUri, prefix);
            }
            writeAttribute(prefix + ":" + String(name), value);
        }

        void writeTextElement(StringView qualifiedName, StringView text)
        {
            writeStartElement(qualifiedName);
            if (!text.isEmpty())
                writeCharacters(text);
            writeEndElement();
        }

        void writeTextElement(StringView namespaceUri, StringView name, StringView text)
        {
            writeStartElement(namespaceUri, name);
            if (!text.isEmpty())
                writeCharacters(text);
            writeEndElement();
        }

        void writeCharacters(StringView text)
        {
            finishPendingTag();
            if (text.isEmpty())
                return;
            if (!stack.isEmpty())
                stack.back().hasText = true;
            escapeText(text, targetBuffer());
            hasWrittenContent = true;
        }

        void writeCDATA(StringView text)
        {
            finishPendingTag();
            if (!stack.isEmpty())
                stack.back().hasText = true;
            String& dst = targetBuffer();
            dst.append("<![CDATA[");
            sizetype pos = 0;
            while (pos < text.size())
            {
                const auto endMarker = text.indexOf("]]>", pos);
                if (endMarker == StringView::npos)
                {
                    dst.append(text.mid(pos));
                    break;
                }
                dst.append(text.sliced(pos, endMarker - pos));
                dst.append("]]]]><![CDATA[>");
                pos = endMarker + 3;
            }
            dst.append("]]>");
            hasWrittenContent = true;
        }

        void writeComment(StringView text)
        {
            finishPendingTag();
            const sizetype depth = stack.size();
            if (autoFormat && hasWrittenContent)
                appendNewlineAndIndent(depth);
            if (!stack.isEmpty())
                stack.back().hasChildElements = true;
            String& dst = targetBuffer();
            dst.append("<!--");
            for (sizetype i = 0; i < text.size(); ++i)
            {
                if (text[i] == '-' && i + 1 < text.size() && text[i + 1] == '-')
                    dst.append("- ");
                else
                    dst.append(text[i]);
            }
            if (!text.isEmpty() && text[text.size() - 1] == '-')
                dst.append(' ');
            dst.append("-->");
            hasWrittenContent = true;
        }

        void writeProcessingInstruction(StringView target, StringView data = {})
        {
            if (!XmlDetail::isValidXmlName(target))
            {
                errorFlag = true;
                return;
            }
            finishPendingTag();
            const sizetype depth = stack.size();
            if (autoFormat && hasWrittenContent)
                appendNewlineAndIndent(depth);
            if (!stack.isEmpty())
                stack.back().hasChildElements = true;
            String& dst = targetBuffer();
            dst.append("<?");
            dst.append(target);
            if (!data.isEmpty())
            {
                dst.append(' ');
                for (sizetype i = 0; i < data.size(); ++i)
                {
                    if (data[i] == '?' && i + 1 < data.size() && data[i + 1] == '>')
                    {
                        dst.append("? >");
                        ++i;
                    }
                    else
                    {
                        dst.append(data[i]);
                    }
                }
            }
            dst.append("?>");
            hasWrittenContent = true;
        }

        void writeNamespace(StringView namespaceUri, StringView prefix = {})
        {
            if (!prefix.isEmpty() && !XmlDetail::isValidXmlName(prefix))
            {
                errorFlag = true;
                return;
            }
            if (startTagOpen)
            {
                emitNamespaceAttr(namespaceUri, prefix);
                registerNamespace(namespaceUri, prefix);
            }
            else
            {
                pendingNamespaces.push_back(NamespaceDecl{String(prefix), String(namespaceUri)});
            }
        }

        void writeDefaultNamespace(StringView namespaceUri) { writeNamespace(namespaceUri, StringView{}); }
        String toString() const { return externalTarget ? *externalTarget : buffer; }
        ByteArray toBytes() const { return ByteArray(toString().view()); }

    private:
        struct NamespaceDecl { String prefix; String uri; };
        struct ElementFrame { String qualifiedName; bool hasChildElements = false; bool hasText = false; List<NamespaceDecl> namespaces; };

        String& targetBuffer() noexcept { return externalTarget ? *externalTarget : buffer; }

        void finishPendingTag()
        {
            if (!startTagOpen)
                return;
            if (emptyTagPending)
            {
                targetBuffer().append("/>");
                emptyTagPending = false;
            }
            else
            {
                targetBuffer().append('>');
            }
            startTagOpen = false;
        }

        void flushPendingNamespaces()
        {
            if (pendingNamespaces.isEmpty())
                return;
            for (const auto& ns : pendingNamespaces)
            {
                emitNamespaceAttr(ns.uri, ns.prefix);
                registerNamespace(ns.uri, ns.prefix);
            }
            pendingNamespaces.clear();
        }

        void emitNamespaceAttr(StringView namespaceUri, StringView prefix)
        {
            String& dst = targetBuffer();
            if (prefix.isEmpty())
            {
                dst.append(" xmlns=\"");
            }
            else
            {
                dst.append(" xmlns:");
                dst.append(prefix);
                dst.append("=\"");
            }
            escapeAttr(namespaceUri, dst);
            dst.append('"');
        }

        void registerNamespace(StringView namespaceUri, StringView prefix)
        {
            if (stack.isEmpty())
                return;
            auto& nsList = stack.back().namespaces;
            for (auto& existing : nsList)
            {
                if (existing.prefix == prefix)
                {
                    existing.uri = String(namespaceUri);
                    return;
                }
            }
            nsList.push_back(NamespaceDecl{String(prefix), String(namespaceUri)});
        }

        String resolvePrefix(StringView namespaceUri) const
        {
            if (namespaceUri.isEmpty())
                return {};
            for (sizetype i = stack.size(); i > 0; --i)
            {
                const auto& nsList = stack[i - 1].namespaces;
                for (sizetype j = nsList.size(); j > 0; --j)
                {
                    if (nsList[j - 1].uri == namespaceUri)
                        return nsList[j - 1].prefix;
                }
            }
            for (sizetype j = pendingNamespaces.size(); j > 0; --j)
            {
                if (pendingNamespaces[j - 1].uri == namespaceUri)
                    return pendingNamespaces[j - 1].prefix;
            }
            return {};
        }

        bool hasDefaultNamespace(StringView namespaceUri) const
        {
            for (sizetype i = stack.size(); i > 0; --i)
            {
                const auto& nsList = stack[i - 1].namespaces;
                for (sizetype j = nsList.size(); j > 0; --j)
                {
                    if (nsList[j - 1].prefix.isEmpty())
                        return nsList[j - 1].uri == namespaceUri;
                }
            }
            for (sizetype j = pendingNamespaces.size(); j > 0; --j)
            {
                if (pendingNamespaces[j - 1].prefix.isEmpty())
                    return pendingNamespaces[j - 1].uri == namespaceUri;
            }
            return false;
        }

        void appendNewlineAndIndent(sizetype depth)
        {
            String& dst = targetBuffer();
            dst.append('\n');
            if (indentSize > 0)
            {
                const sizetype count = depth * static_cast<sizetype>(indentSize);
                for (sizetype i = 0; i < count; ++i)
                    dst.append(' ');
            }
            else if (indentSize < 0)
            {
                const sizetype count = depth * static_cast<sizetype>(-indentSize);
                for (sizetype i = 0; i < count; ++i)
                    dst.append('\t');
            }
        }

        static void escapeText(StringView text, String& out)
        {
            for (char c : text)
            {
                switch (c)
                {
                    case '&': out.append("&amp;"); break;
                    case '<': out.append("&lt;"); break;
                    case '>': out.append("&gt;"); break;
                    case '"': out.append("&quot;"); break;
                    case '\'': out.append("&apos;"); break;
                    default: out.append(c); break;
                }
            }
        }

        static void escapeAttr(StringView text, String& out)
        {
            for (char c : text)
            {
                switch (c)
                {
                    case '&': out.append("&amp;"); break;
                    case '<': out.append("&lt;"); break;
                    case '>': out.append("&gt;"); break;
                    case '"': out.append("&quot;"); break;
                    case '\'': out.append("&apos;"); break;
                    case '\t': out.append("&#9;"); break;
                    case '\n': out.append("&#10;"); break;
                    case '\r': out.append("&#13;"); break;
                    default: out.append(c); break;
                }
            }
        }

        String buffer;
        String* externalTarget = nullptr;
        List<ElementFrame> stack;
        List<NamespaceDecl> pendingNamespaces;
        bool autoFormat = false;
        int indentSize = 4;
        bool startTagOpen = false;
        bool emptyTagPending = false;
        bool hasWrittenContent = false;
        bool errorFlag = false;
        uint32 autoPrefixCounter = 0;
    };
} // namespace Kite
