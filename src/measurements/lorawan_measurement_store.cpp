#include "measurements/lorawan_measurement_store.hpp"
#include "common.hpp"
#include "catalog_repository.hpp"
#include "database/database.hpp"
#include "database/sqlite_statement.hpp"
#include <mutex>
#include <stdexcept>

namespace { using Statement = SqliteStatement; }

std::size_t LoraWanMeasurementStore::record_measurements(const std::string& eui,const std::string& timestamp,
    const std::function<MeasurementValues(const json&)>& decode) {
    std::lock_guard<std::mutex> l(database_.mutex());
    std::string profile_id;
    {
        Statement device(database_.handle(),"SELECT profile FROM devices WHERE deveui=? AND enabled=1");
        device.bind(1,eui);
        if (!device.step()) return 0;
        profile_id=device.str(0);
    }
    auto values=decode(catalog_.profile_mappings(profile_id));
    if (values.empty()) return 0;
    std::size_t recorded=0;
    database_.exec("BEGIN IMMEDIATE");
    try {
        for (const auto& v : values) {
            if (!catalog_.has_quantity(v.first)) continue;
            Statement insert(database_.handle(), "INSERT INTO measurements(timestamp_utc,deveui,type,value) VALUES(?,?,?,?)");
            insert.bind(1,timestamp); insert.bind(2,eui); insert.bind(3,v.first); insert.bind(4,v.second); insert.step();
            ++recorded;
        }
        database_.exec("COMMIT");
    } catch (...) { database_.exec("ROLLBACK"); throw; }
    return recorded;
}

