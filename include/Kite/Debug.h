// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Containers.h"
#include "DateTime.h"
#include "Dir.h"
#include "File.h"
#include "FileInfo.h"
#include "Json.h"
#include "String.h"
#include "Thread.h"
#include "Variant.h"

#include <cstdio>
#include <cstring>
#include <functional>
#include <iostream>
#include <memory>
#include <sstream>
#include <utility>

namespace Kite
{
    class Settings;

    enum class LogLevel
    {
        Debug = 0,
        Info,
        Warning,
        Critical
    };

    enum MsgType : int
    {
        DebugMsg = 0,
        InfoMsg,
        WarningMsg,
        CriticalMsg
    };

    constexpr LogLevel toLogLevel(MsgType type) noexcept
    {
        return static_cast<LogLevel>(static_cast<int>(type));
    }

    constexpr MsgType toMsgType(LogLevel level) noexcept
    {
        return static_cast<MsgType>(static_cast<int>(level));
    }

    struct MessageContext
    {
        const char* file = nullptr;
        int line = 0;
        const char* function = nullptr;
        const char* category = "default";
    };

    using MessageHandler = std::function<void(MsgType, const MessageContext&, const String&)>;

    namespace DebugDetail
    {
        struct FilterRule
        {
            String categoryPattern;
            int levelMask = 0;
            bool enabled = true;
        };

        inline Mutex& logMutex()
        {
            static Mutex mtx;
            return mtx;
        }

        inline MessageHandler& customHandler()
        {
            static MessageHandler handler;
            return handler;
        }

        inline AtomicInt& globalMinLevel() noexcept
        {
            static AtomicInt level{static_cast<int>(LogLevel::Debug)};
            return level;
        }

        inline List<FilterRule>& filterRules()
        {
            static List<FilterRule> rules;
            return rules;
        }

        inline const char* levelPrefix(MsgType type) noexcept
        {
            switch (type)
            {
                case DebugMsg: return "[DEBUG] ";
                case InfoMsg: return "[INFO] ";
                case WarningMsg: return "[WARN] ";
                case CriticalMsg: return "[ERROR] ";
                default: return "";
            }
        }

        inline const char* levelPrefix(LogLevel level) noexcept
        {
            return levelPrefix(toMsgType(level));
        }

        inline bool matchCategoryPattern(StringView pattern, StringView category) noexcept
        {
            if (pattern == "*" || pattern == category)
                return true;
            if (pattern.endsWith("*"))
            {
                const StringView prefix = pattern.left(pattern.size() - 1);
                return category.startsWith(prefix);
            }
            return false;
        }

        inline bool isCategoryEnabled(StringView category, LogLevel level, LogLevel defaultLevel = LogLevel::Debug)
        {
            if (static_cast<int>(level) < globalMinLevel().load())
                return false;

            bool enabled = static_cast<int>(level) >= static_cast<int>(defaultLevel);
            const int bit = 1 << static_cast<int>(level);
            const StringView effectiveCat = category.isEmpty() ? StringView("default") : category;

            MutexLocker lock(logMutex());
            for (const auto& rule : filterRules())
            {
                if ((rule.levelMask & bit) != 0 && matchCategoryPattern(rule.categoryPattern, effectiveCat))
                    enabled = rule.enabled;
            }
            return enabled;
        }

        inline String stripQuotes(StringView sv)
        {
            const StringView s = sv.trimmed();
            if (s.size() >= 2 && ((s.first() == '"' && s.last() == '"') || (s.first() == '\'' && s.last() == '\'')))
                return s.sliced(1, s.size() - 2).trimmed().toString();
            return s.toString();
        }

        inline sizetype findRuleSeparator(StringView line) noexcept
        {
            bool inSingle = false;
            bool inDouble = false;
            for (sizetype i = 0; i < line.size(); ++i)
            {
                const char c = line[i];
                if (c == '\\' && inDouble && i + 1 < line.size())
                {
                    ++i;
                    continue;
                }
                if (c == '"' && !inSingle)
                    inDouble = !inDouble;
                else if (c == '\'' && !inDouble)
                    inSingle = !inSingle;
                else if (!inSingle && !inDouble && (c == '=' || c == ':'))
                    return i;
            }
            return String::npos;
        }

