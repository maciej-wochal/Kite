#include "SqlTestModels.h"
#include "TestAssert.h"

void runTypedDslDialectAndMultiDbTests()
{
#ifdef KITE_ENABLE_SQLITE
    TestDb::DevicesTable d{};
    // 12. Scenario D: 2 databases with differing schemas and colliding table name ("users" in both, different columns)
    {
        struct AppUserRow
        {
            int64 id = 0;
            String email;
            static AppUserRow fromSql(const SqlRecord& r) { return {r["id"].toLongLong(), r["email"].toString()}; }
        };
        struct AppUserPatch
        {
            std::optional<String> email;
            List<Pair<StringView, Variant>> toFields() const
            {
                List<Pair<StringView, Variant>> out;
                if (email)
                    out.append({"email", Variant(*email)});
                return out;
            }
        };
        struct AppUsersTable : SqlTableBase<AppUsersTable, AppUserRow, AppUserPatch>
        {
            using Base = SqlTableBase<AppUsersTable, AppUserRow, AppUserPatch>;
            static StringList columnNames() { return {"id", "email"}; }
            constexpr AppUsersTable() noexcept : Base("users", "app_db") {}
            SqlColumn<int64> id{"id", "users"};
            SqlColumn<String> email{"email", "users"};
        };

        struct AuditUserRow
        {
            int64 id = 0;
            String username;
            int64 loginCount = 0;
            static AuditUserRow fromSql(const SqlRecord& r)
            {
                return {r["id"].toLongLong(), r["username"].toString(), r["login_count"].toLongLong()};
            }
        };
        struct AuditUserPatch
        {
            std::optional<String> username;
            std::optional<int64> loginCount;
            List<Pair<StringView, Variant>> toFields() const
            {
                List<Pair<StringView, Variant>> out;
                if (username)
                    out.append({"username", Variant(*username)});
                if (loginCount)
                    out.append({"login_count", Variant(*loginCount)});
                return out;
            }
        };
        struct AuditUsersTable : SqlTableBase<AuditUsersTable, AuditUserRow, AuditUserPatch>
        {
            using Base = SqlTableBase<AuditUsersTable, AuditUserRow, AuditUserPatch>;
            static StringList columnNames() { return {"id", "username", "login_count"}; }
            constexpr AuditUsersTable() noexcept : Base("users", "audit_db") {}
            SqlColumn<int64> id{"id", "users"};
            SqlColumn<String> username{"username", "users"};
            SqlColumn<int64> loginCount{"login_count", "users"};
        };

        constexpr AppUsersTable appUsers{};
        constexpr AuditUsersTable auditUsers{};

        const String pApp = Dir::tempPath() + "/kite_dsl_collision_app.db";
        const String pAudit = Dir::tempPath() + "/kite_dsl_collision_audit.db";
        File::remove(pApp);
        File::remove(pAudit);

        assert(SqlDatabase::addDatabase("QSQLITE", "app_db", DatabaseName{pApp}));
        assert(SqlDatabase::addDatabase("QSQLITE", "audit_db", DatabaseName{pAudit}));

        SqlDatabase dbApp = SqlDatabase::database("app_db");
        SqlDatabase dbAudit = SqlDatabase::database("audit_db");

        assert(dbApp.exec("CREATE TABLE users (id INTEGER PRIMARY KEY AUTOINCREMENT, email TEXT NOT NULL)"));
        assert(dbAudit.exec(
            "CREATE TABLE users (id INTEGER PRIMARY KEY AUTOINCREMENT, username TEXT NOT NULL, login_count INTEGER NOT NULL)"
        ));

        assert(dbApp.verifyTables(appUsers));
        assert(dbAudit.verifyTables(auditUsers));
        assert(!dbAudit.verifyTables(appUsers));
        assert(!dbApp.verifyTables(auditUsers));

        assert(appUsers.insert({.email = "jan@example.com"}));
        assert(auditUsers.insert({.username = "jkowalski", .loginCount = 7}));

        const auto appList = appUsers.select().where(appUsers.email == "jan@example.com").toList();
        const auto auditList = auditUsers.select().where(auditUsers.loginCount >= 5).toList();
        assert(appList.size() == 1 && appList[0].email == "jan@example.com");
        assert(auditList.size() == 1 && auditList[0].username == "jkowalski" && auditList[0].loginCount == 7);

        SqlDatabase::removeDatabase("app_db");
        SqlDatabase::removeDatabase("audit_db");
        File::remove(pApp);
        File::remove(pAudit);
    }

    // 13. .count(), .exists(), .orIgnore(), fluent .row(), and insertBatch(...) in nested transactions
    {
        const String pBatch1 = Dir::tempPath() + "/kite_dsl_batch_primary.db";
        const String pBatch2 = Dir::tempPath() + "/kite_dsl_batch_replica.db";
        File::remove(pBatch1);
        File::remove(pBatch2);

        SqlDatabase dbB1 = SqlDatabase::database("QSQLITE", "b_primary", pBatch1);
        SqlDatabase dbB2 = SqlDatabase::database("QSQLITE", "b_replica", pBatch2);
        assert(dbB1.isValid() && dbB2.isValid());

        const String ddl = "CREATE TABLE devices (id INTEGER PRIMARY KEY AUTOINCREMENT, group_id INTEGER NOT NULL, "
                           "name TEXT NOT NULL UNIQUE, port INTEGER NOT NULL, active INTEGER NOT NULL)";
        assert(dbB1.exec(ddl));
        assert(dbB2.exec(ddl));

        // 1) Fluent .row() + .orIgnore() without calling .exec() (RAII execution in destructor)
        d.on("b_primary")
            .insert()
            .groupId(1)
            .name("PLC-01")
            .port(502)
            .active(true)
            .row()
            .groupId(1)
            .name("PLC-02")
            .port(503)
            .active(true)
            .row()
            .groupId(1)
            .name("PLC-01") // duplicate -> skipped by orIgnore()
            .port(999)
            .active(false)
            .orIgnore();

        assert(d.on("b_primary").select().count() == 2);
        assert(d.on("b_primary").select().where(d.port == 503).count() == 1);
        assert(d.on("b_primary").select().where(d.name == "PLC-02").exists());
        assert(!d.on("b_primary").select().where(d.name == "NON-EXISTENT").exists());

        // 2) Defining a batch BEFORE transaction using d.rows() syntax (including range-for over Map)
        const Map<String, int64> extraDevices = {
            {"PLC-02", 503}, // already exists in dbB1 -> orIgnore()
            {"PLC-03", 504},
            {"RTU-04", 505}
        };

        auto rows = d.rows();
        for (const auto& [devName, devPort] : extraDevices)
        {
            rows.groupId(1).name(devName).port(devPort).active(devName != "RTU-04").row();
        }
        assert(rows.rowCount() == 3);

        const bool batchSyncOk = dbB1.transaction({
            dbB2.transaction({
                d.insertBatch(rows).orIgnore()
            }),
            d.insertBatch(rows).orIgnore()
        });
        assert(batchSyncOk);
        assert(d.on("b_primary").select().count() == 4);
        assert(d.on("b_replica").select().count() == 3);
        assert(d.on("b_primary").select().where(d.active == true).count() == 3);

        // 3) UPSERT: .onConflict(col1, col2).doUpdate(col3, col4), .doNothing(), and .groupBy()/.having()/.paginate()
        {
            const String pUpsert = Dir::tempPath() + "/kite_dsl_upsert_agg.db";
            File::remove(pUpsert);
            SqlDatabase dbUp = SqlDatabase::database("QSQLITE", "upsert_db", pUpsert);
            assert(dbUp.isValid());
            assert(dbUp.exec(
                "CREATE TABLE devices (id INTEGER PRIMARY KEY AUTOINCREMENT, group_id INTEGER NOT NULL, "
                "name TEXT NOT NULL, port INTEGER NOT NULL, active INTEGER NOT NULL, UNIQUE(group_id, name))"
            ));

            auto initialRows = d.rows()
                .groupId(1).name("PLC-01").port(502).active(false).row()
                .groupId(1).name("PLC-02").port(503).active(true).row()
                .groupId(2).name("RTU-01").port(601).active(true);
            assert(d.on("upsert_db").insertBatch(initialRows));

            // Conflict on composite key (groupId, name): update multiple columns (port, active)
            auto upsertRows = d.rows()
                .groupId(1).name("PLC-01").port(1502).active(true).row() // conflict -> updates port and active
                .groupId(2).name("RTU-02").port(602).active(true);       // new record
            assert(d.on("upsert_db").insertBatch(upsertRows).onConflict(d.groupId, d.name).doUpdate(d.port, d.active));

            const auto plc01 = d.on("upsert_db").select().where(d.groupId == 1 && d.name == "PLC-01").first();
            assert(plc01.has_value() && plc01->port == 1502 && plc01->active);

            // Conflict on composite key with .doNothing() (skips duplicate without changing port)
            auto dupRow = d.rows().groupId(1).name("PLC-01").port(9999).active(false);
            assert(d.on("upsert_db").insertBatch(dupRow).onConflict(d.groupId, d.name).doNothing());
            const auto plc01AfterIgnore = d.on("upsert_db").select().where(d.groupId == 1 && d.name == "PLC-01").first();
            assert(plc01AfterIgnore.has_value() && plc01AfterIgnore->port == 1502);

            // GROUP BY + HAVING + SQL aggregates
            SqlQuery grpQ = d.on("upsert_db")
                .select(d.groupId, SqlCount().as("cnt"), SqlAvg(d.port).as("avg_port"))
                .groupBy(d.groupId)
                .having(SqlCount() >= 2)
                .orderBy(d.groupId)
                .exec();
            assert(!grpQ.lastError().isValid());
            assert(grpQ.rowCount() == 2);
            assert(grpQ.rows()[0]["group_id"].toInt() == 1);
            assert(grpQ.rows()[0]["cnt"].toInt() == 2);

            // Pagination (page 1 and page 2, 2 records each)
            const auto page1 = d.on("upsert_db").select().orderBy(d.id).paginate(1, 2).toList();
            const auto page2 = d.on("upsert_db").select().orderBy(d.id).paginate(2, 2).toList();
            assert(page1.size() == 2 && page2.size() == 2);
            assert(page1[0].id != page2[0].id);

            // Keyset pagination (.after(...) and .before(...)) by name (alphabetical order: PLC-01, PLC-02, RTU-01, RTU-02)
            const auto afterPlc01 = d.on("upsert_db").select().after(d.name, "PLC-01").limit(2).toList();
            assert(afterPlc01.size() == 2);
            assert(afterPlc01[0].name == "PLC-02" && afterPlc01[1].name == "RTU-01");

            const auto beforeRtu02 = d.on("upsert_db").select().before(d.name, "RTU-02").limit(2).toList();
            assert(beforeRtu02.size() == 2);
            assert(beforeRtu02[0].name == "PLC-02" && beforeRtu02[1].name == "RTU-01");

            // .distinct() at start and end of query chain + COUNT(DISTINCT ...)
            assert(d.on("upsert_db").select(d.groupId).count() == 4);
            assert(d.on("upsert_db").select(d.groupId).distinct().count() == 2);
            assert(d.on("upsert_db").select(d.groupId, d.active).distinct().count() == 2);

            const auto distinctGroupsEarly = d.on("upsert_db").select(d.groupId).distinct().orderBy(d.groupId).exec();
            assert(distinctGroupsEarly.rowCount() == 2);
            assert(distinctGroupsEarly.rows()[0]["group_id"].toInt() == 1);
            assert(distinctGroupsEarly.rows()[1]["group_id"].toInt() == 2);

            const auto distinctGroupsLate = d.on("upsert_db").select(d.groupId).orderBy(d.groupId).distinct().exec();
            assert(distinctGroupsLate.rowCount() == 2);
            assert(distinctGroupsLate.rows()[0]["group_id"].toInt() == 1);
            assert(distinctGroupsLate.rows()[1]["group_id"].toInt() == 2);

            // RETURNING on INSERT / UPDATE / DELETE
            auto retBuilder = d.on("upsert_db").insert()
                .groupId(3).name("GW-01").port(8080).active(true)
                .returning(d.id, d.name);
            assert(retBuilder.exec());
            assert(retBuilder.returnedRows().size() == 1);
            assert(retBuilder.returnedRows()[0]["name"].toString() == "GW-01");
            assert(retBuilder.returnedRows()[0]["id"].toLongLong() > 0);

            auto updBuilder = d.on("upsert_db").update()
                .port(9090)
                .where(d.name == "GW-01")
                .returning(d.id, d.name, d.port);
            assert(updBuilder.exec());
            assert(updBuilder.returnedRows().size() == 1);
            assert(updBuilder.returnedRows()[0]["port"].toInt() == 9090);

            auto delBuilder = d.on("upsert_db").remove()
                .where(d.name == "GW-01")
                .returning(d.name);
            assert(delBuilder.exec());
            assert(delBuilder.returnedRows().size() == 1);
            assert(delBuilder.returnedRows()[0]["name"].toString() == "GW-01");
            assert(!d.on("upsert_db").select().where(d.name == "GW-01").exists());

            // Subqueries: notIn(subquery), SqlExists / SqlNotExists, and scalar comparisons (port > AVG(port))
            const auto group2Ids = d.on("upsert_db").select(d.id).where(d.groupId == 2);
            const auto notGroup2 = d.on("upsert_db").select().where(d.id.notIn(group2Ids)).orderBy(d.id).toList();
            assert(notGroup2.size() == 2);
            assert(notGroup2[0].name == "PLC-01" && notGroup2[1].name == "PLC-02");

            const auto aboveAvgPort = d.on("upsert_db").select()
                .where(d.port > d.on("upsert_db").select(SqlAvg(d.port)))
                .orderBy(d.port)
                .toList();
            assert(aboveAvgPort.size() == 1);
            assert(aboveAvgPort[0].name == "PLC-01");

            assert(
                d.on("upsert_db").select()
                    .where(SqlExists(d.on("upsert_db").select(d.id).where(d.groupId == 2 && d.active == true)))
                    .exists()
            );

            // SqlWith CTAD: automatic row type deduction (DeviceRow) without explicit <DeviceRow>
            SqlWith activeDevices("active_devices", d.on("upsert_db").select().where(d.active == true));
            const auto cteHighPort = activeDevices.select()
                .where(activeDevices(d.port) > 1000)
                .orderBy(activeDevices(d.name))
                .toList();
            assert(cteHighPort.size() == 1);
            assert(cteHighPort[0].name == "PLC-01");
            assert(cteHighPort[0].port == 1502);
            assert(
                d.on("upsert_db").select()
                    .where(SqlNotExists(d.on("upsert_db").select(d.id).where(d.groupId == 999)))
                    .count() == 4
            );

            // CTE (SqlWith — WITH ... AS (...) SELECT ...): automatic name + typed columns without raw strings
            const SqlWith activeDevs(
                d.on("upsert_db").select(d.id, d.groupId, d.name, d.port).where(d.active == true && d.port >= 502)
            );
            const auto cteGroupCounts = activeDevs.select(activeDevs(d.groupId), SqlCount())
                .groupBy(activeDevs(d.groupId))
                .orderBy(activeDevs(d.groupId))
                .exec();
            assert(cteGroupCounts.rowCount() == 2);
            assert(cteGroupCounts.rows()[0]["group_id"].toInt() == 1);
            assert(cteGroupCounts.rows()[0]["count"].toInt() == 2);
            assert(cteGroupCounts.rows()[1]["group_id"].toInt() == 2);
            assert(cteGroupCounts.rows()[1]["count"].toInt() == 2);
            assert(activeDevs.select().where(activeDevs(d.port) > 1000).count() == 1);

            const SqlWith highPortDevs(
                "high_port_devs",
                activeDevs.select(activeDevs(d.id), activeDevs(d.name))
                    .where(activeDevs(d.port) > 1000)
            );
            const auto chainedCteRows = d.on("upsert_db").select(d.name)
                .with(activeDevs)
                .with(highPortDevs)
                .where(d.id.in(highPortDevs.select(highPortDevs(d.id))))
                .toList();
            assert(chainedCteRows.size() == 1);
            assert(chainedCteRows[0].name == "PLC-01");

            SqlDatabase::removeDatabase("upsert_db");
            File::remove(pUpsert);
        }

        // 4) Placeholder conversion '?' -> '$1, $2...' for PostgreSQL + SQL verification for UPSERT / ON CONFLICT / RETURNING on QPSQL
        {
            const String rawSql = "SELECT * FROM devices WHERE name = ? AND note != 'czy? tak ''?''' AND \"col?\" = ? AND port > ?";
            const String pgSql = Kite::SqlDetail::convertQuestionMarksToPgParams(rawSql);
            assert(
                pgSql == "SELECT * FROM devices WHERE name = $1 AND note != 'czy? tak ''?''' AND \"col?\" = $2 AND port > $3"
            );

            static StringList capturedPgSql;
            static List<List<Variant>> capturedPgParams;
            capturedPgSql.clear();
            capturedPgParams.clear();

            class MockPostgresDriver final : public SqlDriverConnection
            {
            public:
                bool open(const SqlConnectOptions&, SqlError&) override { return true; }
                void close() override {}
                bool isOpen() const override { return true; }
                bool ping() override { return true; }
                bool beginTransaction(SqlError&) override { return true; }
                bool commitTransaction(SqlError&) override { return true; }
                bool rollbackTransaction(SqlError&) override { return true; }

                SqlExecutionResult execute(StringView sql, const List<Variant>& params) override
                {
                    capturedPgSql.append(Kite::SqlDetail::convertQuestionMarksToPgParams(sql));
                    capturedPgParams.append(params);
                    SqlExecutionResult res;
                    res.ok = true;
                    SqlRecord rec;
                    rec.append("id", Variant(int64(42)));
                    rec.append("name", Variant("GW-PG"));
                    res.rows.append(std::move(rec));
                    res.lastInsertId = Variant(int64(42));
                    return res;
                }
            };

            SqlDatabase::registerDriver("QPSQL_MOCK", []() { return std::make_unique<MockPostgresDriver>(); });
            assert(SqlDatabase::addDatabase("QPSQL_MOCK", "pg_mock_conn", DatabaseName{"mock_pg"}));

            auto pgUpsert = d.on("pg_mock_conn").insert()
                .groupId(1).name("GW-PG").port(5432).active(true)
                .onConflict(d.name).doUpdate(d.port, d.active)
                .returning(d.id, d.name);
            assert(pgUpsert.exec());
            assert(pgUpsert.returnedRows().size() == 1);
            assert(pgUpsert.returnedRows()[0]["id"].toLongLong() == 42);
            assert(capturedPgSql.size() == 1);
            assert(
                capturedPgSql[0] ==
                "INSERT INTO devices (group_id, name, port, active) VALUES ($1, $2, $3, $4) "
                "ON CONFLICT(name) DO UPDATE SET port = excluded.port, active = excluded.active "
                "RETURNING devices.id, devices.name"
            );
            assert(capturedPgParams[0].size() == 4);

            assert(
                d.on("pg_mock_conn").insert()
                    .groupId(1).name("GW-PG").port(5432).active(true)
                    .onConflictDoNothing()
            );
            assert(capturedPgSql.size() == 2);
            assert(
                capturedPgSql[1] ==
                "INSERT INTO devices (group_id, name, port, active) VALUES ($1, $2, $3, $4) "
                "ON CONFLICT DO NOTHING"
            );

            auto pgUpd = d.on("pg_mock_conn").update()
                .port(5433)
                .where(d.name == "GW-PG")
                .returning(d.id, d.name);
            assert(pgUpd.exec());
            assert(pgUpd.returnedRows().size() == 1);
            assert(
                capturedPgSql[2] ==
                "UPDATE devices SET port = $1 WHERE devices.name = $2 RETURNING devices.id, devices.name"
            );

            // 4b) Complex PostgreSQL queries (QPSQL_MOCK): self-join with table.as("alias"), multiple aliases, CTE, IN subquery, DELETE RETURNING
            {
                struct EmployeesPgTbl : SqlTableBase<EmployeesPgTbl, SqlRecord, SqlRecord>
                {
                    constexpr EmployeesPgTbl() noexcept : SqlTableBase("employees", "pg_mock_conn") {}
                    SqlColumn<int> id{"id", "employees"};
                    SqlColumn<String> name{"name", "employees"};
                    SqlColumn<int> managerId{"manager_id", "employees"};
                    SqlColumn<String> dept{"dept", "employees"};

                    struct Alias : SqlTableAlias<EmployeesPgTbl>
                    {
                        constexpr Alias(const EmployeesPgTbl& base, StringView aliasName) noexcept
                            : SqlTableAlias<EmployeesPgTbl>(base, aliasName)
                        {
                        }
                        SqlColumn<int> id{baseTable().id.validatedName, validatedAlias()};
                        SqlColumn<String> name{baseTable().name.validatedName, validatedAlias()};
                        SqlColumn<int> managerId{baseTable().managerId.validatedName, validatedAlias()};
                        SqlColumn<String> dept{baseTable().dept.validatedName, validatedAlias()};
                    };
                };
                static constexpr EmployeesPgTbl empPg{};

                const auto e = empPg.as("e");
                const auto m = empPg.as("m");
                const auto seniorCte = SqlWith(
                    "senior_mgrs",
                    empPg.select(empPg.id).where(empPg.dept == String("R&D")),
                    "pg_mock_conn"
                );

                const auto pgComplex = e.select(e.name, m.name)
                    .with(seniorCte)
                    .leftJoin(m, e.managerId == m.id && m.dept == String("Engineering"))
                    .where(e.id >= 10 && m.id.in(seniorCte.select(seniorCte.col<int>("id"))))
                    .orderBy(e.id.asc())
                    .limit(25);
                const auto pgRes = pgComplex.exec();
                assert(pgRes.rowCount() == 1);
                assert(
                    capturedPgSql[3] ==
                    "WITH senior_mgrs AS (SELECT employees.id FROM employees WHERE employees.dept = $1) "
                    "SELECT e.name, m.name FROM employees e "
                    "LEFT JOIN employees m ON (e.manager_id = m.id AND m.dept = $2) "
                    "WHERE (e.id >= $3 AND m.id IN (SELECT senior_mgrs.id FROM senior_mgrs)) "
                    "ORDER BY e.id ASC LIMIT $4"
                );
                assert(capturedPgParams[3].size() == 4);
                assert(capturedPgParams[3][0].toString() == "R&D");
                assert(capturedPgParams[3][1].toString() == "Engineering");
                assert(capturedPgParams[3][2].toInt() == 10);
                assert(capturedPgParams[3][3].toInt() == 25);

                auto pgDel = d.on("pg_mock_conn").remove()
                    .where(d.name == "GW-PG" && d.port == 5433)
                    .returning(d.id, d.name);
                assert(pgDel.exec());
                assert(
                    capturedPgSql[4] ==
                    "DELETE FROM devices WHERE (devices.name = $1 AND devices.port = $2) RETURNING devices.id, devices.name"
                );
                assert(capturedPgParams[4].size() == 2);
                assert(capturedPgParams[4][0].toString() == "GW-PG");
                assert(capturedPgParams[4][1].toInt() == 5433);
            }

            SqlDatabase::removeDatabase("pg_mock_conn");
        }

        // 5) MySQL / MariaDB dialect tests (QMYSQL_MOCK): ON DUPLICATE KEY UPDATE, INSERT IGNORE, self-join via table.as("alias"), CTE, parameterized JOIN
        {
            static StringList capturedMysqlSql;
            static List<List<Variant>> capturedMysqlParams;
            capturedMysqlSql.clear();
            capturedMysqlParams.clear();

            class MockMysqlDriver final : public SqlDriverConnection
            {
            public:
                bool open(const SqlConnectOptions&, SqlError&) override { return true; }
                void close() override {}
                bool isOpen() const override { return true; }
                bool ping() override { return true; }
                bool beginTransaction(SqlError&) override { return true; }
                bool commitTransaction(SqlError&) override { return true; }
                bool rollbackTransaction(SqlError&) override { return true; }

                SqlExecutionResult execute(StringView sql, const List<Variant>& params) override
                {
                    capturedMysqlSql.append(sql.toString());
                    capturedMysqlParams.append(params);
                    SqlExecutionResult res;
                    res.ok = true;
                    res.lastInsertId = Variant(int64(77));
                    return res;
                }
            };

            SqlDatabase::registerDriver("QMYSQL_MOCK", []() { return std::make_unique<MockMysqlDriver>(); });
            assert(SqlDatabase::addDatabase("QMYSQL_MOCK", "mysql_mock_conn", DatabaseName{"mock_mysql"}));

            // UPSERT -> ON DUPLICATE KEY UPDATE
            auto myUpsert = d.on("mysql_mock_conn").insert()
                .groupId(2).name("GW-MY").port(3306).active(true)
                .onConflict(d.name).doUpdate(d.port, d.active);
            assert(myUpsert.exec());
            assert(
                capturedMysqlSql[0] ==
                "INSERT INTO devices (group_id, name, port, active) VALUES (?, ?, ?, ?) "
                "ON DUPLICATE KEY UPDATE port = VALUES(port), active = VALUES(active)"
            );
            assert(capturedMysqlParams[0].size() == 4);
            assert(capturedMysqlParams[0][0].toInt() == 2);
            assert(capturedMysqlParams[0][1].toString() == "GW-MY");
            assert(capturedMysqlParams[0][2].toInt() == 3306);
            assert(capturedMysqlParams[0][3].toBool() == true);

            // INSERT IGNORE -> onConflictDoNothing
            assert(
                d.on("mysql_mock_conn").insert()
                    .groupId(2).name("GW-MY").port(3306).active(true)
                    .onConflictDoNothing()
            );
            assert(
                capturedMysqlSql[1] ==
                "INSERT IGNORE INTO devices (group_id, name, port, active) VALUES (?, ?, ?, ?)"
            );

            // Self-join z wielokrotnymi aliasami + CTE + podzapytanie IN w dialekcie MySQL
            struct NodesMyTbl : SqlTableBase<NodesMyTbl, SqlRecord, SqlRecord>
            {
                constexpr NodesMyTbl() noexcept : SqlTableBase("nodes", "mysql_mock_conn") {}
                SqlColumn<int> id{"id", "nodes"};
                SqlColumn<String> label{"label", "nodes"};
                SqlColumn<int> parentId{"parent_id", "nodes"};
                SqlColumn<bool> online{"online", "nodes"};

                struct Alias : SqlTableAlias<NodesMyTbl>
                {
                    constexpr Alias(const NodesMyTbl& base, StringView aliasName) noexcept
                        : SqlTableAlias<NodesMyTbl>(base, aliasName)
                    {
                    }
                    SqlColumn<int> id{baseTable().id.validatedName, validatedAlias()};
                    SqlColumn<String> label{baseTable().label.validatedName, validatedAlias()};
                    SqlColumn<int> parentId{baseTable().parentId.validatedName, validatedAlias()};
                    SqlColumn<bool> online{baseTable().online.validatedName, validatedAlias()};
                };
            };
            static constexpr NodesMyTbl nodesMy{};
            const auto child = nodesMy.as("c");
            const auto parent = nodesMy.as("p");
            const auto root = nodesMy.as("r");

            const auto onlineRoots = SqlWith(
                "online_roots",
                nodesMy.select(nodesMy.id).where(nodesMy.online == true),
                "mysql_mock_conn"
            );

            auto myJoinQ = child.select(child.label, parent.label, root.label)
                .with(onlineRoots)
                .join(parent, child.parentId == parent.id && parent.online == true)
                .leftJoin(root, parent.parentId == root.id)
                .where(root.id.in(onlineRoots.select(onlineRoots.col<int>("id"))) && child.id > 5)
                .orderBy(child.id.asc())
                .limit(10);
            assert(myJoinQ.exec().rowCount() == 0);
            assert(
                capturedMysqlSql[2] ==
                "WITH online_roots AS (SELECT nodes.id FROM nodes WHERE nodes.online = ?) "
                "SELECT c.label, p.label, r.label FROM nodes c "
                "JOIN nodes p ON (c.parent_id = p.id AND p.online = ?) "
                "LEFT JOIN nodes r ON p.parent_id = r.id "
                "WHERE (r.id IN (SELECT online_roots.id FROM online_roots) AND c.id > ?) "
                "ORDER BY c.id ASC LIMIT ?"
            );
            assert(capturedMysqlParams[2].size() == 4);
            assert(capturedMysqlParams[2][0].toBool() == true);
            assert(capturedMysqlParams[2][1].toBool() == true);
            assert(capturedMysqlParams[2][2].toInt() == 5);
            assert(capturedMysqlParams[2][3].toInt() == 10);

            SqlDatabase::removeDatabase("mysql_mock_conn");
        }

        SqlDatabase::removeDatabase("b_primary");
        SqlDatabase::removeDatabase("b_replica");
        File::remove(pBatch1);
        File::remove(pBatch2);
    }
#endif
}

