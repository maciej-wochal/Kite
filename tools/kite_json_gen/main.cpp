// SPDX-License-Identifier: Apache-2.0
#include <Kite/Core.h>
#include <Kite/Json.h>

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
            out = upperFirst ? "Item" : "value";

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

    String toPascalCase(StringView raw)
    {
        return sanitizeIdentifier(raw, true);
    }

    String toCamelCase(StringView raw)
    {
        return sanitizeIdentifier(raw, false);
    }

    String singularizePascal(String pascalName)
    {
        if (pascalName.endsWith("ies") && pascalName.size() > 3)
            return pascalName.left(pascalName.size() - 3) + "y";
        if (pascalName.endsWith("ses") && pascalName.size() > 3)
            return pascalName.left(pascalName.size() - 2);
        if (pascalName.endsWith("s") && !pascalName.endsWith("ss") && pascalName.size() > 1)
            return pascalName.left(pascalName.size() - 1);
        return pascalName + "Item";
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

    enum class FieldKind
    {
        Bool,
        Int64,
        Double,
        String,
        Object,
        Array,
        VariantAny
    };

    struct FieldDef
    {
        String jsonKey;
        String cppName;
        FieldKind kind = FieldKind::VariantAny;
        String structTypeName;
        FieldKind elemKind = FieldKind::VariantAny;
        String elemStructTypeName;
        int elemArrayDepth = 0;
    };

    struct StructDef
    {
        String name;
        List<FieldDef> fields;
    };

    struct GeneratorState
    {
        List<StructDef> structs;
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

        static FieldKind mergeScalarKinds(FieldKind a, FieldKind b)
        {
            if (a == b)
                return a;
            if ((a == FieldKind::Int64 && b == FieldKind::Double) || (a == FieldKind::Double && b == FieldKind::Int64))
                return FieldKind::Double;
            if (a == FieldKind::VariantAny)
                return b;
            if (b == FieldKind::VariantAny)
                return a;
            return FieldKind::VariantAny;
        }

        static FieldKind classifyPrimitive(const JsonValue& val)
        {
            if (val.isBool())
                return FieldKind::Bool;
            if (val.isDouble())
            {
                const double d = val.toDouble();
                const int64 asInt = val.toLongLong();
                if (static_cast<double>(asInt) == d)
                    return FieldKind::Int64;
                return FieldKind::Double;
            }
            if (val.isString())
                return FieldKind::String;
            return FieldKind::VariantAny;
        }

        int buildObjectStruct(StringView hintName, const List<JsonObject>& samples)
        {
            const String structName = allocateStructName(hintName);
            const int structIdx = static_cast<int>(structs.size());
            structs.append(StructDef{structName, {}});

            StringList orderedKeys;
            Map<String, List<JsonValue>> keySamples;

            for (const auto& obj : samples)
            {
                for (const auto& k : obj.keys())
                {
                    if (!keySamples.contains(k))
                        orderedKeys.append(k);
                    keySamples[k].append(obj[k]);
                }
            }

            Map<String, int> usedFieldNames;
            for (const auto& key : orderedKeys)
            {
                FieldDef field;
                field.jsonKey = key;
                String baseField = toCamelCase(key);
                if (!usedFieldNames.contains(baseField))
                {
                    usedFieldNames[baseField] = 1;
                    field.cppName = baseField;
                }
                else
                {
                    int n = usedFieldNames[baseField] + 1;
                    usedFieldNames[baseField] = n;
                    field.cppName = baseField + String::number(n);
                }

                const auto& vals = keySamples[key];
                inferFieldFromSamples(toPascalCase(key), vals, field);
                structs[structIdx].fields.append(std::move(field));
            }

            return structIdx;
        }
        void inferFieldFromSamples(StringView childHint, const List<JsonValue>& vals, FieldDef& outField)
        {
            bool hasObject = false;
            bool hasArray = false;
            bool hasPrimitive = false;
            FieldKind mergedPrim = FieldKind::VariantAny;
            List<JsonObject> objSamples;
            List<JsonArray> arrSamples;

            for (const auto& v : vals)
            {
                if (v.isNull() || v.isUndefined())
                    continue;
                if (v.isObject())
                {
                    hasObject = true;
                    objSamples.append(v.toObject());
                }
                else if (v.isArray())
                {
                    hasArray = true;
                    arrSamples.append(v.toArray());
                }
                else
                {
                    hasPrimitive = true;
                    mergedPrim = mergeScalarKinds(mergedPrim, classifyPrimitive(v));
                }
            }

            if (hasObject && !hasArray && !hasPrimitive)
            {
                outField.kind = FieldKind::Object;
                const int subIdx = buildObjectStruct(childHint, objSamples);
                outField.structTypeName = structs[subIdx].name;
                return;
            }

            if (hasArray && !hasObject && !hasPrimitive)
            {
                outField.kind = FieldKind::Array;
                inferArrayElement(singularizePascal(String(childHint)), arrSamples, outField);
                return;
            }

            if (hasPrimitive && !hasObject && !hasArray)
            {
                outField.kind = mergedPrim;
                return;
            }

            outField.kind = FieldKind::VariantAny;
        }

        void inferArrayElement(StringView elemHint, const List<JsonArray>& arrays, FieldDef& outField)
        {
            List<JsonValue> elements;
            for (const auto& arr : arrays)
            {
                for (std::size_t i = 0; i < arr.size(); ++i)
                    elements.append(arr[i]);
            }

            if (elements.isEmpty())
            {
                outField.elemKind = FieldKind::VariantAny;
                return;
            }

            bool hasObject = false;
            bool hasArray = false;
            bool hasPrimitive = false;
            FieldKind mergedPrim = FieldKind::VariantAny;
            List<JsonObject> objSamples;
            List<JsonArray> nestedArrays;

            for (const auto& el : elements)
            {
                if (el.isNull() || el.isUndefined())
                    continue;
                if (el.isObject())
                {
                    hasObject = true;
                    objSamples.append(el.toObject());
                }
                else if (el.isArray())
                {
                    hasArray = true;
                    nestedArrays.append(el.toArray());
                }
                else
                {
                    hasPrimitive = true;
                    mergedPrim = mergeScalarKinds(mergedPrim, classifyPrimitive(el));
                }
            }

            if (hasObject && !hasArray && !hasPrimitive)
            {
                outField.elemKind = FieldKind::Object;
                const int subIdx = buildObjectStruct(elemHint, objSamples);
                outField.elemStructTypeName = structs[subIdx].name;
                return;
            }

            if (hasPrimitive && !hasObject && !hasArray)
            {
                outField.elemKind = mergedPrim;
                return;
            }

            if (hasArray && !hasObject && !hasPrimitive)
            {
                FieldDef inner;
                inferArrayElement(elemHint, nestedArrays, inner);
                outField.elemKind = inner.elemKind;
                outField.elemStructTypeName = inner.elemStructTypeName;
                outField.elemArrayDepth = inner.elemArrayDepth + 1;
                return;
            }

            outField.elemKind = FieldKind::VariantAny;
        }

        static bool isJsonSchemaDocument(const JsonObject& root)
        {
            if (root.contains("$schema"))
                return true;
            if (root["type"].toString() == "object" && root["properties"].isObject())
                return true;
            return false;
        }

        int buildFromJsonSchema(StringView hintName, const JsonObject& schemaObj)
        {
            const String structName = allocateStructName(hintName);
            const int structIdx = static_cast<int>(structs.size());
            structs.append(StructDef{structName, {}});

            const JsonObject props = schemaObj["properties"].toObject();
            Map<String, int> usedFieldNames;
            for (const auto& key : props.keys())
            {
                const JsonObject propSchema = props[key].toObject();
                FieldDef field;
                field.jsonKey = key;
                String baseField = toCamelCase(key);
                if (!usedFieldNames.contains(baseField))
                {
                    usedFieldNames[baseField] = 1;
                    field.cppName = baseField;
                }
                else
                {
                    int n = usedFieldNames[baseField] + 1;
                    usedFieldNames[baseField] = n;
                    field.cppName = baseField + String::number(n);
                }

                const String typeStr = propSchema["type"].toString();
                if (typeStr == "boolean")
                    field.kind = FieldKind::Bool;
                else if (typeStr == "integer")
                    field.kind = FieldKind::Int64;
                else if (typeStr == "number")
                    field.kind = FieldKind::Double;
                else if (typeStr == "string")
                    field.kind = FieldKind::String;
                else if (typeStr == "object")
                {
                    field.kind = FieldKind::Object;
                    const int subIdx = buildFromJsonSchema(toPascalCase(key), propSchema);
                    field.structTypeName = structs[subIdx].name;
                }
                else if (typeStr == "array")
                {
                    field.kind = FieldKind::Array;
                    const JsonObject itemsObj = propSchema["items"].toObject();
                    const String itemType = itemsObj["type"].toString();
                    if (itemType == "boolean")
                        field.elemKind = FieldKind::Bool;
                    else if (itemType == "integer")
                        field.elemKind = FieldKind::Int64;
                    else if (itemType == "number")
                        field.elemKind = FieldKind::Double;
                    else if (itemType == "string")
                        field.elemKind = FieldKind::String;
                    else if (itemType == "object")
                    {
                        field.elemKind = FieldKind::Object;
                        const int subIdx = buildFromJsonSchema(singularizePascal(toPascalCase(key)), itemsObj);
                        field.elemStructTypeName = structs[subIdx].name;
                    }
                    else
                    {
                        field.elemKind = FieldKind::VariantAny;
                    }
                }
                else
                {
                    field.kind = FieldKind::VariantAny;
                }

                structs[structIdx].fields.append(std::move(field));
            }
            return structIdx;
        }
    };

    String cppScalarType(FieldKind kind)
    {
        switch (kind)
        {
            case FieldKind::Bool: return "bool";
            case FieldKind::Int64: return "Kite::int64";
            case FieldKind::Double: return "double";
            case FieldKind::String: return "Kite::String";
            default: return "Kite::JsonValue";
        }
    }

    String cppFieldType(const FieldDef& f)
    {
        if (f.kind == FieldKind::Object)
            return f.structTypeName;
        if (f.kind == FieldKind::Array)
        {
            String elemType = (f.elemKind == FieldKind::Object) ? f.elemStructTypeName : cppScalarType(f.elemKind);
            for (int d = 0; d < f.elemArrayDepth; ++d)
                elemType = "Kite::List<" + elemType + ">";
            return "Kite::List<" + elemType + ">";
        }
        return cppScalarType(f.kind);
    }

    String cppFieldInitializer(const FieldDef& f)
    {
        switch (f.kind)
        {
            case FieldKind::Bool: return " = false";
            case FieldKind::Int64: return " = 0";
            case FieldKind::Double: return " = 0.0";
            default: return "";
        }
    }

    String parseExprForKind(FieldKind kind, StringView structType, StringView valueExpr)
    {
        const String v = valueExpr.toString();
        switch (kind)
        {
            case FieldKind::Bool: return v + ".toBool()";
            case FieldKind::Int64: return v + ".toLongLong()";
            case FieldKind::Double: return v + ".toDouble()";
            case FieldKind::String: return v + ".toString()";
            case FieldKind::Object: return structType.toString() + "::fromJsonValue(" + v + ")";
            default: return v;
        }
    }

    String serializeExprForKind(FieldKind kind, StringView expr)
    {
        const String e = expr.toString();
        if (kind == FieldKind::Object)
            return e + ".toJson()";
        return "Kite::JsonValue(" + e + ")";
    }

    void emitArrayDeserializer(String& out, StringView indent, const FieldDef& f, StringView targetVar, StringView arrExpr, int depth)
    {
        const String pad = indent.toString();
        const String arrName = "arr_" + String::number(depth);
        const String idxName = "i_" + String::number(depth);
        out.append(pad + "{\n");
        out.append(pad + "    const Kite::JsonArray " + arrName + " = (" + arrExpr.toString() + ").toArray();\n");
        out.append(pad + "    " + targetVar.toString() + ".clear();\n");
        out.append(pad + "    " + targetVar.toString() + ".reserve(" + arrName + ".size());\n");
        out.append(pad + "    for (std::size_t " + idxName + " = 0; " + idxName + " < " + arrName + ".size(); ++" + idxName + ")\n");
        out.append(pad + "    {\n");
        if (depth < f.elemArrayDepth)
        {
            String innerType = (f.elemKind == FieldKind::Object) ? f.elemStructTypeName : cppScalarType(f.elemKind);
            for (int d = depth + 1; d < f.elemArrayDepth; ++d)
                innerType = "Kite::List<" + innerType + ">";
            const String subVar = "sub_" + String::number(depth + 1);
            out.append(pad + "        " + innerType + " " + subVar + ";\n");
            emitArrayDeserializer(out, pad + "        ", f, subVar, arrName + "[" + idxName + "]", depth + 1);
            out.append(pad + "        " + targetVar.toString() + ".append(std::move(" + subVar + "));\n");
        }
        else
        {
            const String parsed = parseExprForKind(f.elemKind, f.elemStructTypeName, arrName + "[" + idxName + "]");
            out.append(pad + "        " + targetVar.toString() + ".append(" + parsed + ");\n");
        }
        out.append(pad + "    }\n");
        out.append(pad + "}\n");
    }

    void emitArraySerializer(String& out, StringView indent, const FieldDef& f, StringView srcExpr, StringView outArrVar, int depth)
    {
        const String pad = indent.toString();
        const String itemVar = "el_" + String::number(depth);
        out.append(pad + "Kite::JsonArray " + outArrVar.toString() + ";\n");
        out.append(pad + "for (const auto& " + itemVar + " : " + srcExpr.toString() + ")\n");
        out.append(pad + "{\n");
        if (depth < f.elemArrayDepth)
        {
            const String subArr = "subArr_" + String::number(depth + 1);
            emitArraySerializer(out, pad + "    ", f, itemVar, subArr, depth + 1);
            out.append(pad + "    " + outArrVar.toString() + ".append(Kite::JsonValue(std::move(" + subArr + ")));\n");
        }
        else
        {
            out.append(pad + "    " + outArrVar.toString() + ".append(" + serializeExprForKind(f.elemKind, itemVar) + ");\n");
        }
        out.append(pad + "}\n");
    }
} // namespace

