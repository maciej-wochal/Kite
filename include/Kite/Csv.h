// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Core.h"

#include <memory>

namespace Kite
{
    struct CsvParseError
    {
        String message;
        sizetype line = 0;
        sizetype column = 0;

        bool hasError() const noexcept
        {
            return !message.isEmpty();
        }

        explicit operator bool() const noexcept
        {
            return hasError();
        }
    };

    struct CsvOptions
    {
        char delimiter = ',';
        char quoteChar = '"';
        char commentChar = '\0';
        bool hasHeader = true;
        bool autoDetectDelimiter = true;
        bool trimWhitespace = false;
        bool skipEmptyLines = true;
        String lineEnding = "\n";

        static CsvOptions withDelimiter(char sep, bool withHeader = true)
        {
            return CsvOptions{sep, '"', '\0', withHeader, false, false, true, "\n"};
        }

        static CsvOptions excel()
        {
            return CsvOptions{';', '"', '\0', true, false, false, true, "\r\n"};
        }

        static CsvOptions tsv()
        {
            return CsvOptions{'\t', '"', '\0', true, false, false, true, "\n"};
        }

        static CsvOptions autoDetect(bool withHeader = true)
        {
            return CsvOptions{',', '"', '\0', withHeader, true, false, true, "\n"};
        }
    };

    class CsvRow
    {
    public:
        using HeaderIndexMap = HashMap<String, sizetype>;

        CsvRow() = default;

        explicit CsvRow(StringList values, std::shared_ptr<const HeaderIndexMap> headerMap = nullptr)
            : m_values(std::move(values)), m_headerMap(std::move(headerMap))
        {
        }

        sizetype size() const noexcept
        {
            return m_values.size();
        }

        int count() const noexcept
        {
            return m_values.count();
        }

        bool isEmpty() const noexcept
        {
            return m_values.isEmpty();
        }

        const StringList& values() const noexcept
        {
            return m_values;
        }

        StringList& values() noexcept
        {
            return m_values;
        }

        String at(sizetype index) const
        {
            return (index < m_values.size()) ? m_values[index] : String{};
        }

        String operator[](sizetype index) const
        {
            return at(index);
        }

        String value(StringView columnName, const String& defaultValue = {}) const
        {
            if (!m_headerMap)
                return defaultValue;
            const auto it = m_headerMap->find(String(columnName));
            if (it == m_headerMap->end() || it->second >= m_values.size())
                return defaultValue;
            return m_values[it->second];
        }

        String operator[](StringView columnName) const
        {
            return value(columnName);
        }

        bool contains(StringView columnName) const
        {
            return m_headerMap && m_headerMap->find(String(columnName)) != m_headerMap->end();
        }

        void set(sizetype index, String val)
        {
            while (m_values.size() <= index)
                m_values.append(String{});
            m_values[index] = std::move(val);
        }

        void set(StringView columnName, String val)
        {
            if (!m_headerMap)
                return;
            const auto it = m_headerMap->find(String(columnName));
            if (it != m_headerMap->end())
                set(it->second, std::move(val));
        }

        void append(String val)
        {
            m_values.append(std::move(val));
        }

        int toInt(sizetype col, int defaultValue = 0, bool* ok = nullptr) const
        {
            if (col >= m_values.size())
            {
                if (ok)
                    *ok = false;
                return defaultValue;
            }
            bool parsed = false;
            const int v = m_values[col].trimmed().toInt(&parsed);
            if (ok)
                *ok = parsed;
            return parsed ? v : defaultValue;
        }

        int toInt(StringView colName, int defaultValue = 0, bool* ok = nullptr) const
        {
            const sizetype idx = resolveColumn(colName);
            return (idx == String::npos) ? (ok ? (*ok = false, defaultValue) : defaultValue)
                                         : toInt(idx, defaultValue, ok);
        }

        long long toLongLong(sizetype col, long long defaultValue = 0, bool* ok = nullptr) const
        {
            if (col >= m_values.size())
            {
                if (ok)
                    *ok = false;
                return defaultValue;
            }
            bool parsed = false;
            const long long v = m_values[col].trimmed().toLongLong(&parsed);
            if (ok)
                *ok = parsed;
            return parsed ? v : defaultValue;
        }

        long long toLongLong(StringView colName, long long defaultValue = 0, bool* ok = nullptr) const
        {
            const sizetype idx = resolveColumn(colName);
            return (idx == String::npos) ? (ok ? (*ok = false, defaultValue) : defaultValue)
                                         : toLongLong(idx, defaultValue, ok);
        }

        double toDouble(sizetype col, double defaultValue = 0.0, bool* ok = nullptr) const
        {
            if (col >= m_values.size())
            {
                if (ok)
                    *ok = false;
                return defaultValue;
            }
            bool parsed = false;
            const double v = m_values[col].trimmed().toDouble(&parsed);
            if (ok)
                *ok = parsed;
            return parsed ? v : defaultValue;
        }

        double toDouble(StringView colName, double defaultValue = 0.0, bool* ok = nullptr) const
        {
            const sizetype idx = resolveColumn(colName);
            return (idx == String::npos) ? (ok ? (*ok = false, defaultValue) : defaultValue)
                                         : toDouble(idx, defaultValue, ok);
        }

        bool toBool(sizetype col, bool defaultValue = false) const
        {
            if (col >= m_values.size())
                return defaultValue;
            const String s = m_values[col].trimmed().toLower();
            if (s == "true" || s == "1" || s == "yes" || s == "tak" || s == "on")
                return true;
            if (s == "false" || s == "0" || s == "no" || s == "nie" || s == "off")
                return false;
            return defaultValue;
        }

        bool toBool(StringView colName, bool defaultValue = false) const
        {
            const sizetype idx = resolveColumn(colName);
            return (idx == String::npos) ? defaultValue : toBool(idx, defaultValue);
        }

        auto begin() const noexcept
        {
            return m_values.begin();
        }

        auto end() const noexcept
        {
            return m_values.end();
        }

        bool operator==(const CsvRow& other) const noexcept
        {
            return m_values == other.m_values;
        }

        bool operator!=(const CsvRow& other) const noexcept
        {
            return m_values != other.m_values;
        }

    private:
        friend class CsvDocument;

        sizetype resolveColumn(StringView columnName) const
        {
            if (!m_headerMap)
                return String::npos;
            const auto it = m_headerMap->find(String(columnName));
            return (it != m_headerMap->end()) ? it->second : String::npos;
        }

        StringList m_values;
        std::shared_ptr<const HeaderIndexMap> m_headerMap;
    };

    /// @brief RFC 4180 CSV parser and generator with delimiter auto-detection and column-name lookup.
    ///
    /// @code
    /// auto csv = CsvDocument::fromCsv("name;port\nPLC-01;502\n");
    /// for (const auto& row : csv)
    ///     println("{}: {}", row["name"], row["port"].toInt());
    /// @endcode
    /// @note Choosing the right tabular tool in Kite:
    /// - `File::lineViews(path).rows(",")`: zero-allocation line-by-line streaming for large simple CSV/TSV files.
    /// - `CsvDocument`: full RFC 4180 in-memory parser (quoted multiline fields, escaping, in-place mutation).
    /// - `SqlDatabase` / `SqlQuery`: relational joins, `GROUP BY`, `ORDER BY`, and indexed queries.
    class CsvDocument
    {
    public:
        CsvDocument() = default;

