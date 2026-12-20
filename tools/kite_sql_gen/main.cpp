// SPDX-License-Identifier: Apache-2.0
#include <Kite/Core.h>
#include <Kite/Sql.h>

using namespace Kite;

#include <cstdio>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <io.h>
#include <windows.h>
#else
#include <termios.h>
#include <unistd.h>
#endif

namespace
{
    bool isInteractiveTerminal() noexcept
    {
#ifdef _WIN32
        return _isatty(_fileno(stdin)) != 0;
#else
        return ::isatty(STDIN_FILENO) != 0;
#endif
    }

    String readPasswordHidden(StringView prompt)
    {
        std::fprintf(stderr, "%.*s", static_cast<int>(prompt.size()), prompt.data());
        std::fflush(stderr);

        String password;
#ifdef _WIN32
        HANDLE hStdin = GetStdHandle(STD_INPUT_HANDLE);
        DWORD oldMode = 0;
        const bool hasConsole = (hStdin != INVALID_HANDLE_VALUE && GetConsoleMode(hStdin, &oldMode) != 0);
        if (hasConsole)
            SetConsoleMode(hStdin, oldMode & ~ENABLE_ECHO_INPUT);

        int ch = 0;
        while ((ch = std::fgetc(stdin)) != EOF && ch != '\n' && ch != '\r')
            password.append(static_cast<char>(ch));

        if (hasConsole)
            SetConsoleMode(hStdin, oldMode);
#else
        termios oldAttr{};
        const bool hasTerm = (::tcgetattr(STDIN_FILENO, &oldAttr) == 0);
        if (hasTerm)
        {
            termios noEcho = oldAttr;
            noEcho.c_lflag &= ~static_cast<tcflag_t>(ECHO);
            ::tcsetattr(STDIN_FILENO, TCSANOW, &noEcho);
        }

        int ch = 0;
        while ((ch = std::fgetc(stdin)) != EOF && ch != '\n' && ch != '\r')
            password.append(static_cast<char>(ch));

        if (hasTerm)
            ::tcsetattr(STDIN_FILENO, TCSANOW, &oldAttr);
#endif
        std::fprintf(stderr, "\n");
        std::fflush(stderr);
        return password;
    }

    String toPascalCase(StringView snake)
    {
        String out;
        bool upperNext = true;
        for (sizetype i = 0; i < snake.size(); ++i)
        {
            const char c = snake[i];
            if (c == '_' || c == '-')
            {
                upperNext = true;
                continue;
            }
            if (upperNext && c >= 'a' && c <= 'z')
                out.append(static_cast<char>(c - 'a' + 'A'));
            else
                out.append(c);
            upperNext = false;
        }
        return out;
    }

    String toCamelCase(StringView snake)
    {
        String p = toPascalCase(snake);
        if (!p.isEmpty() && p[0] >= 'A' && p[0] <= 'Z')
            p[0] = static_cast<char>(p[0] - 'A' + 'a');
        static const StringList keywords = {
            "and",
            "or",
            "not",
            "default",
            "delete",
            "new",
            "class",
            "struct",
            "operator",
            "register",
            "template",
            "typename",
            "namespace",
            "switch",
            "case"};
        if (keywords.contains(p))
            p.append('_');
        return p;
    }

    String singularize(String pascalName)
    {
        if (pascalName.endsWith("ies") && pascalName.size() > 3)
            return pascalName.left(pascalName.size() - 3) + "y";
        if (pascalName.endsWith("s") && !pascalName.endsWith("ss") && pascalName.size() > 1)
            return pascalName.left(pascalName.size() - 1);
        return pascalName + "Row";
    }

