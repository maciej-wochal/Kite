# Serialization, Archives & Compile-Time Schema Generators (`Json`, `Xml`, `Csv`, `Settings`, `Archive`)

Kite includes zero-dependency parsers, serializers, compression/archive utilities, and build-time C++20 code generators that turn sample JSON, XML, CSV, and INI/TOML/YAML files into strongly typed C++ structs with zero runtime reflection overhead:

- **`Kite::Json`** (`#include <Kite/Json.h>`) — RFC 8259 JSON DOM (`JsonDocument`, `JsonObject`, `JsonArray`, `JsonValue`) with configurable recursion depth and payload size limits.
- **`Kite::Xml`** (`#include <Kite/Xml.h>`) — DOM XML parser/serializer (`XmlDocument`, `XmlElement`) with XXE protection and SOAP 1.1/1.2 + WS-Security (`SoapEnvelope`).
- **`Kite::Csv`** (`#include <Kite/Csv.h>`) — RFC 4180 CSV reader/writer (`CsvDocument`, `CsvRow`) with delimiter auto-detection (`CsvOptions::excel`, `CsvOptions::tsv`), UTF-8 BOM handling, and column-name lookups.
- **`Kite::Settings`** (`#include <Kite/Settings.h>`) — Unified INI, YAML, TOML, and native Windows Registry (`HKCU` / `HKLM`) configuration store.
- **`Kite::Archive` & `Kite::Compression`** (`#include <Kite/Archive.h>`, `#include <Kite/Compression.h>`) — Pure C++20 Deflate/Zlib/Gzip + ZIP/TAR/TAR.GZ creation, lazy zero-copy `entryViews()` queries, Zip-Slip path traversal protection, and optional `libarchive` support (RAR/7z/ZIP64/XZ/BZ2).
- **Build-Time Schema Generators** (`kite_json_gen`, `kite_xml_gen`, `kite_csv_gen`, `kite_settings_gen`) — CMake-integrated code generators that produce native C++20 structs (`fromJson`/`toJson`, `fromXml`/`toXml`, `fromCsv`/`toCsv`, typed settings).

---

## 1. JSON Parsing & Serialization (`Kite::Json`)

```cpp
#include <Kite/Kite.h>

int main()
{
    JsonParseError err;
    JsonDocument doc = JsonDocument::fromJson(R"({
        "service": "gateway",
        "port": 8080,
        "features": ["tls", "gzip", "jwt"]
    })", &err);

    if (!doc.isValid())
    {
        eprintln("JSON parse error at offset {}: {}", err.offset, err.errorString());
        return 1;
    }

    JsonObject root = doc.object();
    println("Service: {} on port {}", root.value("service").toString(), root.value("port").toInt());

    // Build and serialize JSON
    JsonObject reply;
    reply.insert("ok", true);
    reply.insert("uptime_sec", 4210);
    File::writeText("status.json", JsonDocument(reply).toJson(JsonFormat::Indented));
    return 0;
}
```

---

## 2. XML & SOAP 1.1/1.2 with WS-Security (`Kite::Xml`)

`XmlDocument` blocks external entity expansion (`XXE`) by default. `SoapEnvelope` streamlines SOAP 1.1/1.2 requests (used in industrial ONVIF/PLC integrations) with `WS-Security` `UsernameToken` headers (`PasswordDigest` or `PasswordText`):

```cpp
#include <Kite/Kite.h>

int main()
{
    // 1. Parse & inspect XML
    XmlDocument doc = XmlDocument::fromXml(R"(
        <device id="42" online="true">
            <name>Camera-North</name>
            <stream uri="rtsp://192.168.1.20/h264"/>
        </device>
    )");

    XmlElement root = doc.root();
    if (const XmlElement* nameEl = root.firstChild("name"))
        println("Device #{}: {}", root.attribute("id"), nameEl->text());

    // 2. Build a SOAP 1.2 request with WS-Security PasswordDigest
    SoapEnvelope soap(SoapEnvelope::Soap12);
    soap.addWsSecurity("admin", "secret123", /*useDigest=*/true);
    soap.addNamespace("trt", "http://onvif.org");
    XmlElement& body = soap.addBodyElement("trt:GetStreamUri");
    body.addChild("trt:ProfileToken", "MainProfile");

    const String xmlPayload = soap.toXml();
    return 0;
}
```

---

## 3. CSV Tables (`Kite::Csv`)

`CsvDocument` automatically detects delimiters (`,`, `;`, `\t`) when `CsvOptions::autoDetect()` is used, handles quoted multiline fields, and supports typed column access by name or index:

