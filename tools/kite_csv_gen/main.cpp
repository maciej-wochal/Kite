// SPDX-License-Identifier: Apache-2.0
#include <Kite/Core.h>
#include <Kite/Csv.h>

using namespace Kite;

namespace
{
    String sanitizeIdentifier(StringView raw, bool upperFirst)
    {
        String out;
        bool upperNext = upperFirst;
        for (sizetype i = 0; i < raw.size(); ++i)
        {
            const char c = raw[i];
            const bool isAlpha = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
            const bool isDigit = (c >= '0' && c <= '9');
            if (!isAlpha && !isDigit)
            {
                upperNext = true;
                continue;
            }
            if (out.isEmpty() && isDigit)
                out.append('_');
            if (upperNext && c >= 'a' && c <= 'z')
                out.append(static_cast<char>(c - 'a' + 'A'));
            else if (!upperNext && out.isEmpty() && c >= 'A' && c <= 'Z')
                out.append(static_cast<char>(c - 'A' + 'a'));
            else
                out.append(c);
            upperNext = false;
        }
        if (out.isEmpty())
            out = upperFirst ? "CsvRow" : "column";

        static const StringList keywords = {
            "alignas", "alignof", "and", "asm", "auto", "bool", "break", "case", "catch", "char",
            "class", "const", "constexpr", "continue", "default", "delete", "do", "double", "else",
            "enum", "explicit", "export", "extern", "false", "float", "for", "friend", "goto", "if",
            "inline", "int", "long", "mutable", "namespace", "new", "noexcept", "not", "nullptr",
            "operator", "or", "private", "protected", "public", "register", "return", "short",
            "signed", "sizeof", "static", "struct", "switch", "template", "this", "throw", "true",
            "try", "typedef", "typename", "union", "unsigned", "using", "virtual", "void", "volatile",
            "while"};
        if (keywords.contains(out))
            out.append('_');
        return out;
    }

    String toPascalCase(StringView raw) { return sanitizeIdentifier(raw, true); }
    String toCamelCase(StringView raw) { return sanitizeIdentifier(raw, false); }

    String escapeCppString(StringView s)
    {
        String out;
        out.reserve(s.size() + 4);
        for (char c : s)
        {
            switch (c)
            {
                case '\\': out.append("\\\\"); break;
                case '"': out.append("\\\""); break;
                case '\n': out.append("\\n"); break;
                case '\r': out.append("\\r"); break;
                case '\t': out.append("\\t"); break;
                default: out.append(c); break;
            }
        }
        return out;
    }

    enum class ColType
    {
        Unknown,
        Bool,
        Int64,
        Double,
        String
    };

    ColType classifyCell(StringView raw)
    {
        const StringView sv = raw.trimmed();
        if (sv.isEmpty())
            return ColType::Unknown;
        const String low = sv.toString().toLower();
        if (low == "true" || low == "false" || low == "yes" || low == "no" || low == "tak" || low == "nie")
            return ColType::Bool;

        bool intOk = false;
        (void)sv.toLongLong(&intOk, 10);
        if (intOk)
            return ColType::Int64;

        bool dblOk = false;
        (void)sv.toDouble(&dblOk);
        if (dblOk)
            return ColType::Double;

        return ColType::String;
    }

    ColType mergeColTypes(ColType a, ColType b)
    {
        if (a == ColType::Unknown)
            return b;
        if (b == ColType::Unknown || a == b)
            return a;
        if ((a == ColType::Int64 && b == ColType::Double) || (a == ColType::Double && b == ColType::Int64))
            return ColType::Double;
        return ColType::String;
    }

    String cppColType(ColType t)
    {
        switch (t)
        {
            case ColType::Bool: return "bool";
            case ColType::Int64: return "Kite::int64";
            case ColType::Double: return "double";
            default: return "Kite::String";
        }
    }

    String cppColInit(ColType t)
    {
        switch (t)
        {
            case ColType::Bool: return " = false";
            case ColType::Int64: return " = 0";
            case ColType::Double: return " = 0.0";
            default: return "";
        }
    }

