#include <Kite/Kite.h>
#include "TelemetrySchema.h"

int main()
{
    const String dbPath = Dir::tempPath() + "/kite_sql_dsl_example.db";
    File::remove(dbPath);

    if (not SqlDatabase::addDatabase("QSQLITE", "telemetry", DatabaseName{dbPath}))
    {
        eprintln("Failed to connect to SQLite database");
        return 1;
    }

    // 1. Create all tables directly from generated TelemetrySchema.h (zero raw CREATE TABLE in C++)
    Db::Telemetry::createAllTables();

    auto d = Db::Telemetry::Devices;
    auto logs = Db::Telemetry::TelemetryLogs;

    // 2. Fluent insert & update builders (only specified columns are emitted)
    const int64 plc1Id = d.insert()
                          .name("PLC-01").port(502).active(true)
                          .returning(d.id)
                          .returnedRows()[0]["id"].toLongLong();

    // Multi-row insert in a single fluent chain
    d.insert()
        .name("PLC-02").port(503).active(true).row()
        .name("RTU-03").port(0).active(false);

    d.update().port(1502).where(d.id == plc1Id);

    logs.insert()
        .deviceId(plc1Id)
        .temperature(24.7)
        .createdAt(DateTime::isoString());

    // 3. Strongly typed JOIN query with automatic column casting via row[col]
    println("Active PLC controllers (SqlRecord + JOIN):");
    for (auto row : logs.select(d.name, d.port, logs.temperature)
                        .join(d, logs.deviceId == d.id)
                        .where(d.active == true and d.name.like("%PLC%") and not (d.port == 0))
                        .orderBy(d.name.desc()))
    {
        println(" - {} (port {}, temp: {} C)", row[d.name], row[d.port], row[logs.temperature]);
    }

    // 4. Materialize strongly typed Device structs via .toList()
    println("Active PLC controllers (toList):");
    for (auto dev : d.select().where(d.active == true).orderBy(d.name).toList())
    {
        println(" * {} -> port {}", dev.name, dev.port);
    }

    // 5. Export query results directly to JSON (Compact by default)
    println("JSON: {}", d.select().where(d.active == true).toJson().toString());

    SqlDatabase::removeDatabase("telemetry");
    File::remove(dbPath);
    return 0;
}
