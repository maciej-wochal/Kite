#include <Kite/Core.h>

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            cCritical() << "Test failed at line" << __LINE__ << ":" << #condition;                                     \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (false)

namespace
{
    bool writeRawText(const String& path, StringView content)
    {
        const String parent = FileInfo(path).dirPath();
        if (!parent.isEmpty() && parent != ".")
        {
            Dir dir(parent);
            if (!dir.exists() && !dir.mkpath("."))
                return false;
        }
        File f(path);
        if (!f.open(File::WriteOnly))
            return false;
        const bool ok = f.write(content) && f.flush();
        f.close();
        return ok;
    }

    int testDefaultPathsAndSanitization()
    {
        // UserScope vs SystemScope na Linux, macOS, Windows
        CHECK(
            Settings::resolveDefaultFilePath(
                "MyOrg", "MyApp", Settings::UserScope, Settings::LinuxPlatform, "/home/jan/.config"
            ) == "/home/jan/.config/MyOrg/MyApp/MyApp.ini"
        );
        CHECK(
            Settings::resolveDefaultFilePath(
                "MyOrg", "MyApp", Settings::UserScope, Settings::LinuxPlatform, "/root/.config"
            ) == "/root/.config/MyOrg/MyApp/MyApp.ini"
        );
        CHECK(
            Settings::resolveDefaultFilePath("MyOrg", "MyApp", Settings::SystemScope, Settings::LinuxPlatform) ==
            "/etc/MyOrg/MyApp/MyApp.ini"
        );

        CHECK(
            Settings::resolveDefaultFilePath(
                "MyOrg", "MyApp", Settings::UserScope, Settings::MacOSPlatform, "/Users/jan/Library/Application Support"
            ) == "/Users/jan/Library/Application Support/MyOrg/MyApp/MyApp.ini"
        );
        CHECK(
            Settings::resolveDefaultFilePath("MyOrg", "MyApp", Settings::SystemScope, Settings::MacOSPlatform) ==
            "/Library/Application Support/MyOrg/MyApp/MyApp.ini"
        );

        CHECK(
            Settings::resolveDefaultFilePath(
                "MyOrg", "MyApp", Settings::UserScope, Settings::WindowsPlatform, "C:/Users/Jan/AppData/Roaming"
            ) == "C:/Users/Jan/AppData/Roaming/MyOrg/MyApp/MyApp.ini"
        );
        CHECK(
            Settings::resolveDefaultFilePath(
                "MyOrg",
                "MyApp",
                Settings::UserScope,
                Settings::WindowsPlatform,
                "C:/Windows/System32/config/systemprofile/AppData/Roaming"
            ) == "C:/Windows/System32/config/systemprofile/AppData/Roaming/MyOrg/MyApp/MyApp.ini"
        );

        const auto winSystemScope =
            Settings::resolveDefaultFilePath("MyOrg", "MyApp", Settings::SystemScope, Settings::WindowsPlatform);
        CHECK(winSystemScope.endsWith("/MyOrg/MyApp/MyApp.ini"));
        CHECK(winSystemScope.contains("ProgramData"));

        const auto winUserAutoDir =
            Settings::resolveDefaultFilePath("MyOrg", "MyApp", Settings::UserScope, Settings::WindowsPlatform);
        CHECK(winUserAutoDir.endsWith("/MyOrg/MyApp/MyApp.ini"));

        const auto macUserAutoDir =
            Settings::resolveDefaultFilePath("MyOrg", "MyApp", Settings::UserScope, Settings::MacOSPlatform);
        CHECK(macUserAutoDir.endsWith("/Library/Application Support/MyOrg/MyApp/MyApp.ini"));

        const auto linuxUserAutoDir =
            Settings::resolveDefaultFilePath("MyOrg", "MyApp", Settings::UserScope, Settings::LinuxPlatform);
        CHECK(linuxUserAutoDir.endsWith("/MyOrg/MyApp/MyApp.ini"));

        // Pusta organizacja/aplikacja, brak nazwy aplikacji lub app == org (bez duplikacji podkatalogu)
        CHECK(
            Settings::resolveDefaultFilePath("", "", Settings::UserScope, Settings::LinuxPlatform, "/tmp/cfg") ==
            "/tmp/cfg/CoreApp/CoreApp.ini"
        );
        CHECK(
            Settings::resolveDefaultFilePath("SingleName", "", Settings::UserScope, Settings::LinuxPlatform, "/tmp/cfg") ==
            "/tmp/cfg/SingleName/SingleName.ini"
        );
        CHECK(
            Settings::resolveDefaultFilePath(
                "SameOrg", "SameOrg", Settings::UserScope, Settings::LinuxPlatform, "/tmp/cfg"
            ) == "/tmp/cfg/SameOrg/SameOrg.ini"
        );

        // Path traversal and disallowed characters in segment names
        CHECK(
            Settings::resolveDefaultFilePath(
                "..", "..", Settings::UserScope, Settings::LinuxPlatform, "/home/jan/.config"
            ) == "/home/jan/.config/CoreApp/CoreApp.ini"
        );
        const auto sanitizedPath = Settings::resolveDefaultFilePath(
            ".", "App<>:\"/\\|?*\x01 ..", Settings::UserScope, Settings::LinuxPlatform, "/tmp/cfg"
        );
        CHECK(sanitizedPath.startsWith("/tmp/cfg/CoreApp/App_"));
        CHECK(sanitizedPath.endsWith(".ini"));
        CHECK(!sanitizedPath.contains('<'));
        CHECK(!sanitizedPath.contains('>'));
        CHECK(!sanitizedPath.contains(':'));
        CHECK(!sanitizedPath.contains('\\'));
        CHECK(!sanitizedPath.contains('|'));
        CHECK(!sanitizedPath.contains('?'));
        CHECK(!sanitizedPath.contains('*'));
        CHECK(!sanitizedPath.endsWith(" .ini"));
        CHECK(!sanitizedPath.endsWith("..ini"));

        // Registry paths and normalization of HKCU/HKLM/HKCR/HKU/HKCC shorthand prefixes
        CHECK(Settings::resolveDefaultRegistryPath("MyOrg", "MyApp", Settings::UserScope) == "HKEY_CURRENT_USER/Software/MyOrg/MyApp");
        CHECK(Settings::resolveDefaultRegistryPath("MyOrg", "MyApp", Settings::SystemScope) == "HKEY_LOCAL_MACHINE/Software/MyOrg/MyApp");
        CHECK(Settings::resolveDefaultRegistryPath("OnlyOrg", "", Settings::UserScope) == "HKEY_CURRENT_USER/Software/OnlyOrg");
        CHECK(Settings::resolveDefaultRegistryPath("", "", Settings::UserScope) == "HKEY_CURRENT_USER/Software/CoreApp");

        {
            Settings hkcu("HKCU\\Software\\KiteOrg\\App1///", Settings::RegistryFormat);
            CHECK(hkcu.format() == Settings::RegistryFormat);
            CHECK(hkcu.scope() == Settings::UserScope);
            CHECK(hkcu.fileName() == "HKEY_CURRENT_USER/Software/KiteOrg/App1");

            Settings hklm("HKLM\\Software\\KiteOrg\\App2", Settings::RegistryFormat);
            CHECK(hklm.scope() == Settings::SystemScope);
            CHECK(hklm.fileName() == "HKEY_LOCAL_MACHINE/Software/KiteOrg/App2");

            Settings hkcr("HKCR\\KiteExt", Settings::RegistryFormat);
            CHECK(hkcr.fileName() == "HKEY_CLASSES_ROOT/KiteExt");

            Settings hku("HKU\\.DEFAULT\\Software\\Kite", Settings::RegistryFormat);
            CHECK(hku.fileName() == "HKEY_USERS/.DEFAULT/Software/Kite");

            Settings hkcc("HKCC\\System\\CurrentControlSet", Settings::RegistryFormat);
            CHECK(hkcc.fileName() == "HKEY_CURRENT_CONFIG/System/CurrentControlSet");
        }

        // Constructors (organization/application, File, StringView, const char*)
        {
            Settings orgApp(Settings::IniFormat, Settings::UserScope, "KiteTestSuiteOrg", "KiteTestSuiteApp");
            CHECK(orgApp.format() == Settings::IniFormat);
            CHECK(orgApp.scope() == Settings::UserScope);
            CHECK(orgApp.fileName().endsWith("/KiteTestSuiteOrg/KiteTestSuiteApp/KiteTestSuiteApp.ini"));

            const String tmpFilePath = Dir::tempPath() + "/kite_settings_ctor_file.ini";
            File::remove(tmpFilePath);
            File fileObj(tmpFilePath);
            Settings fromFile(fileObj, Settings::IniFormat);
            CHECK(fromFile.fileName() == FileInfo(tmpFilePath).filePath());

            StringView svPath(tmpFilePath);
            Settings fromSv(svPath, Settings::IniFormat);
            CHECK(fromSv.fileName() == FileInfo(tmpFilePath).filePath());
            File::remove(tmpFilePath);
        }

        return 0;
    }
} // namespace
namespace
{
    int testYamlAndTomlFormats(const String& sandboxDir)
    {
        // 1. TomlFormat: value types, nested sections, lists, special keys, comments
        const String tomlPath = sandboxDir + "/toml/app.toml";
        {
            Settings tomlOut(tomlPath, Settings::TomlFormat);
            CHECK(tomlOut.format() == Settings::TomlFormat);
            tomlOut.setValue("title", "TOML Config");
            tomlOut.setValue("intVal", -42);
            tomlOut.setValue("int64Val", static_cast<int64>(9007199254740993LL));
            tomlOut.setValue("doubleVal", 2.71828);
            tomlOut.setValue("boolTrue", true);
            tomlOut.setValue("boolFalse", false);
            tomlOut.setValue("bytesVal", ByteArray("TOML_BIN"));
            tomlOut.setValue("emptyList", StringList{});
            tomlOut.setValue("network/port", 8443);
            tomlOut.setValue("network/host", "0.0.0.0");
            tomlOut.setValue("network/tags", StringList{"api", "v2", "a,b"});
            tomlOut.setValue("logging/*.debug", false);
            tomlOut.setValue("logging/http.debug", true);
            tomlOut.setValue("logging/spaced key", "val # not comment");
            CHECK(tomlOut.sync());
            CHECK(tomlOut.status() == Settings::NoError);
        }

        const String rawToml = File::readText(tomlPath);
        CHECK(rawToml.contains("[network]"));
        CHECK(rawToml.contains("\"*.debug\" = false"));
        CHECK(rawToml.contains("\"spaced key\" = \"val # not comment\""));

        {
            Settings tomlIn(tomlPath);
            CHECK(tomlIn.format() == Settings::TomlFormat);
            CHECK(tomlIn.value("title").toString() == "TOML Config");
            CHECK(tomlIn.value("intVal").toInt() == -42);
            CHECK(tomlIn.value("int64Val").toLongLong() == static_cast<int64>(9007199254740993LL));
            CHECK(tomlIn.value("doubleVal").toDouble() > 2.71 && tomlIn.value("doubleVal").toDouble() < 2.72);
            CHECK(tomlIn.value("boolTrue").toBool() == true);
            CHECK(tomlIn.value("boolFalse").toBool() == false);
            CHECK(tomlIn.value("bytesVal").toByteArray() == ByteArray("TOML_BIN"));
            CHECK(tomlIn.valueStringList("emptyList").isEmpty());
            CHECK(tomlIn.value("network/port").toInt() == 8443);
            CHECK(tomlIn.value("network/host").toString() == "0.0.0.0");
            CHECK(tomlIn.valueStringList("network/tags") == (StringList{"api", "v2", "a,b"}));
            CHECK(tomlIn.value("logging/*.debug").toBool() == false);
            CHECK(tomlIn.value("logging/http.debug").toBool() == true);
            CHECK(tomlIn.value("logging/spaced key").toString() == "val # not comment");
        }

        // Manual TOML: single quotes, null, ~, @Invalid(), inline comments
        const String manualToml = sandboxDir + "/toml/manual.toml";
        CHECK(writeRawText(
            manualToml,
            "# Komentarz TOML\n"
            "single = 'raw # text'\n"
            "n1 = null\n"
            "n2 = ~\n"
            "n3 = @Invalid()\n"
            "[a.b.c]\n"
            "flag = TRUE # komentarz\n"
        ));
        {
            Settings mToml(manualToml, Settings::TomlFormat);
            CHECK(mToml.value("single").toString() == "raw # text");
            CHECK(mToml.value("n1").isNull());
            CHECK(mToml.value("n2").isNull());
            CHECK(mToml.value("n3").isNull());
            CHECK(mToml.value("a/b/c/flag").toBool() == true);
        }

        // 2. YamlFormat: indentation hierarchy, block lists, special values, and quoting
        const String yamlPath = sandboxDir + "/yaml/app.yaml";
        {
            Settings yamlOut(yamlPath, Settings::YamlFormat);
            CHECK(yamlOut.format() == Settings::YamlFormat);
            yamlOut.setValue("appTitle", "YAML Gateway");
            yamlOut.setValue("intVal", 1024);
            yamlOut.setValue("int64Val", static_cast<int64>(8888888888888LL));
            yamlOut.setValue("doubleVal", 0.5);
            yamlOut.setValue("boolVal", false);
            yamlOut.setValue("nullVal", Variant());
            yamlOut.setValue("emptyStr", "");
            yamlOut.setValue("boolLikeStr", "true");
            yamlOut.setValue("nullLikeStr", "null");
            yamlOut.setValue("tildeStr", "~");
            yamlOut.setValue("numLikeStr", "00123");
            yamlOut.setValue("colonStr", "http://example.com:8080");
            yamlOut.setValue("hashStr", "color #ff00aa");
            yamlOut.setValue("spacedStr", " padded ");
            yamlOut.setValue("bytesVal", ByteArray("YAML_BIN"));
            yamlOut.setValue("network/port", 9443);
            yamlOut.setValue("network/tags", StringList{"gateway", "edge", "true"});
            yamlOut.setValue("logging/http.warning", true);
            CHECK(yamlOut.sync());
            CHECK(yamlOut.status() == Settings::NoError);
        }

        const String rawYaml = File::readText(yamlPath);
        CHECK(rawYaml.contains("network:"));
        CHECK(rawYaml.contains("  port: 9443"));
        CHECK(rawYaml.contains("    - gateway"));

        {
            Settings yamlIn(yamlPath);
            CHECK(yamlIn.format() == Settings::YamlFormat);
            CHECK(yamlIn.value("appTitle").toString() == "YAML Gateway");
            CHECK(yamlIn.value("intVal").toInt() == 1024);
            CHECK(yamlIn.value("int64Val").toLongLong() == static_cast<int64>(8888888888888LL));
            CHECK(yamlIn.value("doubleVal").toDouble() == 0.5);
            CHECK(yamlIn.value("boolVal").toBool() == false);
            CHECK(yamlIn.value("nullVal").isNull());
            CHECK(yamlIn.value("emptyStr").toString() == "");
            CHECK(yamlIn.value("boolLikeStr").isString());
            CHECK(yamlIn.value("boolLikeStr").toString() == "true");
            CHECK(yamlIn.value("nullLikeStr").isString());
            CHECK(yamlIn.value("nullLikeStr").toString() == "null");
            CHECK(yamlIn.value("tildeStr").isString());
            CHECK(yamlIn.value("tildeStr").toString() == "~");
            CHECK(yamlIn.value("numLikeStr").isString());
            CHECK(yamlIn.value("numLikeStr").toString() == "00123");
            CHECK(yamlIn.value("colonStr").toString() == "http://example.com:8080");
            CHECK(yamlIn.value("hashStr").toString() == "color #ff00aa");
            CHECK(yamlIn.value("spacedStr").toString() == " padded ");
            CHECK(yamlIn.value("bytesVal").toByteArray() == ByteArray("YAML_BIN"));
            CHECK(yamlIn.value("network/port").toInt() == 9443);
            CHECK(yamlIn.valueStringList("network/tags") == (StringList{"gateway", "edge", "true"}));
            CHECK(yamlIn.value("logging/http.warning").toBool() == true);
        }

        // Manual YAML: ---, ..., tabs, inline lists, empty '-' items, and indentation changes
        const String manualYaml = sandboxDir + "/yaml/manual.yml";
        CHECK(writeRawText(
            manualYaml,
            "---\n"
            "# Komentarz YAML\n"
            "svc:\n"
            "\thost: '10.0.0.5' # inline\n"
            "\tports: [80, 443]\n"
            "\titems:\n"
            "\t  - \"first\"\n"
            "\t  - 'second'\n"
            "\t  -\n"
            "topAfter: 77\n"
            "...\n"
        ));
        {
            Settings mYaml(manualYaml);
            CHECK(mYaml.format() == Settings::YamlFormat);
            CHECK(mYaml.value("svc/host").toString() == "10.0.0.5");
            CHECK(mYaml.valueStringList("svc/ports") == (StringList{"80", "443"}));
            CHECK(mYaml.valueStringList("svc/items") == (StringList{"first", "second", ""}));
            CHECK(mYaml.value("topAfter").toInt() == 77);
        }

        return 0;
    }
} // namespace
namespace
{
    int testIniGroupsArraysAndTypes(const String& sandboxDir)
    {
        const String iniPath = sandboxDir + "/ini/app.ini";

        // 1. Writing various Variant types, nested groups, StringList, ByteArray, and INI escaping
        {
            Settings s(iniPath, Settings::IniFormat);
            CHECK(s.format() == Settings::IniFormat);
            CHECK(s.status() == Settings::NoError);

            s.setValue("appName", "Core Demo");
            s.setValue("intVal", 42);
            s.setValue("int64Val", static_cast<int64>(9007199254740993LL));
            s.setValue("doubleVal", 1.75);
            s.setValue("boolTrue", true);
            s.setValue("boolFalse", false);
            s.setValue("numericStr", "0042");
            s.setValue("boolStr", "true");
            s.setValue("spacedStr", "  padded  ");
            s.setValue("emptyStr", "");
            s.setValue("nullVal", Variant());
            s.setValue("multiline", "line1\nline2\r\t\\end");
            s.setValue("bytesVal", ByteArray("INI_BIN_DATA"));
            s.setValue("tags", StringList{"alpha", "beta", "gamma"});
            s.setValue("csvRaw", "one, two, three");
            s.setValue("a=b", "c=d");
            s.setValue("quoted", "hello \"world\"");
            s.setValue("sec=eq/key\\slash", "val\\slash");

            // Empty keys and groups are ignored
            s.setValue("", "ignored");
            s.setValue("///", StringList{"ignored"});
            s.beginGroup("");
            CHECK(s.group().isEmpty());
            s.beginGroup("///");
            CHECK(s.group().isEmpty());
            s.endGroup();

            // Nested groups
            s.beginGroup("/network/");
            CHECK(s.group() == "network");
            s.setValue("host", "127.0.0.1");
            s.setValue("port", 8080);

            s.beginGroup("tls");
            s.setValue("verify", false);
            s.setValue("ciphers", StringList{"AES256", "CHACHA20"});
            CHECK(s.group() == "network/tls");
            CHECK(s.allKeys() == (StringList{"ciphers", "verify"}));
            CHECK(s.childKeys() == (StringList{"ciphers", "verify"}));
            CHECK(s.childGroups().isEmpty());
            s.endGroup();

            CHECK(s.group() == "network");
            CHECK(s.childKeys() == (StringList{"host", "port"}));
            CHECK(s.childGroups() == (StringList{"tls"}));
            CHECK(s.allKeys() == (StringList{"host", "port", "tls/ciphers", "tls/verify"}));
            s.endGroup();
            CHECK(s.group().isEmpty());

            // Indexed array (QSettings group pattern)
            s.beginGroup("endpoints");
            s.setValue("size", 2);
            s.beginGroup("1");
            s.setValue("url", "https://api1.local");
            s.endGroup();
            s.beginGroup("2");
            s.setValue("url", "https://api2.local");
            s.endGroup();
            s.endGroup();

            CHECK(s.sync());
            CHECK(s.status() == Settings::NoError);
        }

        // 2. Disk reading, tree operations, reload, remove, clear
        {
            Settings loaded(iniPath, Settings::IniFormat);
            CHECK(loaded.status() == Settings::NoError);
            CHECK(loaded.contains("appName"));
            CHECK(!loaded.contains(""));
            CHECK(!loaded.contains("/"));
            CHECK(!loaded.contains("network"));

            CHECK(loaded.value("").isNull());
            CHECK(loaded.value("", "fallback").toString() == "fallback");
            CHECK(loaded.value("missing", "fallback").toString() == "fallback");

            CHECK(loaded.value("appName").toString() == "Core Demo");
            CHECK(loaded.value("intVal").isInt());
            CHECK(loaded.value("intVal").toInt() == 42);
            // Note: decodeVariant in INI uses 32-bit toInt() with fallback to double (unlike TOML/YAML with toLongLong())
            CHECK(loaded.value("int64Val").isDouble());
            CHECK(loaded.value("int64Val").toDouble() > 9.0e15);
            CHECK(loaded.value("doubleVal").isDouble());
            CHECK(loaded.value("doubleVal").toDouble() > 1.74 && loaded.value("doubleVal").toDouble() < 1.76);
            CHECK(loaded.value("boolTrue").isBool());
            CHECK(loaded.value("boolTrue").toBool() == true);
            CHECK(loaded.value("boolFalse").isBool());
            CHECK(loaded.value("boolFalse").toBool() == false);
            CHECK(loaded.value("numericStr").isString());
            CHECK(loaded.value("numericStr").toString() == "0042");
            CHECK(loaded.value("boolStr").isString());
            CHECK(loaded.value("boolStr").toString() == "true");
            CHECK(loaded.value("spacedStr").toString() == "  padded  ");
            CHECK(loaded.value("emptyStr").toString() == "");
            CHECK(loaded.value("nullVal").isNull());
            CHECK(loaded.value("multiline").toString() == "line1\nline2\r\t\\end");
            CHECK(loaded.value("bytesVal").toByteArray() == ByteArray("INI_BIN_DATA"));

            CHECK(loaded.valueStringList("tags") == (StringList{"alpha", "beta", "gamma"}));
            CHECK(loaded.valueStringList("csvRaw") == (StringList{"one", "two", "three"}));
            CHECK(loaded.valueStringList("emptyStr").isEmpty());
            CHECK(loaded.valueStringList("noSuchKey", StringList{"def"}) == StringList{"def"});

            CHECK(loaded.value("a=b").toString() == "c=d");
            CHECK(loaded.value("quoted").toString() == "hello \"world\"");
            CHECK(loaded.value("sec=eq/key\\slash").toString() == "val\\slash");

            // Overwriting StringList with a single value
            loaded.setValue("tags", "single");
            CHECK(loaded.valueStringList("tags") == StringList{"single"});

            CHECK(loaded.childGroups() == (StringList{"endpoints", "network", "sec=eq"}));

            loaded.beginGroup("endpoints");
            CHECK(loaded.value("size").toInt() == 2);
            CHECK(loaded.childGroups() == (StringList{"1", "2"}));
            loaded.beginGroup("1");
            CHECK(loaded.value("url").toString() == "https://api1.local");
            loaded.endGroup();
            loaded.beginGroup("2");
            CHECK(loaded.value("url").toString() == "https://api2.local");
            loaded.endGroup();
            loaded.endGroup();

            // reload() discards unsaved changes
            loaded.setValue("transient", "temp");
            CHECK(loaded.contains("transient"));
            loaded.reload();
            CHECK(!loaded.contains("transient"));

            // remove() of a single key and an entire group
            loaded.remove("appName");
            CHECK(!loaded.contains("appName"));
            loaded.remove("");
            loaded.remove("network/tls");
            CHECK(!loaded.contains("network/tls/verify"));
            CHECK(!loaded.contains("network/tls/ciphers"));
            CHECK(loaded.contains("network/host"));

            // clear() on non-empty and empty settings
            loaded.clear();
            CHECK(loaded.allKeys().isEmpty());
            loaded.clear();
            CHECK(loaded.sync());
        }

        // 3. Destructor ~Settings() automatically flushing when dirty == true
        const String autoSyncPath = sandboxDir + "/ini/autosync.ini";
        {
            Settings autoOut(autoSyncPath, Settings::IniFormat);
            autoOut.setValue("persistedByDtor", 999);
        }
        {
            Settings autoIn(autoSyncPath, Settings::IniFormat);
            CHECK(autoIn.value("persistedByDtor").toInt() == 999);
        }

        return 0;
    }
} // namespace
namespace
{
    int testAutoFormatStatusAndSyntaxErrors(const String& sandboxDir)
    {
        // 1. AutoFormat by file extension (case-insensitive)
        {
            CHECK(Settings(sandboxDir + "/auto/a.INI").format() == Settings::IniFormat);
            CHECK(Settings(sandboxDir + "/auto/a.TOML").format() == Settings::TomlFormat);
            CHECK(Settings(sandboxDir + "/auto/a.YAML").format() == Settings::YamlFormat);
            CHECK(Settings(sandboxDir + "/auto/a.Yml").format() == Settings::YamlFormat);
            CHECK(Settings("HKCU\\Software\\KiteTestOrg\\AutoApp").format() == Settings::RegistryFormat);
            CHECK(Settings("HKEY_LOCAL_MACHINE/Software/KiteTestOrg/AutoApp").format() == Settings::RegistryFormat);
            CHECK(Settings("HKCR/KiteAuto").format() == Settings::RegistryFormat);
            CHECK(Settings("HKU/KiteAuto").format() == Settings::RegistryFormat);
        }

        // 2. AutoFormat by content inspection (extensionless or .conf files)
        {
            const String yamlDoc = sandboxDir + "/auto/doc_yaml";
            CHECK(writeRawText(yamlDoc, "---\napp:\n  mode: prod\n"));
            Settings d1(yamlDoc);
            CHECK(d1.format() == Settings::YamlFormat);
            CHECK(d1.value("app/mode").toString() == "prod");

            const String yamlList = sandboxDir + "/auto/list_yaml";
            CHECK(writeRawText(yamlList, "- alpha\n- beta\n"));
            Settings d2(yamlList);
            CHECK(d2.format() == Settings::YamlFormat);

            const String tomlArr = sandboxDir + "/auto/arr.conf";
            CHECK(writeRawText(tomlArr, "[[nodes]]\nhost = \"10.0.0.1\"\n"));
            Settings d3(tomlArr);
            CHECK(d3.format() == Settings::TomlFormat);
            CHECK(d3.value("host").toString() == "10.0.0.1");

            const String tomlQuoted = sandboxDir + "/auto/quoted.conf";
            CHECK(writeRawText(tomlQuoted, "[net]\nport = 7071\nhost = '127.0.0.1'\n"));
            Settings d4(tomlQuoted);
            CHECK(d4.format() == Settings::TomlFormat);
            CHECK(d4.value("net/port").toInt() == 7071);

            const String plainIni = sandboxDir + "/auto/plain.conf";
            CHECK(writeRawText(plainIni, "[general]\nmode = basic\ncount = 5\n"));
            Settings d5(plainIni);
            CHECK(d5.format() == Settings::IniFormat);
            CHECK(d5.value("general/mode").toString() == "basic");

            // Non-existent extensionless file -> fallback to IniFormat
            Settings d6(sandboxDir + "/auto/missing_extless");
            CHECK(d6.format() == Settings::IniFormat);

            // > 32 line limit in detectFormatFromContent
            String manyLines;
            for (int i = 0; i < 36; ++i)
                manyLines += "k" + String::number(i) + " = plain\n";
            manyLines += "lateYaml: true\n";
            const String manyPath = sandboxDir + "/auto/many.conf";
            CHECK(writeRawText(manyPath, manyLines));
            Settings d7(manyPath);
            CHECK(d7.format() == Settings::IniFormat);
        }

        // 3. Error statuses (AccessError)
        {
            Settings emptyPath(String(), Settings::IniFormat);
            CHECK(emptyPath.status() == Settings::AccessError);
            CHECK(!emptyPath.sync());
            CHECK(emptyPath.status() == Settings::AccessError);

            const String blockingFile = sandboxDir + "/blocking_file";
            CHECK(writeRawText(blockingFile, "data"));
            Settings badParent(blockingFile + "/sub/cfg.ini", Settings::IniFormat);
            badParent.setValue("a", 1);
            CHECK(!badParent.sync());
            CHECK(badParent.status() == Settings::AccessError);
        }

        // 4. Resilience to syntax errors (INI, TOML, YAML)
        {
            const String brokenIni = sandboxDir + "/err/broken.ini";
            CHECK(writeRawText(
                brokenIni,
                "; komentarz\n"
                "# komentarz\n"
                "linia_bez_rownosci\n"
                "= brak_klucza\n"
                "[niezamknieta_sekcja\n"
                "[///]\n"
                "/// = pusty_klucz\n"
                "okKey = okVal\n"
            ));
            Settings iniErr(brokenIni, Settings::IniFormat);
            CHECK(iniErr.status() == Settings::NoError);
            CHECK(iniErr.allKeys() == StringList{"okKey"});
            CHECK(iniErr.value("okKey").toString() == "okVal");

            const String brokenToml = sandboxDir + "/err/broken.toml";
            CHECK(writeRawText(
                brokenToml,
                "linia bez rownosci\n"
                "= 123\n"
                "\"\" = \"pusty_klucz\"\n"
                "[niezamknieta\n"
                "unterminated = \"brak zamykajacego cudzyslowu\n"
                "good = 77\n"
            ));
            Settings tomlErr(brokenToml, Settings::TomlFormat);
            CHECK(tomlErr.status() == Settings::NoError);
            CHECK(tomlErr.value("good").toInt() == 77);
            CHECK(tomlErr.value("unterminated").toString() == "\"brak zamykajacego cudzyslowu");

            const String brokenYaml = sandboxDir + "/err/broken.yaml";
            CHECK(writeRawText(
                brokenYaml,
                "- osierocony_element\n"
                "linia_bez_dwukropka\n"
                ": brak_klucza\n"
                "\"\": pusty_klucz\n"
                "validKey: 55\n"
            ));
            Settings yamlErr(brokenYaml, Settings::YamlFormat);
            CHECK(yamlErr.status() == Settings::NoError);
            CHECK(yamlErr.allKeys() == StringList{"validKey"});
            CHECK(yamlErr.value("validKey").toInt() == 55);
        }

        // 5. LoggingCategory::loadFilterRules
        {
            const String rulesPath = sandboxDir + "/logging/rules.ini";
            Settings rules(rulesPath, Settings::IniFormat);
            rules.setValue("logging/cute.net.debug", "true");
            rules.setValue("logging/cute.sql.warning", "false");
            rules.setValue("logging/emptyRule", "");
            rules.setValue("logging/nested/ignored", "true");
            CHECK(rules.sync());

            CHECK(LoggingCategory::loadFilterRules(rules, "/logging/", true));
            CHECK(LoggingCategory::loadFilterRules(rules, "logging", false));

            Settings invalid(String(), Settings::IniFormat);
            CHECK(!LoggingCategory::loadFilterRules(invalid, "logging", true));
        }

        return 0;
    }
} // namespace

int main()
{
    const String sandboxDir = "CoreSettingsSandbox";
    Dir sandbox(sandboxDir);
    sandbox.removeRecursively();
    CHECK(sandbox.mkpath("."));

    int rc = testDefaultPathsAndSanitization();
    if (rc != 0)
        return rc;

    rc = testYamlAndTomlFormats(sandboxDir);
    if (rc != 0)
        return rc;

    rc = testIniGroupsArraysAndTypes(sandboxDir);
    if (rc != 0)
        return rc;

    rc = testAutoFormatStatusAndSyntaxErrors(sandboxDir);
    if (rc != 0)
        return rc;

    CHECK(sandbox.removeRecursively());
    return 0;
}