        inline void parseAndApplyRulesLocked(StringView rulesText)
        {
            String normalized = rulesText.toString();
            normalized.replace(';', '\n');
            const StringList lines = normalized.split('\n');
            bool inLoggingSection = true;
            int yamlSectionIndent = -1;

            for (const auto& rawLine : lines)
            {
                sizetype indent = 0;
                while (indent < rawLine.size() && (rawLine[indent] == ' ' || rawLine[indent] == '\t'))
                    ++indent;

                String line = rawLine.trimmed();
                const sizetype commentHash = line.indexOf('#');
                if (commentHash != String::npos)
                    line = line.left(commentHash).trimmed();
                if (line.isEmpty())
                    continue;

                // INI / TOML section header: [logging], [rules], [logging.rules]
                if (line.startsWith('[') && line.endsWith(']'))
                {
                    const String sec = line.mid(1, line.size() - 2).trimmed().toLower();
                    inLoggingSection = (sec == "logging" || sec == "rules" || sec == "logging.rules");
                    yamlSectionIndent = -1;
                    continue;
                }

                // Leave indented YAML section once indentation returns to the header level
                if (yamlSectionIndent >= 0 && static_cast<int>(indent) <= yamlSectionIndent)
                {
                    yamlSectionIndent = -1;
                    inLoggingSection = false;
                }

                // Top-level YAML section header (e.g., "logging:" or "network:")
                if (line.endsWith(':') && findRuleSeparator(line) == line.size() - 1)
                {
                    const String yamlSec = stripQuotes(line.left(line.size() - 1)).toLower();
                    if (yamlSec == "logging" || yamlSec == "rules")
                    {
                        inLoggingSection = true;
                        yamlSectionIndent = static_cast<int>(indent);
                    }
                    else if (yamlSectionIndent < 0)
                    {
                        inLoggingSection = false;
                    }
                    continue;
                }

                if (!inLoggingSection)
                    continue;

                if (line.startsWith("- "))
                    line = line.mid(2).trimmed();

                const sizetype sepPos = findRuleSeparator(line);
                if (sepPos == String::npos || sepPos == 0)
                    continue;

                const String lhs = stripQuotes(line.left(sepPos));
                const String rhs = stripQuotes(line.mid(sepPos + 1)).toLower();

                if (lhs.toLower() == "level")
                {
                    if (rhs == "debug")
                        globalMinLevel().store(static_cast<int>(LogLevel::Debug));
                    else if (rhs == "info")
                        globalMinLevel().store(static_cast<int>(LogLevel::Info));
                    else if (rhs == "warning" || rhs == "warn")
                        globalMinLevel().store(static_cast<int>(LogLevel::Warning));
                    else if (rhs == "critical" || rhs == "error")
                        globalMinLevel().store(static_cast<int>(LogLevel::Critical));
                    continue;
                }

                const bool enable = (rhs == "true" || rhs == "1" || rhs == "yes" || rhs == "on");
                const bool disable = (rhs == "false" || rhs == "0" || rhs == "no" || rhs == "off");
                if (!enable && !disable)
                    continue;

                String catPat = lhs;
                int mask = 0x0F;
                if (lhs.endsWith(".debug", CaseInsensitive))
                {
                    catPat = lhs.left(lhs.size() - 6);
                    mask = 1 << static_cast<int>(LogLevel::Debug);
                }
                else if (lhs.endsWith(".info", CaseInsensitive))
                {
                    catPat = lhs.left(lhs.size() - 5);
                    mask = 1 << static_cast<int>(LogLevel::Info);
                }
                else if (lhs.endsWith(".warning", CaseInsensitive))
                {
                    catPat = lhs.left(lhs.size() - 8);
                    mask = 1 << static_cast<int>(LogLevel::Warning);
                }
                else if (lhs.endsWith(".critical", CaseInsensitive))
                {
                    catPat = lhs.left(lhs.size() - 9);
                    mask = 1 << static_cast<int>(LogLevel::Critical);
                }

                if (!catPat.isEmpty())
                    filterRules().append(FilterRule{std::move(catPat), mask, enable});
            }
        }
    } // namespace DebugDetail

    inline void setLogLevel(LogLevel minLevel) noexcept
    {
        DebugDetail::globalMinLevel().store(static_cast<int>(minLevel));
    }

    inline void setLogLevel(MsgType minLevel) noexcept
    {
        setLogLevel(toLogLevel(minLevel));
    }

    inline LogLevel logLevel() noexcept
    {
        return static_cast<LogLevel>(DebugDetail::globalMinLevel().load());
    }

    inline MessageHandler installMessageHandler(MessageHandler handler)
    {
        MutexLocker lock(DebugDetail::logMutex());
        MessageHandler previous = std::move(DebugDetail::customHandler());
        DebugDetail::customHandler() = std::move(handler);
        return previous;
    }

    class Debug
    {
    public:
        explicit Debug(MsgType type = DebugMsg, MessageContext ctx = {}) : state(std::make_shared<State>(type, ctx)) {}

        Debug(const Debug&) = default;
        Debug& operator=(const Debug&) = default;
        Debug(Debug&&) noexcept = default;
        Debug& operator=(Debug&&) noexcept = default;

