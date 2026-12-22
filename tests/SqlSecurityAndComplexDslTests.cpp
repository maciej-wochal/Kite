#include <Kite/Core.h>
#include <Kite/Sql.h>

#include "TestAssert.h"
#include <optional>

using namespace Kite;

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
        SqlDatabase schemaDb = SqlDatabase::database(connName);
        assert(schemaDb.isOpen());

        assert(schemaDb.exec("CREATE TABLE users_meta (id INTEGER PRIMARY KEY, username TEXT NOT NULL, score REAL)"));
        assert(schemaDb.exec("CREATE TABLE audit_logs (log_id INTEGER PRIMARY KEY, action TEXT)"));

        const StringList tbls = schemaDb.tables();
        assert(tbls.size() == 2);
        assert(tbls.contains("users_meta"));
        assert(tbls.contains("audit_logs"));

        const SqlRecord rec = schemaDb.record("users_meta");
        assert(rec.count() == 3);
        assert(rec.fieldName(0) == "id");
        assert(rec.fieldName(1) == "username");
        assert(rec.fieldName(2) == "score");
        assert(schemaDb.record("nonexistent_table_xyz").isEmpty());

        SqlQuery qPos(schemaDb);
        qPos.prepare("INSERT INTO users_meta (username, score) VALUES (?, ?)");
        qPos.bindValue(Variant("alice"));
        qPos.bindValue(Variant(98.5));
        const auto posBound = qPos.boundValues();
        assert(posBound.size() == 2);
        assert(posBound.value("0").toString() == "alice");
        assert(qPos.exec());
        assert(qPos.numRowsAffected() == 1);
        assert(qPos.numRowsAffected() == qPos.rowsAffected());

        SqlQuery qNamed(schemaDb);
        qNamed.prepare("INSERT INTO users_meta (username, score) VALUES (:user, :pts)");
        qNamed.bindValue(":user", Variant("bob"));
        qNamed.bindValue(":pts", Variant(77.0));
        const auto namedBound = qNamed.boundValues();
        assert(namedBound.size() == 2);
        assert(namedBound.value(":user").toString() == "bob");
        assert(namedBound.value(":pts").toDouble() == 77.0);
        assert(qNamed.exec());
        assert(qNamed.numRowsAffected() == 1);

        SqlQuery qCheck(schemaDb);
        qCheck.prepare("SELECT username FROM users_meta ORDER BY id");
        assert(qCheck.exec());
        assert(qCheck.rowCount() == 2);
        assert(qCheck.rows()[0]["username"].toString() == "alice");
        assert(qCheck.rows()[1]["username"].toString() == "bob");

        SqlDatabase::removeDatabase(connName);
#endif
    }
}