        explicit CsvDocument(const StringList& headers)
        {
            setHeaders(headers);
        }

        CsvDocument(StringView csvText, CsvParseError* error = nullptr)
            : CsvDocument(fromCsv(csvText, CsvOptions{}, error))
        {
        }

        CsvDocument(StringView csvText, const CsvOptions& options, CsvParseError* error = nullptr)
            : CsvDocument(fromCsv(csvText, options, error))
        {
        }

        CsvDocument(const String& csvText, CsvParseError* error = nullptr)
            : CsvDocument(fromCsv(csvText.view(), CsvOptions{}, error))
        {
        }

        CsvDocument(const String& csvText, const CsvOptions& options, CsvParseError* error = nullptr)
            : CsvDocument(fromCsv(csvText.view(), options, error))
        {
        }

        CsvDocument(const char* csvText, CsvParseError* error = nullptr)
            : CsvDocument(fromCsv(StringView(csvText), CsvOptions{}, error))
        {
        }

        CsvDocument(const char* csvText, const CsvOptions& options, CsvParseError* error = nullptr)
            : CsvDocument(fromCsv(StringView(csvText), options, error))
        {
        }

        CsvDocument(ByteArrayView data, CsvParseError* error = nullptr)
            : CsvDocument(fromBytes(data, CsvOptions{}, error))
        {
        }

        CsvDocument(ByteArrayView data, const CsvOptions& options, CsvParseError* error = nullptr)
            : CsvDocument(fromBytes(data, options, error))
        {
        }

        CsvDocument(const ByteArray& data, CsvParseError* error = nullptr)
            : CsvDocument(fromBytes(data.view(), CsvOptions{}, error))
        {
        }

        CsvDocument(const ByteArray& data, const CsvOptions& options, CsvParseError* error = nullptr)
            : CsvDocument(fromBytes(data.view(), options, error))
        {
        }

        explicit CsvDocument(const File& file, CsvParseError* error = nullptr)
            : CsvDocument(fromFile(file.fileName(), CsvOptions{}, error))
        {
        }

        CsvDocument(const File& file, const CsvOptions& options, CsvParseError* error = nullptr)
            : CsvDocument(fromFile(file.fileName(), options, error))
        {
        }

        CsvDocument(StringView csvText, CsvParseError& error)
            : CsvDocument(fromCsv(csvText, CsvOptions{}, &error))
        {
        }

        CsvDocument(StringView csvText, const CsvOptions& options, CsvParseError& error)
            : CsvDocument(fromCsv(csvText, options, &error))
        {
        }

        CsvDocument(const String& csvText, CsvParseError& error)
            : CsvDocument(fromCsv(csvText.view(), CsvOptions{}, &error))
        {
        }

        CsvDocument(const String& csvText, const CsvOptions& options, CsvParseError& error)
            : CsvDocument(fromCsv(csvText.view(), options, &error))
        {
        }

        CsvDocument(const char* csvText, CsvParseError& error)
            : CsvDocument(fromCsv(StringView(csvText), CsvOptions{}, &error))
        {
        }

        CsvDocument(const char* csvText, const CsvOptions& options, CsvParseError& error)
            : CsvDocument(fromCsv(StringView(csvText), options, &error))
        {
        }

        CsvDocument(ByteArrayView data, CsvParseError& error)
            : CsvDocument(fromBytes(data, CsvOptions{}, &error))
        {
        }

        CsvDocument(ByteArrayView data, const CsvOptions& options, CsvParseError& error)
            : CsvDocument(fromBytes(data, options, &error))
        {
        }

        CsvDocument(const ByteArray& data, CsvParseError& error)
            : CsvDocument(fromBytes(data.view(), CsvOptions{}, &error))
        {
        }

        CsvDocument(const ByteArray& data, const CsvOptions& options, CsvParseError& error)
            : CsvDocument(fromBytes(data.view(), options, &error))
        {
        }

        explicit CsvDocument(const File& file, CsvParseError& error)
            : CsvDocument(fromFile(file.fileName(), CsvOptions{}, &error))
        {
        }

        CsvDocument(const File& file, const CsvOptions& options, CsvParseError& error)
            : CsvDocument(fromFile(file.fileName(), options, &error))
        {
        }

        static char detectDelimiter(StringView sample)
        {
            static constexpr char candidates[] = {',', ';', '\t', '|'};
            sizetype counts[4] = {0, 0, 0, 0};
            bool inQuotes = false;
            int linesChecked = 0;

            for (sizetype i = 0; i < sample.size() && linesChecked < 10; ++i)
            {
                const char c = sample[i];
                if (c == '"')
                {
                    if (inQuotes && i + 1 < sample.size() && sample[i + 1] == '"')
                        ++i;
                    else
                        inQuotes = !inQuotes;
                }
                else if (!inQuotes)
                {
                    if (c == '\n')
                    {
                        ++linesChecked;
                        continue;
                    }
                    for (int k = 0; k < 4; ++k)
                    {
                        if (c == candidates[k])
                            ++counts[k];
                    }
                }
            }

            char best = ',';
            sizetype bestCount = 0;
            for (int k = 0; k < 4; ++k)
            {
                if (counts[k] > bestCount)
                {
                    bestCount = counts[k];
                    best = candidates[k];
                }
            }
            return best;
        }

