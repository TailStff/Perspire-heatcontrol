#include "measurements/history_statistics.hpp"
#include "database/sqlite_reader.hpp"
#include "database/sqlite_statement.hpp"
#include "store.hpp"
#include <cstdint>

namespace {
json source_statistics(const std::string& path,bool zigbee) {
    SqliteReader reader(path);
    // Both identifiers are fixed here. The device/time indexes cover the join.
    const std::string key=zigbee ? "ieee" : "deveui";
    const std::string sql="SELECT d."+key+",d.name,COUNT(m."+key+"),MIN(m.timestamp_utc),MAX(m.timestamp_utc) "
        "FROM devices d LEFT JOIN measurements m ON m."+key+"=d."+key+
        " GROUP BY d."+key+",d.name ORDER BY d.name,d."+key;
    SqliteStatement query(reader.get(),sql.c_str());
    std::int64_t count=0;
    json sensors=json::array();
    while (query.step()) {
        auto n=query.int64(2);
        count+=n;
        sensors.push_back({{"sensorId",zigbee ? zigbee_sensor_id(query.str(0)) : lora_sensor_id(query.str(0))},
            {"name",query.str(1)},{"count",n},
            {"first",query.is_null(3) ? json(nullptr) : json(query.str(3))},
            {"last",query.is_null(4) ? json(nullptr) : json(query.str(4))}});
    }
    return {{"count",count},{"sensors",std::move(sensors)}};
}
}

json HistoryStatistics::collect() const {
    auto lora=source_statistics(store_.lorawan_database().path(),false);
    auto zigbee=source_statistics(store_.zigbee_database().path(),true);
    auto total=lora.at("count").get<std::int64_t>()+zigbee.at("count").get<std::int64_t>();
    return {{"total",total},{"lorawan",std::move(lora)},{"zigbee",std::move(zigbee)}};
}