```cpp
#include <Kite/Kite.h>

int main()
{
    CsvDocument csv = CsvDocument::fromCsv(
        "sensor_id;location;temperature;online\n"
        "101;Boiler Room;72.4;true\n"
        "102;Cooling Tower;18.9;true\n"
    );

    for (const CsvRow& row : csv.rows())
    {
        if (row["online"] == "true")
            println("Sensor {} ({}): {:.1f} C",
                    row["sensor_id"].toInt(),
                    row["location"],
                    row["temperature"].toDouble());
    }

    csv.toFile("report.csv", CsvOptions::excel());
    return 0;
}
```

---

## 4. Multi-Format Configuration (`Kite::Settings`)

`Settings` reads and writes INI, YAML, TOML, and Windows Registry keys through a single hierarchical key path API (`"network/port"`, `"auth/token"`):

```cpp
#include <Kite/Core.h>

int main()
{
    Settings cfg("app.toml", Settings::TomlFormat);
    cfg.setValue("server/host", "0.0.0.0");
    cfg.setValue("server/port", 8080);
    cfg.setValue("server/workers", 4);
    cfg.sync();

    const int port = cfg.value("server/port", 80).toInt();
    println("Configured port: {}", port);
    return 0;
}
```

---

## 5. Archives & Compression (`Kite::Archive` & `Kite::Compression`)

`Archive` inspects entries lazily (`entryViews()`) without unpacking payloads into RAM, enforces Zip-Slip path traversal protection during extraction, and provides one-line `Pack` / `Unpack` helpers:

```cpp
#include <Kite/Kite.h>

int main()
{
    // 1. One-line directory archive creation & extraction
    Pack("dist/", "release.tar.gz");
    Unpack("release.tar.gz", Destination{"unpacked_release/"});

    // 2. Lazy zero-copy archive inspection + selective extraction
    Archive zip = Archive::fromFile("bundle.zip");
    for (const auto& entry : zip.entryViews())
    {
        if (entry.name().endsWith(".json") && entry.size() < 1 * MB)
        {
            ByteArray jsonBytes = entry.read();
            println("Read {} ({} bytes)", entry.name(), jsonBytes.size());
        }
    }

    // 3. Direct buffer compression (Gzip / Zlib / Deflate)
    ByteArray raw("Repeated payload data...");
    ByteArray gz = raw.compressed(Kite::CompressionFormat::Gzip);
    ByteArray restored = gz.uncompressed(Kite::CompressionFormat::Gzip);
    return 0;
}
```

---

## 6. Build-Time C++20 Schema Generators

Instead of writing repetitive `json.value("field").toInt()` parsing boilerplate by hand, generate native C++20 structs directly in CMake from sample JSON, XML, CSV, or INI files:

```cmake
find_package(Kite REQUIRED)
add_executable(plant_gateway main.cpp)
target_link_libraries(plant_gateway PRIVATE Kite::Kite)

kite_add_json_schema(TARGET plant_gateway SAMPLE "schemas/cluster.json"  OUTPUT "\${CMAKE_CURRENT_BINARY_DIR}/ClusterSchema.h"  NAMESPACE "AppModels" ROOT_STRUCT "ClusterConfig")
kite_add_xml_schema (TARGET plant_gateway SAMPLE "schemas/profile.xml"   OUTPUT "\${CMAKE_CURRENT_BINARY_DIR}/ProfileSchema.h"  NAMESPACE "AppModels" ROOT_STRUCT "DeviceProfile")
kite_add_csv_schema (TARGET plant_gateway SAMPLE "schemas/sensors.csv"   OUTPUT "\${CMAKE_CURRENT_BINARY_DIR}/SensorsCsvSchema.h" NAMESPACE "AppModels" ROOT_STRUCT "SensorTable")
kite_add_settings_schema(TARGET plant_gateway SAMPLE "schemas/service.ini" OUTPUT "\${CMAKE_CURRENT_BINARY_DIR}/ServiceSettingsSchema.h" NAMESPACE "AppModels" ROOT_STRUCT "ServiceConfig")
```

```cpp
#include <Kite/Kite.h>
#include "ClusterSchema.h"
#include "ProfileSchema.h"
#include "SensorsCsvSchema.h"
#include "ServiceSettingsSchema.h"

int main()
{
    auto cluster = AppModels::ClusterConfig::fromJson(File::readText("cluster.json"));
    cluster.nodes[0].net.port = 5020;
    File::writeText("cluster.json", cluster.toJson(JsonFormat::Indented));

    auto profile = AppModels::DeviceProfile::fromXml(File::readText("profile.xml"));
    auto table   = AppModels::SensorTable::fromCsv(File::readText("sensors.csv"));

    AppModels::ServiceConfig settings{};
    settings.loadFromFile("service.ini");
    return 0;
}
```