        static CsvDocument fromCsv(StringView csvText, const CsvOptions& options = {}, CsvParseError* error = nullptr)
        {
            if (error)
                *error = CsvParseError{};

            CsvDocument doc;
            if (csvText.startsWith("\xEF\xBB\xBF"))
                csvText = csvText.sliced(3);

            if (csvText.isEmpty())
                return doc;

            const char delim = options.autoDetectDelimiter ? detectDelimiter(csvText) : options.delimiter;
            const char quote = options.quoteChar;
            const char comment = options.commentChar;

            List<StringList> records;
            StringList currentRow;
            String currentField;
            bool inQuotes = false;
            bool fieldWasQuoted = false;
            bool atLineStart = true;
            sizetype line = 1;
            sizetype col = 1;
            sizetype quoteStartLine = 1;
            sizetype quoteStartCol = 1;

            auto finishField = [&]()
            {
                String val(std::move(currentField));
                currentField.clear();
                if (options.trimWhitespace && !fieldWasQuoted)
                    val = val.trimmed();
                currentRow.append(std::move(val));
                fieldWasQuoted = false;
            };

            auto finishRow = [&]()
            {
                const bool isBlankRow = (currentRow.size() == 1 && currentRow[0].isEmpty() && !fieldWasQuoted);
                if (!options.skipEmptyLines || !isBlankRow)
                    records.push_back(std::move(currentRow));
                currentRow = StringList{};
            };

            for (sizetype i = 0; i < csvText.size(); ++i)
            {
                const char c = csvText[i];

                if (!inQuotes && atLineStart && comment != '\0' && c == comment)
                {
                    while (i < csvText.size() && csvText[i] != '\n')
                        ++i;
                    ++line;
                    col = 1;
                    atLineStart = true;
                    continue;
                }

                if (inQuotes)
                {
                    if (quote != '\0' && c == quote)
                    {
                        if (i + 1 < csvText.size() && csvText[i + 1] == quote)
                        {
                            currentField.append(quote);
                            ++i;
                            col += 2;
                        }
                        else
                        {
                            inQuotes = false;
                            ++col;
                        }
                    }
                    else
                    {
                        currentField.append(c);
                        if (c == '\n')
                        {
                            ++line;
                            col = 1;
                        }
                        else
                        {
                            ++col;
                        }
                    }
                    continue;
                }

                if (quote != '\0' && c == quote && currentField.isEmpty())
                {
                    inQuotes = true;
                    fieldWasQuoted = true;
                    atLineStart = false;
                    quoteStartLine = line;
                    quoteStartCol = col;
                    ++col;
                }
                else if (c == delim)
                {
                    finishField();
                    atLineStart = false;
                    ++col;
                }
                else if (c == '\r')
                {
                    finishField();
                    finishRow();
                    if (i + 1 < csvText.size() && csvText[i + 1] == '\n')
                        ++i;
                    ++line;
                    col = 1;
                    atLineStart = true;
                }
                else if (c == '\n')
                {
                    finishField();
                    finishRow();
                    ++line;
                    col = 1;
                    atLineStart = true;
                }
                else
                {
                    currentField.append(c);
                    atLineStart = false;
                    ++col;
                }
            }

            if (inQuotes)
            {
                CsvDocument failed;
                failed.m_error = CsvParseError{"Unterminated quoted field in CSV", quoteStartLine, quoteStartCol};
                if (error)
                    *error = failed.m_error;
                return failed;
            }

            if (!currentField.isEmpty() || !currentRow.isEmpty())
            {
                finishField();
                finishRow();
            }

            if (records.empty())
                return doc;

            sizetype startIndex = 0;
            if (options.hasHeader)
            {
                doc.setHeaders(records[0]);
                startIndex = 1;
            }

            doc.m_rows.reserve(records.size() - startIndex);
            for (sizetype r = startIndex; r < records.size(); ++r)
                doc.m_rows.emplace_back(std::move(records[r]), doc.m_headerMap);

            return doc;
        }

        static CsvDocument fromCsv(StringView csvText, CsvParseError* error)
        {
            return fromCsv(csvText, CsvOptions{}, error);
        }

        static CsvDocument fromBytes(ByteArrayView data, CsvParseError* error)
        {
            return fromBytes(data, CsvOptions{}, error);
        }

        static CsvDocument fromFile(StringView filePath, CsvParseError* error)
        {
            return fromFile(filePath, CsvOptions{}, error);
        }

        static CsvDocument fromCsv(StringView csvText, CsvParseError& error)
        {
            return fromCsv(csvText, CsvOptions{}, &error);
        }

        static CsvDocument fromCsv(StringView csvText, const CsvOptions& options, CsvParseError& error)
        {
            return fromCsv(csvText, options, &error);
        }

        static CsvDocument fromBytes(ByteArrayView data, CsvParseError& error)
        {
            return fromBytes(data, CsvOptions{}, &error);
        }

        static CsvDocument fromBytes(ByteArrayView data, const CsvOptions& options, CsvParseError& error)
        {
            return fromBytes(data, options, &error);
        }

        static CsvDocument fromFile(StringView filePath, CsvParseError& error)
        {
            return fromFile(filePath, CsvOptions{}, &error);
        }

        static CsvDocument fromFile(StringView filePath, const CsvOptions& options, CsvParseError& error)
        {
            return fromFile(filePath, options, &error);
        }

        static CsvDocument
        fromBytes(ByteArrayView data, const CsvOptions& options = {}, CsvParseError* error = nullptr)
        {
            if (data.isEmpty())
            {
                if (error)
                    *error = CsvParseError{};
                return CsvDocument{};
            }
            return fromCsv(data, options, error);
        }

        static CsvDocument
        fromFile(StringView filePath, const CsvOptions& options = {}, CsvParseError* error = nullptr)
        {
            File file(filePath);
            if (!file.open(File::ReadOnly))
            {
                CsvDocument failed;
                failed.m_error = CsvParseError{"Cannot open CSV file: " + file.errorString(), 0, 0};
                if (error)
                    *error = failed.m_error;
                return failed;
            }
            return fromBytes(file.readAllBytes(), options, error);
        }

        bool hasError() const noexcept
        {
            return m_error.hasError();
        }

        bool isValid() const noexcept
        {
            return !m_error.hasError();
        }

        explicit operator bool() const noexcept
        {
            return isValid();
        }

        const CsvParseError& error() const noexcept
        {
            return m_error;
        }

        const String& errorString() const noexcept
        {
            return m_error.message;
        }

        String toCsv(const CsvOptions& options = {}) const
        {
            const char delim = options.delimiter;
            const char quote = options.quoteChar;
            const String& eol = options.lineEnding.isEmpty() ? String("\n") : options.lineEnding;

            auto formatField = [&](const String& field) -> String
            {
                bool needsQuoting = false;
                for (char ch : field.view())
                {
                    if (ch == delim || ch == quote || ch == '\n' || ch == '\r')
                    {
                        needsQuoting = true;
                        break;
                    }
                }
                if (!needsQuoting && !field.isEmpty() && (field.first() == ' ' || field.last() == ' '))
                    needsQuoting = true;

                if (!needsQuoting || quote == '\0')
                    return field;

                String out;
                out.reserve(field.size() + 4);
                out.append(quote);
                for (char ch : field.view())
                {
                    if (ch == quote)
                        out.append(quote);
                    out.append(ch);
                }
                out.append(quote);
                return out;
            };

            auto formatRow = [&](const StringList& cells) -> String
            {
                String line;
                for (sizetype i = 0; i < cells.size(); ++i)
                {
                    if (i > 0)
                        line.append(delim);
                    line += formatField(cells[i]);
                }
                return line;
            };

            String result;
            bool firstLine = true;

            if (!m_headers.isEmpty())
            {
                result += formatRow(m_headers);
                firstLine = false;
            }

            for (const auto& r : m_rows)
            {
                if (!firstLine)
                    result += eol;
                result += formatRow(r.values());
                firstLine = false;
            }

            if (!firstLine)
                result += eol;

            return result;
        }

        ByteArray toBytes(const CsvOptions& options = {}, bool includeUtf8Bom = false) const
        {
            ByteArray out;
            if (includeUtf8Bom)
                out.append("\xEF\xBB\xBF", 3);
            const String text = toCsv(options);
            out.append(text.view());
            return out;
        }

        bool toFile(StringView filePath, const CsvOptions& options = {}, bool includeUtf8Bom = false) const
        {
            return File::writeFile(filePath, toBytes(options, includeUtf8Bom));
        }

