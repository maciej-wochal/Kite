// SPDX-License-Identifier: Apache-2.0
#include <Kite/Core.h>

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
            out = upperFirst ? "Section" : "setting";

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

    enum class ValKind
    {
        Bool,
        Int64,
        Double,
        String
    };

    ValKind inferValKind(const Variant& v)
    {
        const StringView tn(v.typeName());
        if (tn == "bool")
            return ValKind::Bool;
        if (tn == "int64" || tn == "uint64")
            return ValKind::Int64;
        if (tn == "double")
            return ValKind::Double;

        const String s = v.toString().trimmed();
        if (s.compare("true", CaseInsensitive) == 0 || s.compare("false", CaseInsensitive) == 0)
            return ValKind::Bool;
        bool intOk = false;
        (void)s.toLongLong(&intOk, 10);
        if (intOk)
            return ValKind::Int64;
        bool dblOk = false;
        (void)s.toDouble(&dblOk);
        if (dblOk)
            return ValKind::Double;
        return ValKind::String;
    }

    String cppTypeName(ValKind k)
    {
        switch (k)
        {
            case ValKind::Bool: return "bool";
            case ValKind::Int64: return "Kite::int64";
            case ValKind::Double: return "double";
            default: return "Kite::String";
        }
    }

    String cppDefaultLiteral(ValKind k, const Variant& v)
    {
        switch (k)
        {
            case ValKind::Bool:
            {
                const bool b = (StringView(v.typeName()) == "bool")
                                   ? v.toBool()
                                   : (v.toString().trimmed().compare("true", CaseInsensitive) == 0);
                return b ? "true" : "false";
            }
            case ValKind::Int64:
                return String::number(v.toLongLong());
            case ValKind::Double:
                return String::number(v.toDouble());
            default:
                return "\"" + escapeCppString(v.toString()) + "\"";
        }
    }

    struct LeafSetting
    {
        String fullKey;
        String cppName;
        ValKind kind = ValKind::String;
        String defaultLiteral;
    };

    struct SettingsNode
    {
        String structName;
        String fieldName;
        List<LeafSetting> leaves;
        List<int> childNodeIndices;
        Map<String, int> childBySegment;
    };
} // namespace
namespace
{
    void emitSettingsStruct(String& out, const List<SettingsNode>& nodes, int idx, bool isRoot, StringView rootAlias)
    {
        const SettingsNode& node = nodes[idx];
        for (int childIdx : node.childNodeIndices)
            emitSettingsStruct(out, nodes, childIdx, false, {});

        out.append("    struct " + node.structName + "\n    {\n");
        for (const auto& leaf : node.leaves)
        {
            out.append("        " + cppTypeName(leaf.kind) + " " + leaf.cppName + " = " + leaf.defaultLiteral + ";\n");
        }
        for (int childIdx : node.childNodeIndices)
        {
            const SettingsNode& ch = nodes[childIdx];
            out.append("        " + ch.structName + " " + ch.fieldName + "{};\n");
        }
        if (!node.leaves.isEmpty() || !node.childNodeIndices.isEmpty())
            out.append("\n");

        out.append("        void loadFrom(const Kite::Settings& cfg)\n");
        out.append("        {\n");
        for (const auto& leaf : node.leaves)
        {
            const String kEsc = escapeCppString(leaf.fullKey);
            switch (leaf.kind)
            {
                case ValKind::Bool:
                    out.append("            " + leaf.cppName + " = cfg.value(\"" + kEsc + "\", " + leaf.cppName + ").toBool();\n");
                    break;
                case ValKind::Int64:
                    out.append("            " + leaf.cppName + " = cfg.value(\"" + kEsc + "\", " + leaf.cppName + ").toLongLong();\n");
                    break;
                case ValKind::Double:
                    out.append("            " + leaf.cppName + " = cfg.value(\"" + kEsc + "\", " + leaf.cppName + ").toDouble();\n");
                    break;
                default:
                    out.append("            " + leaf.cppName + " = cfg.value(\"" + kEsc + "\", " + leaf.cppName + ").toString();\n");
                    break;
            }
        }
        for (int childIdx : node.childNodeIndices)
        {
            out.append("            " + nodes[childIdx].fieldName + ".loadFrom(cfg);\n");
        }
        out.append("        }\n\n");

        out.append("        void saveTo(Kite::Settings& cfg) const\n");
        out.append("        {\n");
        for (const auto& leaf : node.leaves)
        {
            const String kEsc = escapeCppString(leaf.fullKey);
            out.append("            cfg.setValue(\"" + kEsc + "\", " + leaf.cppName + ");\n");
        }
        for (int childIdx : node.childNodeIndices)
        {
            out.append("            " + nodes[childIdx].fieldName + ".saveTo(cfg);\n");
        }
        out.append("        }\n\n");

        if (isRoot)
        {
            out.append("        static " + node.structName + " fromFile(const Kite::String& path, Kite::Settings::Format fmt = Kite::Settings::AutoFormat)\n");
            out.append("        {\n");
            out.append("            Kite::Settings cfg(path, fmt);\n");
            out.append("            " + node.structName + " out{};\n");
            out.append("            out.loadFrom(cfg);\n");
            out.append("            return out;\n");
            out.append("        }\n\n");

            out.append("        bool toFile(const Kite::String& path, Kite::Settings::Format fmt = Kite::Settings::AutoFormat) const\n");
            out.append("        {\n");
            out.append("            Kite::Settings cfg(path, fmt);\n");
            out.append("            saveTo(cfg);\n");
            out.append("            cfg.sync();\n");
            out.append("            return cfg.status() == Kite::Settings::NoError;\n");
            out.append("        }\n\n");
        }

        out.append("        bool operator==(const " + node.structName + "&) const = default;\n");
        out.append("    };\n\n");

        if (isRoot && !rootAlias.isEmpty() && node.structName != rootAlias)
        {
            out.append("    using " + rootAlias.toString() + " = " + node.structName + ";\n\n");
        }
    }
} // namespace

