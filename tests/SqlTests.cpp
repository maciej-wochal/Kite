#include <Kite/Kite.h>

#include "TestAssert.h"
#include <optional>

namespace
{
    struct DeviceRow
    {
        int id = 0;
        String name;
        bool active = false;

        static DeviceRow fromSql(const SqlRecord& r)
        {
            return DeviceRow{r["id"].toInt(), r["name"].toString(), r["active"].toBool()};
        }
    };

    AtomicInt gFlakyOpenCount{0};
    AtomicInt gFlakyExecCount{0};

    class MockFlakyDriver final : public SqlDriverConnection
    {
    public:
        bool open(const SqlConnectOptions&, SqlError&) override
        {
            m_open = true;
            m_generation = gFlakyOpenCount.fetch_add(1) + 1;
            return true;
        }

        void close() override
        {
            m_open = false;
        }

        bool isOpen() const override
        {
            return m_open;
        }

        bool ping() override
        {
            return m_open;
        }

        SqlExecutionResult execute(StringView, const List<Variant>&) override
        {
            const int callNum = gFlakyExecCount.fetch_add(1) + 1;
            SqlExecutionResult res;
            if (m_generation == 1 && callNum == 1)
            {
                m_open = false;
                res.error.type = SqlError::StatementError;
                res.error.nativeErrorCode = 2006;
                res.error.text = "MySQL server has gone away";
                res.error.connectionLost = true;
                return res;
            }
            res.ok = true;
            SqlRecord rec;
            rec.append("gen", Variant(m_generation));
            res.rows.append(std::move(rec));
            return res;
        }

        bool beginTransaction(SqlError&) override
        {
            return true;
        }

        bool commitTransaction(SqlError&) override
        {
            return true;
        }

        bool rollbackTransaction(SqlError&) override
        {
            return true;
        }

    private:
        bool m_open = false;
        int m_generation = 0;
    };
} // namespace

int main()
{
#ifdef KITE_ENABLE_SQLITE
    const String dbPath = Dir::tempPath() + "/kite_sql_test.db";
    File::remove(dbPath);

    assert(SqlDatabase::addDatabase(
        "QSQLITE",
        DatabaseName{dbPath},
        PoolSize{1, 4},
        MaxIdleTime{Minutes(10)},
        MaxConnectionLifetime{Hours(1)},
        Timeout{Seconds(3)}
    ));

    SqlDatabase db = SqlDatabase::database();
    assert(db.isValid() && db.isOpen());

    assert(db.exec("CREATE TABLE devices ("
                   "id INTEGER PRIMARY KEY AUTOINCREMENT, "
                   "name TEXT NOT NULL, "
                   "role TEXT NOT NULL, "
                   "active INTEGER NOT NULL, "
                   "note TEXT)"));

    {
        const std::optional<String> notePresent("Sala A");
        const std::optional<String> noteEmpty = std::nullopt;
        const String maliciousName = "Sensor' OR '1'='1";

        SqlQuery q;
        assert(
            q.insert("devices", {{"name", "PLC-01"}, {"role", "controller"}, {"active", true}, {"note", notePresent}})
        );
        assert(q.insert("devices", {{"name", "RTU-02"}, {"role", "sensor"}, {"active", true}, {"note", noteEmpty}}));
        assert(q.insert("devices", {{"name", maliciousName}, {"role", "sensor"}, {"active", false}, {"note", nullptr}})
        );

        assert(db.scalar("SELECT COUNT(*) FROM devices").toInt() == 3);
    }

    {
        const List<int> ids{1, 2, 3};
        SqlQuery q;
        q << "SELECT id, name, active FROM devices WHERE id IN " << ids << " AND active = " << true;
        q.orderBy("id", DescendingOrder);
        q.limit(10);

        List<DeviceRow> fetched;
        for (const auto& row : q)
            fetched.append(row.to<DeviceRow>());
        assert(fetched.size() == 2);
        assert(fetched[0].id == 2 && fetched[0].name == "RTU-02" && fetched[0].active);
        assert(fetched[1].id == 1 && fetched[1].name == "PLC-01" && fetched[1].active);

        const auto typedList = q.as<DeviceRow>();
        assert(typedList.size() == 2);

        const JsonArray jsonRows = db.queryJson("SELECT id, name FROM devices WHERE active = ? ORDER BY id ASC", 1);
        assert(jsonRows.size() == 2);
        assert(jsonRows[0].toObject().value("name").toString() == "PLC-01");
    }

    {
        SqlQuery bad;
        bad << "SELECT * FROM " << Sql::ident("devices; DROP TABLE devices") << " WHERE id = " << 1;
        assert(!bad.exec());
        assert(bad.lastError().isValid());
        assert(db.scalar("SELECT COUNT(*) FROM devices").toInt() == 3);
    }

    {
        {
            SqlTransaction tx;
            assert(tx.isActive());
            assert(db.exec("DELETE FROM devices"));
            assert(db.scalar("SELECT COUNT(*) FROM devices").toInt() == 0);
        }
        assert(db.scalar("SELECT COUNT(*) FROM devices").toInt() == 3);

        {
            SqlTransaction tx;
            SqlQuery upd;
            assert(upd.update("devices", {{"active", 1}}, "id = ?", 3));
            assert(tx.commit());
        }
        assert(db.scalar("SELECT COUNT(*) FROM devices WHERE active = ?", 1).toInt() == 3);
    }

    SqlDatabase::removeDatabase();
    File::remove(dbPath);
#endif

    {
        gFlakyOpenCount.store(0);
        gFlakyExecCount.store(0);
        SqlDatabase::registerDriver("QFLAKY", []() { return std::make_unique<MockFlakyDriver>(); });
        assert(SqlDatabase::addDatabase("QFLAKY", "flaky", PoolSize{1, 2}, RetryForever{true}));

        SqlDatabase flakyDb("flaky");
        const Variant gen = flakyDb.scalar("SELECT 1");
        assert(gen.toInt() == 2);
        assert(gFlakyOpenCount.load() == 2);
        assert(gFlakyExecCount.load() == 2);

        SqlDatabase::removeDatabase("flaky");
    }

    void runTypedDslTests();
    runTypedDslTests();

    void runSecurityAndComplexDslTests();
    runSecurityAndComplexDslTests();

    return 0;
}

namespace TestDb
{
    struct Group
    {
        int64 id = 0;
        String title;
        bool enabled = false;

        static Group fromSql(const SqlRecord& r)
        {
            return Group{r["id"].toLongLong(), r["title"].toString(), r["enabled"].toBool()};
        }
    };

    struct GroupPatch
    {
        std::optional<int64> id = std::nullopt;
        std::optional<String> title = std::nullopt;
        std::optional<bool> enabled = std::nullopt;

        List<Pair<StringView, Variant>> toFields() const
        {
            List<Pair<StringView, Variant>> out;
            if (id.has_value())
                out.append({"id", Variant(*id)});
            if (title.has_value())
                out.append({"title", Variant(*title)});
            if (enabled.has_value())
                out.append({"enabled", Variant(*enabled)});
            return out;
        }
    };

    struct GroupsTable : SqlTableBase<GroupsTable, Group, GroupPatch>
    {
        constexpr GroupsTable() noexcept : SqlTableBase("groups", "default") {}

        SqlColumn<int64> id{"id", "groups"};
        SqlColumn<String> title{"title", "groups"};
        SqlColumn<bool> enabled{"enabled", "groups"};
    };

    inline constexpr GroupsTable Groups{};

    struct Device
    {
        int64 id = 0;
        int64 groupId = 0;
        String name;
        int64 port = 0;
        bool active = false;

        static Device fromSql(const SqlRecord& r)
        {
            return Device{
                r["id"].toLongLong(),
                r["group_id"].toLongLong(),
                r["name"].toString(),
                r["port"].toLongLong(),
                r["active"].toBool()};
        }
    };

