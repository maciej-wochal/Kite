#include <Kite/Kite.h>
#include "MigratedSchema.h"

int main()
{
    const String dbPath = Dir::tempPath() + "/kite_sql_migrations_example.db";
    File::remove(dbPath);

    if (not SqlDatabase::addDatabase("QSQLITE", "plant", DatabaseName{dbPath}))
    {
        eprintln("Failed to connect to SQLite database");
        return 1;
    }

    SqlDatabase db = SqlDatabase::database("plant");
    println("Database schema version before migration: {}", db.schemaVersion());

    // 1. Execute all migrations (001_init.sql -> 002_add_location.sql) inside atomic transactions:
    if (not Db::Plant::migrate())
    {
        eprintln("Migration failed: {}", db.lastError().text);
        return 1;
    }
    println("Database schema version after migration: {}", db.schemaVersion());

    // 2. Calling migrate() again safely skips already applied versions:
    Db::Plant::migrate();

    // 3. Use the 'location' column added in migration 002 (verified at compile time):
    auto d = Db::Plant::Devices;
    d.insert({.name = "PLC-02", .port = 503, .location = "Warehouse B"});

    for (auto row : d.select().orderBy(d.id))
    {
        println(" - {} (port {}, location: {})", row[d.name], row[d.port], row[d.location]);
    }

    SqlDatabase::removeDatabase("plant");
    File::remove(dbPath);
    return 0;
}