        Debug& space() noexcept
        {
            state->autoSpace = true;
            return *this;
        }

        Debug& nospace() noexcept
        {
            state->autoSpace = false;
            return *this;
        }

        Debug& quote() noexcept
        {
            state->autoQuote = true;
            return *this;
        }

        Debug& noquote() noexcept
        {
            state->autoQuote = false;
            return *this;
        }

        Debug& operator<<(bool value)
        {
            appendToken(value ? "true" : "false", false);
            return *this;
        }

        Debug& operator<<(char value)
        {
            const String s(1, value);
            appendToken(s, state->autoQuote);
            return *this;
        }

        Debug& operator<<(const char* value)
        {
            if (!value)
                appendToken("(null)", false);
            else
                appendToken(value, state->autoQuote);
            return *this;
        }

        Debug& operator<<(const String& value)
        {
            appendToken(value, state->autoQuote);
            return *this;
        }

        Debug& operator<<(StringView value)
        {
            appendToken(value, state->autoQuote);
            return *this;
        }

        Debug& operator<<(const StringViewList& list)
        {
            String out = "(";
            bool first = true;
            for (const auto& item : list)
            {
                if (!first)
                    out += ", ";
                first = false;
                out.append('"');
                out.append(item.view());
                out.append('"');
            }
            out.append(')');
            appendToken(out, false);
            return *this;
        }

        Debug& operator<<(const StringList& list)
        {
            String out = "(";
            bool first = true;
            for (const auto& item : list)
            {
                if (!first)
                    out += ", ";
                first = false;
                out.append('"');
                out.append(item.view());
                out.append('"');
            }
            out.append(')');
            appendToken(out, false);
            return *this;
        }

        Debug& operator<<(const ByteArray& bytes)
        {
            appendToken(bytes.toHex(), false);
            return *this;
        }

        Debug& operator<<(const DateTime& dt)
        {
            if (!dt.isValid())
                appendToken("DateTime(Invalid)", false);
            else
                appendToken(dt.toIsoString(), false);
            return *this;
        }

        Debug& operator<<(const Variant& var)
        {
            appendToken(var.toString(), false);
            return *this;
        }

        template <typename T> Debug& operator<<(const T& value)
        {
            std::ostringstream oss;
            oss << value;
            appendToken(String(oss.str()), false);
            return *this;
        }

        void setEnabled(bool enabled) noexcept
        {
            state->enabled = enabled;
        }

        bool isEnabled() const noexcept
        {
            return state->enabled;
        }

    private:
        struct State
        {
            MsgType type;
            MessageContext context;
            String buffer;
            bool autoSpace = true;
            bool autoQuote = true;
            bool hasItems = false;
            bool enabled = true;

            State(MsgType t, MessageContext ctx, bool isEnabled = true) : type(t), context(ctx), enabled(isEnabled) {}

            ~State()
            {
                if (!enabled)
                    return;

                MutexLocker lock(DebugDetail::logMutex());
                if (DebugDetail::customHandler())
                {
                    DebugDetail::customHandler()(type, context, buffer);
                }
                else
                {
                    std::fwrite(
                        DebugDetail::levelPrefix(type),
                        1,
                        std::char_traits<char>::length(DebugDetail::levelPrefix(type)),
                        stderr
                    );
                    if (context.category && context.category[0] != '\0' &&
                        std::strcmp(context.category, "default") != 0)
                    {
                        std::fputc('[', stderr);
                        std::fwrite(context.category, 1, std::strlen(context.category), stderr);
                        std::fwrite("] ", 1, 2, stderr);
                    }
                    std::fwrite(buffer.c_str(), 1, buffer.size(), stderr);
                    std::fputc('\n', stderr);
                    std::fflush(stderr);
                }
            }
        };

        void appendToken(StringView token, bool shouldQuote)
        {
            if (!state->enabled)
                return;

            if (state->hasItems && state->autoSpace)
                state->buffer.append(' ');
            state->hasItems = true;

            if (shouldQuote)
                state->buffer.append('"');
            state->buffer.append(token.view());
            if (shouldQuote)
                state->buffer.append('"');
        }

        std::shared_ptr<State> state;
    };

    class LoggingCategory
    {
    public:
        constexpr explicit LoggingCategory(const char* name, LogLevel defaultLevel = LogLevel::Debug) noexcept
            : m_name(name ? name : "default"), m_defaultLevel(defaultLevel)
        {
        }

        constexpr const char* categoryName() const noexcept
        {
            return m_name;
        }

        constexpr LogLevel defaultLevel() const noexcept
        {
            return m_defaultLevel;
        }

        bool isEnabled(LogLevel level) const
        {
            return DebugDetail::isCategoryEnabled(m_name, level, m_defaultLevel);
        }