    struct DevicePatch
    {
        std::optional<int64> id = std::nullopt;
        std::optional<int64> groupId = std::nullopt;
        std::optional<String> name = std::nullopt;
        std::optional<int64> port = std::nullopt;
        std::optional<bool> active = std::nullopt;

        List<Pair<StringView, Variant>> toFields() const
        {
            List<Pair<StringView, Variant>> out;
            if (id.has_value())
                out.append({"id", Variant(*id)});
            if (groupId.has_value())
                out.append({"group_id", Variant(*groupId)});
            if (name.has_value())
                out.append({"name", Variant(*name)});
            if (port.has_value())
                out.append({"port", Variant(*port)});
            if (active.has_value())
                out.append({"active", Variant(*active)});
            return out;
        }
    };

    struct DevicesSelectBuilder : SqlSelectBuilder<Device, DevicesSelectBuilder>
    {
        using SqlSelectBuilder<Device, DevicesSelectBuilder>::SqlSelectBuilder;
        DevicesSelectBuilder& id() & { return column(SqlColumnRef{"devices", "id"}); }
        DevicesSelectBuilder id() && { return std::move(*this).column(SqlColumnRef{"devices", "id"}); }
        DevicesSelectBuilder& groupId() & { return column(SqlColumnRef{"devices", "group_id"}); }
        DevicesSelectBuilder groupId() && { return std::move(*this).column(SqlColumnRef{"devices", "group_id"}); }
        DevicesSelectBuilder& name() & { return column(SqlColumnRef{"devices", "name"}); }
        DevicesSelectBuilder name() && { return std::move(*this).column(SqlColumnRef{"devices", "name"}); }
        DevicesSelectBuilder& port() & { return column(SqlColumnRef{"devices", "port"}); }
        DevicesSelectBuilder port() && { return std::move(*this).column(SqlColumnRef{"devices", "port"}); }
        DevicesSelectBuilder& active() & { return column(SqlColumnRef{"devices", "active"}); }
        DevicesSelectBuilder active() && { return std::move(*this).column(SqlColumnRef{"devices", "active"}); }
    };

    struct DevicesInsertBuilder : SqlInsertBuilder<DevicesInsertBuilder>
    {
        using SqlInsertBuilder<DevicesInsertBuilder>::SqlInsertBuilder;
        DevicesInsertBuilder& id(int64 v) & { return field("id", Variant(v)); }
        DevicesInsertBuilder id(int64 v) && { return std::move(*this).field("id", Variant(v)); }
        DevicesInsertBuilder& groupId(int64 v) & { return field("group_id", Variant(v)); }
        DevicesInsertBuilder groupId(int64 v) && { return std::move(*this).field("group_id", Variant(v)); }
        DevicesInsertBuilder& name(String v) & { return field("name", Variant(std::move(v))); }
        DevicesInsertBuilder name(String v) && { return std::move(*this).field("name", Variant(std::move(v))); }
        DevicesInsertBuilder& port(int64 v) & { return field("port", Variant(v)); }
        DevicesInsertBuilder port(int64 v) && { return std::move(*this).field("port", Variant(v)); }
        DevicesInsertBuilder& active(bool v) & { return field("active", Variant(v)); }
        DevicesInsertBuilder active(bool v) && { return std::move(*this).field("active", Variant(v)); }
    };

    struct DevicesInsertBatch : SqlInsertBatch<DevicesInsertBatch>
    {
        using SqlInsertBatch<DevicesInsertBatch>::SqlInsertBatch;
        DevicesInsertBatch& id(int64 v) & { return field("id", Variant(v)); }
        DevicesInsertBatch id(int64 v) && { return std::move(*this).field("id", Variant(v)); }
        DevicesInsertBatch& groupId(int64 v) & { return field("group_id", Variant(v)); }
        DevicesInsertBatch groupId(int64 v) && { return std::move(*this).field("group_id", Variant(v)); }
        DevicesInsertBatch& name(String v) & { return field("name", Variant(std::move(v))); }
        DevicesInsertBatch name(String v) && { return std::move(*this).field("name", Variant(std::move(v))); }
        DevicesInsertBatch& port(int64 v) & { return field("port", Variant(v)); }
        DevicesInsertBatch port(int64 v) && { return std::move(*this).field("port", Variant(v)); }
        DevicesInsertBatch& active(bool v) & { return field("active", Variant(v)); }
        DevicesInsertBatch active(bool v) && { return std::move(*this).field("active", Variant(v)); }
    };

    struct DevicesUpdateBuilder : SqlUpdateBuilder<DevicesUpdateBuilder>
    {
        using SqlUpdateBuilder<DevicesUpdateBuilder>::SqlUpdateBuilder;
        DevicesUpdateBuilder& groupId(int64 v) & { return field("group_id", Variant(v)); }
        DevicesUpdateBuilder groupId(int64 v) && { return std::move(*this).field("group_id", Variant(v)); }
        DevicesUpdateBuilder& name(String v) & { return field("name", Variant(std::move(v))); }
        DevicesUpdateBuilder name(String v) && { return std::move(*this).field("name", Variant(std::move(v))); }
        DevicesUpdateBuilder& port(int64 v) & { return field("port", Variant(v)); }
        DevicesUpdateBuilder port(int64 v) && { return std::move(*this).field("port", Variant(v)); }
        DevicesUpdateBuilder& active(bool v) & { return field("active", Variant(v)); }
        DevicesUpdateBuilder active(bool v) && { return std::move(*this).field("active", Variant(v)); }
    };

    struct DevicesTable : SqlTableBase<DevicesTable, Device, DevicePatch>
    {
        using Base = SqlTableBase<DevicesTable, Device, DevicePatch>;
        using Base::select;
        using Base::insert;
        using Base::update;

        static StringList columnNames()
        {
            return {"id", "group_id", "name", "port", "active"};
        }

        constexpr DevicesTable() noexcept : Base("devices", "default") {}
        DevicesSelectBuilder select() const
        {
            return DevicesSelectBuilder(m_connectionName.toString(), m_tableName.toString(), {}, m_txSlot.get());
        }
        DevicesInsertBuilder insert() const
        {
            return DevicesInsertBuilder(m_connectionName.toString(), m_tableName.toString(), {}, m_txSlot.get());
        }
        DevicesInsertBatch rows() const noexcept
        {
            return DevicesInsertBatch{};
        }
        DevicesUpdateBuilder update() const
        {
            return DevicesUpdateBuilder(m_connectionName.toString(), m_tableName.toString(), {}, m_txSlot.get());
        }

        SqlColumn<int64> id{"id", "devices"};
        SqlColumn<int64> groupId{"group_id", "devices"};
        SqlColumn<String> name{"name", "devices"};
        SqlColumn<int64> port{"port", "devices"};
        SqlColumn<bool> active{"active", "devices"};
    };

    inline constexpr DevicesTable Devices{};
} // namespace TestDb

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