int main(int argc, char** argv)
{
    CoreApplication app(argc, argv);
    app.setApplicationName("kite_settings_gen");
    app.setApplicationVersion("0.1.0");

    CommandLineParser parser;
    parser.setApplicationDescription("Typed C++20 INI/TOML/YAML settings generator for Kite");
    parser.addHelpOption();
    parser.addOption({"in", "Input INI, TOML, or YAML sample file", "file", ""});
    parser.addOption({"out", "Output C++ header file (.h)", "file", "AppSettingsSchema.h"});
    parser.addOption({"namespace", "Target C++ namespace", "ns", "ConfigModels"});
    parser.addOption({"root", "Root C++ struct name", "name", "AppSettings"});
    parser.addOption({"format", "Settings format: auto, ini, toml, yaml", "fmt", "auto"});
    parser.addPositionalArgument("input", "Input settings file (optional if --in is given)", "[input.ini|toml|yaml]");
    parser.process(app);

    String inputPath = parser.value("in");
    if (inputPath.isEmpty() && !parser.positionalArguments().isEmpty())
        inputPath = parser.positionalArguments().first();

    const String outPath = parser.value("out");
    const String nsName = parser.value("namespace");
    const String rootStructName = toPascalCase(parser.value("root"));
    const String fmtArg = parser.value("format").toLower();

    if (inputPath.isEmpty())
    {
        eprintln("Error: input settings file is required (--in <file> or positional argument).");
        return 1;
    }
    if (!File::exists(inputPath))
    {
        eprintln("Error: input file does not exist: {}", inputPath);
        return 1;
    }

    Settings::Format fmt = Settings::AutoFormat;
    if (fmtArg == "ini")
        fmt = Settings::IniFormat;
    else if (fmtArg == "toml")
        fmt = Settings::TomlFormat;
    else if (fmtArg == "yaml" || fmtArg == "yml")
        fmt = Settings::YamlFormat;

    Settings cfg(inputPath, fmt);
    if (cfg.status() != Settings::NoError)
    {
        eprintln("Error: failed to parse settings file: {}", inputPath);
        return 1;
    }

    List<SettingsNode> nodes;
    Map<String, int> usedStructNames;
    auto allocStructName = [&](StringView desired) -> String {
        String base = toPascalCase(desired);
        if (!usedStructNames.contains(base))
        {
            usedStructNames[base] = 1;
            return base;
        }
        int idx = usedStructNames[base] + 1;
        usedStructNames[base] = idx;
        return base + String::number(idx);
    };

    nodes.append(SettingsNode{allocStructName(rootStructName), {}, {}, {}, {}});
    List<Map<String, int>> usedFieldNamesPerNode;
    usedFieldNamesPerNode.append(Map<String, int>{});

    auto reserveField = [&](int nodeIdx, StringView raw) -> String {
        String base = toCamelCase(raw);
        auto& map = usedFieldNamesPerNode[nodeIdx];
        if (!map.contains(base))
        {
            map[base] = 1;
            return base;
        }
        int n = map[base] + 1;
        map[base] = n;
        return base + String::number(n);
    };

    for (const String& fullKey : cfg.allKeys())
    {
        const StringList parts = fullKey.split('/', SkipEmptyParts);
        if (parts.isEmpty())
            continue;

        int curIdx = 0;
        for (sizetype i = 0; i + 1 < parts.size(); ++i)
        {
            const String& seg = parts[i];
            if (!nodes[curIdx].childBySegment.contains(seg))
            {
                const int nextIdx = static_cast<int>(nodes.size());
                const String stName = allocStructName(seg);
                const String fldName = reserveField(curIdx, seg);
                nodes.append(SettingsNode{stName, fldName, {}, {}, {}});
                usedFieldNamesPerNode.append(Map<String, int>{});
                nodes[curIdx].childBySegment[seg] = nextIdx;
                nodes[curIdx].childNodeIndices.append(nextIdx);
            }
            curIdx = nodes[curIdx].childBySegment[seg];
        }

        const String& leafKeyName = parts.last();
        const Variant val = cfg.value(fullKey);
        const ValKind kind = inferValKind(val);
        LeafSetting leaf;
        leaf.fullKey = fullKey;
        leaf.cppName = reserveField(curIdx, leafKeyName);
        leaf.kind = kind;
        leaf.defaultLiteral = cppDefaultLiteral(kind, val);
        nodes[curIdx].leaves.append(std::move(leaf));
    }

    String out;
    out.append("// SPDX-License-Identifier: Apache-2.0\n");
    out.append("// Auto-generated by kite_settings_gen from ");
    out.append(FileInfo(inputPath).fileName());
    out.append(" -- DO NOT EDIT MANUALLY.\n");
    out.append("#pragma once\n\n");
    out.append("#include <Kite/Core.h>\n");
    out.append("#include <Kite/Settings.h>\n\n");

    const StringList nsParts = nsName.split("::", SkipEmptyParts);
    for (const auto& part : nsParts)
        out.append("namespace " + part + "\n{\n");

    emitSettingsStruct(out, nodes, 0, true, rootStructName);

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

    println("Generated {} ({} structs) -> {}", outPath, nodes.size(), nsName);
    return 0;
}