        bool hasHeader() const noexcept
        {
            return !m_headers.isEmpty();
        }

        const StringList& headers() const noexcept
        {
            return m_headers;
        }

        void setHeaders(const StringList& headers)
        {
            m_headers = headers;
            auto map = std::make_shared<CsvRow::HeaderIndexMap>();
            for (sizetype i = 0; i < m_headers.size(); ++i)
                (*map)[m_headers[i]] = i;
            m_headerMap = std::move(map);
            for (auto& r : m_rows)
                r.m_headerMap = m_headerMap;
        }

        sizetype rowCount() const noexcept
        {
            return m_rows.size();
        }

        sizetype columnCount() const noexcept
        {
            if (!m_headers.isEmpty())
                return m_headers.size();
            return m_rows.empty() ? 0 : m_rows.front().size();
        }

        bool isEmpty() const noexcept
        {
            return m_rows.empty() && m_headers.isEmpty();
        }

        const CsvRow& row(sizetype index) const
        {
            return m_rows.at(index);
        }

        CsvRow& row(sizetype index)
        {
            return m_rows.at(index);
        }

        const CsvRow& operator[](sizetype index) const
        {
            return m_rows[index];
        }

        CsvRow& operator[](sizetype index)
        {
            return m_rows[index];
        }

        const List<CsvRow>& rows() const noexcept
        {
            return m_rows;
        }

        void appendRow(const StringList& values)
        {
            m_rows.emplace_back(values, m_headerMap);
        }

        void appendRow(CsvRow r)
        {
            r.m_headerMap = m_headerMap;
            m_rows.push_back(std::move(r));
        }

        void insertRow(sizetype index, const StringList& values)
        {
            if (index >= m_rows.size())
                appendRow(values);
            else
                m_rows.insert(m_rows.begin() + static_cast<std::ptrdiff_t>(index), CsvRow(values, m_headerMap));
        }

        void removeRow(sizetype index)
        {
            if (index < m_rows.size())
                m_rows.erase(m_rows.begin() + static_cast<std::ptrdiff_t>(index));
        }

        StringList column(sizetype colIndex) const
        {
            StringList result;
            result.reserve(m_rows.size());
            for (const auto& r : m_rows)
                result.append(r.at(colIndex));
            return result;
        }

        StringList column(StringView columnName) const
        {
            if (!m_headerMap)
                return {};
            const auto it = m_headerMap->find(String(columnName));
            if (it == m_headerMap->end())
                return {};
            return column(it->second);
        }

        List<CsvRow> findRows(StringView columnName, StringView expectedValue) const
        {
            List<CsvRow> matches;
            if (!m_headerMap)
                return matches;
            const auto it = m_headerMap->find(String(columnName));
            if (it == m_headerMap->end())
                return matches;
            const sizetype colIdx = it->second;
            for (const auto& r : m_rows)
            {
                if (r.at(colIdx) == expectedValue)
                    matches.push_back(r);
            }
            return matches;
        }

        void clear()
        {
            m_headers.clear();
            m_rows.clear();
            m_headerMap.reset();
            m_error = CsvParseError{};
        }

        auto begin() const noexcept
        {
            return m_rows.begin();
        }

        auto end() const noexcept
        {
            return m_rows.end();
        }

        auto begin() noexcept
        {
            return m_rows.begin();
        }

        auto end() noexcept
        {
            return m_rows.end();
        }

    private:
        StringList m_headers;
        List<CsvRow> m_rows;
        std::shared_ptr<const CsvRow::HeaderIndexMap> m_headerMap;
        CsvParseError m_error;
    };

    namespace CsvDetail
    {
        inline String formatField(StringView field, char delim, char quote)
        {
            bool needsQuoting = false;
            for (char ch : field)
            {
                if (ch == delim || ch == quote || ch == '\n' || ch == '\r')
                {
                    needsQuoting = true;
                    break;
                }
            }
            if (!needsQuoting && !field.isEmpty() && (field.first() == ' ' || field.last() == ' '))
                needsQuoting = true;

            if (!needsQuoting || quote == '\0')
                return String(field);

            String out;
            out.reserve(field.size() + 4);
            out.append(quote);
            for (char ch : field)
            {
                if (ch == quote)
                    out.append(quote);
                out.append(ch);
            }
            out.append(quote);
            return out;
        }

        inline String formatRow(const StringList& cells, char delim, char quote)
        {
            String line;
            for (sizetype i = 0; i < cells.size(); ++i)
            {
                if (i > 0)
                    line.append(delim);
                line += formatField(cells[i].view(), delim, quote);
            }
            return line;
        }
    } // namespace CsvDetail

    /// @brief Streaming RAII row-by-row CSV reader for large files with bounded memory usage.
    ///
    /// @code
    /// auto reader = CsvReader::fromFile("metrics.csv");
    /// if (reader)
    /// {
    ///     CsvRow row;
    ///     while (reader.readNext(row))
    ///         println("{}", row[0]);
    /// }
    /// @endcode
    class CsvReader
    {
    public:
        static constexpr sizetype DefaultMaxRecordSize = 16u * 1024u * 1024u;

        CsvReader() = default;

        explicit CsvReader(StringView csvText, const CsvOptions& options = {})
            : m_options(options)
        {
            initFromView(csvText);
        }

        explicit CsvReader(const String& csvText, const CsvOptions& options = {})
            : CsvReader(csvText.view(), options)
        {
        }

        explicit CsvReader(const char* csvText, const CsvOptions& options = {})
            : CsvReader(csvText ? StringView(csvText) : StringView{}, options)
        {
        }

        explicit CsvReader(ByteArrayView data, const CsvOptions& options = {})
            : CsvReader(StringView(data.data(), data.size()), options)
        {
        }

        explicit CsvReader(const ByteArray& data, const CsvOptions& options = {})
            : CsvReader(data.view(), options)
        {
        }

        explicit CsvReader(File& file, const CsvOptions& options = {})
            : m_file(&file), m_options(options)
        {
            initFromFile();
        }

        CsvReader(const CsvReader&) = delete;
        CsvReader& operator=(const CsvReader&) = delete;
        CsvReader(CsvReader&&) noexcept = default;
        CsvReader& operator=(CsvReader&&) noexcept = default;

        ~CsvReader()
        {
            close();
        }

        static CsvReader fromFile(StringView filePath, const CsvOptions& options = {})
        {
            CsvReader reader;
            reader.openFile(filePath, options);
            return reader;
        }

        bool openFile(StringView filePath, const CsvOptions& options = {})
        {
            close();
            m_options = options;
            m_source = StringView{};
            m_srcPos = 0;
            m_buffer.clear();
            m_bufPos = 0;
            m_headers.clear();
            m_headerMap.reset();
            m_error = CsvParseError{};
            m_line = 1;
            m_col = 1;
            m_eof = false;

            m_ownedFile = std::make_unique<File>(filePath);
            if (!m_ownedFile->open(File::ReadOnly))
            {
                m_error = CsvParseError{"Cannot open CSV file: " + m_ownedFile->errorString(), 0, 0};
                m_file = nullptr;
                m_eof = true;
                return false;
            }
            m_file = m_ownedFile.get();
            initFromFile();
            return !hasError();
        }

