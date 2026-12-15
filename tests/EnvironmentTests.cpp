#include <Kite/Core.h>

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            cCritical() << "EnvironmentTest failed at line" << __LINE__ << ":" << #condition;                          \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (false)

int main()
{
    const String key = "KITE_TEST_ENV_VAR_98765";

    // 1. Initial state (variable does not exist)
    CHECK(Env::unset(key));
    CHECK(!Env::contains(key));
    CHECK(!Env::isSet(key));
    CHECK(Env::isEmpty(key));
    CHECK(Env::get(key).isEmpty());
    CHECK(Env::get(key, "fallback") == "fallback");
    CHECK(!qEnvironmentVariableIsSet(key));
    CHECK(qEnvironmentVariableIsEmpty(key));
    CHECK(qEnvironmentVariable(key, "def") == "def");

    // 2. Write and read (Env::set / qputenv)
    CHECK(Env::set(key, "hello_cute"));
    CHECK(Env::contains(key));
    CHECK(Env::isSet(key));
    CHECK(!Env::isEmpty(key));
    CHECK(Env::get(key) == "hello_cute");
    CHECK(Env::value(key) == "hello_cute");
    CHECK(qEnvironmentVariable(key) == "hello_cute");

    // 3. Empty vs unset value
    CHECK(qputenv(key, ""));
    CHECK(Env::isEmpty(key));
    CHECK(qEnvironmentVariableIsEmpty(key));

    // 4. Integer conversion (Env::intValue / qEnvironmentVariableIntValue)
    CHECK(Env::set(key, "4242"));
    bool ok = false;
    CHECK(Env::intValue(key, -1, &ok) == 4242 && ok);
    CHECK(qEnvironmentVariableIntValue(key, &ok) == 4242 && ok);

    CHECK(Env::set(key, "not_a_number"));
    CHECK(Env::intValue(key, -7, &ok) == -7 && !ok);

    // 5. systemEnvironment() and removal (Env::unset / qunsetenv)
    const auto allEnv = Env::systemEnvironment();
    CHECK(allEnv.contains(key));
    CHECK(allEnv.value(key) == "not_a_number");

    CHECK(qunsetenv(key));
    CHECK(!Env::contains(key));

    // 6. Backward compatibility with Kite::Run(..., Env{...})
    Env procEnv{{"A", "1"}};
    procEnv.insert("B", "2");
    CHECK(procEnv.containsKey("A"));
    CHECK(procEnv.valueOf("B") == "2");

    // 7. Env::loadDotEnv() — parsing .env, quotes, escape sequences, export, inline comments, and overwrite
    {
        const String kBase = "KITE_DOTENV_BASE_106";
        const String kExport = "KITE_DOTENV_EXPORT_106";
        const String kSingle = "KITE_DOTENV_SINGLE_106";
        const String kDouble = "KITE_DOTENV_DOUBLE_106";
        const String kInline = "KITE_DOTENV_INLINE_106";
        const String kHash = "KITE_DOTENV_HASH_106";
        const String kPre = "KITE_DOTENV_PRE_106";
        const String kEmpty = "KITE_DOTENV_EMPTY_106";

        Env::unset(kBase);
        Env::unset(kExport);
        Env::unset(kSingle);
        Env::unset(kDouble);
        Env::unset(kInline);
        Env::unset(kHash);
        Env::unset(kEmpty);
        CHECK(Env::set(kPre, "initial_val"));

        int loaded = -1;
        CHECK(!Env::loadDotEnv("nonexistent_file_kite_106.env", false, &loaded));
        CHECK(loaded == 0);

        const String dotEnvPath = Dir::tempPath() + "/kite_test_106.env";
        const String content =
            "# Comment at the start of the file\n"
            "\n"
            "   # Indented comment\n"
            "KITE_DOTENV_BASE_106 = plain_value\r\n"
            "export KITE_DOTENV_EXPORT_106=exported_val\n"
            "KITE_DOTENV_SINGLE_106='single quoted # not comment \\n literal'\n"
            "KITE_DOTENV_DOUBLE_106=\"line1\\nline2\\r\\t\\\"quoted\\\"\\\\end\" # comment after quote\n"
            "KITE_DOTENV_INLINE_106=value_before_comment   # inline comment\n"
            "KITE_DOTENV_HASH_106=abc#def\n"
            "KITE_DOTENV_PRE_106=overwritten_val\n"
            "KITE_DOTENV_EMPTY_106=\n"
            "malformed_line_without_equals\n";

        CHECK(File::writeText(dotEnvPath, content));

        // First overwrite = false (KITE_DOTENV_PRE_106 should not be overwritten)
        loaded = 0;
        CHECK(Env::loadDotEnv(dotEnvPath, false, &loaded));
        CHECK(loaded == 7);
        CHECK(Env::get(kBase) == "plain_value");
        CHECK(Env::get(kExport) == "exported_val");
        CHECK(Env::get(kSingle) == "single quoted # not comment \\n literal");
        CHECK(Env::get(kDouble) == "line1\nline2\r\t\"quoted\"\\end");
        CHECK(Env::get(kInline) == "value_before_comment");
        CHECK(Env::get(kHash) == "abc#def");
        CHECK(Env::get(kPre) == "initial_val");
        CHECK(Env::isSet(kEmpty));
        CHECK(Env::isEmpty(kEmpty));

        // Now overwrite = true (overwrites existing KITE_DOTENV_PRE_106 variable)
        loaded = 0;
        CHECK(Env::loadDotEnv(dotEnvPath, true, &loaded));
        CHECK(loaded == 8);
        CHECK(Env::get(kPre) == "overwritten_val");

        // Cleanup
        File::remove(dotEnvPath);
        Env::unset(kBase);
        Env::unset(kExport);
        Env::unset(kSingle);
        Env::unset(kDouble);
        Env::unset(kInline);
        Env::unset(kHash);
        Env::unset(kPre);
        Env::unset(kEmpty);
    }

    return 0;
}
