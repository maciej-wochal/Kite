# Working with Single and Multiple Databases (Kite/Sql.h and kite_sql_gen)

The `Kite/Sql.h` module operates in a **Zero-Config model for single databases** and an **Explicit Context / Namespace model for multiple databases**. All connections are managed through a thread-safe connection pool (`SqlPool`).

---

## 1. Single Database with Default Connection ("default")

The simplest setup for applications using a single database.

### Schema Generation (CLI or CMake Automation)
```bash
./build/kite_sql_gen --driver QSQLITE --migrations-dir migrations/ --db app.db --out DbSchema.h
```

In projects using `find_package(Kite REQUIRED)` or `FetchContent`, the generated header refreshes automatically whenever `.sql` files change via `kite_add_sql_schema(...)`:
```cmake
find_package(Kite REQUIRED)
add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE Kite::Kite)

kite_add_sql_schema(
    TARGET my_app
    OUTPUT "\${CMAKE_CURRENT_BINARY_DIR}/DbSchema.h"
    MIGRATIONS_DIR "\${CMAKE_CURRENT_SOURCE_DIR}/migrations"
    NAMESPACE "Db"
)
```

### Usage in C++
```cpp
#include <Kite/Kite.h>
#include "DbSchema.h"

int main()
{
    SqlDatabase db = SqlDatabase::database("QSQLITE", "app.db");
    if (!db.isValid())
    {
        eprintln("Connection error: {}", db.lastError().text);
        return 1;
    }

    Db::migrate(); // or Db::createAllTables()

    Db::Users.insert().name("John Doe").email("john@example.com");
    auto users = Db::Users.select().where(Db::Users.name.like("%John%")).toList();
    return 0;
}
```

---

## 2. Single Database with a Named Connection

When registering a single database under a custom name (e.g. `"main_db"`), generated code targeting `"default"` **automatically resolves to the sole registered connection** without needing explicit `db(...)` calls:

```cpp
SqlDatabase db = SqlDatabase::database("QSQLITE", "main_db", "app.db");
Db::migrate("main_db");

// Works without passing "main_db" because exactly one connection is registered:
Db::Users.insert().name("Jane Smith").email("jane@example.com");
```

**Note:** Once a second database connection is registered, automatic `"default"` fallback is disabled and raises `SqlError::ConnectionError` (`Ambiguous 'default' database connection`) to prevent writing to the wrong database.

---

## 3. Multiple Databases Sharing the Same Schema (Primary + Replica / Test DB)

When two or more databases share an identical schema (such as `primary` and `replica`), generate **one** shared header `DbSchema.h` from your migrations directory:

```bash
./build/kite_sql_gen --driver QSQLITE --migrations-dir migrations/ --db app.db --namespace Db --out DbSchema.h
```

### Connecting & Verifying Schema Versions at Startup
```cpp
SqlDatabase dbPrimary = SqlDatabase::database("QSQLITE", "primary", "primary.db");
SqlDatabase dbReplica = SqlDatabase::database("QSQLITE", "replica", "replica.db");

// PostgreSQL (`QPSQL` / `libpq`, default port 5432):
// SqlDatabase dbPg = SqlDatabase::database(
//     "QPSQL", "primary",
//     HostName{"10.0.0.1"}, Port{5432}, DatabaseName{"prod"}, UserName{"app"}, Password{"secret"},
//     ConnectTimeout{Seconds(5)}, PoolSize{2, 16}
// );

if (!Db::migrate("primary") || !Db::migrate("replica"))
{
    eprintln("Migration failed! primary: {}, replica: {}",
             dbPrimary.lastError().text, dbReplica.lastError().text);
    return 1;
}

if (dbPrimary.schemaVersion() != dbReplica.schemaVersion())
{
    eprintln("Schema version mismatch: primary=v{}, replica=v{}",
             dbPrimary.schemaVersion(), dbReplica.schemaVersion());
    return 1;
}
```
*(When working with pre-provisioned databases without migrations, call `Db::verifyAllTables("primary")` to verify that all tables and columns match the generated schema).*

### Batch Inserts, Subqueries, CTEs (SqlWith) and Self-Joins
```cpp
auto rows = Db::Users.rows();
rows.name("John").email("john@example.com").row()
    .name("Jane").email("jane@example.com");

SqlCommand tx = dbPrimary.transaction({
    dbReplica.transaction({ Db::Users.insertBatch(rows).orIgnore() }),
    Db::Users.insertBatch(rows).orIgnore()
});

// Subqueries & Common Table Expressions (SqlWith):
auto bannedUserIds = Db::Users.select(Db::Users.id).where(Db::Users.banned == true);
auto validOrders = Db::Orders.select().where(Db::Orders.userId.notIn(bannedUserIds)).toList();

SqlWith activeUsers("active_users", Db::Users.select(Db::Users.id, Db::Users.email).where(Db::Users.active == true));
auto joinedWithCte = Db::Orders.select(Db::Orders.id, activeUsers(Db::Users.email))
                               .with(activeUsers)
                               .join(activeUsers, Db::Orders.userId == activeUsers(Db::Users.id))
                               .exec();

// Self-joins with table.as("alias"):
const auto e = Db::Employees.as("e");
const auto m = Db::Employees.as("m");
auto teamRows = e.select(e.name, m.name).leftJoin(m, e.managerId == m.id).exec();
```

---

## 3a. PostgreSQL (QPSQL) and MySQL / MariaDB (QMYSQL) Specifics