    String mapSqlTypeToCpp(StringView sqlType)
    {
        const String t = sqlType.toString().trimmed().toUpper();
        if (t.contains("BOOL"))
            return "bool";
        if (t.contains("DATETIME") || t.contains("TIMESTAMP"))
            return "DateTime";
        if (t == "DATE" || t.startsWith("DATE ") || t.startsWith("DATE("))
            return "Date";
        if (t == "TIME" || t.startsWith("TIME ") || t.startsWith("TIME(") || t.startsWith("TIMETZ"))
            return "Time";
        if (t.contains("INT"))
            return "int64";
        if (t.contains("REAL") || t.contains("FLOAT") || t.contains("DOUBLE") || t.contains("DEC") || t.contains("NUM"))
            return "double";
        if (t.contains("BLOB") || t.contains("BIN"))
            return "ByteArray";
        return "String";
    }

    String mapRecordGetter(StringView sqlName, StringView cppType)
    {
        if (cppType == "DateTime")
            return "r.dateTime(\"" + sqlName.toString() + "\")";
        if (cppType == "Date")
            return "r.date(\"" + sqlName.toString() + "\")";
        if (cppType == "Time")
            return "r.time(\"" + sqlName.toString() + "\")";
        if (cppType == "bool")
            return "r[\"" + sqlName.toString() + "\"].toBool()";
        if (cppType == "int64")
            return "r[\"" + sqlName.toString() + "\"].toLongLong()";
        if (cppType == "double")
            return "r[\"" + sqlName.toString() + "\"].toDouble()";
        if (cppType == "ByteArray")
            return "r[\"" + sqlName.toString() + "\"].toByteArray()";
        return "r[\"" + sqlName.toString() + "\"].toString()";
    }

    String defaultInitializer(StringView cppType)
    {
        if (cppType == "bool")
            return " = false";
        if (cppType == "int64")
            return " = 0";
        if (cppType == "double")
            return " = 0.0";
        return "";
    }
} // namespace

