#include <Kite/Core.h>
#include <Kite/Sql.h>

#include "TestAssert.h"
#include <optional>

using namespace Kite;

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