        bool isDebugEnabled() const
        {
            return isEnabled(LogLevel::Debug);
        }

        bool isInfoEnabled() const
        {
            return isEnabled(LogLevel::Info);
        }

        bool isWarningEnabled() const
        {
            return isEnabled(LogLevel::Warning);
        }

        bool isCriticalEnabled() const
        {
            return isEnabled(LogLevel::Critical);
        }

        Debug debug(const char* file = nullptr, int line = 0, const char* func = nullptr) const
        {
            Debug d(DebugMsg, MessageContext{file, line, func, m_name});
            d.setEnabled(isDebugEnabled());
            return d;
        }

        Debug info(const char* file = nullptr, int line = 0, const char* func = nullptr) const
        {
            Debug d(InfoMsg, MessageContext{file, line, func, m_name});
            d.setEnabled(isInfoEnabled());
            return d;
        }

        Debug warning(const char* file = nullptr, int line = 0, const char* func = nullptr) const
        {
            Debug d(WarningMsg, MessageContext{file, line, func, m_name});
            d.setEnabled(isWarningEnabled());
            return d;
        }

        Debug critical(const char* file = nullptr, int line = 0, const char* func = nullptr) const
        {
            Debug d(CriticalMsg, MessageContext{file, line, func, m_name});
            d.setEnabled(isCriticalEnabled());
            return d;
        }

        static void setFilterRules(StringView rules)
        {
            MutexLocker lock(DebugDetail::logMutex());
            DebugDetail::filterRules().clear();
            DebugDetail::parseAndApplyRulesLocked(rules);
        }

        static void addFilterRules(StringView rules)
        {
            MutexLocker lock(DebugDetail::logMutex());
            DebugDetail::parseAndApplyRulesLocked(rules);
        }

        static void clearFilterRules()
        {
            MutexLocker lock(DebugDetail::logMutex());
            DebugDetail::filterRules().clear();
        }

        static void setCategoryLevel(StringView categoryPattern, LogLevel minLevel)
        {
            if (categoryPattern.isEmpty())
                return;
            MutexLocker lock(DebugDetail::logMutex());
            const String pat(categoryPattern);
            for (int lvl = 0; lvl <= static_cast<int>(LogLevel::Critical); ++lvl)
            {
                const int mask = 1 << lvl;
                const bool enable = lvl >= static_cast<int>(minLevel);
                DebugDetail::filterRules().append(DebugDetail::FilterRule{pat, mask, enable});
            }
        }

        static bool loadFilterRulesFromFile(StringView filePath, bool replaceExisting = true)
        {
            if (filePath.trimmed().isEmpty())
                return false;
            const String path(filePath);
            std::FILE* fp = std::fopen(path.c_str(), "rb");
            if (!fp)
                return false;
            String content;
            char chunk[1024];
            while (const std::size_t n = std::fread(chunk, 1, sizeof(chunk), fp))
                content.append(StringView(chunk, static_cast<sizetype>(n)));
            std::fclose(fp);
            if (replaceExisting)
                setFilterRules(content);
            else
                addFilterRules(content);
            return true;
        }

        static bool
        loadFilterRules(const Settings& settings, StringView group = "logging", bool replaceExisting = true);

    private:
        const char* m_name = "default";
        LogLevel m_defaultLevel = LogLevel::Debug;
    };

    inline Debug debug(const char* file = nullptr, int line = 0, const char* func = nullptr)
    {
        Debug d(DebugMsg, MessageContext{file, line, func, "default"});
        d.setEnabled(DebugDetail::isCategoryEnabled("default", LogLevel::Debug));
        return d;
    }

    inline Debug debug(const char* file, int line, const char* func, const char* category)
    {
        const char* cat = (category && category[0] != '\0') ? category : "default";
        Debug d(DebugMsg, MessageContext{file, line, func, cat});
        d.setEnabled(DebugDetail::isCategoryEnabled(cat, LogLevel::Debug));
        return d;
    }

    inline Debug debug(const char* file, int line, const char* func, const LoggingCategory& category)
    {
        return category.debug(file, line, func);
    }

    inline Debug info(const char* file = nullptr, int line = 0, const char* func = nullptr)
    {
        Debug d(InfoMsg, MessageContext{file, line, func, "default"});
        d.setEnabled(DebugDetail::isCategoryEnabled("default", LogLevel::Info));
        return d;
    }

    inline Debug info(const char* file, int line, const char* func, const char* category)
    {
        const char* cat = (category && category[0] != '\0') ? category : "default";
        Debug d(InfoMsg, MessageContext{file, line, func, cat});
        d.setEnabled(DebugDetail::isCategoryEnabled(cat, LogLevel::Info));
        return d;
    }

