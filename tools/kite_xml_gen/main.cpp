// SPDX-License-Identifier: Apache-2.0
#include <Kite/Core.h>
#include <Kite/Xml.h>

using namespace Kite;

namespace
{
    String sanitizeIdentifier(StringView raw, bool upperFirst)
    {
        const auto colonCut = raw.splitOnce(':');
        if (colonCut && !colonCut.second.isEmpty())
            raw = colonCut.second;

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
            out = upperFirst ? "Node" : "value";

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

    String pluralizeCamel(String camel)
    {
        if (camel.endsWith('s') || camel.endsWith('x') || camel.endsWith("ch") || camel.endsWith("sh"))
            return camel + "List";
        if (camel.endsWith('y') && camel.size() > 1)
            return camel.left(camel.size() - 1) + "ies";
        return camel + "s";
    }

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

    enum class ScalarType
    {
        Bool,
        Int64,
        Double,
        String
    };

    ScalarType inferScalarFromText(StringView raw)
    {
        const StringView sv = raw.trimmed();
        if (sv.isEmpty())
            return ScalarType::String;
        if (sv == "true" || sv == "false")
            return ScalarType::Bool;

        bool intOk = false;
        (void)sv.toLongLong(&intOk, 10);
        if (intOk)
            return ScalarType::Int64;

        bool dblOk = false;
        (void)sv.toDouble(&dblOk);
        if (dblOk)
            return ScalarType::Double;

        return ScalarType::String;
    }

    ScalarType mergeScalarTypes(ScalarType a, ScalarType b)
    {
        if (a == b)
            return a;
        if ((a == ScalarType::Int64 && b == ScalarType::Double) || (a == ScalarType::Double && b == ScalarType::Int64))
            return ScalarType::Double;
        return ScalarType::String;
    }

    String cppScalarTypeName(ScalarType t)
    {
        switch (t)
        {
            case ScalarType::Bool: return "bool";
            case ScalarType::Int64: return "Kite::int64";
            case ScalarType::Double: return "double";
            default: return "Kite::String";
        }
    }

    String cppScalarInit(ScalarType t)
    {
        switch (t)
        {
            case ScalarType::Bool: return " = false";
            case ScalarType::Int64: return " = 0";
            case ScalarType::Double: return " = 0.0";
            default: return "";
        }
    }

    String parseScalarFromStringExpr(ScalarType t, StringView strExpr)
    {
        const String e = strExpr.toString();
        switch (t)
        {
            case ScalarType::Bool:
                return "(" + e + ".trimmed().compare(\"true\", Kite::CaseInsensitive) == 0 || " + e + ".trimmed() == \"1\")";
            case ScalarType::Int64:
                return e + ".trimmed().toLongLong()";
            case ScalarType::Double:
                return e + ".trimmed().toDouble()";
            default:
                return e;
        }
    }

    String formatScalarToStringExpr(ScalarType t, StringView valExpr)
    {
        const String v = valExpr.toString();
        switch (t)
        {
            case ScalarType::Bool:
                return "(" + v + " ? Kite::String(\"true\") : Kite::String(\"false\"))";
            case ScalarType::Int64:
            case ScalarType::Double:
                return "Kite::String::number(" + v + ")";
            default:
                return v;
        }
    }
    struct XmlFieldDef
    {
        enum class Kind
        {
            Attribute,
            TextContent,
            ChildScalar,
            ChildStruct,
            RepeatedScalar,
            RepeatedStruct
        };

        Kind kind = Kind::ChildScalar;
        String xmlName;
        String cppName;
        ScalarType scalarType = ScalarType::String;
        String structTypeName;
    };

    struct XmlStructDef
    {
        String name;
        String defaultTagName;
        List<XmlFieldDef> fields;
    };

    struct XmlGeneratorState
    {
        List<XmlStructDef> structs;
        Map<String, int> usedStructNames;

        String allocateStructName(StringView desired)
        {
            String base = toPascalCase(desired);
            if (!usedStructNames.contains(base))
            {
                usedStructNames[base] = 1;
                return base;
            }
            int idx = usedStructNames[base] + 1;
            usedStructNames[base] = idx;
            return base + String::number(idx);
        }

        static bool isLeafScalarElement(const XmlElement& el)
        {
            return el.attributes().isEmpty() && el.children().isEmpty();
        }

        int buildStructForTag(StringView tagName, StringView structHint, const List<const XmlElement*>& samples)
        {
            const String structName = allocateStructName(structHint);
            const int structIdx = static_cast<int>(structs.size());
            structs.append(XmlStructDef{structName, String(tagName), {}});

            Map<String, int> usedFieldNames;
            auto reserveFieldName = [&](StringView baseRaw) -> String {
                String base = toCamelCase(baseRaw);
                if (!usedFieldNames.contains(base))
                {
                    usedFieldNames[base] = 1;
                    return base;
                }
                int idx = usedFieldNames[base] + 1;
                usedFieldNames[base] = idx;
                return base + String::number(idx);
            };

            StringList attrNames;
            Map<String, ScalarType> attrTypes;
            Map<String, bool> attrSeen;
            for (const XmlElement* el : samples)
            {
                for (const auto& kv : el->attributes())
                {
                    const String& aName = kv.first;
                    const ScalarType inferred = inferScalarFromText(kv.second);
                    if (!attrSeen.contains(aName))
                    {
                        attrSeen[aName] = true;
                        attrNames.append(aName);
                        attrTypes[aName] = inferred;
                    }
                    else
                    {
                        attrTypes[aName] = mergeScalarTypes(attrTypes[aName], inferred);
                    }
                }
            }

            for (const auto& aName : attrNames)
            {
                XmlFieldDef f;
                f.kind = XmlFieldDef::Kind::Attribute;
                f.xmlName = aName;
                f.cppName = reserveFieldName(aName);
                f.scalarType = attrTypes[aName];
                structs[structIdx].fields.append(std::move(f));
            }

            bool hasNonEmptyText = false;
            ScalarType textType = ScalarType::String;
            bool firstText = true;
            for (const XmlElement* el : samples)
            {
                const StringView trimmed = el->text().view().trimmed();
                if (!trimmed.isEmpty())
                {
                    hasNonEmptyText = true;
                    const ScalarType t = inferScalarFromText(trimmed);
                    textType = firstText ? t : mergeScalarTypes(textType, t);
                    firstText = false;
                }
            }

            if (hasNonEmptyText)
            {
                XmlFieldDef f;
                f.kind = XmlFieldDef::Kind::TextContent;
                f.xmlName = "#text";
                f.cppName = reserveFieldName("text");
                f.scalarType = textType;
                structs[structIdx].fields.append(std::move(f));
            }

            StringList childTags;
            Map<String, List<const XmlElement*>> childSamples;
            Map<String, bool> childRepeated;

            for (const XmlElement* el : samples)
            {
                Map<String, int> perParentCount;
                for (const auto& ch : el->children())
                {
                    const String& cTag = ch.tagName();
                    if (!childSamples.contains(cTag))
                        childTags.append(cTag);
                    childSamples[cTag].append(&ch);
                    perParentCount[cTag] = perParentCount[cTag] + 1;
                }
                for (const auto& kv : perParentCount)
                {
                    if (kv.second > 1)
                        childRepeated[kv.first] = true;
                }
            }

            for (const auto& cTag : childTags)
            {
                const auto& cList = childSamples[cTag];
                const bool repeated = childRepeated[cTag];

                bool allLeaf = true;
                ScalarType leafType = ScalarType::String;
                bool firstLeaf = true;
                for (const XmlElement* ch : cList)
                {
                    if (!isLeafScalarElement(*ch))
                    {
                        allLeaf = false;
                        break;
                    }
                    const ScalarType t = inferScalarFromText(ch->text());
                    leafType = firstLeaf ? t : mergeScalarTypes(leafType, t);
                    firstLeaf = false;
                }

                XmlFieldDef f;
                f.xmlName = cTag;
                const String baseCamel = toCamelCase(cTag);
                f.cppName = reserveFieldName(repeated ? pluralizeCamel(baseCamel) : baseCamel);

                if (allLeaf)
                {
                    f.kind = repeated ? XmlFieldDef::Kind::RepeatedScalar : XmlFieldDef::Kind::ChildScalar;
                    f.scalarType = leafType;
                }
                else
                {
                    f.kind = repeated ? XmlFieldDef::Kind::RepeatedStruct : XmlFieldDef::Kind::ChildStruct;
                    const int subIdx = buildStructForTag(cTag, toPascalCase(cTag), cList);
                    f.structTypeName = structs[subIdx].name;
                }

                structs[structIdx].fields.append(std::move(f));
            }

            return structIdx;
        }
    };
    String cppXmlFieldType(const XmlFieldDef& f)
    {
        switch (f.kind)
        {
            case XmlFieldDef::Kind::Attribute:
            case XmlFieldDef::Kind::TextContent:
            case XmlFieldDef::Kind::ChildScalar:
                return cppScalarTypeName(f.scalarType);
            case XmlFieldDef::Kind::ChildStruct:
                return f.structTypeName;
            case XmlFieldDef::Kind::RepeatedScalar:
                return "Kite::List<" + cppScalarTypeName(f.scalarType) + ">";
            case XmlFieldDef::Kind::RepeatedStruct:
                return "Kite::List<" + f.structTypeName + ">";
        }
        return "Kite::String";
    }

    String cppXmlFieldInit(const XmlFieldDef& f)
    {
        switch (f.kind)
        {
            case XmlFieldDef::Kind::Attribute:
            case XmlFieldDef::Kind::TextContent:
            case XmlFieldDef::Kind::ChildScalar:
                return cppScalarInit(f.scalarType);
            default:
                return "";
        }
    }
} // namespace

int main(int argc, char** argv)
{
    CoreApplication app(argc, argv);
    app.setApplicationName("kite_xml_gen");
    app.setApplicationVersion("0.1.0");

    CommandLineParser parser;
    parser.setApplicationDescription("Typed C++20 XML model generator for Kite");
    parser.addHelpOption();
    parser.addOption({"in", "Input XML example file", "file", ""});
    parser.addOption({"out", "Output C++ header file (.h)", "file", "XmlSchema.h"});
    parser.addOption({"namespace", "Target C++ namespace", "ns", "XmlModels"});
    parser.addOption({"root", "Optional override for root C++ struct name", "name", ""});
    parser.addPositionalArgument("input", "Input XML file (optional if --in is given)", "[input.xml]");
    parser.process(app);

    String inputPath = parser.value("in");
    if (inputPath.isEmpty() && !parser.positionalArguments().isEmpty())
        inputPath = parser.positionalArguments().first();

    const String outPath = parser.value("out");
    const String nsName = parser.value("namespace");
    const String rootOverride = parser.value("root");

    if (inputPath.isEmpty())
    {
        eprintln("Error: input XML file is required (--in <file.xml> or positional argument).");
        return 1;
    }

    XmlParseError parseErr{};
    const XmlDocument doc = XmlDocument::fromFile(inputPath, &parseErr);
    if (parseErr.hasError || doc.isNull())
    {
        eprintln("Error: cannot parse XML file {} at offset {}: {}", inputPath, parseErr.offset, parseErr.message);
        return 1;
    }

    const XmlElement& rootEl = doc.root();
    const String rootStructHint = rootOverride.isEmpty() ? toPascalCase(rootEl.tagName()) : rootOverride;

    XmlGeneratorState gen;
    const int rootIdx = gen.buildStructForTag(rootEl.tagName(), rootStructHint, {&rootEl});

    String out;
    out.append("// SPDX-License-Identifier: Apache-2.0\n");
    out.append("// Auto-generated by kite_xml_gen from ");
    out.append(FileInfo(inputPath).fileName());
    out.append(" -- DO NOT EDIT MANUALLY.\n");
    out.append("#pragma once\n\n");
    out.append("#include <Kite/File.h>\n");
    out.append("#include <Kite/Xml.h>\n\n");

    const StringList nsParts = nsName.split("::", SkipEmptyParts);
    for (const auto& part : nsParts)
        out.append("namespace " + part + "\n{\n");
    for (sizetype idx = gen.structs.size(); idx > 0; --idx)
    {
        const XmlStructDef& st = gen.structs[idx - 1];
        const String tagEsc = escapeCppString(st.defaultTagName);

        out.append("    struct " + st.name + "\n    {\n");
        for (const auto& f : st.fields)
        {
            out.append("        " + cppXmlFieldType(f) + " " + f.cppName + cppXmlFieldInit(f) + ";\n");
        }
        if (!st.fields.isEmpty())
            out.append("\n");

        out.append("        static " + st.name + " fromXml(const Kite::XmlElement& el)\n");
        out.append("        {\n");
        out.append("            " + st.name + " out{};\n");
        out.append("            if (el.isNull())\n");
        out.append("                return out;\n");
        for (const auto& f : st.fields)
        {
            const String xNameEsc = escapeCppString(f.xmlName);
            switch (f.kind)
            {
                case XmlFieldDef::Kind::Attribute:
                {
                    out.append("            if (el.hasAttribute(\"" + xNameEsc + "\"))\n");
                    out.append("                out." + f.cppName + " = " +
                               parseScalarFromStringExpr(f.scalarType, "el.attribute(\"" + xNameEsc + "\")") + ";\n");
                    break;
                }
                case XmlFieldDef::Kind::TextContent:
                {
                    out.append("            if (!el.text().view().trimmed().isEmpty())\n");
                    out.append("                out." + f.cppName + " = " +
                               parseScalarFromStringExpr(f.scalarType, "el.text()") + ";\n");
                    break;
                }
                case XmlFieldDef::Kind::ChildScalar:
                {
                    out.append("            if (const auto* ch = el.firstChild(\"" + xNameEsc + "\"))\n");
                    out.append("                out." + f.cppName + " = " +
                               parseScalarFromStringExpr(f.scalarType, "ch->text()") + ";\n");
                    break;
                }
                case XmlFieldDef::Kind::ChildStruct:
                {
                    out.append("            if (const auto* ch = el.firstChild(\"" + xNameEsc + "\"))\n");
                    out.append("                out." + f.cppName + " = " + f.structTypeName + "::fromXml(*ch);\n");
                    break;
                }
                case XmlFieldDef::Kind::RepeatedScalar:
                {
                    out.append("            for (const auto* ch : el.childElements(\"" + xNameEsc + "\"))\n");
                    out.append("                out." + f.cppName + ".append(" +
                               parseScalarFromStringExpr(f.scalarType, "ch->text()") + ");\n");
                    break;
                }
                case XmlFieldDef::Kind::RepeatedStruct:
                {
                    out.append("            for (const auto* ch : el.childElements(\"" + xNameEsc + "\"))\n");
                    out.append("                out." + f.cppName + ".append(" + f.structTypeName + "::fromXml(*ch));\n");
                    break;
                }
            }
        }
        out.append("            return out;\n");
        out.append("        }\n\n");

        out.append("        static " + st.name + " fromXml(Kite::StringView xml, Kite::XmlParseError* error = nullptr)\n");
        out.append("        {\n");
        out.append("            const auto doc = Kite::XmlDocument::fromXml(xml, error);\n");
        out.append("            return fromXml(doc.root());\n");
        out.append("        }\n\n");

        out.append("        static " + st.name + " fromFile(const Kite::String& path, Kite::XmlParseError* error = nullptr)\n");
        out.append("        {\n");
        out.append("            const auto doc = Kite::XmlDocument::fromFile(path, error);\n");
        out.append("            return fromXml(doc.root());\n");
        out.append("        }\n\n");

        out.append("        Kite::XmlElement toXmlElement(Kite::StringView tagName = \"" + tagEsc + "\") const\n");
        out.append("        {\n");
        out.append("            Kite::XmlElement el{Kite::String(tagName)};\n");
        for (const auto& f : st.fields)
        {
            const String xNameEsc = escapeCppString(f.xmlName);
            switch (f.kind)
            {
                case XmlFieldDef::Kind::Attribute:
                    out.append("            el.setAttribute(\"" + xNameEsc + "\", " +
                               formatScalarToStringExpr(f.scalarType, f.cppName) + ");\n");
                    break;
                case XmlFieldDef::Kind::TextContent:
                    out.append("            el.setText(" +
                               formatScalarToStringExpr(f.scalarType, f.cppName) + ");\n");
                    break;
                case XmlFieldDef::Kind::ChildScalar:
                    out.append("            el.addChild(\"" + xNameEsc + "\", " +
                               formatScalarToStringExpr(f.scalarType, f.cppName) + ");\n");
                    break;
                case XmlFieldDef::Kind::ChildStruct:
                    out.append("            el.addChild(" + f.cppName + ".toXmlElement(\"" + xNameEsc + "\"));\n");
                    break;
                case XmlFieldDef::Kind::RepeatedScalar:
                    out.append("            for (const auto& item : " + f.cppName + ")\n");
                    out.append("                el.addChild(\"" + xNameEsc + "\", " +
                               formatScalarToStringExpr(f.scalarType, "item") + ");\n");
                    break;
                case XmlFieldDef::Kind::RepeatedStruct:
                    out.append("            for (const auto& item : " + f.cppName + ")\n");
                    out.append("                el.addChild(item.toXmlElement(\"" + xNameEsc + "\"));\n");
                    break;
            }
        }
        out.append("            return el;\n");
        out.append("        }\n\n");

        out.append("        Kite::String toXml(Kite::XmlDocument::XmlFormat format = Kite::XmlDocument::Indented, bool includeDeclaration = true) const\n");
        out.append("        {\n");
        out.append("            return Kite::XmlDocument(toXmlElement()).toXml(format, includeDeclaration);\n");
        out.append("        }\n\n");

        out.append("        bool toFile(const Kite::String& path, Kite::XmlDocument::XmlFormat format = Kite::XmlDocument::Indented, bool includeDeclaration = true) const\n");
        out.append("        {\n");
        out.append("            return Kite::File::writeText(path, toXml(format, includeDeclaration));\n");
        out.append("        }\n\n");

        out.append("        bool operator==(const " + st.name + "&) const = default;\n");
        out.append("    };\n\n");
    }

    if (!rootOverride.isEmpty() && gen.structs[rootIdx].name != toPascalCase(rootOverride))
    {
        out.append("    using " + toPascalCase(rootOverride) + " = " + gen.structs[rootIdx].name + ";\n\n");
    }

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

    println("Generated {} ({} structs) -> {}", outPath, gen.structs.size(), nsName);
    return 0;
}