        void close() noexcept
        {
            if (m_ownedFile && m_ownedFile->isOpen())
                m_ownedFile->close();
        }

        bool isOpen() const noexcept
        {
            if (m_file)
                return m_file->isOpen();
            return !m_source.isEmpty() && !hasError();
        }

        explicit operator bool() const noexcept
        {
            return !hasError() && (m_file ? m_file->isOpen() : true);
        }

        void setMaxRecordSize(sizetype maxBytes) noexcept { m_maxRecordSize = maxBytes; }
        sizetype maxRecordSize() const noexcept { return m_maxRecordSize; }
        bool hasError() const noexcept { return m_error.hasError(); }
        const CsvParseError& error() const noexcept { return m_error; }
        const String& errorString() const noexcept { return m_error.message; }
        bool hasHeader() const noexcept { return m_options.hasHeader && !m_headers.isEmpty(); }
        const StringList& headers() const noexcept { return m_headers; }
        char delimiter() const noexcept { return m_delimiter; }

        bool atEnd() const
        {
            if (m_error.hasError() || m_eof)
                return true;
            if (m_file)
                return m_bufPos >= m_buffer.size() && m_file->atEnd();
            return m_srcPos >= m_source.size();
        }

        bool readNext(CsvRow& row)
        {
            row = CsvRow{};
            if (m_error.hasError() || m_eof)
                return false;
            StringList record;
            if (!parseNextRecord(record))
                return false;
            row = CsvRow(std::move(record), m_headerMap);
            return true;
        }

        CsvRow readNext()
        {
            CsvRow row;
            readNext(row);
            return row;
        }

        List<CsvRow> readAll()
        {
            List<CsvRow> rows;
            CsvRow row;
            while (readNext(row))
                rows.push_back(std::move(row));
            return rows;
        }

        bool readAsMap(Map<String, String>& outMap)
        {
            outMap.clear();
            CsvRow row;
            if (!readNext(row))
                return false;

            const StringList& vals = row.values();
            if (!m_headers.isEmpty())
            {
                const sizetype count = (m_headers.size() < vals.size()) ? m_headers.size() : vals.size();
                for (sizetype i = 0; i < count; ++i)
                    outMap.insert(m_headers[i], vals[i]);
                for (sizetype i = count; i < m_headers.size(); ++i)
                    outMap.insert(m_headers[i], String{});
            }
            else
            {
                for (sizetype i = 0; i < vals.size(); ++i)
                    outMap.insert(String::number(static_cast<long long>(i)), vals[i]);
            }
            return true;
        }

        Map<String, String> readAsMap()
        {
            Map<String, String> result;
            readAsMap(result);
            return result;
        }

        struct EndSentinel
        {
        };

        class Iterator
        {
        public:
            using value_type = CsvRow;
            using difference_type = int64;

            Iterator() = default;

            explicit Iterator(CsvReader* readerPtr) : m_reader(readerPtr)
            {
                advance();
            }

            const CsvRow& operator*() const noexcept
            {
                return m_current;
            }

            const CsvRow* operator->() const noexcept
            {
                return &m_current;
            }

            Iterator& operator++()
            {
                advance();
                return *this;
            }

            void operator++(int)
            {
                ++(*this);
            }

            bool operator==(EndSentinel) const noexcept
            {
                return m_done;
            }

            bool operator!=(EndSentinel) const noexcept
            {
                return !m_done;
            }

        private:
            void advance()
            {
                if (!m_reader || !m_reader->readNext(m_current))
                    m_done = true;
                else
                    m_done = false;
            }

            CsvReader* m_reader = nullptr;
            CsvRow m_current;
            bool m_done = true;
        };

        Iterator begin()
        {
            return Iterator(this);
        }

        EndSentinel end() const noexcept
        {
            return {};
        }

        template <typename Pred>
        class QueryPipe;

        template <typename Pred>
            requires std::predicate<Pred, const CsvRow&>
        auto where(Pred pred) &;

        template <typename Pred>
            requires std::predicate<Pred, const CsvRow&>
        auto where(Pred pred) &&;

        auto skip(sizetype countToSkip) &;
        auto skip(sizetype countToSkip) &&;

        auto limit(sizetype maxCount) &;
        auto limit(sizetype maxCount) &&;

        template <typename... Projs>
            requires(sizeof...(Projs) >= 1)
        auto select(Projs... projs) &;

        template <typename... Projs>
            requires(sizeof...(Projs) >= 1)
        auto select(Projs... projs) &&;

        sizetype count()
        {
            sizetype total = 0;
            CsvRow row;
            while (readNext(row))
                ++total;
            return total;
        }

        bool any()
        {
            CsvRow row;
            return readNext(row);
        }

        template <typename CheckPred>
            requires std::predicate<CheckPred, const CsvRow&>
        bool any(CheckPred checkPred)
        {
            CsvRow row;
            while (readNext(row))
                if (checkPred(row))
                    return true;
            return false;
        }

        template <typename CheckPred>
            requires std::predicate<CheckPred, const CsvRow&>
        bool all(CheckPred checkPred)
        {
            CsvRow row;
            while (readNext(row))
                if (!checkPred(row))
                    return false;
            return true;
        }

        List<CsvRow> toList()
        {
            return readAll();
        }

    private:
        void initFromView(StringView csvText)
        {
            if (csvText.startsWith("\xEF\xBB\xBF"))
                csvText = csvText.sliced(3);

            m_source = csvText;
            m_srcPos = 0;
            if (m_source.isEmpty())
            {
                m_eof = true;
                return;
            }

            m_delimiter = m_options.autoDetectDelimiter ? CsvDocument::detectDelimiter(m_source) : m_options.delimiter;
            consumeHeaderIfNeeded();
        }

        void initFromFile()
        {
            if (!m_file || !m_file->isOpen())
            {
                m_error = CsvParseError{"CSV input file is not open", 0, 0};
                m_eof = true;
                return;
            }

            fillBuffer();
            if (m_buffer.startsWith("\xEF\xBB\xBF"))
                m_bufPos = 3;

            if (m_bufPos >= m_buffer.size() && m_file->atEnd())
            {
                m_eof = true;
                return;
            }

            m_delimiter = m_options.autoDetectDelimiter
                              ? CsvDocument::detectDelimiter(m_buffer.view().sliced(m_bufPos))
                              : m_options.delimiter;
            consumeHeaderIfNeeded();
        }

        void consumeHeaderIfNeeded()
        {
            if (!m_options.hasHeader || m_eof || m_error.hasError())
                return;

            StringList headerRecord;
            if (parseNextRecord(headerRecord))
            {
                m_headers = std::move(headerRecord);
                auto map = std::make_shared<CsvRow::HeaderIndexMap>();
                for (sizetype i = 0; i < m_headers.size(); ++i)
                    (*map)[m_headers[i]] = i;
                m_headerMap = std::move(map);
            }
        }