    inline Debug info(const char* file, int line, const char* func, const LoggingCategory& category)
    {
        return category.info(file, line, func);
    }

    inline Debug warning(const char* file = nullptr, int line = 0, const char* func = nullptr)
    {
        Debug d(WarningMsg, MessageContext{file, line, func, "default"});
        d.setEnabled(DebugDetail::isCategoryEnabled("default", LogLevel::Warning));
        return d;
    }

    inline Debug warning(const char* file, int line, const char* func, const char* category)
    {
        const char* cat = (category && category[0] != '\0') ? category : "default";
        Debug d(WarningMsg, MessageContext{file, line, func, cat});
        d.setEnabled(DebugDetail::isCategoryEnabled(cat, LogLevel::Warning));
        return d;
    }

    inline Debug warning(const char* file, int line, const char* func, const LoggingCategory& category)
    {
        return category.warning(file, line, func);
    }

    inline Debug critical(const char* file = nullptr, int line = 0, const char* func = nullptr)
    {
        Debug d(CriticalMsg, MessageContext{file, line, func, "default"});
        d.setEnabled(DebugDetail::isCategoryEnabled("default", LogLevel::Critical));
        return d;
    }

    inline Debug critical(const char* file, int line, const char* func, const char* category)
    {
        const char* cat = (category && category[0] != '\0') ? category : "default";
        Debug d(CriticalMsg, MessageContext{file, line, func, cat});
        d.setEnabled(DebugDetail::isCategoryEnabled(cat, LogLevel::Critical));
        return d;
    }

    inline Debug critical(const char* file, int line, const char* func, const LoggingCategory& category)
    {
        return category.critical(file, line, func);
    }

    enum class LogFormat
    {
        Text = 0,
        Json = 1
    };

    class RotatingFileSink
    {
    public:
        RotatingFileSink() = default;

        explicit RotatingFileSink(
            StringView filePath,
            uint64 maxFileSizeBytes = 10ULL * 1024ULL * 1024ULL,
            int maxBackupFiles = 5,
            bool rotateDaily = false
        )
            : m_filePath(filePath.toString())
            , m_maxFileSizeBytes(maxFileSizeBytes)
            , m_maxBackupFiles(maxBackupFiles < 0 ? 0 : maxBackupFiles)
            , m_rotateDaily(rotateDaily)
        {
            if (!m_filePath.isEmpty())
                open(m_filePath);
        }

        RotatingFileSink(const RotatingFileSink&) = delete;
        RotatingFileSink& operator=(const RotatingFileSink&) = delete;

        ~RotatingFileSink()
        {
            close();
        }

        bool open(StringView filePath = {})
        {
            MutexLocker lock(m_mutex);
            if (!filePath.isEmpty())
                m_filePath = filePath.toString();
            return openLocked();
        }

        void close()
        {
            MutexLocker lock(m_mutex);
            if (m_file.isOpen())
            {
                m_file.flush();
                m_file.close();
            }
        }

        bool isOpen() const
        {
            MutexLocker lock(m_mutex);
            return m_file.isOpen();
        }

        String filePath() const
        {
            MutexLocker lock(m_mutex);
            return m_filePath;
        }

        uint64 maxFileSize() const
        {
            MutexLocker lock(m_mutex);
            return m_maxFileSizeBytes;
        }

        void setMaxFileSize(uint64 maxFileSizeBytes)
        {
            MutexLocker lock(m_mutex);
            m_maxFileSizeBytes = maxFileSizeBytes;
        }

        int maxBackupFiles() const
        {
            MutexLocker lock(m_mutex);
            return m_maxBackupFiles;
        }

        void setMaxBackupFiles(int maxBackupFiles)
        {
            MutexLocker lock(m_mutex);
            m_maxBackupFiles = maxBackupFiles < 0 ? 0 : maxBackupFiles;
        }

        bool rotateDaily() const
        {
            MutexLocker lock(m_mutex);
            return m_rotateDaily;
        }

        void setRotateDaily(bool enabled)
        {
            MutexLocker lock(m_mutex);
            m_rotateDaily = enabled;
        }

        uint64 currentFileSize() const
        {
            MutexLocker lock(m_mutex);
            return m_currentSize;
        }

        bool rotateNow()
        {
            MutexLocker lock(m_mutex);
            if (m_filePath.isEmpty())
                return false;
            return rotateLocked(Date::currentDate());
        }

