#include <Kite/Debug.h>
#include <Kite/Dir.h>
#include <Kite/Json.h>

#include <limits>

using Kite::Array;
using Kite::ByteArray;
using Kite::ByteArrayView;
using Kite::Dir;
using Kite::File;
using Kite::int64;
using Kite::JsonArray;
using Kite::JsonDocument;
using Kite::JsonFormat;
using Kite::JsonObject;
using Kite::JsonParseError;
using Kite::JsonValue;
using Kite::List;
using Kite::Span;
using Kite::String;
using Kite::StringView;
using Kite::uint64;
using Kite::uint8;
using Kite::Variant;
using Kite::VariantList;
using Kite::VariantMap;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            cCritical() << "Test failed at line" << __LINE__ << ":" << #condition;                                     \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (false)

int main()
{
    // 1. Tworzenie obiektu i tablicy JSON + serializacja
    JsonObject camera;
    camera["name"] = "Kamera Brama";
    camera["port"] = 8080;
    camera["active"] = true;
    camera["fps"] = 25.5;
    camera["streams"] = JsonArray{"rtsp://192.168.1.10/main", "rtsp://192.168.1.10/sub"};

    JsonDocument doc(camera);
    const String jsonText = doc.toJson(JsonDocument::Compact);
    CHECK(jsonText.contains("\"name\":\"Kamera Brama\""));
    CHECK(jsonText.contains("\"port\":8080"));

    // 2. Parsowanie JSON z ucieczkami Unicode i odczyt przez operator[]
    JsonParseError err;
    const String raw = R"({"ok":true,"count":42,"label":"Zażółć \u0041","nested":{"items":[10,20,30]}})";
    JsonDocument parsed = JsonDocument::fromJson(raw, err);
    CHECK(err.error == JsonParseError::NoError);
    CHECK(parsed.isObject());
    CHECK(parsed["ok"].toBool());
    CHECK(parsed["count"].toInt() == 42);
    CHECK(parsed["label"].toString() == "Zażółć A");
    CHECK(parsed["nested"]["items"].toArray().at(1).toInt() == 20);

    // 3. Syntax error handling
    JsonParseError badErr;
    JsonDocument invalid = JsonDocument::fromJson(R"({"broken": [1, 2,})", badErr);
    CHECK(invalid.isNull());
    CHECK(badErr.error != JsonParseError::NoError);

    // 4. Direct file save and load (toFile / fromFile)
    const String jsonPath = "kite_json_helper_test.json";
    CHECK(doc.toFile(jsonPath));
    JsonParseError fileErr;
    JsonDocument loadedDoc = JsonDocument::fromFile(jsonPath, &fileErr);
    CHECK(fileErr.error == JsonParseError::NoError);
    CHECK(loadedDoc["port"].toInt() == 8080);
    Kite::File(jsonPath).remove();

    // 5. JSON security tests:
    // - unpaired UTF-16 surrogate (\uD800 without low surrogate)
    {
        JsonParseError surrErr;
        JsonDocument surrDoc = JsonDocument::fromJson(R"({"bad":"\uD800"})", surrErr);
        CHECK(surrDoc.isNull());
        CHECK(surrErr.error == JsonParseError::IllegalEscapeSequence);
    }

    // - deep recursion protection (DeepNesting)
    {
        String deep;
        deep.reserve(600);
        for (int i = 0; i < 300; ++i)
            deep.append('[');
        for (int i = 0; i < 300; ++i)
            deep.append(']');
        JsonParseError nestErr;
        JsonDocument nestDoc = JsonDocument::fromJson(deep, nestErr);
        CHECK(nestDoc.isNull());
        CHECK(nestErr.error == JsonParseError::DeepNesting);
    }

    // - document size limit (DocumentTooLarge)
    {
        JsonParseError sizeErr;
        JsonDocument largeDoc = JsonDocument::fromJson(R"({"k":"1234567890"})", &sizeErr, 8);
        CHECK(largeDoc.isNull());
        CHECK(sizeErr.error == JsonParseError::DocumentTooLarge);
    }

    // - serializacja NaN/Infinity jako null zgodnie z RFC 8259
    {
        JsonObject nanObj;
        nanObj["val"] = JsonValue(std::numeric_limits<double>::quiet_NaN());
        CHECK(JsonDocument(nanObj).toJson(JsonDocument::Compact) == R"({"val":null})");
    }

    // - consistent constructors (String, ByteArray, File) and isValid() / errorString()
    {
        const JsonDocument fromStr(String(R"({"port":8080,"ok":true})"));
        CHECK(fromStr.isValid());
        CHECK(static_cast<bool>(fromStr));
        CHECK(fromStr.errorString().isEmpty());
        CHECK(fromStr["port"].toInt() == 8080);

        const JsonDocument fromBytes(ByteArray(R"([10,20,30])"));
        CHECK(fromBytes.isValid());
        CHECK(fromBytes.isArray());
        CHECK(fromBytes[1].toInt() == 20);

        const JsonDocument broken("{bad");
        CHECK(!broken.isValid());
        CHECK(!static_cast<bool>(broken));
        CHECK(!broken.errorString().isEmpty());

        const String ctorJsonPath = Dir::tempPath() + "/kite_json_file_ctor.json";
        CHECK(fromStr.toFile(ctorJsonPath));
        const JsonDocument fromFileObj{File(ctorJsonPath)};
        CHECK(fromFileObj.isValid());
        CHECK(fromFileObj["ok"].toBool());
        File::remove(ctorJsonPath);
    }

    // JsonObject::take and JsonArray::insert / takeAt / contains
    {
        JsonObject obj{{"a", 10}, {"b", "hello"}};
        const JsonValue takenVal = obj.take("a");
        CHECK(takenVal.toInt() == 10);
        CHECK(!obj.contains("a"));
        CHECK(obj.take("missing").isUndefined());

        JsonArray arr{1, 3};
        arr.insert(1, 2);
        CHECK(arr.size() == 3);
        CHECK(arr[1].toInt() == 2);
        CHECK(arr.contains(JsonValue(2)));
        CHECK(!arr.contains(JsonValue(99)));

        const JsonValue removed = arr.takeAt(1);
        CHECK(removed.toInt() == 2);
        CHECK(arr.size() == 2);
        CHECK(arr.takeAt(99).isUndefined());
    }

    // Direct serialization of JsonObject and JsonArray (Compact by default, optional Indented)
    {
        const JsonObject obj{{"k", "v"}, {"n", 42}};
        CHECK(obj.toString() == R"({"k":"v","n":42})");
        CHECK(obj.toByteArray() == ByteArray(R"({"k":"v","n":42})"));
        CHECK(obj.toString(JsonFormat::Indented).contains("\n"));

        const JsonArray arr{1, "two", true};
        CHECK(arr.toString() == R"([1,"two",true])");
        CHECK(arr.toByteArray() == ByteArray(R"([1,"two",true])"));
        CHECK(arr.toString(JsonFormat::Indented).contains("\n"));
    }

    // JsonParseError, Variant/type conversions, container operations, UTF-8/surrogates, and parser errors
    {
        const JsonParseError::ParseError allErrs[] = {
            JsonParseError::NoError,
            JsonParseError::UnterminatedObject,
            JsonParseError::MissingNameSeparator,
            JsonParseError::UnterminatedArray,
            JsonParseError::MissingValueSeparator,
            JsonParseError::IllegalValue,
            JsonParseError::TerminationByNumber,
            JsonParseError::IllegalNumber,
            JsonParseError::IllegalEscapeSequence,
            JsonParseError::IllegalUTF8String,
            JsonParseError::UnterminatedString,
            JsonParseError::MissingObject,
            JsonParseError::DeepNesting,
            JsonParseError::DocumentTooLarge,
            JsonParseError::GarbageAtEnd,
        };
        for (const auto e : allErrs)
        {
            JsonParseError pe{e, 0};
            CHECK(!pe.errorString().isEmpty());
        }

        CHECK(JsonValue::fromVariant(Kite::Variant()).isNull());
        CHECK(JsonValue::fromVariant(Kite::Variant(true)).isBool());
        CHECK(JsonValue::fromVariant(Kite::Variant(static_cast<Kite::int64>(123))).isInt());
        CHECK(JsonValue::fromVariant(Kite::Variant(3.25)).isDouble());
        CHECK(JsonValue::fromVariant(Kite::Variant(String("abc"))).isString());

        CHECK(JsonValue(true).toVariant().toBool());
        CHECK(JsonValue(7).toVariant().toInt() == 7);
        CHECK(JsonValue(2.5).toVariant().toDouble() == 2.5);
        CHECK(JsonValue("txt").toVariant().toString() == "txt");
        CHECK(JsonValue(JsonValue::Undefined).isUndefined());

        // Konwersje JsonArray <-> VariantList
        {
            const VariantList vList{
                Variant(),
                Variant(true),
                Variant(static_cast<int64>(42)),
                Variant(static_cast<uint64>(99u)),
                Variant(3.5),
                Variant(String("kite"))
            };
            const JsonArray fromList = JsonArray::fromVariantList(vList);
            CHECK(fromList.size() == 6);
            CHECK(fromList.at(0).isNull());
            CHECK(fromList.at(1).isBool() && fromList.at(1).toBool());
            CHECK(fromList.at(2).isInt() && fromList.at(2).toLongLong() == 42);
            CHECK(fromList.at(3).isInt() && fromList.at(3).toLongLong() == 99);
            CHECK(fromList.at(4).isDouble() && fromList.at(4).toDouble() == 3.5);
            CHECK(fromList.at(5).isString() && fromList.at(5).toString() == "kite");

            const VariantList backList = fromList.toVariantList();
            CHECK(backList.size() == 6);
            CHECK(backList.at(0).isNull());
            CHECK(backList.at(1).isBool() && backList.at(1).toBool());
            CHECK(backList.at(2).isInt() && backList.at(2).toLongLong() == 42);
            CHECK(backList.at(3).isInt() && backList.at(3).toLongLong() == 99);
            CHECK(backList.at(4).isDouble() && backList.at(4).toDouble() == 3.5);
            CHECK(backList.at(5).isString() && backList.at(5).toString() == "kite");

            CHECK(JsonArray::fromVariantList(VariantList{}).isEmpty());
            CHECK(JsonArray().toVariantList().isEmpty());
        }

        // Konwersje JsonObject <-> VariantMap
        {
            VariantMap vMap;
            vMap.insert(String("nullVal"), Variant());
            vMap.insert(String("flag"), Variant(false));
            vMap.insert(String("count"), Variant(static_cast<int64>(-7)));
            vMap.insert(String("ratio"), Variant(1.25));
            vMap.insert(String("name"), Variant(String("sensor")));

            const JsonObject fromMap = JsonObject::fromVariantMap(vMap);
            CHECK(fromMap.size() == 5);
            CHECK(fromMap["nullVal"].isNull());
            CHECK(fromMap["flag"].isBool() && !fromMap["flag"].toBool());
            CHECK(fromMap["count"].isInt() && fromMap["count"].toLongLong() == -7);
            CHECK(fromMap["ratio"].isDouble() && fromMap["ratio"].toDouble() == 1.25);
            CHECK(fromMap["name"].isString() && fromMap["name"].toString() == "sensor");

            const VariantMap backMap = fromMap.toVariantMap();
            CHECK(backMap.size() == 5);
            CHECK(backMap.value(String("nullVal")).isNull());
            CHECK(backMap.value(String("flag")).isBool() && !backMap.value(String("flag")).toBool());
            CHECK(backMap.value(String("count")).isInt() && backMap.value(String("count")).toLongLong() == -7);
            CHECK(backMap.value(String("ratio")).isDouble() && backMap.value(String("ratio")).toDouble() == 1.25);
            CHECK(backMap.value(String("name")).isString() && backMap.value(String("name")).toString() == "sensor");

            CHECK(JsonObject::fromVariantMap(VariantMap{}).isEmpty());
            CHECK(JsonObject().toVariantMap().isEmpty());
        }

        // Konwersje JsonDocument <-> Variant
        {
            const JsonDocument emptyDoc;
            CHECK(emptyDoc.toVariant().isNull());

            const JsonDocument fromNullVar = JsonDocument::fromVariant(Variant());
            CHECK(fromNullVar.isNull());
            CHECK(!fromNullVar.isValid());
            CHECK(fromNullVar.toVariant().isNull());

            const JsonDocument fromScalarVar = JsonDocument::fromVariant(Variant(123));
            CHECK(fromScalarVar.isNull());
            CHECK(!fromScalarVar.isValid());
            CHECK(fromScalarVar.toVariant().toInt() == 123);

            const JsonDocument objDoc(JsonObject{{"a", 1}});
            CHECK(objDoc.toVariant().isNull());
        }
        CHECK(JsonValue(5).isNumber());
        CHECK(JsonValue(true).toBool(false));
        CHECK(JsonValue(9).toLongLong() == 9);
        CHECK(JsonValue(9).toDouble() == 9.0);
        CHECK(JsonValue("x").toString() == "x");

        JsonArray arr{2, 3};
        arr.prepend(1);
        CHECK(arr.first().toInt() == 1);
        CHECK(arr.last().toInt() == 3);
        arr.removeAt(1);
        CHECK(arr.size() == 2);
        CHECK(arr.toStdVector().size() == 2);

        JsonObject obj{{"x", 1}, {"y", 2}};
        CHECK(obj.keys().size() == 2);
        CHECK(obj.toStdMap().size() == 2);
        obj.remove("x");
        CHECK(!obj.contains("x"));

        // Escaping and decoding \uXXXX (1-, 2-, 3-, and 4-byte UTF-8 via surrogate pair)
        const String ctrlStr("a\b\f\n\r\t\x01\"\\");
        JsonObject escObj{{"s", ctrlStr}};
        const JsonDocument roundTrip = JsonDocument::fromJson(escObj.toString());
        CHECK(roundTrip.isValid());
        CHECK(roundTrip["s"].toString() == ctrlStr);

        const JsonDocument uni = JsonDocument::fromJson(R"({"u":"\u0041\u00E9\u20AC\uD83D\uDE00"})");
        CHECK(uni.isValid());
        CHECK(!uni["u"].toString().isEmpty());

        const char* badInputs[] = {
            "",
            R"({"a" 1})",
            R"({"a":1 "b":2})",
            "[1, 2",
            R"({"a":"\q"})",
            R"({"a":"unterminated})",
            R"({"a":1} trailing)",
            R"({"a":01})",
        };
        for (const char* bad : badInputs)
        {
            JsonParseError malformedErr;
            const JsonDocument badDoc = JsonDocument::fromJson(Kite::StringView(bad), &malformedErr);
            CHECK(!badDoc.isValid());
            CHECK(malformedErr.error != JsonParseError::NoError);
        }

        String deep;
        for (int i = 0; i < 260; ++i)
            deep.append('[');
        for (int i = 0; i < 260; ++i)
            deep.append(']');
        JsonParseError deepErr;
        CHECK(!JsonDocument::fromJson(deep, &deepErr).isValid());
        CHECK(deepErr.error == JsonParseError::DeepNesting);
    }

    // 6. Comprehensive JsonValue tests (types, constructors, copying, conversions with defaultValue, comparisons)
    {
        JsonParseError unknownErr{static_cast<JsonParseError::ParseError>(999), 7};
        CHECK(unknownErr.errorString() == "Unknown JSON parse error");

        const JsonValue defNull;
        CHECK(defNull.isNull());
        CHECK(defNull.type() == JsonValue::Null);
        CHECK(!defNull.isUndefined());
        CHECK(!defNull.isBool());
        CHECK(!defNull.isNumber());
        CHECK(!defNull.isInt());
        CHECK(!defNull.isDouble());
        CHECK(!defNull.isString());
        CHECK(!defNull.isArray());
        CHECK(!defNull.isObject());

        const JsonValue ptrNull(nullptr);
        CHECK(ptrNull.isNull());
        CHECK(ptrNull == defNull);

        const JsonValue undefVal(JsonValue::Undefined);
        CHECK(undefVal.isUndefined());
        CHECK(undefVal == JsonValue(JsonValue::Undefined));
        CHECK(undefVal != defNull);

        const JsonValue boolTrue(true);
        const JsonValue boolFalse(false);
        CHECK(boolTrue.isBool());
        CHECK(boolTrue == JsonValue(true));
        CHECK(boolTrue != boolFalse);

        const JsonValue intVal(42);
        const JsonValue dblVal(3.5);
        CHECK(intVal.isNumber() && intVal.isInt() && intVal.isDouble());
        CHECK(dblVal.isNumber() && !dblVal.isInt() && dblVal.isDouble());
        CHECK(intVal == JsonValue(42));
        CHECK(JsonValue(5) == JsonValue(5.0));
        CHECK(dblVal == JsonValue(3.5));
        CHECK(intVal != dblVal);

        const JsonValue svVal(StringView("widok"));
        CHECK(svVal.isString());
        CHECK(svVal == JsonValue("widok"));
        CHECK(svVal != JsonValue("inny"));

        // Conversions toBool / toInt / toLongLong / toDouble / toString with default values
        CHECK(JsonValue(1).toBool(false));
        CHECK(!JsonValue(0).toBool(true));
        CHECK(JsonValue("TRUE").toBool(false));
        CHECK(JsonValue("1").toBool(false));
        CHECK(!JsonValue("false").toBool(true));
        CHECK(defNull.toBool(true));
        CHECK(!undefVal.toBool(false));

        CHECK(JsonValue(7.9).toInt(-1) == 7);
        CHECK(JsonValue(true).toInt(-1) == 1);
        CHECK(JsonValue(false).toInt(-1) == 0);
        CHECK(JsonValue("12345").toLongLong(-1) == 12345);
        CHECK(JsonValue("nie_liczba").toLongLong(-99) == -99);
        CHECK(defNull.toInt(55) == 55);

        CHECK(JsonValue(true).toDouble(-1.0) == 1.0);
        CHECK(JsonValue(false).toDouble(-1.0) == 0.0);
        CHECK(JsonValue("2.75").toDouble(-1.0) > 2.74);
        CHECK(JsonValue("abc").toDouble(-3.5) == -3.5);
        CHECK(undefVal.toDouble(9.25) == 9.25);

        CHECK(JsonValue(false).toString("def") == "false");
        CHECK(JsonValue(12.5).toString("def").startsWith("12.5"));
        CHECK(defNull.toString("domyslny") == "domyslny");
        CHECK(undefVal.toString("brak") == "brak");

        // Accessing mismatched types via toArray / toObject / operator[]
        CHECK(intVal.toArray().isEmpty());
        CHECK(intVal.toObject().isEmpty());
        CHECK(intVal["klucz"].isUndefined());
        CHECK(intVal[0].isUndefined());

        // Variant <-> JsonValue for all supported branches
        CHECK(JsonValue::fromVariant(Variant(static_cast<int64>(77))).toLongLong() == 77);
        CHECK(JsonValue::fromVariant(Variant(static_cast<uint64>(88))).toLongLong() == 88);
        CHECK(defNull.toVariant().isNull());
        CHECK(undefVal.toVariant().isNull());

        // Copying and assigning JsonValue with Array and Object
        JsonValue arrVal(JsonArray{1, 2});
        JsonValue arrCopy(arrVal);
        CHECK(arrCopy == arrVal);
        JsonValue& selfRef = arrCopy;
        arrCopy = selfRef;
        arrCopy = JsonValue(JsonObject{{"k", "v"}});
        CHECK(arrCopy.isObject());
        CHECK(arrCopy == JsonValue(JsonObject{{"k", "v"}}));
        CHECK(arrCopy != arrVal);
    }

    // 7. Operacje na JsonArray i JsonObject (konstruktory, iteratory, indeksy brzegowe, == / !=)
    {
        JsonArray emptyArr;
        CHECK(emptyArr.isEmpty());
        CHECK(emptyArr.first().isUndefined());
        CHECK(emptyArr.last().isUndefined());
        CHECK(emptyArr.at(5).isUndefined());
        emptyArr.removeAt(5);

        const Array<JsonValue, 2> rawArr{JsonValue(10), JsonValue(20)};
        JsonArray fromSpan(Span<const JsonValue>(rawArr.data(), rawArr.size()));
        CHECK(fromSpan.size() == 2);

        List<JsonValue> listVals;
        listVals.append(JsonValue("a"));
        listVals.append(JsonValue("b"));
        JsonArray fromRange(listVals);
        CHECK(fromRange.size() == 2);

        const JsonValue lv(1);
        fromRange.append(lv);
        fromRange.insert(99, lv);
        fromRange.insert(99, JsonValue(2));
        fromRange.insert(1, JsonValue(3));
        int mutArrCount = 0;
        for (auto& el : fromRange)
        {
            if (!el.isUndefined())
                ++mutArrCount;
        }
        CHECK(mutArrCount == 6);

        const JsonArray& cArr = fromRange;
        int constArrCount = 0;
        for (const auto& el : cArr)
        {
            if (!el.isUndefined())
                ++constArrCount;
        }
        CHECK(constArrCount == 6);
        CHECK(cArr[0].toString() == "a");
        CHECK(cArr[99].isUndefined());
        CHECK(fromRange == cArr);
        CHECK(fromRange != emptyArr);

        JsonObject emptyObj;
        CHECK(emptyObj.isEmpty());
        CHECK(emptyObj.size() == 0);
        CHECK(emptyObj.value("none").isUndefined());

        JsonObject obj;
        const JsonValue ov("v1");
        obj.insert("k1", ov);
        obj.insert("k2", JsonValue("v2"));
        CHECK(obj.size() == 2);
        CHECK(!obj.isEmpty());
        int mutObjCount = 0;
        for (auto& kv : obj)
        {
            if (kv.second.isString())
                ++mutObjCount;
        }
        CHECK(mutObjCount == 2);

        const JsonObject& cObj = obj;
        int constObjCount = 0;
        for (const auto& kv : cObj)
        {
            if (kv.second.isString())
                ++constObjCount;
        }
        CHECK(constObjCount == 2);
        CHECK(cObj["k1"].toString() == "v1");
        CHECK(cObj["brak"].isUndefined());
        CHECK(obj == cObj);
        CHECK(obj != emptyObj);
    }

    // 8. Compact/Indented serialization, empty containers, Undefined, chars < 0x20, and JsonDocument overloads
    {
        JsonObject complex;
        complex["emptyArr"] = JsonArray{};
        complex["emptyObj"] = JsonObject{};
        complex["undef"] = JsonValue(JsonValue::Undefined);
        complex["nullVal"] = JsonValue(nullptr);
        complex["flag"] = false;
        complex["nested"] = JsonArray{JsonObject{{"a", 1}, {"b", 2}}, JsonArray{true, false}};

        const String compact = JsonDocument(complex).toJson(JsonDocument::Compact);
        CHECK(compact.contains("\"emptyArr\":[]"));
        CHECK(compact.contains("\"emptyObj\":{}"));
        CHECK(compact.contains("\"undef\":null"));
        const String indented = JsonDocument(complex).toJson(JsonDocument::Indented);
        CHECK(indented.contains("\n    \"nested\": [\n"));
        CHECK(JsonDocument::fromJson(indented).isValid());

        String lowCtrl;
        lowCtrl.append(static_cast<char>(0x02));
        lowCtrl.append(static_cast<char>(0x1f));
        const String ctrlJson = JsonObject{{"c", lowCtrl}}.toString();
        CHECK(ctrlJson.contains("\\u0002"));
        CHECK(ctrlJson.contains("\\u001f"));
        CHECK(JsonDocument::fromJson(ctrlJson)["c"].toString() == lowCtrl);

        JsonDocument defDoc;
        CHECK(defDoc.isNull());
        CHECK(!defDoc.isValid());
        CHECK(defDoc.toJson().isEmpty());
        CHECK(defDoc.toJsonBytes().isEmpty());
        CHECK(defDoc.object().isEmpty());
        CHECK(defDoc.array().isEmpty());

        defDoc.setObject(JsonObject{{"x", 7}});
        CHECK(defDoc.isObject());
        CHECK(defDoc.object()["x"].toInt() == 7);
        CHECK(!defDoc.toJsonBytes(JsonDocument::Compact).isEmpty());
        CHECK(!defDoc.toJsonBytes(JsonDocument::Indented).isEmpty());

        defDoc.setArray(JsonArray{1, 2});
        CHECK(defDoc.isArray());
        CHECK(defDoc.array().size() == 2);

        JsonDocument arrDoc(JsonArray{3, 4});
        CHECK(arrDoc.isArray());

        const ByteArray bytes(R"({"v":9})");
        const Span<const uint8> u8Span(reinterpret_cast<const uint8*>(bytes.data()), bytes.size());
        const Span<const std::byte> bSpan(reinterpret_cast<const std::byte*>(bytes.data()), bytes.size());
        CHECK(JsonDocument(u8Span)["v"].toInt() == 9);
        CHECK(JsonDocument(bSpan)["v"].toInt() == 9);

        JsonParseError spanErr;
        JsonParseError errRef;
        CHECK(JsonDocument::fromJson(static_cast<const char*>(nullptr), &spanErr).isNull());
        CHECK(JsonDocument::fromJson(R"({"v":1})", errRef).isValid());
        const String sJson(R"({"v":2})");
        CHECK(JsonDocument::fromJson(sJson, &spanErr).isValid());
        CHECK(JsonDocument::fromJson(sJson, errRef).isValid());
        const ByteArrayView bav(bytes);
        CHECK(JsonDocument::fromJson(bav, &spanErr).isValid());
        CHECK(JsonDocument::fromJson(bav, errRef).isValid());
        CHECK(JsonDocument::fromJson(bytes, &spanErr).isValid());
        CHECK(JsonDocument::fromJson(bytes, errRef).isValid());
        CHECK(JsonDocument::fromJson(u8Span, &spanErr).isValid());
        CHECK(JsonDocument::fromJson(u8Span, errRef).isValid());
        CHECK(JsonDocument::fromJson(bSpan, &spanErr).isValid());
        CHECK(JsonDocument::fromJson(bSpan, errRef).isValid());

        JsonParseError missingFileErr;
        CHECK(!JsonDocument::fromFile("brak_pliku_json_test.json", &missingFileErr).isValid());
        CHECK(missingFileErr.error == JsonParseError::MissingObject);
    }

    // 9. Parser edge cases and all syntax error paths
    {
        JsonParseError okErr;
        const JsonDocument numDoc = JsonDocument::fromJson(
            R"({"e1":1.25e+2,"e2":-3.5E-1,"z":0.5,"sl":"a\/b","hx":"\u00e9\u00E9"})", okErr);
        CHECK(okErr.error == JsonParseError::NoError);
        CHECK(numDoc.parseError().error == JsonParseError::NoError);
        CHECK(numDoc["e1"].toDouble() == 125.0);
        CHECK(numDoc["e2"].toDouble() == -0.35);
        CHECK(numDoc["sl"].toString() == "a/b");

        struct ErrCase
        {
            const char* input;
            JsonParseError::ParseError code;
        };
        const ErrCase cases[] = {
            {"   \t\r\n ", JsonParseError::MissingObject},
            {"123", JsonParseError::MissingObject},
            {"{\"a\":\"\x01\"}", JsonParseError::IllegalUTF8String},
            {"{\"a\":\"\\", JsonParseError::UnterminatedString},
            {"{\"a\":\"\\u12\"}", JsonParseError::IllegalEscapeSequence},
            {"{\"a\":\"\\u123g\"}", JsonParseError::IllegalEscapeSequence},
            {"{\"a\":\"\\uDC00\"}", JsonParseError::IllegalEscapeSequence},
            {"{\"a\":\"\\uD800abc\"}", JsonParseError::IllegalEscapeSequence},
            {"{\"a\":\"\\uD800\\u0041\"}", JsonParseError::IllegalEscapeSequence},
            {"{\"a\":\"\\uD800\\uZZZZ\"}", JsonParseError::IllegalEscapeSequence},
            {"{\"a\":-}", JsonParseError::IllegalNumber},
            {"{\"a\":1.}", JsonParseError::IllegalNumber},
            {"{\"a\":1e}", JsonParseError::IllegalNumber},
            {"{\"a\":1e+}", JsonParseError::IllegalNumber},
            {"{\"a\": ", JsonParseError::IllegalValue},
            {"{\"a\": undefined}", JsonParseError::IllegalValue},
            {"{", JsonParseError::UnterminatedObject},
            {"{123}", JsonParseError::UnterminatedObject},
            {"{\"\\q\":1}", JsonParseError::IllegalEscapeSequence},
            {"{\"a\":1", JsonParseError::UnterminatedObject},
            {"{\"a\":1,}", JsonParseError::UnterminatedObject},
            {"[bad]", JsonParseError::IllegalValue},
            {"[1", JsonParseError::UnterminatedArray},
            {"[1 2]", JsonParseError::MissingValueSeparator},
        };
        for (const auto& tc : cases)
        {
            JsonParseError pe;
            const JsonDocument badDoc = JsonDocument::fromJson(tc.input, &pe);
            CHECK(!badDoc.isValid());
            CHECK(pe.error == tc.code);
            CHECK(!badDoc.errorString().isEmpty());
        }
    }

    // 10. atPath() & rozszerzone projekcje Item (toInt, toBool, toString, atPath)
    {
        const auto nestedDoc = JsonDocument::fromJson(R"({
            "cluster": "eu-central",
            "nodes": [
                { "name": "PLC-01", "active": true,  "net": { "port": 502, "tags": ["edge", "modbus"] } },
                { "name": "PLC-02", "active": false, "net": { "port": 502, "tags": ["backup"] } },
                { "name": "SRV-01", "active": true,  "net": { "port": 443, "tags": ["cloud"] } }
            ]
        })");
        CHECK(nestedDoc.isValid());
        CHECK(nestedDoc.atPath("cluster").toString() == "eu-central");
        CHECK(nestedDoc.atPath("nodes[0].net.port").toInt() == 502);
        CHECK(nestedDoc.atPath("nodes[0].net.tags[1]").toString() == "modbus");
        CHECK(nestedDoc.atPath("nodes.2.name").toString() == "SRV-01");
        CHECK(nestedDoc.atPath("nodes[99].name").isUndefined());

        using Kite::Item;
        const JsonArray matchingNodes = nestedDoc["nodes"].toArray()
            .where(Item["active"].toBool() == true && Item.atPath("net.port").toInt() == 502 && Item["name"].toString().startsWith("PLC"));
        CHECK(matchingNodes.size() == 1);
        CHECK(matchingNodes[0]["name"].toString() == "PLC-01");
    }

    // Global static default document size cap
    {
        const Kite::sizetype origJson = JsonDocument::defaultMaxDocumentSize();
        JsonDocument::setDefaultMaxDocumentSize(16);
        JsonParseError jErr{};
        const auto tooBigJson = JsonDocument::fromJson("{\"key\":\"value_exceeding_16_bytes\"}", &jErr);
        CHECK(tooBigJson.isNull());
        CHECK(jErr.error == JsonParseError::DocumentTooLarge);
        JsonDocument::setDefaultMaxDocumentSize(origJson);
    }

    return 0;
}