int main(int argc, char** argv)
{
    CoreApplication app(argc, argv);
    app.setApplicationName("kite_json_gen");
    app.setApplicationVersion("0.1.0");

    CommandLineParser parser;
    parser.setApplicationDescription("Typed C++20 JSON model generator for Kite");
    parser.addHelpOption();
    parser.addOption({"in", "Input JSON example or JSON Schema file", "file", ""});
    parser.addOption({"out", "Output C++ header file (.h)", "file", "JsonSchema.h"});
    parser.addOption({"namespace", "Target C++ namespace", "ns", "JsonModels"});
    parser.addOption({"root", "Root C++ struct name", "name", "Root"});
    parser.addOption({"mode", "Input mode: auto, example, schema", "mode", "auto"});
    parser.addPositionalArgument("input", "Input JSON file (optional if --in is given)", "[input.json]");
    parser.process(app);

    String inputPath = parser.value("in");
    if (inputPath.isEmpty() && !parser.positionalArguments().isEmpty())
        inputPath = parser.positionalArguments().first();

    const String outPath = parser.value("out");
    const String nsName = parser.value("namespace");
    const String rootName = parser.value("root");
    const String mode = parser.value("mode").toLower();

    if (inputPath.isEmpty())
    {
        eprintln("Error: input JSON file is required (--in <file.json> or positional argument).");
        return 1;
    }

    bool readOk = false;
    const String jsonText = File::readText(inputPath, &readOk);
    if (!readOk)
    {
        eprintln("Error: cannot read input file: {}", inputPath);
        return 1;
    }

    JsonParseError parseErr{};
    const JsonDocument doc = JsonDocument::fromJson(jsonText, &parseErr);
    if (!doc.isValid())
    {
        eprintln("Error: invalid JSON in {} at offset {}: {}", inputPath, parseErr.offset, parseErr.errorString());
        return 1;
    }

    GeneratorState gen;
    int rootStructIdx = -1;

    if (doc.isObject())
    {
        const JsonObject rootObj = doc.object();
        const bool useSchema = (mode == "schema") || (mode == "auto" && GeneratorState::isJsonSchemaDocument(rootObj));
        if (useSchema)
        {
            const String titleHint = rootObj["title"].isString() ? rootObj["title"].toString() : rootName;
            rootStructIdx = gen.buildFromJsonSchema(titleHint, rootObj);
        }
        else
        {
            rootStructIdx = gen.buildObjectStruct(rootName, {rootObj});
        }
    }
    else if (doc.isArray())
    {
        const JsonArray arr = doc.array();
        List<JsonObject> samples;
        for (std::size_t i = 0; i < arr.size(); ++i)
        {
            if (arr[i].isObject())
                samples.append(arr[i].toObject());
        }
        if (samples.isEmpty())
        {
            eprintln("Error: root JSON array must contain at least one object to infer struct fields.");
            return 1;
        }
        rootStructIdx = gen.buildObjectStruct(rootName, samples);
    }
    else
    {
        eprintln("Error: root JSON value must be an object or an array of objects.");
        return 1;
    }

    String out;
    out.append("// SPDX-License-Identifier: Apache-2.0\n");
    out.append("// Auto-generated by kite_json_gen from ");
    out.append(FileInfo(inputPath).fileName());
    out.append(" -- DO NOT EDIT MANUALLY.\n");
    out.append("#pragma once\n\n");
    out.append("#include <Kite/File.h>\n");
    out.append("#include <Kite/Json.h>\n\n");

    const StringList nsParts = nsName.split("::", SkipEmptyParts);
    for (const auto& part : nsParts)
        out.append("namespace " + part + "\n{\n");

    for (sizetype idx = gen.structs.size(); idx > 0; --idx)
    {
        const StructDef& st = gen.structs[idx - 1];
        out.append("    struct " + st.name + "\n    {\n");
        for (const auto& f : st.fields)
        {
            out.append("        " + cppFieldType(f) + " " + f.cppName + cppFieldInitializer(f) + ";\n");
        }
        if (!st.fields.isEmpty())
            out.append("\n");

        out.append("        static " + st.name + " fromJsonValue(const Kite::JsonValue& val)\n");
        out.append("        {\n");
        out.append("            " + st.name + " out{};\n");
        out.append("            if (!val.isObject())\n");
        out.append("                return out;\n");
        if (!st.fields.isEmpty())
            out.append("            const Kite::JsonObject obj = val.toObject();\n");
        for (const auto& f : st.fields)
        {
            const String keyEsc = escapeCppString(f.jsonKey);
            out.append("            if (obj.contains(\"" + keyEsc + "\") && !obj[\"" + keyEsc + "\"].isNull())\n");
            out.append("            {\n");
            if (f.kind == FieldKind::Array)
            {
                emitArrayDeserializer(out, "                ", f, "out." + f.cppName, "obj[\"" + keyEsc + "\"]", 0);
            }
            else
            {
                const String expr = parseExprForKind(f.kind, f.structTypeName, "obj[\"" + keyEsc + "\"]");
                out.append("                out." + f.cppName + " = " + expr + ";\n");
            }
            out.append("            }\n");
        }
        out.append("            return out;\n");
        out.append("        }\n\n");

        out.append("        static " + st.name + " fromJson(Kite::StringView json, Kite::JsonParseError* error = nullptr)\n");
        out.append("        {\n");
        out.append("            const auto doc = Kite::JsonDocument::fromJson(json, error);\n");
        out.append("            return doc.isObject() ? fromJsonValue(Kite::JsonValue(doc.object())) : " + st.name + "{};\n");
        out.append("        }\n\n");

        out.append("        static " + st.name + " fromFile(const Kite::String& path, Kite::JsonParseError* error = nullptr)\n");
        out.append("        {\n");
        out.append("            const auto doc = Kite::JsonDocument::fromFile(path, error);\n");
        out.append("            return doc.isObject() ? fromJsonValue(Kite::JsonValue(doc.object())) : " + st.name + "{};\n");
        out.append("        }\n\n");

        out.append("        Kite::JsonValue toJson() const\n");
        out.append("        {\n");
        out.append("            Kite::JsonObject obj;\n");
        for (const auto& f : st.fields)
        {
            const String keyEsc = escapeCppString(f.jsonKey);
            if (f.kind == FieldKind::Array)
            {
                out.append("            {\n");
                emitArraySerializer(out, "                ", f, f.cppName, "arr_0", 0);
                out.append("                obj.insert(\"" + keyEsc + "\", Kite::JsonValue(std::move(arr_0)));\n");
                out.append("            }\n");
            }
            else
            {
                out.append("            obj.insert(\"" + keyEsc + "\", " + serializeExprForKind(f.kind, f.cppName) + ");\n");
            }
        }
        out.append("            return Kite::JsonValue(std::move(obj));\n");
        out.append("        }\n\n");

        out.append("        Kite::String toJsonString(Kite::JsonFormat format = Kite::JsonFormat::Compact) const\n");
        out.append("        {\n");
        out.append("            return toJson().toObject().toString(format);\n");
        out.append("        }\n\n");

        out.append("        bool toFile(const Kite::String& path, Kite::JsonFormat format = Kite::JsonFormat::Indented) const\n");
        out.append("        {\n");
        out.append("            return Kite::File::writeText(path, toJsonString(format));\n");
        out.append("        }\n\n");

        out.append("        bool operator==(const " + st.name + "&) const = default;\n");
        out.append("    };\n\n");
    }

    if (rootStructIdx >= 0 && gen.structs[rootStructIdx].name != toPascalCase(rootName))
    {
        out.append("    using " + toPascalCase(rootName) + " = " + gen.structs[rootStructIdx].name + ";\n\n");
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