        bool writeLine(StringView line)
        {
            MutexLocker lock(m_mutex);
            if (m_filePath.isEmpty())
                return false;

            if (!m_file.isOpen() && !openLocked())
                return false;

            const Date today = Date::currentDate();
            const uint64 incomingBytes = static_cast<uint64>(line.size()) + 1ULL;

            const bool dayChanged = m_rotateDaily && m_activeDate.isValid() && today.isValid() && (today != m_activeDate);
            const bool sizeExceeded = (m_maxFileSizeBytes > 0ULL) && (m_currentSize > 0ULL) &&
                                      ((m_currentSize + incomingBytes) > m_maxFileSizeBytes);

            if (dayChanged || sizeExceeded)
            {
                if (!rotateLocked(today))
                    return false;
            }

            if (!m_file.writeLine(line))
                return false;

            m_file.flush();
            m_currentSize += incomingBytes;
            if (!m_activeDate.isValid() && today.isValid())
                m_activeDate = today;
            return true;
        }

        void flush()
        {
            MutexLocker lock(m_mutex);
            if (m_file.isOpen())
                m_file.flush();
        }

    private:
        bool openLocked()
        {
            if (m_file.isOpen())
                m_file.close();

            if (m_filePath.isEmpty())
                return false;

            const FileInfo info(m_filePath);
            const String parentDir = info.path();
            if (!parentDir.isEmpty() && parentDir != ".")
            {
                Dir dir;
                if (!dir.exists(parentDir))
                    dir.mkpath(parentDir);
            }

            const bool existedBefore = File::exists(m_filePath);
            const uint64 existingSize = existedBefore ? static_cast<uint64>(info.size()) : 0ULL;
            const Date existingDate = existedBefore ? info.lastModified().date() : Date();

            if (!m_file.open(m_filePath, File::Append))
                return false;

            m_currentSize = existingSize;
            m_activeDate = existingDate.isValid() ? existingDate : Date::currentDate();
            return true;
        }

        bool rotateLocked(const Date& newActiveDate)
        {
            if (m_file.isOpen())
            {
                m_file.flush();
                m_file.close();
            }

            if (m_maxBackupFiles > 0)
            {
                const String oldestBackup = m_filePath + "." + String::number(m_maxBackupFiles);
                if (File::exists(oldestBackup))
                    File::remove(oldestBackup);

                for (int idx = m_maxBackupFiles - 1; idx >= 1; --idx)
                {
                    const String srcBackup = m_filePath + "." + String::number(idx);
                    const String dstBackup = m_filePath + "." + String::number(idx + 1);
                    if (File::exists(srcBackup))
                    {
                        if (File::exists(dstBackup))
                            File::remove(dstBackup);
                        File::rename(srcBackup, dstBackup);
                    }
                }

                const String firstBackup = m_filePath + ".1";
                if (File::exists(m_filePath))
                {
                    if (File::exists(firstBackup))
                        File::remove(firstBackup);
                    File::rename(m_filePath, firstBackup);
                }
            }
            else
            {
                if (File::exists(m_filePath))
                    File::remove(m_filePath);
            }

            if (!m_file.open(m_filePath, File::WriteOnly))
                return false;

            m_currentSize = 0ULL;
            m_activeDate = newActiveDate.isValid() ? newActiveDate : Date::currentDate();
            return true;
        }

        mutable Mutex m_mutex;
        String m_filePath;
        uint64 m_maxFileSizeBytes = 10ULL * 1024ULL * 1024ULL;
        int m_maxBackupFiles = 5;
        bool m_rotateDaily = false;
        uint64 m_currentSize = 0ULL;
        Date m_activeDate;
        File m_file;
    };

    class Logger
    {
    public:
        using LogSink = std::function<void(LogLevel level, StringView formattedLine, const JsonObject& record)>;
        using SimpleSink = std::function<void(LogLevel level, const String& formattedLine)>;

        Logger() = default;

        explicit Logger(StringView category)
            : m_category(category.isEmpty() ? String("default") : category.toString())
        {
        }

        Logger(const Logger&) = delete;
        Logger& operator=(const Logger&) = delete;

        static Logger& global()
        {
            static Logger instance;
            return instance;
        }

        void setMinLevel(LogLevel level) noexcept
        {
            m_minLevel.store(static_cast<int>(level));
        }

        LogLevel minLevel() const noexcept
        {
            return static_cast<LogLevel>(m_minLevel.load());
        }

        void setFormat(LogFormat format) noexcept
        {
            m_format.store(static_cast<int>(format));
        }

        LogFormat format() const noexcept
        {
            return static_cast<LogFormat>(m_format.load());
        }

        void setCategory(StringView category)
        {
            MutexLocker lock(m_mutex);
            m_category = category.isEmpty() ? String("default") : category.toString();
        }

        String category() const
        {
            MutexLocker lock(m_mutex);
            return m_category;
        }

        void enableConsole(bool enabled) noexcept
        {
            m_consoleEnabled.store(enabled);
        }

        bool isConsoleEnabled() const noexcept
        {
            return m_consoleEnabled.load();
        }