int main(int argc, char** argv)
{
    CoreApplication app(argc, argv);
    app.setApplicationName("kite_sql_gen");
    app.setApplicationVersion("0.1.0");

    CommandLineParser parser;
    parser.setApplicationDescription("Generator schematu SQL dla biblioteki Kite");
    parser.addHelpOption();
    parser.addOption({"driver", "Sterownik bazy (QSQLITE, QMYSQL, QPSQL)", "driver", "QSQLITE"});
    parser.addOption({"host", "Adres hosta bazy", "host", "127.0.0.1"});
    parser.addOption({"port", "Port bazy", "port", "3306"});
    parser.addOption({"db", "Nazwa bazy lub sciezka SQLite", "db", ""});
    parser.addOption({"user", "Uzytkownik bazy", "user", ""});
    parser.addOption({"pass", "Haslo bazy", "pass", ""});
    parser.addOption({"prompt-pass", "Wymus interaktywne pytanie o haslo na konsoli (bez echo)"});
    parser.addOption({"namespace", "Docelowa przestrzen nazw C++", "ns", "Db"});
    parser.addOption({"connection", "Domyslna nazwa polaczenia", "conn", "default"});
    parser.addOption({"init-sql", "Opcjonalny skrypt .sql inicjujacy tabele przed generowaniem", "sql", ""});
    parser.addOption({"migrations-dir", "Opcjonalny katalog z plikami migracji *.sql (np. 001_init.sql)", "dir", ""});
    parser.addOption({"out", "Wyjsciowy plik .h", "file", "DbSchema.h"});
    parser.process(app);

    const String driver = parser.value("driver").toUpper();
    const String dbName = parser.value("db");
    const String userName = parser.value("user");
    String password = parser.value("pass");
    const String nsName = parser.value("namespace");
    const String connName = parser.value("connection");
    const String initSqlPath = parser.value("init-sql");
    const String migrationsDirPath = parser.value("migrations-dir");
    const String outFile = parser.value("out");

    if (dbName.isEmpty())
    {
        cWarning("sql_gen") << "Brak wymaganego parametru --db";
        return 1;
    }

    const bool remoteSqlDriver = (driver != "QSQLITE" && driver != "SQLITE");
    const bool shouldPromptPass =
        parser.isSet("prompt-pass") || (!parser.isSet("pass") && remoteSqlDriver && !userName.isEmpty());
    if (shouldPromptPass && isInteractiveTerminal())
    {
        const String prompt = "Haslo dla " + (userName.isEmpty() ? String("bazy") : userName) + "@" + dbName + ": ";
        password = readPasswordHidden(prompt);
    }

    if (!SqlDatabase::addDatabase(
            driver,
            "gen",
            HostName{parser.value("host")},
            Port{parser.value("port").toInt()},
            DatabaseName{dbName},
            UserName{userName},
            Password{password}
        ))
    {
        cWarning("sql_gen") << "Nie udalo sie polaczyc z baza danych:" << dbName;
        return 1;
    }

    SqlDatabase db = SqlDatabase::database("gen");

    if (!initSqlPath.isEmpty())
    {
        File sqlFile(initSqlPath);
        if (!sqlFile.open(File::ReadOnly))
        {
            cWarning("sql_gen") << "Nie mozna otworzyc skryptu --init-sql:" << initSqlPath;
            return 1;
        }
        const String script = sqlFile.readAll();
        for (const String& stmt : Kite::SqlDetail::splitSqlStatements(script))
        {
            if (!db.exec(stmt))
            {
                cWarning("sql_gen") << "Blad wykonania SQL ze skryptu:" << db.lastError().text;
                return 1;
            }
        }
    }

    struct OwnedMigration
    {
        int64 version = 0;
        String fileName;
        String sql;
    };

    List<OwnedMigration> loadedMigrations;

    if (!migrationsDirPath.isEmpty())
    {
        Dir mDir(migrationsDirPath);
        if (!mDir.exists())
        {
            cWarning("sql_gen") << "Katalog --migrations-dir nie istnieje:" << migrationsDirPath;
            return 1;
        }
        StringList files = mDir.entryList(StringList{"*.sql"}, Dir::Files, Dir::Name);
        int64 fallbackVersion = 1;
        for (const String& fname : files)
        {
            int64 ver = 0;
            sizetype idx = 0;
            while (idx < fname.size() && fname[idx] >= '0' && fname[idx] <= '9')
            {
                ver = ver * 10 + (fname[idx] - '0');
                ++idx;
            }
            if (ver <= 0)
                ver = fallbackVersion;
            fallbackVersion = ver + 1;

            File mf(mDir.filePath(fname));
            if (!mf.open(File::ReadOnly))
            {
                cWarning("sql_gen") << "Nie mozna otworzyc pliku migracji:" << fname;
                return 1;
            }
            loadedMigrations.append({ver, fname, mf.readAll()});
        }

        List<SqlMigrationStep> steps;
        for (const auto& m : loadedMigrations)
            steps.append({m.version, m.sql});

        if (!db.migrate(steps))
        {
            cWarning("sql_gen") << "Blad wykonania migracji z --migrations-dir:" << db.lastError().text;
            return 1;
        }
    }

    StringList tables;

    if (driver.contains("SQLITE"))
    {
        SqlQuery q = db.select("SELECT name FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite_%' AND "
                               "name != '_kite_migrations' ORDER BY name");
        for (auto row : q.rows())
            tables.append(row["name"].toString());
    }
    else if (driver.contains("PSQL") || driver.contains("POSTGRES"))
    {
        SqlQuery q = db.select(
            "SELECT table_name FROM information_schema.tables WHERE table_schema = 'public' AND table_type = 'BASE TABLE' "
            "AND table_name != '_kite_migrations' ORDER BY table_name"
        );
        for (auto row : q.rows())
            tables.append(row["table_name"].toString());
    }
    else
    {
        SqlQuery q = db.select(
            "SELECT TABLE_NAME FROM INFORMATION_SCHEMA.TABLES WHERE TABLE_SCHEMA = ? AND TABLE_NAME != "
            "'_kite_migrations' ORDER BY TABLE_NAME",
            dbName
        );
        for (auto row : q.rows())
            tables.append(row["TABLE_NAME"].toString());
    }

    auto ensureIfNotExists = [](String ddl) -> String
    {
        ddl = ddl.trimmed();
        if (ddl.startsWith("CREATE TABLE ", CaseInsensitive) &&
            !ddl.startsWith("CREATE TABLE IF NOT EXISTS ", CaseInsensitive))
        {
            ddl = "CREATE TABLE IF NOT EXISTS " + ddl.mid(13);
        }
        return ddl;
    };

    String code;
    code.append("// Auto-generated file by kite_sql_gen — do not edit manually\n");
    code.append("#pragma once\n\n");
    code.append("#include <Kite/Sql.h>\n\n");
    code.append("namespace " + nsName + "\n{\n    using namespace Kite;\n\n");

    StringList generatedTableVars;

    for (const String& tbl : tables)
    {
        struct ColInfo
        {
            String sqlName;
            String cppName;
            String cppType;
            int timePrecision = -1;
        };

        List<ColInfo> cols;
        String createDdl;

        if (driver.contains("SQLITE"))
        {
            createDdl = ensureIfNotExists(
                db.scalar("SELECT sql FROM sqlite_master WHERE type = 'table' AND name = ?", tbl).toString()
            );
            SqlQuery pragma = db.select("PRAGMA table_info(" + Sql::ident(tbl).value + ")");
            for (auto r : pragma.rows())
            {
                const String cName = r["name"].toString();
                const String rawType = r["type"].toString();
                const String cppT = mapSqlTypeToCpp(rawType);
                const int prec = (cppT == "DateTime" || cppT == "Time")
                                     ? Kite::SqlDetail::parseTemporalPrecisionFromSqlType(rawType, driver)
                                     : -1;
                cols.append({cName, toCamelCase(cName), cppT, prec});
            }
        }
        else if (driver.contains("PSQL") || driver.contains("POSTGRES"))
        {
            SqlQuery cQuery = db.select(
                "SELECT column_name, data_type, datetime_precision, is_nullable, column_default "
                "FROM information_schema.columns "
                "WHERE table_schema = 'public' AND table_name = ? ORDER BY ordinal_position",
                tbl
            );
            StringList colDefs;
            for (auto r : cQuery.rows())
            {
                const String cName = r["column_name"].toString();
                const String dType = r["data_type"].toString();
                const bool notNull = (r["is_nullable"].toString().toUpper() == "NO");
                const String defVal = r["column_default"].toString();
                const String cppT = mapSqlTypeToCpp(dType);
                int prec = -1;
                if (cppT == "DateTime" || cppT == "Time")
                {
                    const Variant pv = r["datetime_precision"];
                    if (pv.isValid() && !pv.isNull() && !pv.toString().trimmed().isEmpty())
                    {
                        bool ok = false;
                        const int pVal = pv.toString().trimmed().toInt(&ok);
                        if (ok && pVal >= 0)
                            prec = pVal > 6 ? 6 : pVal;
                    }
                    if (prec < 0)
                        prec = Kite::SqlDetail::parseTemporalPrecisionFromSqlType(dType, driver);
                }
                cols.append({cName, toCamelCase(cName), cppT, prec});

                String colSql = Sql::ident(cName).value + " " + dType.toUpper();
                if (notNull)
                    colSql.append(" NOT NULL");
                if (!defVal.isEmpty() && !defVal.startsWith("nextval(", CaseInsensitive))
                    colSql.append(" DEFAULT " + defVal);
                colDefs.append(std::move(colSql));
            }
            if (!colDefs.isEmpty())
            {
                createDdl = "CREATE TABLE IF NOT EXISTS " + Sql::ident(tbl).value + " (" + colDefs.join(", ") + ")";
            }
        }
        else
        {
            SqlQuery showCreate = db.select("SHOW CREATE TABLE " + Sql::ident(tbl).value);
            if (!showCreate.rows().isEmpty())
                createDdl = ensureIfNotExists(showCreate.rows().first()[1].toString());
            SqlQuery cQuery = db.select(
                "SELECT COLUMN_NAME, DATA_TYPE FROM INFORMATION_SCHEMA.COLUMNS "
                "WHERE TABLE_SCHEMA = ? AND TABLE_NAME = ? ORDER BY ORDINAL_POSITION",
                dbName,
                tbl
            );
            for (auto r : cQuery.rows())
            {
                const String cName = r["COLUMN_NAME"].toString();
                cols.append({cName, toCamelCase(cName), mapSqlTypeToCpp(r["DATA_TYPE"].toString())});
            }
        }

        const String tablePascal = toPascalCase(tbl);
        const String rowStruct = singularize(tablePascal);
        const String patchStruct = rowStruct + "Patch";
        const String tableClass = tablePascal + "Table";
        generatedTableVars.append(tablePascal);

        // 1. Struktura rekordu (Row)
        code.append("    struct " + rowStruct + "\n    {\n");
        for (const auto& c : cols)
            code.append("        " + c.cppType + " " + c.cppName + defaultInitializer(c.cppType) + ";\n");
        code.append(
            "\n        static " + rowStruct + " fromSql(const SqlRecord& r)\n        {\n            return " +
            rowStruct + "{\n"
        );
        for (sizetype i = 0; i < cols.size(); ++i)
        {
            code.append("                " + mapRecordGetter(cols[i].sqlName, cols[i].cppType));
            code.append(i + 1 < cols.size() ? ",\n" : "\n");
        }
        code.append("            };\n        }\n    };\n\n");

        // 2. Struktura Patch dla insert({...}) i update({...})
        code.append("    struct " + patchStruct + "\n    {\n");
        for (const auto& c : cols)
            code.append("        std::optional<" + c.cppType + "> " + c.cppName + " = std::nullopt;\n");
        code.append("\n        List<Pair<StringView, Variant>> toFields() const\n        {\n");
        code.append("            List<Pair<StringView, Variant>> out;\n");
        for (const auto& c : cols)
        {
            String valExpr = "Variant(*" + c.cppName + ")";
            if (c.cppType == "DateTime" || c.cppType == "Time")
            {
                const int prec = c.timePrecision >= 0 ? c.timePrecision : 3;
                valExpr = "Sql::toSqlVariant(*" + c.cppName + ", " + String::number(prec) + ")";
            }
            else if (c.cppType == "Date")
            {
                valExpr = "Sql::toSqlVariant(*" + c.cppName + ")";
            }
            code.append(
                "            if (" + c.cppName + ".has_value()) out.append({\"" + c.sqlName + "\", " + valExpr + "});\n"
            );
        }
        code.append("            return out;\n        }\n    };\n\n");

        const String selectBuilderClass = tablePascal + "SelectBuilder";
        const String insertBuilderClass = tablePascal + "InsertBuilder";
        const String insertBatchClass = tablePascal + "InsertBatch";
        const String updateBuilderClass = tablePascal + "UpdateBuilder";

        // 3. Fluent SelectBuilder (d.select().kolumna1().kolumna2().where(...))
        code.append(
            "    struct " + selectBuilderClass + " : SqlSelectBuilder<" + rowStruct + ", " + selectBuilderClass +
            ">\n    {\n"
        );
        code.append("        using SqlSelectBuilder<" + rowStruct + ", " + selectBuilderClass + ">::SqlSelectBuilder;\n");
        for (const auto& c : cols)
        {
            code.append(
                "        " + selectBuilderClass + "& " + c.cppName + "() & { return column(SqlColumnRef{\"" + tbl +
                "\", \"" + c.sqlName + "\"}); }\n"
            );
            code.append(
                "        " + selectBuilderClass + " " + c.cppName +
                "() && { return std::move(*this).column(SqlColumnRef{\"" + tbl + "\", \"" + c.sqlName + "\"}); }\n"
            );
        }
        code.append("    };\n\n");

        // 4. Fluent InsertBuilder (d.insert().kolumna1(val).kolumna2(val);)
        code.append("    struct " + insertBuilderClass + " : SqlInsertBuilder<" + insertBuilderClass + ">\n    {\n");
        code.append("        using SqlInsertBuilder<" + insertBuilderClass + ">::SqlInsertBuilder;\n");
        for (const auto& c : cols)
        {
            code.append(
                "        " + insertBuilderClass + "& " + c.cppName + "(" + c.cppType + " val) & { return field(\"" +
                c.sqlName + "\", Variant(std::move(val))); }\n"
            );
            code.append(
                "        " + insertBuilderClass + " " + c.cppName + "(" + c.cppType +
                " val) && { return std::move(*this).field(\"" + c.sqlName + "\", Variant(std::move(val))); }\n"
            );
        }
        code.append("    };\n\n");

        // 4b. Standalone batch outside a transaction (auto rows = d.rows().col1(val).row()...;)
        code.append("    struct " + insertBatchClass + " : SqlInsertBatch<" + insertBatchClass + ">\n    {\n");
        code.append("        using SqlInsertBatch<" + insertBatchClass + ">::SqlInsertBatch;\n");
        for (const auto& c : cols)
        {
            code.append(
                "        " + insertBatchClass + "& " + c.cppName + "(" + c.cppType + " val) & { return field(\"" +
                c.sqlName + "\", Variant(std::move(val))); }\n"
            );
            code.append(
                "        " + insertBatchClass + " " + c.cppName + "(" + c.cppType +
                " val) && { return std::move(*this).field(\"" + c.sqlName + "\", Variant(std::move(val))); }\n"
            );
        }
        code.append("    };\n\n");

        // 5. Fluent UpdateBuilder (d.update().kolumna1(val).where(...);)
        code.append("    struct " + updateBuilderClass + " : SqlUpdateBuilder<" + updateBuilderClass + ">\n    {\n");
        code.append("        using SqlUpdateBuilder<" + updateBuilderClass + ">::SqlUpdateBuilder;\n");
        for (const auto& c : cols)
        {
            code.append(
                "        " + updateBuilderClass + "& " + c.cppName + "(" + c.cppType + " val) & { return field(\"" +
                c.sqlName + "\", Variant(std::move(val))); }\n"
            );
            code.append(
                "        " + updateBuilderClass + " " + c.cppName + "(" + c.cppType +
                " val) && { return std::move(*this).field(\"" + c.sqlName + "\", Variant(std::move(val))); }\n"
            );
        }
        code.append("    };\n\n");

        // 6. Obiekt tabeli z polami SqlColumn<T> oraz wbudowanym DDL CREATE TABLE
        code.append(
            "    struct " + tableClass + " : SqlTableBase<" + tableClass + ", " + rowStruct + ", " + patchStruct +
            ">\n    {\n"
        );
        code.append("        using Base = SqlTableBase<" + tableClass + ", " + rowStruct + ", " + patchStruct + ">;\n");
        code.append("        using Base::select;\n");
        code.append("        using Base::insert;\n");
        code.append("        using Base::update;\n\n");
        code.append("        static constexpr StringView createTableSql = R\"sql(" + createDdl + ")sql\";\n");
        code.append("        static StringList columnNames()\n        {\n            return {");
        for (sizetype i = 0; i < cols.size(); ++i)
        {
            code.append("\"" + cols[i].sqlName + "\"");
            if (i + 1 < cols.size())
                code.append(", ");
        }
        code.append("};\n        }\n\n");
        code.append(
            "        constexpr " + tableClass + "() noexcept : Base(\"" + tbl + "\", \"" + connName + "\") {}\n\n"
        );
        code.append(
            "        " + selectBuilderClass + " select() const { return " + selectBuilderClass +
            "(m_connectionName.toString(), m_validatedTable, {}, m_txSlot.get()); }\n"
        );
        code.append(
            "        " + insertBuilderClass + " insert() const { return " + insertBuilderClass +
            "(m_connectionName.toString(), m_tableName.toString(), {}, m_txSlot.get()); }\n"
        );
        code.append("        " + insertBatchClass + " rows() const noexcept { return " + insertBatchClass + "{}; }\n");
        code.append(
            "        " + updateBuilderClass + " update() const { return " + updateBuilderClass +
            "(m_connectionName.toString(), m_tableName.toString(), {}, m_txSlot.get()); }\n\n"
        );
        for (const auto& c : cols)
            code.append(
                "        SqlColumn<" + c.cppType + "> " + c.cppName + "{\"" + c.sqlName + "\", \"" + tbl + "\"};\n"
            );
        code.append("\n        struct Alias : SqlTableAlias<" + tableClass + ">\n        {\n");
        code.append(
            "            constexpr Alias(const " + tableClass + "& base, StringView aliasName) noexcept\n"
            "                : SqlTableAlias<" + tableClass + ">(base, aliasName) {}\n"
        );
        for (const auto& c : cols)
            code.append(
                "            SqlColumn<" + c.cppType + "> " + c.cppName + "{baseTable()." + c.cppName +
                ".validatedName, validatedAlias()};\n"
            );
        code.append("        };\n");
        code.append("    };\n\n");
        code.append("    inline constexpr " + tableClass + " " + tablePascal + "{};\n\n");
    }

    code.append("    inline bool createAllTables(StringView connectionName = \"" + connName + "\")\n    {\n");
    if (generatedTableVars.isEmpty())
    {
        code.append("        (void)connectionName;\n        return true;\n");
    }
    else
    {
        code.append("        return ");
        for (sizetype i = 0; i < generatedTableVars.size(); ++i)
        {
            if (i > 0)
                code.append(" &&\n               ");
            code.append(generatedTableVars[i] + ".on(connectionName).createTable()");
        }
        code.append(";\n");
    }
    code.append("    }\n\n");

    code.append("    inline bool verifyAllTables(StringView connectionName = \"" + connName + "\")\n    {\n");
    if (generatedTableVars.isEmpty())
    {
        code.append("        (void)connectionName;\n        return true;\n");
    }
    else
    {
        code.append("        return SqlDatabase::database(connectionName).verifyTables(");
        for (sizetype i = 0; i < generatedTableVars.size(); ++i)
        {
            if (i > 0)
                code.append(", ");
            code.append(generatedTableVars[i]);
        }
        code.append(");\n");
    }
    code.append("    }\n\n");

    if (!loadedMigrations.isEmpty())
    {
        code.append("    inline bool migrate(StringView connectionName = \"" + connName + "\")\n    {\n");
        code.append("        return SqlDatabase::database(connectionName).migrate({\n");
        for (sizetype i = 0; i < loadedMigrations.size(); ++i)
        {
            code.append(
                "            {" + String::number(loadedMigrations[i].version) + ", R\"sql(" +
                loadedMigrations[i].sql.trimmed() + ")sql\"}"
            );
            code.append(i + 1 < loadedMigrations.size() ? ",\n" : "\n");
        }
        code.append("        });\n    }\n\n");
    }

    code.append("} // namespace " + nsName + "\n");

    // Write only when content has changed (avoids unnecessary CMake rebuilds)
    File existing(outFile);
    if (existing.exists() && existing.open(File::ReadOnly))
    {
        if (existing.readAll() == code)
            return 0;
        existing.close();
    }

    File out(outFile);
    if (!out.open(File::WriteOnly))
    {
        cWarning("sql_gen") << "Nie mozna zapisac pliku:" << outFile;
        return 1;
    }
    out.write(code);
    return 0;
}
