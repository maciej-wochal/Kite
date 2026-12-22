#include "SqlTestModels.h"
#include "TestAssert.h"


void runTypedDslTests()
{
#ifdef KITE_ENABLE_SQLITE
    const String dbPath1 = Dir::tempPath() + "/kite_dsl_srv1.db";
    const String dbPath2 = Dir::tempPath() + "/kite_dsl_srv2.db";
    File::remove(dbPath1);
    File::remove(dbPath2);

    assert(SqlDatabase::addDatabase("QSQLITE", DatabaseName{dbPath1}));
    assert(SqlDatabase::addDatabase("QSQLITE", "srv2", DatabaseName{dbPath2}));

    SqlDatabase db1 = SqlDatabase::database();
    SqlDatabase db2 = SqlDatabase::database("srv2");

    assert(db1.exec(
        "CREATE TABLE groups (id INTEGER PRIMARY KEY AUTOINCREMENT, title TEXT NOT NULL, enabled INTEGER NOT NULL)"
    ));
    assert(db1.exec("CREATE TABLE devices (id INTEGER PRIMARY KEY AUTOINCREMENT, group_id INTEGER NOT NULL, name TEXT "
                    "NOT NULL, port INTEGER NOT NULL, active INTEGER NOT NULL)"));
    assert(db2.exec("CREATE TABLE devices (id INTEGER PRIMARY KEY AUTOINCREMENT, group_id INTEGER NOT NULL, name TEXT "
                    "NOT NULL, port INTEGER NOT NULL, active INTEGER NOT NULL)"));

    auto g = TestDb::Groups;
    auto d = TestDb::Devices;

    // 1. Insertion via designated initializers
    assert(g.insert({.title = "Hala A", .enabled = true}));
    assert(g.insert({.title = "Magazyn", .enabled = false}));

    assert(d.insert({.groupId = 1, .name = "PLC-01", .port = 502, .active = true}));
    assert(d.insert({.groupId = 1, .name = "PLC-02", .port = 503, .active = true}));
    assert(d.insert({.groupId = 1, .name = "RTU-03", .port = 0, .active = true}));
    assert(d.insert({.groupId = 2, .name = "PLC-99", .port = 502, .active = true}));

    // 2. Compound conditions (and / or / not), .like(), .desc(), typed row[d.name] lookup, and range-for loop
    {
        StringList names;
        List<int64> ports;
        for (auto row : d.select()
                            .where(d.active == true && d.name.like("%PLC%") && !(d.port == 0))
                            .orderBy(d.name.desc())
                            .limit(10))
        {
            names.append(row[d.name]);
            ports.append(row[d.port]);
        }
        assert(names.size() == 3);
        assert(names[0] == "PLC-99" && ports[0] == 502);
        assert(names[1] == "PLC-02" && ports[1] == 503);
        assert(names[2] == "PLC-01" && ports[2] == 502);
    }

    // 3. Subquery in .in(...) and .toList() / .as() mapping
    {
        auto enabledGroups = g.select(g.id).where(g.enabled == true);
        const auto activeInEnabled =
            d.select().where(d.groupId.in(enabledGroups) && d.port != 0).orderBy(d.name).toList();

        assert(activeInEnabled.size() == 2);
        assert(activeInEnabled[0].name == "PLC-01");
        assert(activeInEnabled[1].name == "PLC-02");

        StringList directNames;
        for (auto dev : d.select().where(d.active == true && d.groupId == 1).orderBy(d.name).toList())
            directNames.append(dev.name);
        assert(directNames.size() == 3);
    }

    // 4. JOIN between Devices and Groups (including disambiguating identically named columns d.id vs g.id)
    {
        auto joined =
            d.select(d.id, d.name, g.id, g.title).join(g, d.groupId == g.id).where(g.enabled == true && d.port == 503);

        const auto firstMatch = joined.exec();
        assert(firstMatch.rowCount() == 1);
        const auto& rec = firstMatch.rows().first();
        assert(rec[d.id] == 2);
        assert(rec[g.id] == 1);
        assert(rec[d.name] == "PLC-02");
        assert(rec[g.title] == "Hala A");
    }

    // 5. Updating via update({...}) and deleting via remove()
    {
        assert(d.update({.active = false}).where(d.name == "PLC-02"));
        const auto updated = d.select().where(d.name == "PLC-02").first();
        assert(updated.has_value() && !updated->active);

        assert(d.remove().where(d.port == 0));
        assert(db1.scalar("SELECT COUNT(*) FROM devices").toInt() == 3);
    }

    // 6. Switching servers sharing the same schema via .on("srv2")
    {
        assert(d.on("srv2").insert({.groupId = 1, .name = "SRV2-PLC", .port = 1502, .active = true}));
        const auto srv2Rows = d.on("srv2").select().where(d.active == true).as();
        assert(srv2Rows.size() == 1);
        assert(srv2Rows.first().name == "SRV2-PLC");
        assert(srv2Rows.first().port == 1502);
    }

    // 7. Schema migrations db.migrate(...) — multiple statements in one transaction + atomic rollback on error
    {
        const String migDbPath = Dir::tempPath() + "/kite_sql_migrations_test.db";
        File::remove(migDbPath);
        assert(SqlDatabase::addDatabase("QSQLITE", "mig", DatabaseName{migDbPath}));
        SqlDatabase mdb = SqlDatabase::database("mig");
        assert(mdb.schemaVersion() == 0);

        // Version 1: multiple semicolon-separated SQL statements (including semicolons inside string literals) in one transaction
        assert(mdb.migrate(
            {{1,
              R"(
                CREATE TABLE sensors (id INTEGER PRIMARY KEY AUTOINCREMENT, label TEXT NOT NULL);
                CREATE INDEX idx_sensors_label ON sensors(label);
                INSERT INTO sensors (label) VALUES ('A;B');
             )"}}
        ));
        assert(mdb.schemaVersion() == 1);
        assert(mdb.scalar("SELECT label FROM sensors WHERE id = 1").toString() == "A;B");

        // Version 2 with an error in the second statement -> entire step (including ALTER TABLE) must roll back!
        const bool failedMig = mdb.migrate(
            {{2,
              R"(
                ALTER TABLE sensors ADD COLUMN unit TEXT DEFAULT 'C';
                INSERT INTO non_existent_table VALUES (123);
             )"}}
        );
        assert(!failedMig);
        assert(mdb.schemaVersion() == 1);
        assert(mdb.scalar("SELECT COUNT(*) FROM pragma_table_info('sensors') WHERE name = 'unit'").toInt() == 0);

        // Valid version 2 (step 1 is skipped, only version 2 runs)
        assert(mdb.migrate(
            {{1, "SELECT 1;"},
             {2,
              R"(
                ALTER TABLE sensors ADD COLUMN unit TEXT DEFAULT 'C';
                UPDATE sensors SET unit = 'bar' WHERE id = 1;
             )"}}
        ));
        assert(mdb.schemaVersion() == 2);
        assert(mdb.scalar("SELECT unit FROM sensors WHERE id = 1").toString() == "bar");

        SqlDatabase::removeDatabase("mig");
        File::remove(migDbPath);
    }

    // 8. Fluent Typed DSL (d.select().name().port(), d.insert().name(...), d.update().port(...).where(...)),
    //    declarative db.transaction({ ... }) with multi-database nesting and SAVEPOINT
    {
        d.insert().groupId(1).name("FLUENT-01").port(8080).active(true);
        d.update().port(8443).where(d.name == "FLUENT-01");

        StringList fluentNames;
        List<int64> fluentPorts;
        for (auto row : d.select().name().port().where(d.active == true && d.port > 8000))
        {
            fluentNames.append(row[d.name]);
            fluentPorts.append(row[d.port]);
        }
        assert(fluentNames.size() == 1);
        assert(fluentNames[0] == "FLUENT-01");
        assert(fluentPorts[0] == 8443);

        const bool batchOk = db1.transaction({
            d.insert().groupId(1).name("BATCH-LOCAL").port(9001).active(true),
            d.update().active(false).where(d.name == "FLUENT-01"),
            db2.transaction({
                d.insert().groupId(1).name("BATCH-REMOTE").port(9002).active(true)
            })
        });
        assert(batchOk);
        assert(db1.scalar("SELECT COUNT(*) FROM devices WHERE name = 'BATCH-LOCAL'").toInt() == 1);
        assert(db2.scalar("SELECT COUNT(*) FROM devices WHERE name = 'BATCH-REMOTE'").toInt() == 1);

        const bool batchFail = db1.transaction({
            d.insert().groupId(1).name("SHOULD-ROLLBACK").port(9999).active(true),
            d.update().port(1)
        });
        assert(!batchFail);
        assert(db1.scalar("SELECT COUNT(*) FROM devices WHERE name = 'SHOULD-ROLLBACK'").toInt() == 0);

        auto txOuter = SqlTransaction().on(db1);
        assert(txOuter.isActive());
        txOuter(d).insert().groupId(1).name("TX-OUTER").port(7001).active(true);
        {
            SqlTransaction txInner(db1);
            assert(txInner.isActive());
            txInner(d).insert().groupId(1).name("TX-INNER-RB").port(7002).active(true);
            assert(txInner.rollback());
        }
        assert(txOuter.commit());
        assert(db1.scalar("SELECT COUNT(*) FROM devices WHERE name = 'TX-OUTER'").toInt() == 1);
        assert(db1.scalar("SELECT COUNT(*) FROM devices WHERE name = 'TX-INNER-RB'").toInt() == 0);

        const String tinyDbPath = Dir::tempPath() + "/kite_sql_tiny_pool.db";
        File::remove(tinyDbPath);
        assert(SqlDatabase::addDatabase(
            "QSQLITE", "tiny_pool", DatabaseName{tinyDbPath}, PoolSize{1, 1}, AcquireTimeout{Milliseconds(60)}
        ));
        SqlTransaction holdSlot("tiny_pool");
        assert(holdSlot.isActive());
        bool workerFailedWithTimeout = false;
        auto worker = Thread::create([&](Thread&) {
            SqlQuery blockedQuery("tiny_pool");
            const bool ok = blockedQuery.exec("SELECT 1");
            workerFailedWithTimeout = (!ok && blockedQuery.lastError().type == SqlError::ConnectionError);
        });
        worker->start();
        worker->wait();
        assert(workerFailedWithTimeout);
        holdSlot.rollback();
        SqlDatabase::removeDatabase("tiny_pool");
        File::remove(tinyDbPath);
    }

    SqlDatabase::removeDatabase();
    SqlDatabase::removeDatabase("srv2");
    File::remove(dbPath1);
    File::remove(dbPath2);

    // 9. Scenario A: single database without connection name ("default") -> zero-config
    {
        const String pDefault = Dir::tempPath() + "/kite_dsl_single_default.db";
        File::remove(pDefault);
        assert(SqlDatabase::addDatabase("QSQLITE", DatabaseName{pDefault}));
        SqlDatabase dbDef = SqlDatabase::database();
        assert(dbDef.exec("CREATE TABLE devices (id INTEGER PRIMARY KEY AUTOINCREMENT, group_id INTEGER NOT NULL, name "
                          "TEXT NOT NULL, port INTEGER NOT NULL, active INTEGER NOT NULL)"));

        assert(d.insert().groupId(1).name("DEF-01").port(502).active(true));
        assert(d.select().where(d.name == "DEF-01").as().size() == 1);

        SqlDatabase::removeDatabase();
        File::remove(pDefault);
    }

    // 10. Scenario B: single database with custom connection name (shorthand SqlDatabase::database("QSQLITE", "solo_named", pNamed))
    //     -> automatic fallback for "default" without explicitly calling dbNamed(...)
    {
        const String pNamed = Dir::tempPath() + "/kite_dsl_single_named.db";
        File::remove(pNamed);
        SqlDatabase dbNamed = SqlDatabase::database("QSQLITE", "solo_named", pNamed);
        assert(dbNamed.isValid() && dbNamed.isOpen());
        assert(dbNamed.exec("CREATE TABLE devices (id INTEGER PRIMARY KEY AUTOINCREMENT, group_id INTEGER NOT NULL, name "
                            "TEXT NOT NULL, port INTEGER NOT NULL, active INTEGER NOT NULL)"));

        assert(d.insert().groupId(1).name("SOLO-01").port(502).active(true));
        assert(d.select().where(d.name == "SOLO-01").as().size() == 1);

        SqlDatabase::removeDatabase("solo_named");
        File::remove(pNamed);
    }

    // 11. Scenario C: 2 databases with the same schema (shorthand SqlDatabase::database("QSQLITE", name, path)),
    //     migrations and schemaVersion mismatch detection, manually added NOT NULL column without DEFAULT,
    //     nested transactions, and protection against connection mix-ups
    {
        const String pPrimary = Dir::tempPath() + "/kite_dsl_two_same_primary.db";
        const String pReplica = Dir::tempPath() + "/kite_dsl_two_same_replica.db";
        const String pBroken = Dir::tempPath() + "/kite_dsl_two_broken_schema.db";
        File::remove(pPrimary);
        File::remove(pReplica);
        File::remove(pBroken);

        SqlDatabase dbPrimary = SqlDatabase::database("QSQLITE", "primary", pPrimary);
        SqlDatabase dbReplica = SqlDatabase::database("QSQLITE", "replica", pReplica);
        SqlDatabase dbBroken = SqlDatabase::database("QSQLITE", "broken_srv", pBroken);
        assert(dbPrimary.isValid() && dbReplica.isValid() && dbBroken.isValid());

        const List<SqlMigrationStep> v1Steps = {
            {1,
             "CREATE TABLE devices (id INTEGER PRIMARY KEY AUTOINCREMENT, group_id INTEGER NOT NULL, name TEXT NOT "
             "NULL UNIQUE, port INTEGER NOT NULL, active INTEGER NOT NULL);"}
        };
        assert(dbPrimary.migrate(v1Steps));
        assert(dbReplica.migrate(v1Steps));
        assert(dbPrimary.schemaVersion() == dbReplica.schemaVersion());

        // Database "broken_srv" has not been migrated (version 0 != 1)
        assert(dbBroken.schemaVersion() == 0);
        assert(dbPrimary.schemaVersion() != dbBroken.schemaVersion());
        assert(!dbBroken.verifyTables(d));

        assert(dbBroken.exec("CREATE TABLE devices (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL)"));

        assert(dbPrimary.verifyTables(d));
        assert(dbReplica.verifyTables(d));
        assert(!dbBroken.verifyTables(d));
        assert(dbBroken.lastError().isValid());

        {
            auto ambiguousInsert = d.insert().groupId(1).name("AMBIGUOUS").port(502).active(true);
            assert(!ambiguousInsert.exec());
            assert(ambiguousInsert.lastError().type == SqlError::ConnectionError);
            assert(ambiguousInsert.lastError().text.contains("Ambiguous"));
        }

        const bool syncOk = dbPrimary.transaction({
            dbReplica.transaction({
                d.insert().groupId(1).name("SYNC-PLC-01").port(502).active(true),
                d.insert().groupId(1).name("SYNC-PLC-02").port(503).active(true)
            }),
            d.insert().groupId(1).name("SYNC-PLC-01").port(502).active(true),
            d.insert().groupId(1).name("SYNC-PLC-02").port(503).active(true)
        });
        assert(syncOk);
        assert(dbPrimary.scalar("SELECT COUNT(*) FROM devices").toInt() == 2);
        assert(dbReplica.scalar("SELECT COUNT(*) FROM devices").toInt() == 2);

        const bool syncFail = dbPrimary.transaction({
            dbReplica.transaction({
                d.insert().groupId(1).name("SYNC-PLC-01").port(502).active(true)
            }),
            d.insert().groupId(1).name("SHOULD-NOT-COMMIT-ON-PRIMARY").port(504).active(true)
        });
        assert(!syncFail);
        assert(dbPrimary.scalar("SELECT COUNT(*) FROM devices WHERE name = 'SHOULD-NOT-COMMIT-ON-PRIMARY'").toInt() == 0);

        const bool wrongConnInsideTx = dbPrimary.transaction({
            dbReplica.transaction({
                dbPrimary(d).insert().groupId(1).name("WRONG-CONN").port(505).active(true)
            })
        });
        assert(!wrongConnInsideTx);
        assert(dbReplica.scalar("SELECT COUNT(*) FROM devices WHERE name = 'WRONG-CONN'").toInt() == 0);

        SqlCommand brokenSchemaTx = dbPrimary.transaction({
            dbBroken.transaction({
                d.insert().groupId(1).name("BROKEN-TARGET").port(502).active(true)
            }),
            d.insert().groupId(1).name("BROKEN-SOURCE").port(502).active(true)
        });
        assert(!brokenSchemaTx.ok());
        assert(brokenSchemaTx.lastError().type == SqlError::StatementError);
        assert(dbPrimary.scalar("SELECT COUNT(*) FROM devices WHERE name = 'BROKEN-SOURCE'").toInt() == 0);

        // Simulate manual schema drift by an administrator on dbReplica: extra NOT NULL column without DEFAULT
        // (SQLite disallows ALTER TABLE ADD COLUMN NOT NULL without DEFAULT on non-empty tables, while MySQL/Postgres allow it)
        assert(dbReplica.exec("DROP TABLE devices"));
        assert(dbReplica.exec(
            "CREATE TABLE devices (id INTEGER PRIMARY KEY AUTOINCREMENT, group_id INTEGER NOT NULL, name TEXT NOT "
            "NULL UNIQUE, port INTEGER NOT NULL, active INTEGER NOT NULL, department TEXT NOT NULL)"
        ));
        SqlCommand manualAlterTx = dbPrimary.transaction({
            dbReplica.transaction({
                d.insert().groupId(1).name("MANUAL-ALTER-PLC").port(502).active(true)
            }),
            d.insert().groupId(1).name("MANUAL-ALTER-PLC").port(502).active(true)
        });
        assert(!manualAlterTx.ok());
        assert(manualAlterTx.lastError().type == SqlError::StatementError);
        assert(manualAlterTx.lastError().text.contains("NOT NULL"));
        assert(dbPrimary.scalar("SELECT COUNT(*) FROM devices WHERE name = 'MANUAL-ALTER-PLC'").toInt() == 0);

        SqlDatabase::removeDatabase("primary");
        SqlDatabase::removeDatabase("replica");
        SqlDatabase::removeDatabase("broken_srv");
        File::remove(pPrimary);
        File::remove(pReplica);
        File::remove(pBroken);
    }
#endif

    extern void runTypedDslDialectAndMultiDbTests();
    runTypedDslDialectAndMultiDbTests();
}