        void addSink(LogSink sink)
        {
            if (!sink)
                return;
            MutexLocker lock(m_mutex);
            m_sinks.append(std::move(sink));
        }

        void addSink(SimpleSink sink)
        {
            if (!sink)
                return;
            addSink([fn = std::move(sink)](LogLevel lvl, StringView line, const JsonObject&) {
                fn(lvl, line.toString());
            });
        }

        void addSink(std::shared_ptr<RotatingFileSink> sink)
        {
            if (!sink)
                return;
            MutexLocker lock(m_mutex);
            m_fileSinks.append(std::move(sink));
        }

        void setFileSink(std::shared_ptr<RotatingFileSink> sink)
        {
            MutexLocker lock(m_mutex);
            m_fileSinks.clear();
            if (sink)
                m_fileSinks.append(std::move(sink));
        }

        bool setFileSink(
            StringView filePath,
            uint64 maxFileSizeBytes = 10ULL * 1024ULL * 1024ULL,
            int maxBackupFiles = 5,
            bool rotateDaily = false
        )
        {
            auto sink = std::make_shared<RotatingFileSink>(filePath, maxFileSizeBytes, maxBackupFiles, rotateDaily);
            if (!sink->isOpen())
                return false;
            setFileSink(std::move(sink));
            return true;
        }

        void clearSinks()
        {
            MutexLocker lock(m_mutex);
            m_sinks.clear();
            m_fileSinks.clear();
        }

        void flush()
        {
            MutexLocker lock(m_mutex);
            for (auto& fs : m_fileSinks)
            {
                if (fs)
                    fs->flush();
            }
            if (m_consoleEnabled.load())
                std::fflush(stderr);
        }

        void log(LogLevel level, StringView message, const VariantMap& fields = {})
        {
            emit(level, levelTag(level), StringView(), message, fields, nullptr);
        }

        void log(LogLevel level, StringView message, std::initializer_list<Pair<String, Variant>> fields)
        {
            VariantMap map;
            for (const auto& kv : fields)
                map.insert(kv.first, kv.second);
            log(level, message, map);
        }

        void trace(StringView message, const VariantMap& fields = {})
        {
            emit(LogLevel::Debug, "TRACE", StringView(), message, fields, nullptr);
        }

        void trace(StringView message, std::initializer_list<Pair<String, Variant>> fields)
        {
            VariantMap map;
            for (const auto& kv : fields)
                map.insert(kv.first, kv.second);
            trace(message, map);
        }

        void debug(StringView message, const VariantMap& fields = {})
        {
            emit(LogLevel::Debug, "DEBUG", StringView(), message, fields, nullptr);
        }

        void debug(StringView message, std::initializer_list<Pair<String, Variant>> fields)
        {
            VariantMap map;
            for (const auto& kv : fields)
                map.insert(kv.first, kv.second);
            debug(message, map);
        }

        void info(StringView message, const VariantMap& fields = {})
        {
            emit(LogLevel::Info, "INFO", StringView(), message, fields, nullptr);
        }

        void info(StringView message, std::initializer_list<Pair<String, Variant>> fields)
        {
            VariantMap map;
            for (const auto& kv : fields)
                map.insert(kv.first, kv.second);
            info(message, map);
        }

        void warning(StringView message, const VariantMap& fields = {})
        {
            emit(LogLevel::Warning, "WARN", StringView(), message, fields, nullptr);
        }

        void warning(StringView message, std::initializer_list<Pair<String, Variant>> fields)
        {
            VariantMap map;
            for (const auto& kv : fields)
                map.insert(kv.first, kv.second);
            warning(message, map);
        }

        void error(StringView message, const VariantMap& fields = {})
        {
            emit(LogLevel::Critical, "ERROR", StringView(), message, fields, nullptr);
        }

        void error(StringView message, std::initializer_list<Pair<String, Variant>> fields)
        {
            VariantMap map;
            for (const auto& kv : fields)
                map.insert(kv.first, kv.second);
            error(message, map);
        }

        void fatal(StringView message, const VariantMap& fields = {})
        {
            emit(LogLevel::Critical, "FATAL", StringView(), message, fields, nullptr);
        }

        void fatal(StringView message, std::initializer_list<Pair<String, Variant>> fields)
        {
            VariantMap map;
            for (const auto& kv : fields)
                map.insert(kv.first, kv.second);
            fatal(message, map);
        }

        MessageHandler installAsMessageHandler()
        {
            return installAsMessageHandler(*this);
        }

        static MessageHandler installAsMessageHandler(Logger& target)
        {
            return installMessageHandler([&target](MsgType type, const MessageContext& ctx, const String& msg) {
                const LogLevel lvl = toLogLevel(type);
                const StringView cat = (ctx.category && ctx.category[0] != '\0')
                                           ? StringView(ctx.category)
                                           : StringView();
                VariantMap fields;
                target.emit(lvl, levelTag(lvl), cat, msg.view(), fields, &ctx);
            });
        }