        void fillBuffer()
        {
            if (!m_file)
                return;
            m_buffer = m_file->read(8192);
            m_bufPos = 0;
        }

        int peekChar()
        {
            if (m_file)
            {
                if (m_bufPos >= m_buffer.size())
                {
                    if (m_file->atEnd())
                        return -1;
                    fillBuffer();
                    if (m_bufPos >= m_buffer.size())
                        return -1;
                }
                return static_cast<unsigned char>(m_buffer.view()[m_bufPos]);
            }
            if (m_srcPos >= m_source.size())
                return -1;
            return static_cast<unsigned char>(m_source[m_srcPos]);
        }

        int getChar()
        {
            const int ch = peekChar();
            if (ch < 0)
                return -1;
            if (m_file)
                ++m_bufPos;
            else
                ++m_srcPos;
            return ch;
        }

        bool parseNextRecord(StringList& outRecord)
        {
            outRecord.clear();
            if (m_error.hasError() || m_eof)
                return false;

            const char delim = m_delimiter;
            const char quote = m_options.quoteChar;
            const char comment = m_options.commentChar;

            String currentField;
            bool inQuotes = false;
            bool fieldWasQuoted = false;
            bool atLineStart = true;
            bool hasAnyContent = false;
            sizetype recordBytes = 0;
            sizetype quoteStartLine = m_line;
            sizetype quoteStartCol = m_col;

            auto finishField = [&]()
            {
                String val(std::move(currentField));
                currentField.clear();
                if (m_options.trimWhitespace && !fieldWasQuoted)
                    val = val.trimmed();
                outRecord.append(std::move(val));
                fieldWasQuoted = false;
            };

            while (true)
            {
                const int ic = getChar();
                if (ic < 0)
                {
                    m_eof = true;
                    if (inQuotes)
                    {
                        m_error = CsvParseError{"Unterminated quoted field in CSV", quoteStartLine, quoteStartCol};
                        outRecord.clear();
                        return false;
                    }
                    if (!hasAnyContent && outRecord.isEmpty() && currentField.isEmpty())
                        return false;

                    finishField();
                    const bool isBlankRow = (outRecord.size() == 1 && outRecord[0].isEmpty() && !hasAnyContent);
                    if (m_options.skipEmptyLines && isBlankRow)
                    {
                        outRecord.clear();
                        return false;
                    }
                    return true;
                }

                const char c = static_cast<char>(ic);
                ++recordBytes;
                if (m_maxRecordSize > 0 && recordBytes > m_maxRecordSize)
                {
                    m_error = CsvParseError{"CSV record exceeds maximum allowed size", m_line, m_col};
                    outRecord.clear();
                    return false;
                }

                if (!inQuotes && atLineStart && comment != '\0' && c == comment)
                {
                    while (true)
                    {
                        const int skip = getChar();
                        if (skip < 0 || skip == '\n')
                            break;
                    }
                    ++m_line;
                    m_col = 1;
                    atLineStart = true;
                    recordBytes = 0;
                    continue;
                }

                if (inQuotes)
                {
                    if (quote != '\0' && c == quote)
                    {
                        if (peekChar() == static_cast<unsigned char>(quote))
                        {
                            getChar();
                            currentField.append(quote);
                            m_col += 2;
                        }
                        else
                        {
                            inQuotes = false;
                            ++m_col;
                        }
                    }
                    else
                    {
                        currentField.append(c);
                        if (c == '\n')
                        {
                            ++m_line;
                            m_col = 1;
                        }
                        else
                        {
                            ++m_col;
                        }
                    }
                    continue;
                }

                if (quote != '\0' && c == quote && currentField.isEmpty())
                {
                    inQuotes = true;
                    fieldWasQuoted = true;
                    hasAnyContent = true;
                    atLineStart = false;
                    quoteStartLine = m_line;
                    quoteStartCol = m_col;
                    ++m_col;
                }
                else if (c == delim)
                {
                    finishField();
                    hasAnyContent = true;
                    atLineStart = false;
                    ++m_col;
                }
                else if (c == '\r' || c == '\n')
                {
                    if (c == '\r' && peekChar() == '\n')
                        getChar();

                    finishField();
                    ++m_line;
                    m_col = 1;
                    atLineStart = true;

                    const bool isBlankRow = (outRecord.size() == 1 && outRecord[0].isEmpty() && !hasAnyContent);
                    if (m_options.skipEmptyLines && isBlankRow)
                    {
                        outRecord.clear();
                        hasAnyContent = false;
                        recordBytes = 0;
                        continue;
                    }
                    return true;
                }
                else
                {
                    currentField.append(c);
                    hasAnyContent = true;
                    atLineStart = false;
                    ++m_col;
                }
            }
        }

        std::unique_ptr<File> m_ownedFile;
        File* m_file = nullptr;
        StringView m_source;
        sizetype m_srcPos = 0;
        String m_buffer;
        sizetype m_bufPos = 0;
        CsvOptions m_options;
        char m_delimiter = ',';
        StringList m_headers;
        std::shared_ptr<const CsvRow::HeaderIndexMap> m_headerMap;
        CsvParseError m_error;
        sizetype m_line = 1;
        sizetype m_col = 1;
        bool m_eof = false;
        sizetype m_maxRecordSize = DefaultMaxRecordSize;
    };

    template <typename Pred>
    class CsvReader::QueryPipe
    {
    public:
        struct EndSentinel {};

        class Iterator
        {
        public:
            using value_type = CsvRow;
            using difference_type = int64;

            Iterator() = default;
            Iterator(CsvReader* readerPtr, const Pred* predPtr, sizetype maxItems, sizetype skipItems)
                : m_reader(readerPtr), m_pred(predPtr), m_toSkip(skipItems), m_remaining(maxItems)
            {
                satisfy();
            }

            const CsvRow& operator*() const noexcept { return m_current; }
            const CsvRow* operator->() const noexcept { return &m_current; }
            Iterator& operator++() { if (m_remaining > 0) --m_remaining; ++m_rowIndex; satisfy(); return *this; }
            void operator++(int) { ++(*this); }
            bool operator==(EndSentinel) const noexcept { return m_done; }
            bool operator!=(EndSentinel) const noexcept { return !m_done; }

        private:
            void satisfy()
            {
                if (!m_reader || m_remaining == 0) { m_done = true; return; }
                Detail::QueryIndexScope idxScope(m_rowIndex);
                while (m_reader->readNext(m_current))
                {
                    Detail::currentQueryIndexSlot() = m_rowIndex;
                    if ((*m_pred)(m_current))
                    {
                        if (m_toSkip > 0) { --m_toSkip; ++m_rowIndex; continue; }
                        m_done = false;
                        return;
                    }
                    ++m_rowIndex;
                }
                m_done = true;
            }

            CsvReader* m_reader = nullptr;
            const Pred* m_pred = nullptr;
            CsvRow m_current;
            sizetype m_rowIndex = 0;
            sizetype m_toSkip = 0;
            sizetype m_remaining = static_cast<sizetype>(-1);
            bool m_done = true;
        };