* **PostgreSQL (`KITE_ENABLE_POSTGRES`):** Positional `?` placeholders automatically rewrite to `$1, $2, ...`; `.onConflict(col).doUpdate(...)` emits `ON CONFLICT(col) DO UPDATE SET ...`; `.returning(...)` populates `returnedRows()` and `lastInsertId()`.
* **MySQL / MariaDB (`KITE_ENABLE_MYSQL`):** `.onConflict(col).doUpdate(...)` emits `ON DUPLICATE KEY UPDATE ...`; `.onConflictDoNothing()` / `.orIgnore()` emits `INSERT IGNORE INTO ...`; `table.as("alias")`, `SqlWith`, and subqueries hoist cleanly into `WITH` clauses.

---

## 3b. Runtime Driver Loading (`Kite::Library`) & Licensing Safety

### Dynamic Driver Loading (`dlopen` / `LoadLibraryExW`)
When built with `KITE_ENABLE_SQLITE`, `KITE_ENABLE_POSTGRES`, or `KITE_ENABLE_MYSQL`, Kite links against the C client libraries detected by CMake at configure time. For applications that ship optional database backends, deploy to target machines where a SQL client library may not be pre-installed, or enforce strict runtime boundaries for license compliance, `Kite::Library` (`<Kite/Library.h>`) provides cross-platform runtime loading over `dlopen` (Linux/macOS/BSD) and `LoadLibraryExW` (Windows):

```cpp
#include <Kite/Library.h>
#include <Kite/Sql.h>

// Load a database client or plugin library at runtime without a hard link-time dependency:
#ifdef _WIN32
Kite::Library mariaDriver("libmariadb.dll");
#elif defined(__APPLE__)
Kite::Library mariaDriver("libmariadb.3.dylib");
#else
Kite::Library mariaDriver("libmariadb.so.3");
#endif

if (mariaDriver.load())
{
    // Resolve C API symbols dynamically via mariaDriver.resolve("mysql_init"), etc.,
    // or load an application-specific SQL driver plugin module.
}
```

To omit compile-time linkage to external SQL client libraries altogether, disable the optional CMake flags:
```bash
cmake -B build -DKITE_ENABLE_MYSQL=OFF -DKITE_ENABLE_POSTGRES=OFF
```

### Licensing Safety for Apache-2.0 and Commercial Applications

Kite itself is licensed under **Apache-2.0**, which permits proprietary and commercial distribution. However, the underlying database client libraries have distinct license terms that govern how application binaries may be linked and distributed:

| Backend | Client Library | License | Apache-2.0 & Commercial App Compatibility |
| :--- | :--- | :--- | :--- |
| **SQLite** | `libsqlite3` | Public Domain | Fully compatible (static or dynamic linking) |
| **PostgreSQL** | `libpq` | PostgreSQL License (BSD/MIT-style) | Fully compatible (static or dynamic linking) |
| **MariaDB** | `libmariadb` (Connector/C) | **LGPL v2.1** | **Compatible via dynamic linking / runtime `Kite::Library` loading** |
| **MySQL** | `libmysqlclient` (Oracle) | **GPLv2** (with FOSS exception) | **Copyleft** — incompatible with closed-source distribution without a commercial Oracle license |

#### Practical Guidelines for Commercial / Proprietary Distributions
1. **Prioritize libmariadb (LGPL v2.1) over libmysqlclient (GPLv2):**
   Kite's `CMakeLists.txt` intentionally searches for `mariadb` before `mysqlclient` (`find_library(KITE_MYSQL_LIBRARY NAMES mariadb mysqlclient)`). `libmariadb` is protocol-compatible with both MariaDB and MySQL servers while being licensed under **LGPL v2.1**.
2. **Use Dynamic Linking or Runtime Loading (Kite::Library):**
   Linking `libmariadb` dynamically as a shared library (`.so` / `.dylib` / `.dll`) or loading it at runtime via `Kite::Library` (`dlopen` / `LoadLibrary`) preserves the end user's ability to replace or relink the LGPL component—allowing Apache-2.0 and proprietary commercial applications to distribute without disclosing their own source code (subject to standard LGPL v2.1 notice and library replacement terms).
3. **Avoid Distributing GPLv2 libmysqlclient in Closed-Source Software:**
   Oracle's `libmysqlclient` is licensed under GPLv2, and its FOSS License Exception applies only to approved open-source licenses—not proprietary commercial software. On build hosts where both client libraries are installed, verify with `ldd`, `otool -L`, or `dumpbin /dependents` that your executable links against `libmariadb` rather than `libmysqlclient`, or pass `-DKITE_MYSQL_LIBRARY=/path/to/libmariadb.so` explicitly.

---

## 4. Multiple Databases with Different Schemas and Table Name Collisions

When two databases have **different columns** and share SQL table names, generate separate headers with distinct `--namespace` and `--connection` flags:

```bash
./build/kite_sql_gen --driver QSQLITE --init-sql app.sql   --db app.db   --namespace AppDb   --connection app_db   --out AppSchema.h
./build/kite_sql_gen --driver QSQLITE --init-sql audit.sql --db audit.db --namespace AuditDb --connection audit_db --out AuditSchema.h
```

```cpp
#include <Kite/Kite.h>
#include "AppSchema.h"
#include "AuditSchema.h"

int main()
{
    SqlDatabase appDb   = SqlDatabase::database("QSQLITE", "app_db",   "app.db");
    SqlDatabase auditDb = SqlDatabase::database("QSQLITE", "audit_db", "audit.db");

    AppDb::createAllTables();
    AuditDb::createAllTables();

    AppDb::Users.insert().email("john@example.com");
    AuditDb::Users.insert().username("jdoe").loginCount(1);
    return 0;
}
```