    private:
        static StringView levelTag(LogLevel level) noexcept
        {
            switch (level)
            {
                case LogLevel::Debug: return "DEBUG";
                case LogLevel::Info: return "INFO";
                case LogLevel::Warning: return "WARN";
                case LogLevel::Critical: return "ERROR";
                default: return "INFO";
            }
        }

        static String formatTextLine(
            const String& timestamp,
            StringView tag,
            const String& effectiveCategory,
            StringView message,
            const VariantMap& fields
        )
        {
            String line;
            line.append(timestamp);
            line.append(" [");
            line.append(tag);
            line.append("] [");
            line.append(effectiveCategory);
            line.append("] ");
            line.append(message);
            for (const auto& [k, v] : fields)
            {
                line.append(' ');
                line.append(k);
                line.append('=');
                line.append(v.toString());
            }
            return line;
        }

        static JsonObject buildJsonRecord(
            const String& timestamp,
            StringView tag,
            const String& effectiveCategory,
            StringView message,
            const VariantMap& fields,
            const MessageContext* ctx
        )
        {
            JsonObject obj;
            obj.insert("timestamp", JsonValue(timestamp));
            obj.insert("level", JsonValue(tag.toString()));
            obj.insert("category", JsonValue(effectiveCategory));
            obj.insert("message", JsonValue(message.toString()));
            if (ctx)
            {
                if (ctx->file && ctx->file[0] != '\0')
                    obj.insert("file", JsonValue(String(ctx->file)));
                if (ctx->line > 0)
                    obj.insert("line", JsonValue(static_cast<int64>(ctx->line)));
                if (ctx->function && ctx->function[0] != '\0')
                    obj.insert("function", JsonValue(String(ctx->function)));
            }
            for (const auto& [k, v] : fields)
            {
                if (k != "timestamp" && k != "level" && k != "category" && k != "message")
                    obj.insert(k, JsonValue::fromVariant(v));
            }
            return obj;
        }

        void emit(
            LogLevel level,
            StringView tag,
            StringView categoryOverride,
            StringView message,
            const VariantMap& fields,
            const MessageContext* ctx
        )
        {
            if (static_cast<int>(level) < m_minLevel.load())
                return;

            const String timestamp = DateTime::currentDateTime().toString(DateFormat::ISODateWithMs);
            const LogFormat fmt = static_cast<LogFormat>(m_format.load());

            MutexLocker lock(m_mutex);
            const String effectiveCategory =
                categoryOverride.isEmpty() ? m_category : categoryOverride.toString();

            const JsonObject record = buildJsonRecord(timestamp, tag, effectiveCategory, message, fields, ctx);
            const String formatted = (fmt == LogFormat::Json)
                                         ? record.toString(JsonFormat::Compact)
                                         : formatTextLine(timestamp, tag, effectiveCategory, message, fields);

            if (m_consoleEnabled.load())
            {
                std::fwrite(formatted.constData(), 1, static_cast<std::size_t>(formatted.size()), stderr);
                std::fputc('\n', stderr);
            }

            for (auto& fs : m_fileSinks)
            {
                if (fs)
                    fs->writeLine(formatted);
            }

            for (const auto& sink : m_sinks)
            {
                if (sink)
                    sink(level, formatted, record);
            }
        }

        mutable Mutex m_mutex;
        String m_category = "default";
        AtomicInt m_minLevel{static_cast<int>(LogLevel::Debug)};
        AtomicInt m_format{static_cast<int>(LogFormat::Text)};
        AtomicBool m_consoleEnabled{true};
        List<LogSink> m_sinks;
        List<std::shared_ptr<RotatingFileSink>> m_fileSinks;
    };
} // namespace Kite

#define kDebug(...) ::Kite::debug(__FILE__, __LINE__, __func__ __VA_OPT__(, ) __VA_ARGS__)
#define kInfo(...) ::Kite::info(__FILE__, __LINE__, __func__ __VA_OPT__(, ) __VA_ARGS__)
#define kWarning(...) ::Kite::warning(__FILE__, __LINE__, __func__ __VA_OPT__(, ) __VA_ARGS__)
#define kCritical(...) ::Kite::critical(__FILE__, __LINE__, __func__ __VA_OPT__(, ) __VA_ARGS__)

#define cDebug(...) kDebug(__VA_ARGS__)
#define cInfo(...) kInfo(__VA_ARGS__)
#define cWarning(...) kWarning(__VA_ARGS__)
#define cCritical(...) kCritical(__VA_ARGS__)