        QueryPipe(CsvReader* borrowed, Pred p, sizetype maxItems = static_cast<sizetype>(-1), sizetype skipItems = 0)
            : m_reader(borrowed), m_pred(std::move(p)), m_limitCount(maxItems), m_skipCount(skipItems) {}

        QueryPipe(std::unique_ptr<CsvReader> owned, Pred p, sizetype maxItems = static_cast<sizetype>(-1), sizetype skipItems = 0)
            : m_ownedReader(std::move(owned)), m_reader(m_ownedReader.get()), m_pred(std::move(p)),
              m_limitCount(maxItems), m_skipCount(skipItems) {}

        Iterator begin() { return Iterator(m_reader, &m_pred, m_limitCount, m_skipCount); }
        EndSentinel end() const noexcept { return {}; }

        template <typename NextPred>
            requires std::predicate<NextPred, const CsvRow&>
        auto where(NextPred nextPred) &&
        {
            auto combined = [prev = std::move(m_pred), next = std::move(nextPred)](const CsvRow& row) -> bool
            {
                return prev(row) && next(row);
            };
            return m_ownedReader
                ? QueryPipe<decltype(combined)>(std::move(m_ownedReader), std::move(combined), m_limitCount, m_skipCount)
                : QueryPipe<decltype(combined)>(m_reader, std::move(combined), m_limitCount, m_skipCount);
        }

        auto skip(sizetype countToSkip) &&
        {
            return m_ownedReader
                ? QueryPipe<Pred>(std::move(m_ownedReader), std::move(m_pred), m_limitCount, m_skipCount + countToSkip)
                : QueryPipe<Pred>(m_reader, std::move(m_pred), m_limitCount, m_skipCount + countToSkip);
        }

        auto limit(sizetype maxCount) &&
        {
            const sizetype nextLimit = maxCount < m_limitCount ? maxCount : m_limitCount;
            return m_ownedReader
                ? QueryPipe<Pred>(std::move(m_ownedReader), std::move(m_pred), nextLimit, m_skipCount)
                : QueryPipe<Pred>(m_reader, std::move(m_pred), nextLimit, m_skipCount);
        }

        template <typename... Projs>
            requires(sizeof...(Projs) >= 1)
        auto select(Projs... projs) &&
        {
            return Detail::makeProjectedViewPipe(std::move(*this), std::move(projs)...);
        }

        sizetype count()
        {
            sizetype total = 0;
            for ([[maybe_unused]] const auto& row : *this) ++total;
            return total;
        }

        bool any() { return begin() != end(); }

        template <typename CheckPred>
            requires std::predicate<CheckPred, const CsvRow&>
        bool any(CheckPred checkPred)
        {
            for (const auto& row : *this) if (checkPred(row)) return true;
            return false;
        }

        template <typename CheckPred>
            requires std::predicate<CheckPred, const CsvRow&>
        bool all(CheckPred checkPred)
        {
            for (const auto& row : *this) if (!checkPred(row)) return false;
            return true;
        }

        List<CsvRow> toList()
        {
            List<CsvRow> out;
            for (const auto& row : *this) out.append(row);
            return out;
        }

    private:
        std::unique_ptr<CsvReader> m_ownedReader;
        CsvReader* m_reader = nullptr;
        Pred m_pred;
        sizetype m_limitCount = static_cast<sizetype>(-1);
        sizetype m_skipCount = 0;
    };

    namespace CsvDetail
    {
        struct AllCsvRowsPassPred
        {
            constexpr bool operator()(const CsvRow&) const noexcept { return true; }
        };
    } // namespace CsvDetail

    template <typename Pred>
        requires std::predicate<Pred, const CsvRow&>
    inline auto CsvReader::where(Pred pred) &
    {
        return QueryPipe<Pred>(this, std::move(pred));
    }

    template <typename Pred>
        requires std::predicate<Pred, const CsvRow&>
    inline auto CsvReader::where(Pred pred) &&
    {
        return QueryPipe<Pred>(std::make_unique<CsvReader>(std::move(*this)), std::move(pred));
    }

    inline auto CsvReader::skip(sizetype countToSkip) &
    {
        return QueryPipe<CsvDetail::AllCsvRowsPassPred>(this, CsvDetail::AllCsvRowsPassPred{}, static_cast<sizetype>(-1), countToSkip);
    }

    inline auto CsvReader::skip(sizetype countToSkip) &&
    {
        return QueryPipe<CsvDetail::AllCsvRowsPassPred>(
            std::make_unique<CsvReader>(std::move(*this)), CsvDetail::AllCsvRowsPassPred{}, static_cast<sizetype>(-1), countToSkip
        );
    }

    inline auto CsvReader::limit(sizetype maxCount) &
    {
        return QueryPipe<CsvDetail::AllCsvRowsPassPred>(this, CsvDetail::AllCsvRowsPassPred{}, maxCount);
    }

    inline auto CsvReader::limit(sizetype maxCount) &&
    {
        return QueryPipe<CsvDetail::AllCsvRowsPassPred>(
            std::make_unique<CsvReader>(std::move(*this)), CsvDetail::AllCsvRowsPassPred{}, maxCount
        );
    }

    template <typename... Projs>
        requires(sizeof...(Projs) >= 1)
    inline auto CsvReader::select(Projs... projs) &
    {
        return Detail::makeProjectedViewPipe(
            QueryPipe<CsvDetail::AllCsvRowsPassPred>(this, CsvDetail::AllCsvRowsPassPred{}), std::move(projs)...
        );
    }

    template <typename... Projs>
        requires(sizeof...(Projs) >= 1)
    inline auto CsvReader::select(Projs... projs) &&
    {
        return Detail::makeProjectedViewPipe(
            QueryPipe<CsvDetail::AllCsvRowsPassPred>(std::make_unique<CsvReader>(std::move(*this)), CsvDetail::AllCsvRowsPassPred{}),
            std::move(projs)...
        );
    }

    /// @brief Streaming RAII RFC 4180 CSV writer appending rows directly to a file path, File, String, or ByteArray.
    ///
    /// @code
    /// CsvWriter writer("out.csv");
    /// if (writer)
    /// {
    ///     writer.writeHeader("id", "sensor", "value");
    ///     writer.writeRow(1, "temp_1", 21.4);
    /// }
    /// @endcode
    class CsvWriter
    {
    public:
        CsvWriter() = default;

        explicit CsvWriter(StringView filePath, const CsvOptions& options = {}, bool includeUtf8Bom = false)
            : m_ownedFile(std::make_unique<File>(filePath)),
              m_file(m_ownedFile.get()),
              m_options(options),
              m_includeUtf8Bom(includeUtf8Bom)
        {
            if (!m_ownedFile->open(File::WriteOnly))
            {
                m_error = "Cannot open CSV file for writing: " + m_ownedFile->errorString();
                m_file = nullptr;
            }
        }

