#include <Kite/Kite.h>

#include "ClusterSchema.h"
#include "ProfileSchema.h"
#include "SensorsCsvSchema.h"
#include "ServiceSettingsSchema.h"

int main()
{
    auto cluster = AppModels::ClusterConfig::fromJson(R"({
        "cluster": "eu-central",
        "nodes": [{ "name": "PLC-01", "active": true, "net": { "port": 502, "tags": ["edge", "modbus"] } }]
    })");
    cluster.nodes[0].net.port = 5020;
    println("JSON node: {} -> port {}", cluster.nodes[0].name, cluster.nodes[0].net.port);

    auto profile = AppModels::DeviceProfile::fromXml(R"(
        <device_profile id="7" enabled="true">
            <title>Plant Gateway</title>
            <endpoint host="192.168.1.50" port="8443"/>
        </device_profile>
    )");
    println("XML device #{}: {} ({}:{})", profile.id, profile.title, profile.endpoint.host, profile.endpoint.port);

    auto table = AppModels::SensorTable::fromCsv("sensor_id;location;temperature;online\n101;Boiler;72.4;true\n");
    for (const auto& row : table.rows)
        println("CSV sensor #{}: {} = {} C (online={})", row.sensorId, row.location, row.temperature, row.online);

    AppModels::ServiceConfig cfg{};
    println("INI defaults: {} listening on {}:{}", cfg.serviceName, cfg.network.host, cfg.network.port);

    return 0;
}