    struct CsvColumnDef
    {
        sizetype index = 0;
        String headerName;
        String cppName;
        ColType type = ColType::String;
    };
} // namespace
int main(int argc, char** argv)
{
    CoreApplication app(argc, argv);
    app.setApplicationName("kite_csv_gen");
    app.setApplicationVersion("0.1.0");

    CommandLineParser parser;
    parser.setApplicationDescription("Typed C++20 CSV row and table generator for Kite");
    parser.addHelpOption();
    parser.addOption({"in", "Input CSV sample file", "file", ""});
    parser.addOption({"out", "Output C++ header file (.h)", "file", "CsvSchema.h"});
    parser.addOption({"namespace", "Target C++ namespace", "ns", "CsvModels"});
    parser.addOption({"row-name", "C++ struct name for a single CSV row", "name", "Row"});
    parser.addOption({"table-name", "C++ struct name for the CSV table container", "name", "Table"});
    parser.addOption({"delimiter", "Optional single-char CSV delimiter (auto-detected if empty)", "char", ""});
    parser.addPositionalArgument("input", "Input CSV file (optional if --in is given)", "[input.csv]");
    parser.process(app);

    String inputPath = parser.value("in");
    if (inputPath.isEmpty() && !parser.positionalArguments().isEmpty())
        inputPath = parser.positionalArguments().first();

    const String outPath = parser.value("out");
    const String nsName = parser.value("namespace");
    const String rowStructName = toPascalCase(parser.value("row-name"));
    const String tableStructName = toPascalCase(parser.value("table-name"));
    const String delimOpt = parser.value("delimiter");

    if (inputPath.isEmpty())
    {
        eprintln("Error: input CSV file is required (--in <file.csv> or positional argument).");
        return 1;
    }

    CsvOptions opts = CsvOptions::autoDetect(true);
    if (!delimOpt.isEmpty())
    {
        opts.autoDetectDelimiter = false;
        opts.delimiter = (delimOpt == "\\t" || delimOpt.compare("tab", CaseInsensitive) == 0) ? '\t' : delimOpt[0];
    }

    CsvParseError parseErr{};
    const CsvDocument doc = CsvDocument::fromFile(inputPath, opts, &parseErr);
    if (!doc.isValid())
    {
        eprintln("Error: invalid CSV in {} at line {}: {}", inputPath, parseErr.line, parseErr.message);
        return 1;
    }

    const StringList headers = doc.headers();
    if (headers.isEmpty())
    {
        eprintln("Error: CSV file {} must contain a header row.", inputPath);
        return 1;
    }

    List<CsvColumnDef> cols;
    Map<String, int> usedNames;
    for (sizetype c = 0; c < headers.size(); ++c)
    {
        CsvColumnDef def;
        def.index = c;
        def.headerName = headers[c];
        String base = toCamelCase(headers[c]);
        if (!usedNames.contains(base))
        {
            usedNames[base] = 1;
            def.cppName = base;
        }
        else
        {
            int n = usedNames[base] + 1;
            usedNames[base] = n;
            def.cppName = base + String::number(n);
        }

        ColType inferred = ColType::Unknown;
        for (sizetype r = 0; r < doc.rowCount(); ++r)
        {
            inferred = mergeColTypes(inferred, classifyCell(doc.row(r).at(c)));
        }
        def.type = (inferred == ColType::Unknown) ? ColType::String : inferred;
        cols.append(std::move(def));
    }

    String out;
    out.append("// SPDX-License-Identifier: Apache-2.0\n");
    out.append("// Auto-generated by kite_csv_gen from ");
    out.append(FileInfo(inputPath).fileName());
    out.append(" -- DO NOT EDIT MANUALLY.\n");
    out.append("#pragma once\n\n");
    out.append("#include <Kite/Csv.h>\n");
    out.append("#include <Kite/File.h>\n\n");

    const StringList nsParts = nsName.split("::", SkipEmptyParts);
    for (const auto& part : nsParts)
        out.append("namespace " + part + "\n{\n");

    // 1. Row struct
    out.append("    struct " + rowStructName + "\n    {\n");
    for (const auto& col : cols)
    {
        out.append("        " + cppColType(col.type) + " " + col.cppName + cppColInit(col.type) + ";\n");
    }
    out.append("\n        static " + rowStructName + " fromCsvRow(const Kite::CsvRow& row)\n");
    out.append("        {\n");
    out.append("            " + rowStructName + " out{};\n");
    for (const auto& col : cols)
    {
        const String idxStr = String::number(static_cast<int64>(col.index));
        switch (col.type)
        {
            case ColType::Bool:
                out.append("            out." + col.cppName + " = row.toBool(" + idxStr + ");\n");
                break;
            case ColType::Int64:
                out.append("            out." + col.cppName + " = row.toLongLong(" + idxStr + ");\n");
                break;
            case ColType::Double:
                out.append("            out." + col.cppName + " = row.toDouble(" + idxStr + ");\n");
                break;
            default:
                out.append("            out." + col.cppName + " = row.at(" + idxStr + ");\n");
                break;
        }
    }
    out.append("            return out;\n");
    out.append("        }\n\n");

    out.append("        Kite::StringList toStringList() const\n");
    out.append("        {\n");
    out.append("            Kite::StringList cells;\n");
    out.append("            cells.reserve(" + String::number(static_cast<int64>(cols.size())) + ");\n");
    for (const auto& col : cols)
    {
        switch (col.type)
        {
            case ColType::Bool:
                out.append("            cells.append(" + col.cppName + " ? Kite::String(\"true\") : Kite::String(\"false\"));\n");
                break;
            case ColType::Int64:
            case ColType::Double:
                out.append("            cells.append(Kite::String::number(" + col.cppName + "));\n");
                break;
            default:
                out.append("            cells.append(" + col.cppName + ");\n");
                break;
        }
    }
    out.append("            return cells;\n");
    out.append("        }\n\n");
    out.append("        bool operator==(const " + rowStructName + "&) const = default;\n");
    out.append("    };\n\n");

    // 2. Table struct
    out.append("    struct " + tableStructName + "\n    {\n");
    out.append("        Kite::List<" + rowStructName + "> rows;\n\n");
    out.append("        static Kite::StringList columnHeaders()\n");
    out.append("        {\n");
    out.append("            return {");
    for (sizetype i = 0; i < cols.size(); ++i)
    {
        if (i > 0)
            out.append(", ");
        out.append("\"" + escapeCppString(cols[i].headerName) + "\"");
    }
    out.append("};\n");
    out.append("        }\n\n");

    out.append("        static " + tableStructName + " fromDocument(const Kite::CsvDocument& doc)\n");
    out.append("        {\n");
    out.append("            " + tableStructName + " table;\n");
    out.append("            table.rows.reserve(doc.rowCount());\n");
    out.append("            for (std::size_t i = 0; i < doc.rowCount(); ++i)\n");
    out.append("                table.rows.append(" + rowStructName + "::fromCsvRow(doc.row(i)));\n");
    out.append("            return table;\n");
    out.append("        }\n\n");

    out.append("        static " + tableStructName + " fromCsv(Kite::StringView csvText, const Kite::CsvOptions& opts = Kite::CsvOptions::autoDetect(true), Kite::CsvParseError* error = nullptr)\n");
    out.append("        {\n");
    out.append("            return fromDocument(Kite::CsvDocument::fromCsv(csvText, opts, error));\n");
    out.append("        }\n\n");

    out.append("        static " + tableStructName + " fromFile(const Kite::String& path, const Kite::CsvOptions& opts = Kite::CsvOptions::autoDetect(true), Kite::CsvParseError* error = nullptr)\n");
    out.append("        {\n");
    out.append("            return fromDocument(Kite::CsvDocument::fromFile(path, opts, error));\n");
    out.append("        }\n\n");

    out.append("        Kite::CsvDocument toDocument() const\n");
    out.append("        {\n");
    out.append("            Kite::CsvDocument doc(columnHeaders());\n");
    out.append("            for (const auto& r : rows)\n");
    out.append("                doc.appendRow(r.toStringList());\n");
    out.append("            return doc;\n");
    out.append("        }\n\n");

    out.append("        Kite::String toCsv(const Kite::CsvOptions& opts = {}) const\n");
    out.append("        {\n");
    out.append("            return toDocument().toCsv(opts);\n");
    out.append("        }\n\n");

    out.append("        bool toFile(const Kite::String& path, const Kite::CsvOptions& opts = {}) const\n");
    out.append("        {\n");
    out.append("            return Kite::File::writeText(path, toCsv(opts));\n");
    out.append("        }\n\n");

    out.append("        bool operator==(const " + tableStructName + "&) const = default;\n");
    out.append("    };\n\n");

    for (sizetype i = nsParts.size(); i > 0; --i)
        out.append("} // namespace " + nsParts[i - 1] + "\n");

    const FileInfo outInfo(outPath);
    const String parentDir = outInfo.path();
    if (!parentDir.isEmpty() && parentDir != ".")
        Dir().mkpath(parentDir);

    if (!SaveFile::writeText(outPath, out))
    {
        eprintln("Error: failed to write generated header: {}", outPath);
        return 1;
    }

    println("Generated {} ({} columns) -> {}", outPath, cols.size(), nsName);
    return 0;
}