        explicit CsvWriter(const String& filePath, const CsvOptions& options = {}, bool includeUtf8Bom = false)
            : CsvWriter(filePath.view(), options, includeUtf8Bom)
        {
        }

        explicit CsvWriter(const char* filePath, const CsvOptions& options = {}, bool includeUtf8Bom = false)
            : CsvWriter(StringView(filePath), options, includeUtf8Bom)
        {
        }

        explicit CsvWriter(File& file, const CsvOptions& options = {}, bool includeUtf8Bom = false)
            : m_file(&file), m_options(options), m_includeUtf8Bom(includeUtf8Bom)
        {
        }

        explicit CsvWriter(String& output, const CsvOptions& options = {}, bool includeUtf8Bom = false)
            : m_string(&output), m_options(options), m_includeUtf8Bom(includeUtf8Bom)
        {
        }

        explicit CsvWriter(ByteArray& output, const CsvOptions& options = {}, bool includeUtf8Bom = false)
            : m_bytes(&output), m_options(options), m_includeUtf8Bom(includeUtf8Bom)
        {
        }

        CsvWriter(const CsvWriter&) = delete;
        CsvWriter& operator=(const CsvWriter&) = delete;
        CsvWriter(CsvWriter&&) noexcept = default;
        CsvWriter& operator=(CsvWriter&&) noexcept = default;

        ~CsvWriter()
        {
            close();
        }

        bool open(File::OpenMode mode = File::WriteOnly)
        {
            if (isOpen())
                return true;
            if (!m_ownedFile)
            {
                m_error = "No file path configured for CsvWriter::open()";
                return false;
            }
            m_error.clear();
            m_bomWritten = false;
            m_headerWritten = false;
            if (!m_ownedFile->open(mode))
            {
                m_error = "Cannot open CSV file for writing: " + m_ownedFile->errorString();
                m_file = nullptr;
                return false;
            }
            m_file = m_ownedFile.get();
            return true;
        }

        bool open(StringView filePath, File::OpenMode mode = File::WriteOnly)
        {
            close();
            m_string = nullptr;
            m_bytes = nullptr;
            m_ownedFile = std::make_unique<File>(filePath);
            return open(mode);
        }

        void close()
        {
            if (m_ownedFile && m_ownedFile->isOpen())
            {
                m_ownedFile->flush();
                m_ownedFile->close();
            }
        }

        bool isOpen() const noexcept
        {
            if (m_file)
                return m_file->isOpen();
            return (m_string != nullptr || m_bytes != nullptr) && !hasError();
        }

        explicit operator bool() const noexcept { return isOpen() && !hasError(); }

        const CsvOptions& options() const noexcept { return m_options; }
        void setOptions(const CsvOptions& options) { m_options = options; }

        const StringList& headers() const noexcept { return m_headers; }
        void setHeaders(const StringList& headers) { m_headers = headers; }

        bool hasError() const noexcept { return !m_error.isEmpty(); }
        const String& errorString() const noexcept { return m_error; }

        bool writeHeader(const StringList& headers)
        {
            if (m_headerWritten)
            {
                m_error = "CSV header has already been written";
                return false;
            }
            m_headers = headers;
            m_headerWritten = true;
            if (!ensureHeaderAndBom())
                return false;
            return writeRawRow(m_headers);
        }

        template <typename... Cols>
            requires(sizeof...(Cols) >= 2)
        bool writeHeader(Cols&&... cols)
        {
            StringList list;
            list.reserve(sizeof...(Cols));
            (list.append(toCellString(std::forward<Cols>(cols))), ...);
            return writeHeader(list);
        }

        bool writeRow(const StringList& fields)
        {
            if (!ensureHeaderAndBom())
                return false;
            return writeRawRow(fields);
        }

        bool writeRow(const CsvRow& row)
        {
            return writeRow(row.values());
        }

        template <typename... Cols>
            requires(sizeof...(Cols) >= 2)
        bool writeRow(Cols&&... cols)
        {
            StringList list;
            list.reserve(sizeof...(Cols));
            (list.append(toCellString(std::forward<Cols>(cols))), ...);
            return writeRow(list);
        }

        bool writeMap(const Map<String, String>& rowMap)
        {
            if (m_headers.isEmpty())
            {
                StringList derivedHeaders;
                derivedHeaders.reserve(rowMap.size());
                for (const auto& [k, _] : rowMap)
                    derivedHeaders.append(k);
                m_headers = std::move(derivedHeaders);
            }

            if (!ensureHeaderAndBom())
                return false;

            StringList cells;
            cells.reserve(m_headers.size());
            for (const auto& colName : m_headers)
                cells.append(rowMap.value(colName));
            return writeRawRow(cells);
        }

        bool flush()
        {
            if (m_file)
                return m_file->flush();
            return !hasError();
        }

    private:
        bool writeRaw(StringView data)
        {
            if (data.isEmpty())
                return true;

            if (m_file)
            {
                if (!m_file->isOpen() || !m_file->write(data))
                {
                    m_error = m_file->isOpen() ? "Failed to write CSV data to file" : "CSV output file is not open";
                    return false;
                }
                return true;
            }
            if (m_string)
            {
                m_string->append(data);
                return true;
            }
            if (m_bytes)
            {
                m_bytes->append(data.data(), data.size());
                return true;
            }

            m_error = "No output target configured for CsvWriter";
            return false;
        }

        bool ensureHeaderAndBom()
        {
            if (!m_bomWritten)
            {
                m_bomWritten = true;
                if (m_includeUtf8Bom && !writeRaw("\xEF\xBB\xBF"))
                    return false;
            }

            if (!m_headerWritten)
            {
                m_headerWritten = true;
                if (m_options.hasHeader && !m_headers.isEmpty())
                    return writeRawRow(m_headers);
            }
            return true;
        }

        bool writeRawRow(const StringList& fields)
        {
            const String& eol = m_options.lineEnding.isEmpty() ? String("\n") : m_options.lineEnding;
            String line = CsvDetail::formatRow(fields, m_options.delimiter, m_options.quoteChar);
            line += eol;
            return writeRaw(line.view());
        }

        template <typename T>
        static String toCellString(T&& val)
        {
            using U = std::decay_t<T>;
            if constexpr (std::is_same_v<U, String>)
                return std::forward<T>(val);
            else if constexpr (std::is_convertible_v<T, StringView>)
                return String(StringView(std::forward<T>(val)));
            else if constexpr (std::is_same_v<U, bool>)
                return val ? String("true") : String("false");
            else if constexpr (std::is_integral_v<U>)
                return String::number(static_cast<int64>(val));
            else if constexpr (std::is_floating_point_v<U>)
                return String::number(static_cast<double>(val));
            else
                return String(std::forward<T>(val));
        }

        std::unique_ptr<File> m_ownedFile;
        File* m_file = nullptr;
        String* m_string = nullptr;
        ByteArray* m_bytes = nullptr;
        CsvOptions m_options;
        bool m_includeUtf8Bom = false;
        bool m_bomWritten = false;
        bool m_headerWritten = false;
        StringList m_headers;
        String m_error;
    };
} // namespace Kite