void runSecurityAndComplexDslTests()
{
    using namespace Kite;
    // 1. Identifier validation and rejection of disallowed characters / SQL injection
    {
        constexpr SqlValidatedIdent validCol("user_id");
        constexpr SqlValidatedIdent validQualCol("u.user_id");
        constexpr SqlValidatedIdent badCol1("user_id; DROP TABLE users");
        constexpr SqlValidatedIdent badCol2("123invalid");
        constexpr SqlValidatedIdent badCol3("users..id");
        static_assert(validCol.isValid());
        static_assert(validQualCol.isValid());
        static_assert(!badCol1.isValid());
        static_assert(!badCol2.isValid());
        static_assert(!badCol3.isValid());
        assert(badCol1.view().isEmpty());

        constexpr SqlValidatedTableRef validTbl("users");
        constexpr SqlValidatedTableRef validTblAlias("users u");
        constexpr SqlValidatedTableRef validSchemaAlias("public.orders o");
        constexpr SqlValidatedTableRef badTbl1("users u extra");
        constexpr SqlValidatedTableRef badTbl2("users; DROP TABLE users");
        static_assert(validTbl.isValid());
        static_assert(validTblAlias.isValid());
        static_assert(validSchemaAlias.isValid());
        static_assert(!badTbl1.isValid());
        static_assert(!badTbl2.isValid());
        assert(badTbl1.view().isEmpty());
    }

    // 2. Copying and moving SqlExpr (inline buffer <= 4 and heap transition > 4)
    {
        SqlColumn<int> c1("c1", "t");
        SqlColumn<int> c2("c2", "t");
        SqlColumn<String> c3("c3", "t");
        SqlColumn<double> c4("c4", "t");
        SqlColumn<int> c5("c5", "t");
        SqlColumn<int> c6("c6", "t");

        // Inline (<= 4 parameters): copy + move + operator!
        SqlExpr eInline = (c1 == 10 && c2 != 20) || !(c3 == String("abc"));
        SqlExpr eInlineCopy = eInline;
        SqlExpr eInlineMoved = std::move(eInlineCopy);
        assert(eInlineMoved.params().size() == 3);
        assert(eInlineMoved.params()[0].toInt() == 10);
        assert(eInlineMoved.params()[1].toInt() == 20);
        assert(eInlineMoved.params()[2].toString() == "abc");

        // Inline -> heap transition (> 4 parameters): copy + move
        SqlExpr eHeap = (c1 == 1 && c2 == 2 && c3 == String("three") && c4 >= 4.5) && (c5 < 6 || c6 > 7);
        SqlExpr eHeapCopy = eHeap;
        SqlExpr eHeapMoved = std::move(eHeapCopy);
        assert(eHeapMoved.params().size() == 6);
        assert(eHeapMoved.params()[0].toInt() == 1);
        assert(eHeapMoved.params()[1].toInt() == 2);
        assert(eHeapMoved.params()[2].toString() == "three");
        assert(eHeapMoved.params()[4].toInt() == 6);
        assert(eHeapMoved.params()[5].toInt() == 7);
    }

    // 3. JOIN with aliases, nested subqueries, CTE, copying/moving SqlWith, and real SQLite execution
#ifdef KITE_ENABLE_SQLITE
    const String dbPath = Dir::tempPath() + "/kite_sql_security_complex.db";
    File::remove(dbPath);
    assert(SqlDatabase::addDatabase("QSQLITE", "sec_complex", DatabaseName{dbPath}));
    SqlDatabase db = SqlDatabase::database("sec_complex");

    assert(db.exec("CREATE TABLE users (id INTEGER PRIMARY KEY, email TEXT NOT NULL, region TEXT NOT NULL, active INTEGER NOT NULL)"));
    assert(db.exec("CREATE TABLE orders (id INTEGER PRIMARY KEY, user_id INTEGER NOT NULL, total REAL NOT NULL, status TEXT NOT NULL)"));
    assert(db.exec("INSERT INTO users (id, email, region, active) VALUES "
                   "(1, 'anna@example.com', 'eu-central', 1), "
                   "(2, 'jan@example.com', 'eu-central', 1), "
                   "(3, 'tom@example.com', 'us-east', 1), "
                   "(4, 'off@example.com', 'eu-central', 0)"));
    assert(db.exec("INSERT INTO orders (id, user_id, total, status) VALUES "
                   "(10, 1, 150.0, 'paid'), "
                   "(11, 1, 250.0, 'paid'), "
                   "(12, 2, 80.0, 'paid'), "
                   "(13, 2, 300.0, 'cancelled'), "
                   "(14, 3, 500.0, 'paid'), "
                   "(15, 4, 900.0, 'paid')"));

    struct UsersAliasTbl : SqlTableBase<UsersAliasTbl, SqlRecord, SqlRecord>
    {
        constexpr UsersAliasTbl() noexcept : SqlTableBase("users u", "sec_complex") {}
        SqlColumn<int> id{"id", "u"};
        SqlColumn<String> email{"email", "u"};
        SqlColumn<String> region{"region", "u"};
        SqlColumn<bool> active{"active", "u"};
    };
    struct OrdersAliasTbl : SqlTableBase<OrdersAliasTbl, SqlRecord, SqlRecord>
    {
        constexpr OrdersAliasTbl() noexcept : SqlTableBase("orders o", "sec_complex") {}
        SqlColumn<int> id{"id", "o"};
        SqlColumn<int> user_id{"user_id", "o"};
        SqlColumn<double> total{"total", "o"};
        SqlColumn<String> status{"status", "o"};
    };
    static constexpr UsersAliasTbl u{};
    static constexpr OrdersAliasTbl o{};

    // Complex query: CTE (copied and moved) + JOIN with aliases + GROUP BY + HAVING + nested IN subquery
    auto paidOrdersSub = o.select(o.user_id, o.total)
                          .where(o.status == String("paid") && o.total >= 100.0);
    SqlWith paidCteTmp("paid_orders", paidOrdersSub, "sec_complex");
    SqlWith paidCteCopy = paidCteTmp;
    SqlWith paidCte = std::move(paidCteCopy);
    assert(paidCte.validatedTableName().isValid());
    assert(paidCte.validatedTableName().view() == "paid_orders");

    const auto poUserId = paidCte.col<int>("user_id");
    const auto poTotal = paidCte.col<double>("total");

    const auto eligibleEuUsers = u.select(u.id).where(u.active == true && u.region == String("eu-central"));

    const auto reportQuery = u.select(u.id, u.email, SqlSum(poTotal, "spent"), SqlCount(poTotal, "orders_cnt"))
        .with(paidCte)
        .join(paidCte, poUserId == u.id)
        .where(u.id.in(eligibleEuUsers))
        .groupBy(u.id, u.email)
        .having(SqlSum(poTotal) > 200.0)
        .orderBy(u.id.asc())
        .limit(10);

    const auto built = reportQuery.toSubquery();
    assert(built.ctes.size() == 1);
    assert(built.ctes[0].params.size() == 2);
    assert(built.params.size() == 4);
    const List<SqlRecord> rows = reportQuery.toList();
    assert(rows.size() == 1);
    assert(rows[0]["id"].toInt() == 1);
    assert(rows[0]["email"].toString() == "anna@example.com");
    assert(rows[0]["spent"].toDouble() == 400.0);
    assert(rows[0]["orders_cnt"].toInt() == 2);

    // 4. Self-join via table.as("alias") (both with direct Alias fields and generic operator())
    {
        assert(db.exec("CREATE TABLE employees (id INTEGER PRIMARY KEY, name TEXT NOT NULL, manager_id INTEGER)"));
        assert(db.exec("INSERT INTO employees (id, name, manager_id) VALUES "
                       "(1, 'Anna Nowak', NULL), "
                       "(2, 'Jan Kowalski', 1), "
                       "(3, 'Ewa Zielinska', 2)"));

        struct EmployeesTbl : SqlTableBase<EmployeesTbl, SqlRecord, SqlRecord>
        {
            constexpr EmployeesTbl() noexcept : SqlTableBase("employees", "sec_complex") {}
            SqlColumn<int> id{"id", "employees"};
            SqlColumn<String> name{"name", "employees"};
            SqlColumn<int> managerId{"manager_id", "employees"};

            struct Alias : SqlTableAlias<EmployeesTbl>
            {
                constexpr Alias(const EmployeesTbl& base, StringView aliasName) noexcept
                    : SqlTableAlias<EmployeesTbl>(base, aliasName)
                {
                }
                SqlColumn<int> id{baseTable().id.validatedName, validatedAlias()};
                SqlColumn<String> name{baseTable().name.validatedName, validatedAlias()};
                SqlColumn<int> managerId{baseTable().managerId.validatedName, validatedAlias()};
            };
        };
        static constexpr EmployeesTbl employees{};

        constexpr auto employee = employees.as("e");
        constexpr auto manager = employees.as("m");
        static_assert(employee.validatedAlias().isValid());
        static_assert(manager.validatedAlias().isValid());
        static_assert(!employees.as("e; DROP TABLE employees").validatedAlias().isValid());

        auto selfJoinQuery = employee.select(employee.name, manager.name)
            .leftJoin(manager, employee.managerId == manager.id)
            .where(employee.id >= 2)
            .orderBy(employee.id.asc());

        const auto sjBuilt = selfJoinQuery.toSubquery();
        assert(sjBuilt.sql == "SELECT e.name, m.name FROM employees e LEFT JOIN employees m ON e.manager_id = m.id WHERE e.id >= ? ORDER BY e.id ASC");
        assert(sjBuilt.params.size() == 1 && sjBuilt.params[0].toInt() == 2);

        const List<SqlRecord> sjRows = selfJoinQuery.toList();
        assert(sjRows.size() == 2);
        assert(sjRows[0].value(0).toString() == "Jan Kowalski");
        assert(sjRows[0].value(1).toString() == "Anna Nowak");
        assert(sjRows[1].value(0).toString() == "Ewa Zielinska");
        assert(sjRows[1].value(1).toString() == "Jan Kowalski");

        struct PlainEmployeesTbl : SqlTableBase<PlainEmployeesTbl, SqlRecord, SqlRecord>
        {
            constexpr PlainEmployeesTbl() noexcept : SqlTableBase("employees", "sec_complex") {}
            SqlColumn<int> id{"id", "employees"};
            SqlColumn<String> name{"name", "employees"};
            SqlColumn<int> managerId{"manager_id", "employees"};
        };
        static constexpr PlainEmployeesTbl plainEmployees{};
        constexpr auto pe = plainEmployees.as("pe");
        constexpr auto pm = plainEmployees.as("pm");
        auto plainSelfJoin = pe.select(pe(plainEmployees.name), pm(plainEmployees.name))
            .join(pm, pe(plainEmployees.managerId) == pm(plainEmployees.id));
        const List<SqlRecord> plainRows = plainSelfJoin.toList();
        assert(plainRows.size() == 2);

        // 13d. Row locking clauses (FOR UPDATE / FOR SHARE / NOWAIT / SKIP LOCKED)
        {
            const auto qForUpdate = employees.select(employees.id, employees.name)
                .where(employees.id == 1)
                .forUpdate()
                .toSubquery();
            assert(qForUpdate.sql == "SELECT employees.id, employees.name FROM employees WHERE employees.id = ? FOR UPDATE");
            assert(qForUpdate.params.size() == 1 && qForUpdate.params[0].toInt() == 1);

            const auto qNoWait = employees.select(employees.id)
                .where(employees.id >= 1)
                .orderBy(employees.id.asc())
                .limit(5)
                .forUpdateNoWait()
                .toSubquery();
            assert(qNoWait.sql == "SELECT employees.id FROM employees WHERE employees.id >= ? ORDER BY employees.id ASC LIMIT ? FOR UPDATE NOWAIT");
            assert(qNoWait.params.size() == 2 && qNoWait.params[0].toInt() == 1 && qNoWait.params[1].toLongLong() == 5);

            assert(employees.select(employees.id).forUpdateSkipLocked().toSubquery().sql ==
                   "SELECT employees.id FROM employees FOR UPDATE SKIP LOCKED");
            assert(employees.select(employees.id).forShare().toSubquery().sql ==
                   "SELECT employees.id FROM employees FOR SHARE");
            assert(employees.select(employees.id).forShareNoWait().toSubquery().sql ==
                   "SELECT employees.id FROM employees FOR SHARE NOWAIT");
            assert(employees.select(employees.id).forShareSkipLocked().toSubquery().sql ==
                   "SELECT employees.id FROM employees FOR SHARE SKIP LOCKED");
            assert(employees.select(employees.id).forUpdate().lock(SqlLockMode::None).toSubquery().sql ==
                   "SELECT employees.id FROM employees");
        }

        // 13e. UNION and UNION ALL (including parameter merging, ORDER BY/LIMIT, CTE, and SQLite execution)
        {
            auto branchA = employees.select(employees.id, employees.name).where(employees.id <= 2);
            auto branchB = employees.select(employees.id, employees.name).where(employees.id >= 2);

            auto unionDistinctQuery = branchA.unionWith(branchB).orderBy(employees.id.asc());
            const auto uDistSub = unionDistinctQuery.toSubquery();
            assert(uDistSub.sql ==
                   "SELECT employees.id, employees.name FROM employees WHERE employees.id <= ? "
                   "UNION SELECT employees.id, employees.name FROM employees WHERE employees.id >= ? "
                   "ORDER BY employees.id ASC");
            assert(uDistSub.params.size() == 2);
            assert(uDistSub.params[0].toInt() == 2 && uDistSub.params[1].toInt() == 2);

            const List<SqlRecord> uDistRows = unionDistinctQuery.toList();
            assert(uDistRows.size() == 3);
            assert(uDistRows[0].value(0).toInt() == 1);
            assert(uDistRows[1].value(0).toInt() == 2);
            assert(uDistRows[2].value(0).toInt() == 3);

            auto branchA2 = employees.select(employees.id, employees.name).where(employees.id <= 2);
            auto unionAllQuery = branchA2.unionAll(branchB).orderBy(employees.id.asc()).limit(4);
            const auto uAllSub = unionAllQuery.toSubquery();
            assert(uAllSub.sql ==
                   "SELECT employees.id, employees.name FROM employees WHERE employees.id <= ? "
                   "UNION ALL SELECT employees.id, employees.name FROM employees WHERE employees.id >= ? "
                   "ORDER BY employees.id ASC LIMIT ?");
            assert(uAllSub.params.size() == 3);
            assert(uAllSub.params[0].toInt() == 2 && uAllSub.params[1].toInt() == 2 && uAllSub.params[2].toLongLong() == 4);

            const List<SqlRecord> uAllRows = unionAllQuery.toList();
            assert(uAllRows.size() == 4);
            assert(uAllRows[0].value(0).toInt() == 1);
            assert(uAllRows[1].value(0).toInt() == 2);
            assert(uAllRows[2].value(0).toInt() == 2);
            assert(uAllRows[3].value(0).toInt() == 3);

            // UNION with subqueries having their own CTEs (top-level deduplicated merging)
            SqlWith cteTop("top_emp", employees.select(employees.id, employees.name).where(employees.id == 1), "sec_complex");
            SqlWith cteSub("sub_emp", employees.select(employees.id, employees.name).where(employees.id == 3), "sec_complex");
            auto cteUnion = cteTop.select(cteTop(employees.id), cteTop(employees.name))
                .unionAll(cteSub.select(cteSub(employees.id), cteSub(employees.name)));
            const List<SqlRecord> cteUnionRows = cteUnion.toList();
            assert(cteUnionRows.size() == 2);
            assert(cteUnionRows[0].value(0).toInt() == 1);
            assert(cteUnionRows[1].value(0).toInt() == 3);
        }
    }

    // 7) CancelToken for SqlDatabase, SqlQuery, and waiting for a connection from an exhausted pool (PoolSize{1})
    {
        CancelToken preSqlToken;
        preSqlToken.cancel();
        SqlDatabase canceledDb = db;
        canceledDb.setCancelToken(preSqlToken);
        assert(canceledDb.isCanceled());
        assert(!canceledDb.exec("SELECT 1"));
        assert(canceledDb.lastError().text.contains("canceled"));

        // Exhaust single-slot connection pool with an open transaction and cancel the waiting query
        const String poolCancelDbPath = Dir::tempPath() + "/kite_sql_cancel_" + Uuid::createUuid().toString(Uuid::Id128) + ".sqlite";
        File::remove(poolCancelDbPath);
        assert(SqlDatabase::addDatabase("QSQLITE", "pool_cancel_conn", DatabaseName{poolCancelDbPath}, PoolSize{1}, AcquireTimeout{3000}));

        SqlDatabase poolDb = SqlDatabase::database("pool_cancel_conn");
        assert(poolDb.exec("CREATE TABLE t (id INTEGER PRIMARY KEY, val TEXT)"));

        CancelToken waitToken;
        SqlDatabase waiterDb = SqlDatabase::database("pool_cancel_conn");
        waiterDb.setCancelToken(waitToken);

        AtomicBool txHeld{false};
        AtomicBool releaseTx{false};
        auto holderThread = Thread::create(
            [&](Thread&)
            {
                SqlTransaction tx(poolDb);
                assert(tx.isActive());
                txHeld.store(true);
                while (!releaseTx.load())
                    Thread::msleep(10);
                assert(tx.commit());
            }
        );
        holderThread->start();
        for (int i = 0; i < 200 && !txHeld.load(); ++i)
            Thread::msleep(5);
        assert(txHeld.load());

        auto cancelWaiterThread = Thread::create(
            [waitToken](Thread&)
            {
                Thread::msleep(35);
                waitToken.cancel();
            }
        );
        cancelWaiterThread->start();

        ElapsedTimer sqlTimer;
        sqlTimer.start();
        SqlQuery q = waiterDb.query();
        q.prepare("INSERT INTO t (val) VALUES (?)");
        q.bindValue("blocked");
        assert(!q.exec());
        assert(q.isCanceled());
        assert(q.lastError().text.contains("canceled"));
        assert(sqlTimer.elapsed() < 1000);

        cancelWaiterThread->wait();
        releaseTx.store(true);
        holderThread->wait();

        SqlDatabase::removeDatabase("pool_cancel_conn");
        File::remove(poolCancelDbPath);
    }

    // 8) DateTime, Date, Time handling and automatic time precision verification
    {
        assert(db.exec(
            "CREATE TABLE temporal_events ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT, "
            "label TEXT NOT NULL, "
            "ts_sec DATETIME(0) NOT NULL, "
            "ts_ms DATETIME(3) NOT NULL, "
            "ts_us TIMESTAMP(6) NOT NULL, "
            "event_date DATE NOT NULL, "
            "tm_sec TIME(0) NOT NULL, "
            "tm_cs TIME(2) NOT NULL, "
            "tm_ms TIME(3) NOT NULL, "
            "tm_us TIME(6) NOT NULL, "
            "opt_ts DATETIME(3), "
            "opt_date DATE, "
            "opt_time TIME(3))"
        ));

        assert(db.columnTimePrecision("temporal_events", "ts_sec") == 0);
        assert(db.columnTimePrecision("temporal_events", "ts_ms") == 3);
        assert(db.columnTimePrecision("temporal_events", "ts_us") == 6);
        assert(db.columnTimePrecision("temporal_events", "event_date") == 0);
        assert(db.columnTimePrecision("temporal_events", "tm_sec") == 0);
        assert(db.columnTimePrecision("temporal_events", "tm_cs") == 2);
        assert(db.columnTimePrecision("temporal_events", "tm_ms") == 3);
        assert(db.columnTimePrecision("temporal_events", "tm_us") == 6);

        struct TemporalEventRow
        {
            int64 id = 0;
            String label;
            DateTime tsSec;
            DateTime tsMs;
            DateTime tsUs;
            Date eventDate;
            Time tmSec;
            Time tmCs;
            Time tmMs;
            Time tmUs;
            std::optional<DateTime> optTs;
            std::optional<Date> optDate;
            std::optional<Time> optTime;

            static TemporalEventRow fromSql(const SqlRecord& r)
            {
                return TemporalEventRow{
                    r["id"].toLongLong(),
                    r["label"].toString(),
                    r.dateTime("ts_sec"),
                    r.dateTime("ts_ms"),
                    r.dateTime("ts_us"),
                    r.date("event_date"),
                    r.time("tm_sec"),
                    r.time("tm_cs"),
                    r.time("tm_ms"),
                    r.time("tm_us"),
                    r.value("opt_ts").isNull() ? std::nullopt : std::optional<DateTime>(r.dateTime("opt_ts")),
                    r.value("opt_date").isNull() ? std::nullopt : std::optional<Date>(r.date("opt_date")),
                    r.value("opt_time").isNull() ? std::nullopt : std::optional<Time>(r.time("opt_time"))
                };
            }
        };

        struct TemporalEventPatch
        {
            std::optional<String> label = std::nullopt;
            List<Pair<StringView, Variant>> toFields() const
            {
                List<Pair<StringView, Variant>> out;
                if (label.has_value())
                    out.append({"label", Variant(*label)});
                return out;
            }
        };

        struct TemporalEventsTable : SqlTableBase<TemporalEventsTable, TemporalEventRow, TemporalEventPatch>
        {
            constexpr TemporalEventsTable() noexcept : SqlTableBase("temporal_events", "sec_complex") {}
            SqlColumn<int64> id{"id", "temporal_events"};
            SqlColumn<String> label{"label", "temporal_events"};
            SqlColumn<DateTime> tsSec{"ts_sec", "temporal_events"};
            SqlColumn<DateTime> tsMs{"ts_ms", "temporal_events"};
            SqlColumn<DateTime> tsUs{"ts_us", "temporal_events"};
            SqlColumn<Date> eventDate{"event_date", "temporal_events"};
            SqlColumn<Time> tmSec{"tm_sec", "temporal_events"};
            SqlColumn<Time> tmCs{"tm_cs", "temporal_events"};
            SqlColumn<Time> tmMs{"tm_ms", "temporal_events"};
            SqlColumn<Time> tmUs{"tm_us", "temporal_events"};
            SqlColumn<DateTime> optTs{"opt_ts", "temporal_events"};
            SqlColumn<Date> optDate{"opt_date", "temporal_events"};
            SqlColumn<Time> optTime{"opt_time", "temporal_events"};
        };
        constexpr TemporalEventsTable Events{};

        const DateTime dt1Base(Date(2026, 12, 8), Time(16, 25, 30, 456), TimeSpec::UTC);
        const DateTime dt1(dt1Base.toTimePoint() + std::chrono::microseconds(789), TimeSpec::UTC);
        const Date d1(2026, 12, 8);
        const Time t1(16, 25, 30, 456);

        assert(Events.insert()
                   .field("label", String("event_alpha"))
                   .field("ts_sec", dt1)
                   .field("ts_ms", dt1)
                   .field("ts_us", dt1)
                   .field("event_date", d1)
                   .field("tm_sec", t1)
                   .field("tm_cs", t1)
                   .field("tm_ms", t1)
                   .field("tm_us", t1)
                   .field("opt_ts", std::optional<DateTime>(dt1))
                   .field("opt_date", std::optional<Date>(d1))
                   .field("opt_time", std::optional<Time>(t1))
                   .exec());

        SqlQuery rawQ = db.select("SELECT ts_sec, ts_ms, ts_us, event_date, tm_sec, tm_cs, tm_ms, tm_us FROM temporal_events WHERE id = 1");
        assert(rawQ.rows().size() == 1);
        const SqlRecord rawRec = rawQ.rows().first();
        assert(rawRec["ts_sec"].toString() == "2026-12-08 16:25:30");
        assert(rawRec["ts_ms"].toString() == "2026-12-08 16:25:30.456");
        assert(rawRec["ts_us"].toString() == "2026-12-08 16:25:30.456789");
        assert(rawRec["event_date"].toString() == "2026-12-08");
        assert(rawRec["tm_sec"].toString() == "16:25:30");
        assert(rawRec["tm_cs"].toString() == "16:25:30.45");
        assert(rawRec["tm_ms"].toString() == "16:25:30.456");
        assert(rawRec["tm_us"].toString() == "16:25:30.456000");

        assert(rawRec[Events.tsSec] == DateTime(Date(2026, 12, 8), Time(16, 25, 30, 0), TimeSpec::UTC));
        assert(rawRec[Events.tsMs] == DateTime(Date(2026, 12, 8), Time(16, 25, 30, 456), TimeSpec::UTC));
        assert(rawRec[Events.tsUs] == dt1);
        assert(rawRec[Events.eventDate] == d1);
        assert(rawRec[Events.tmSec] == Time(16, 25, 30, 0));
        assert(rawRec[Events.tmCs] == Time(16, 25, 30, 450));
        assert(rawRec[Events.tmMs] == t1);
        assert(rawRec[Events.tmUs] == t1);

        DateTime dt2(Date(2026, 12, 9), Time(8, 15, 5, 120), TimeSpec::UTC);
        const Date d2(2026, 12, 9);
        const Time t2(8, 15, 5, 120);

        auto batch = Events.rows()
                         .field("label", String("event_beta"))
                         .field("ts_sec", dt2)
                         .field("ts_ms", dt2)
                         .field("ts_us", dt2)
                         .field("event_date", d2)
                         .field("tm_sec", t2)
                         .field("tm_cs", t2)
                         .field("tm_ms", t2)
                         .field("tm_us", t2)
                         .field("opt_ts", std::optional<DateTime>(std::nullopt))
                         .field("opt_date", std::optional<Date>(std::nullopt))
                         .field("opt_time", std::optional<Time>(std::nullopt))
                         .row();
        assert(Events.insertBatch(batch).exec());

        const auto foundBySec = Events.select().where(Events.tsSec == dt1 && Events.tmSec == t1).as();
        assert(foundBySec.size() == 1);
        assert(foundBySec.first().label == "event_alpha");
        assert(foundBySec.first().tsUs == dt1);
        assert(
            foundBySec.first().optTs.has_value() &&
            *foundBySec.first().optTs == DateTime(Date(2026, 12, 8), Time(16, 25, 30, 456), TimeSpec::UTC)
        );
        assert(foundBySec.first().optDate.has_value() && *foundBySec.first().optDate == d1);
        assert(foundBySec.first().optTime.has_value() && *foundBySec.first().optTime == t1);

        const auto inRange = Events.select()
                                 .where(Events.eventDate.between(d1, d2) && Events.tsMs.in(List<DateTime>{dt1, dt2}))
                                 .orderBy(Events.id.asc())
                                 .as();
        assert(inRange.size() == 2);
        assert(!inRange[1].optTs.has_value());
        assert(!inRange[1].optDate.has_value());
        assert(!inRange[1].optTime.has_value());

        SqlQuery streamQ(db);
        streamQ << "SELECT id FROM temporal_events WHERE event_date = " << d1 << " AND tm_ms = " << t1;
        assert(streamQ.exec());
        assert(streamQ.rows().size() == 1);
        assert(streamQ.rows().first()["id"].toLongLong() == 1);

        SqlQuery directQ = db.select(
            "SELECT COUNT(*) FROM temporal_events WHERE ts_ms >= ? AND event_date <= ? AND tm_ms > ?",
            dt1,
            d2,
            Time(8, 0, 0, 0)
        );
        assert(directQ.rows().first().value(0).toLongLong() == 2);

        DateTime dtUpdated(Date(2026, 12, 10), Time(12, 0, 0, 987), TimeSpec::UTC);
        assert(Events.update()
                   .field("ts_sec", dtUpdated)
                   .field("ts_ms", dtUpdated, 1)
                   .where(Events.id == 2)
                   .exec());
        SqlQuery updCheck = db.select("SELECT ts_sec, ts_ms FROM temporal_events WHERE id = 2");
        assert(updCheck.rows().first()["ts_sec"].toString() == "2026-12-10 12:00:00");
        assert(updCheck.rows().first()["ts_ms"].toString() == "2026-12-10 12:00:00.9");

        assert(db.migrate({
            {1, "CREATE TABLE temporal_mig_test (id INTEGER PRIMARY KEY, created_at DATETIME(2));"}
        }));
        assert(db.columnTimePrecision("temporal_mig_test", "created_at") == 2);

        DateTime preEpoch(Date(1965, 3, 14), Time(8, 20, 10, 123), TimeSpec::UTC);
        preEpoch += std::chrono::microseconds(456);
        assert(Events.insert()
                   .field("label", String("pre_epoch"))
                   .field("ts_sec", preEpoch)
                   .field("ts_ms", preEpoch)
                   .field("ts_us", preEpoch)
                   .field("event_date", Date(1965, 3, 14))
                   .field("tm_sec", Time(8, 20, 10, 123))
                   .field("tm_cs", Time(8, 20, 10, 123))
                   .field("tm_ms", Time(8, 20, 10, 123))
                   .field("tm_us", preEpoch.time())
                   .exec());
        const auto foundPreEpoch = Events.select().where(Events.label == String("pre_epoch")).as();
        assert(foundPreEpoch.size() == 1);
        assert(foundPreEpoch.first().tsUs == preEpoch);
        assert(foundPreEpoch.first().eventDate == Date(1965, 3, 14));

        SqlQuery edgeQ = db.select(
            "SELECT NULL AS n_col, 'invalid-ts' AS bad_ts, 'invalid-date' AS bad_dt, "
            "'invalid-time' AS bad_tm, '2026-12-08T18:25:30.456789+02:00' AS tz_ts"
        );
        assert(edgeQ.rows().size() == 1);
        const SqlRecord& edgeRec = edgeQ.rows().first();
        assert(!edgeRec.dateTime("n_col").isValid());
        assert(!edgeRec.dateTime("bad_ts").isValid());
        assert(!edgeRec.date("n_col").isValid());
        assert(!edgeRec.date("bad_dt").isValid());
        assert(!edgeRec.time("n_col").isValid());
        assert(!edgeRec.time("bad_tm").isValid());
        assert(edgeRec.dateTime("tz_ts") == dt1);
        assert(!SqlDetail::dateTimeToSqlVariant(DateTime(), 6).isValid());
        assert(!SqlDetail::dateToSqlVariant(Date()).isValid());
        assert(!SqlDetail::timeToSqlVariant(Time(), 6).isValid());
    }

    // Additional SqlRecord method coverage (copy-on-write detach, toMap/toJson conversions, appendValue, out-of-range indices)
    {
        SqlRecord emptyRec;
        assert(emptyRec.isEmpty());
        assert(emptyRec.count() == 0);
        assert(emptyRec.fieldName(0).isEmpty());
        assert(!emptyRec.contains("missing"));
        assert(emptyRec.indexOf("missing") == -1);
        assert(emptyRec.value(99).isNull());
        assert(emptyRec.toMap().isEmpty());
        assert(emptyRec.toStdMap().empty());
        assert(emptyRec.toStdUnorderedMap().empty());
        assert(emptyRec.toJson().isEmpty());

        SqlRecord r1;
        r1.append("a", 10);
        r1.appendValue(Variant("unnamed"));
        SqlRecord r2 = r1; // shared std::shared_ptr<Data>
        r2.append("b", 20);  // triggers detach() when use_count() > 1
        assert(r1.count() == 2);
        assert(r2.count() == 3);
        assert(r2.fieldName(0) == "a");
        assert(r2.contains("b"));
        assert(r2[0].toInt() == 10);
        assert(r2.toMap().size() == 2);
        assert(r2.toStdMap().size() == 2);
        assert(r2.toStdUnorderedMap().size() == 2);
        assert(r2.toJson().contains("b"));
    }

    // Additional SqlDatabase / SqlTransaction / SqlQuery coverage (RAII rollback, errors, batch, savepoints)
    {
        assert(db.exec("CREATE TABLE tx_cov (id INTEGER PRIMARY KEY, val TEXT NOT NULL);"));
        {
            SqlTransaction autoRollbackTx(db);
            assert(autoRollbackTx.isActive());
            assert(db.exec("INSERT INTO tx_cov (val) VALUES ('rolled_back');"));
            // no commit() -> destructor automatically rolls back the transaction
        }
        assert(db.select("SELECT COUNT(*) AS cnt FROM tx_cov").rows().first()["cnt"].toInt() == 0);

        {
            SqlTransaction commitTx(db);
            assert(commitTx.isActive());
            assert(db.exec("INSERT INTO tx_cov (val) VALUES ('committed');"));
            assert(commitTx.commit());
            assert(!commitTx.isActive());
            assert(!commitTx.commit());
        }
        assert(db.select("SELECT COUNT(*) AS cnt FROM tx_cov").rows().first()["cnt"].toInt() == 1);

        // Invalid SQL query -> lastError()
        assert(!db.exec("SELECT * FROM nonexistent_table_cov_xyz"));
        assert(db.lastError().isValid());
        assert(!db.lastError().text.isEmpty());

        // Unknown / closed connection handling
        SqlDatabase invalidDb = SqlDatabase::database("nonexistent_conn_cov");
        assert(!invalidDb.isValid());
        assert(!invalidDb.isOpen());
        auto badTx = invalidDb.transaction();
        assert(!badTx.isActive());
        assert(!badTx.commit());
        assert(!badTx.rollback());

        // BLOB handling (ByteArray bind + reading BLOB column in SQLite)
        assert(db.exec("CREATE TABLE blob_cov (id INTEGER PRIMARY KEY, payload BLOB);"));
        const ByteArray binPayload("RAW\x00\x01\x02\xFF" "DATA", 11);
        assert(db.exec("INSERT INTO blob_cov (payload) VALUES (?);", binPayload));
        assert(db.exec("INSERT INTO blob_cov (payload) VALUES (?);", ByteArray()));
        SqlQuery blobQ = db.select("SELECT payload FROM blob_cov ORDER BY id ASC");
        assert(blobQ.rows().size() == 2);
        assert(blobQ.rows()[0]["payload"].toByteArray() == binPayload);
        assert(blobQ.rows()[1]["payload"].toByteArray().isEmpty());

        // SqlDetail helpers: identifier validation, driver precision, time/date conversions
        assert(SqlDetail::parseTemporalPrecisionFromSqlType("TIMESTAMP", "QMYSQL") == 0);
        assert(SqlDetail::parseTemporalPrecisionFromSqlType("TIMESTAMP", "QPSQL") == 6);
        assert(SqlDetail::parseTemporalPrecisionFromSqlType("TIMESTAMP", "QSQLITE") == 3);
        assert(SqlDetail::parseTemporalPrecisionFromSqlType("", "QSQLITE") == 3);

        assert(!SqlDetail::isValidIdentifier(""));
        assert(!SqlDetail::isValidIdentifier("1starts_with_digit"));
        assert(!SqlDetail::isValidIdentifier("double..dot"));
        assert(!SqlDetail::isValidIdentifier("trailing."));
        assert(!SqlDetail::isValidTableRef(""));
        assert(!SqlDetail::isValidTableRef("tbl alias extra"));
        assert(!SqlDetail::isValidTableRef(" tbl"));

        assert(!SqlDetail::dateTimeFromSqlVariant(Variant("   ")).isValid());
        assert(!SqlDetail::timeFromSqlVariant(Variant("   ")).isValid());
        const Time extractedTm = SqlDetail::timeFromSqlVariant(Variant("2026-12-08T18:25:30"));
        assert(extractedTm == Time(18, 25, 30));

        assert(!SqlDetail::reformatTemporalVariant(Variant(), 3, true).isValid());
        assert(SqlDetail::reformatTemporalVariant(Variant("09:10:11.250"), 3, true).toString() == "09:10:11.250");
        assert(SqlDetail::reformatTemporalVariant(Variant("09:10:11.250"), 9, true).toString() == "09:10:11.250000");
        assert(!SqlDetail::reformatTemporalVariant(Variant(), 3, false).isValid());
        assert(SqlDetail::reformatTemporalVariant(Variant("2026-05-06 07:08:09.120"), 3, false).toString() == "2026-05-06 07:08:09.120");

        // SQLite open failure in a nonexistent directory
        assert(!SqlDatabase::addDatabase("QSQLITE", "bad_sqlite_cov", DatabaseName{"/nonexistent_kite_sql_dir_xyz/fail.db"}));
        SqlDatabase::removeDatabase("bad_sqlite_cov");

#ifdef KITE_ENABLE_MYSQL
        assert(!SqlDatabase::addDatabase(
            "QMYSQL",
            "bad_mysql_cov",
            HostName{"127.0.0.1"},
            Port{1},
            UserName{"nouser"},
            Password{"nopass"},
            DatabaseName{"nodb"},
            ConnectTimeout{500}
        ));
        SqlDatabase::removeDatabase("bad_mysql_cov");
#endif

#ifdef KITE_ENABLE_POSTGRES
        assert(!SqlDatabase::addDatabase(
            "QPSQL",
            "bad_pg_cov",
            HostName{"127.0.0.1"},
            Port{1},
            UserName{"nouser"},
            Password{"nopass"},
            DatabaseName{"nodb"},
            ConnectTimeout{500}
        ));
        SqlDatabase::removeDatabase("bad_pg_cov");
#endif

        // Additional validation paths for tables, drivers, connection pools, CancelToken, and SqlQuery in Sql.h
        assert(SqlDetail::isValidTableRef("my_schema.my_table tbl_alias"));
        assert(SqlDetail::parseTemporalPrecisionFromSqlType("DATETIME(9)", "QMYSQL") == 6);

        // Unregistered driver and driver with nullptr factory
        assert(!SqlDatabase::addDatabase("QUNKNOWN_DRV_COV", "unk_drv_conn"));
        SqlDatabase::removeDatabase("unk_drv_conn");

        SqlDatabase::registerDriver("QNULL_FACTORY_DRV", nullptr);
        assert(!SqlDatabase::addDatabase("QNULL_FACTORY_DRV", "null_drv_conn"));
        SqlDatabase::removeDatabase("null_drv_conn");

        // Overwriting an existing connection pool with the same name (oldPool->closeAll())
        assert(SqlDatabase::addDatabase("QSQLITE", "dup_pool_cov", DatabaseName{":memory:"}));
        assert(SqlDatabase::addDatabase("QSQLITE", "dup_pool_cov", DatabaseName{":memory:"}));
        SqlDatabase::removeDatabase("dup_pool_cov");

        // Canceling wait for a free connection in pool via CancelToken
        {
            const String cancelPoolDb = Dir::tempPath() + "/kite_sql_cancel_pool.db";
            File::remove(cancelPoolDb);
            assert(SqlDatabase::addDatabase(
                "QSQLITE", "cancel_pool_cov", DatabaseName{cancelPoolDb}, PoolSize{1, 1}, AcquireTimeout{Milliseconds(2000)}
            ));
            SqlTransaction holdTx("cancel_pool_cov");
            assert(holdTx.isActive());

            CancelToken waitCancelTok;
            bool workerCanceled = false;
            auto blockedWorker = Thread::create([&](Thread&) {
                SqlDatabase wdb = SqlDatabase::database("cancel_pool_cov");
                wdb.setCancelToken(waitCancelTok);
                const bool ok = wdb.exec("SELECT 1");
                workerCanceled = (!ok && wdb.lastError().isValid() && wdb.lastError().text.contains("canceled"));
            });
            blockedWorker->start();
            Thread::msleep(25);
            waitCancelTok.cancel();
            blockedWorker->wait();
            assert(workerCanceled);

            holdTx.rollback();
            SqlDatabase::removeDatabase("cancel_pool_cov");
            File::remove(cancelPoolDb);
        }

        // verifyTables with an invalid identifier and a nonexistent table
        struct BadIdentTableMeta
        {
            static StringView tableName() noexcept { return "bad..table_ident"; }
        };
        struct MissingTableMeta
        {
            static StringView tableName() noexcept { return "nonexistent_verify_table_xyz"; }
        };
        assert(!db.verifyTables(BadIdentTableMeta{}));
        assert(db.lastError().text.contains("Invalid table identifier"));
        assert(!db.verifyTables(MissingTableMeta{}));
        assert(db.lastError().isValid());

        // SqlQuery: empty IN operator -> "(NULL)", limit + offset, invalid identifiers in insert/update/orderBy
        assert(db.exec("CREATE TABLE cov_items (id INTEGER PRIMARY KEY AUTOINCREMENT, code TEXT NOT NULL);"));
        {
            SqlQuery ins("sec_complex");
            assert(ins.insert("cov_items", {{"code", "A1"}}));
            assert(ins.insert("cov_items", {{"code", "B2"}}));
            assert(ins.insert("cov_items", {{"code", "C3"}}));

            // Invalid identifiers in insert/update/orderBy
            assert(!ins.insert("", {{"code", "X"}}));
            assert(!ins.insert("cov_items", {{"bad..col", "X"}}));
            assert(!ins.update("", {{"code", "X"}}, "id = 1"));
            assert(!ins.update("cov_items", {{"bad..col", "X"}}, "id = 1"));
        }

        {
            const List<Variant> emptyVals;
            SqlQuery emptyInQ("sec_complex");
            emptyInQ << "SELECT id FROM cov_items WHERE code IN " << emptyVals;
            assert(emptyInQ.exec());
            assert(emptyInQ.rows().isEmpty());

            SqlQuery pageQ("sec_complex");
            pageQ << "SELECT id, code FROM cov_items";
            pageQ.orderBy("bad..col", AscendingOrder);
            assert(!pageQ.exec());

            SqlQuery validPageQ("sec_complex");
            validPageQ << "SELECT id, code FROM cov_items";
            validPageQ.orderBy("id", AscendingOrder);
            validPageQ.limit(1, 1);
            assert(validPageQ.exec());
            assert(validPageQ.rows().size() == 1 && validPageQ.rows()[0]["code"].toString() == "B2");
        }
    }

        // Nested transactions (SAVEPOINT): sub-transaction commit and rollback
        {
            SqlTransaction outerTx("sec_complex");
            assert(outerTx.isActive());
            assert(db.exec("INSERT INTO cov_items (code) VALUES ('OUTER_1');"));

            {
                SqlTransaction innerCommit("sec_complex");
                assert(innerCommit.isActive());
                assert(db.exec("INSERT INTO cov_items (code) VALUES ('INNER_COMMIT');"));
                assert(innerCommit.commit());
                assert(!innerCommit.lastError().isValid());
            }

            {
                SqlTransaction innerRollback("sec_complex");
                assert(innerRollback.isActive());
                assert(db.exec("INSERT INTO cov_items (code) VALUES ('INNER_ROLLBACK');"));
                assert(innerRollback.rollback());
            }

            assert(outerTx.commit());
            assert(db.scalar("SELECT COUNT(*) FROM cov_items WHERE code = 'OUTER_1'").toInt() == 1);
            assert(db.scalar("SELECT COUNT(*) FROM cov_items WHERE code = 'INNER_COMMIT'").toInt() == 1);
            assert(db.scalar("SELECT COUNT(*) FROM cov_items WHERE code = 'INNER_ROLLBACK'").toInt() == 0);
        }

        // SQL migrations: line comments, escaped apostrophes '', double-quoted "a;b", missing trailing semicolon, and rollback on error
        {
            const int64 baseVer = db.schemaVersion();
            const List<SqlMigrationStep> complexSteps = {
                {baseVer + 1,
                 "-- Komentarz liniowy ze srednikiem; w tresci\n"
                 "CREATE TABLE \"mig;notes\" (id INTEGER PRIMARY KEY, body TEXT NOT NULL);\n"
                 "INSERT INTO \"mig;notes\" (id, body) VALUES (1, 'It''s a test; still inside string');\n"
                 "INSERT INTO \"mig;notes\" (id, body) VALUES (2, 'Trailing statement without semicolon')"}
            };
            assert(db.migrate(complexSteps));
            assert(db.schemaVersion() == baseVer + 1);
            assert(db.scalar("SELECT COUNT(*) FROM \"mig;notes\"").toInt() == 2);

            const List<SqlMigrationStep> failingSteps = {
                {baseVer + 2, "INSERT INTO \"mig;notes\" (id, body) VALUES (3, 'Will rollback');\nINVALID_SQL_SYNTAX_HERE;"}
            };
            assert(!db.migrate(failingSteps));
            assert(db.schemaVersion() == baseVer + 1);
            assert(db.scalar("SELECT COUNT(*) FROM \"mig;notes\"").toInt() == 2);
        }

        // verifyTables with an invalid column identifier and CancelToken before query execution
        {
            struct BadColTableMeta
            {
                static StringView tableName() noexcept { return "cov_items"; }
                static StringList columnNames() { return {"id", "bad..col"}; }
            };
            assert(!db.verifyTables(BadColTableMeta{}));
            assert(db.lastError().text.contains("Invalid column identifier"));

            CancelToken preCanceled;
            preCanceled.cancel();
            SqlDatabase canceledDb = SqlDatabase::database("sec_complex");
            canceledDb.setCancelToken(preCanceled);
            assert(!canceledDb.exec("SELECT 1"));
            assert(canceledDb.lastError().text.contains("canceled"));
        }

        // Nonexistent connection -> schemaVersion() == -1, migrate() == false, default connection "" -> "default"
        {
            SqlDatabase missingDb = SqlDatabase::database("nonexistent_conn_for_mig");
            assert(missingDb.schemaVersion() == -1);
            assert(!missingDb.migrate({{1, "SELECT 1;"}}));

            SqlDatabase defaultDb = SqlDatabase::database("");
            assert(defaultDb.connectionName() == "default");
        }

    SqlDatabase::removeDatabase("sec_complex");
    File::remove(dbPath);
#endif

    // T-8.9: SqlDatabase::drivers(), tables(), record(), and SqlQuery::boundValues(), numRowsAffected()
    {
        const StringList availableDrivers = SqlDatabase::drivers();
        assert(!availableDrivers.isEmpty());
#ifdef KITE_ENABLE_SQLITE
        assert(availableDrivers.contains("QSQLITE"));

        const String connName = "t89_schema_conn";
        assert(SqlDatabase::addDatabase("QSQLITE", connName, Kite::DatabaseName{":memory:"}));
        SqlDatabase db = SqlDatabase::database(connName);
        assert(db.isOpen());

        assert(db.exec("CREATE TABLE users_meta (id INTEGER PRIMARY KEY, username TEXT NOT NULL, score REAL)"));
        assert(db.exec("CREATE TABLE audit_logs (log_id INTEGER PRIMARY KEY, action TEXT)"));

        const StringList tbls = db.tables();
        assert(tbls.size() == 2);
        assert(tbls.contains("users_meta"));
        assert(tbls.contains("audit_logs"));

        const SqlRecord rec = db.record("users_meta");
        assert(rec.count() == 3);
        assert(rec.fieldName(0) == "id");
        assert(rec.fieldName(1) == "username");
        assert(rec.fieldName(2) == "score");
        assert(db.record("nonexistent_table_xyz").isEmpty());

        SqlQuery qPos(db);
        qPos.prepare("INSERT INTO users_meta (username, score) VALUES (?, ?)");
        qPos.bindValue(Variant("alice"));
        qPos.bindValue(Variant(98.5));
        const auto posBound = qPos.boundValues();
        assert(posBound.size() == 2);
        assert(posBound.value("0").toString() == "alice");
        assert(qPos.exec());
        assert(qPos.numRowsAffected() == 1);
        assert(qPos.numRowsAffected() == qPos.rowsAffected());

        SqlQuery qNamed(db);
        qNamed.prepare("INSERT INTO users_meta (username, score) VALUES (:user, :pts)");
        qNamed.bindValue(":user", Variant("bob"));
        qNamed.bindValue(":pts", Variant(77.0));
        const auto namedBound = qNamed.boundValues();
        assert(namedBound.size() == 2);
        assert(namedBound.value(":user").toString() == "bob");
        assert(namedBound.value(":pts").toDouble() == 77.0);
        assert(qNamed.exec());
        assert(qNamed.numRowsAffected() == 1);

        SqlQuery qCheck(db);
        qCheck.prepare("SELECT username FROM users_meta ORDER BY id");
        assert(qCheck.exec());
        assert(qCheck.rowCount() == 2);
        assert(qCheck.rows()[0]["username"].toString() == "alice");
        assert(qCheck.rows()[1]["username"].toString() == "bob");

        SqlDatabase::removeDatabase(connName);
#endif
    }
}
