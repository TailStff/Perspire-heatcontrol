#include "lorawan/lorawan_repository.hpp"
#include "catalog_repository.hpp"
#include "database/database.hpp"
#include "database/sqlite_statement.hpp"
#include <mutex>
#include <stdexcept>

namespace {
using Statement = SqliteStatement;
// The caller holds the database mutex. Missing devices must never be treated as empty.
std::int64_t count_device_measurements(sqlite3* db,const std::string& eui) {
    Statement q(db,"SELECT (SELECT COUNT(*) FROM measurements WHERE deveui=d.deveui) FROM devices d WHERE deveui=?");
    q.bind(1,eui);
    if (!q.step()) throw std::invalid_argument("Sonde introuvable.");
    return q.int64(0);
}
}

json LoraWanRepository::settings() {
    std::lock_guard<std::mutex> l(database_.mutex());
    Statement q(database_.handle(), "SELECT value FROM settings WHERE id=1"); q.step();
    return json::parse(q.str(0));
}

void LoraWanRepository::save_settings(const json& j) {
    std::lock_guard<std::mutex> l(database_.mutex());
    Statement q(database_.handle(), "UPDATE settings SET value=? WHERE id=1"); q.bind(1, j.dump()); q.step();
}

json LoraWanRepository::devices() {
    json result=json::array();
    for (const auto& sensor : sensors()) result.push_back(sensor->to_json());
    return result;
}

std::vector<std::unique_ptr<Sensor>> LoraWanRepository::sensors() {
    std::lock_guard<std::mutex> l(database_.mutex());
    Statement q(database_.handle(), "SELECT deveui,name,profile,enabled,color FROM devices ORDER BY deveui");
    std::vector<std::unique_ptr<Sensor>> result;
    while (q.step()) {
        result.push_back(std::make_unique<LoraWanSensor>(json{{"deveui",q.str(0)},{"name",q.str(1)},
            {"profile",q.str(2)},{"enabled",q.integer(3)!=0},{"color",q.str(4)}}));
    }
    return result;
}

void LoraWanRepository::save_device(const json& j) {
    LoraWanSensor sensor(j);
    auto eui=sensor.deveui(), name=sensor.name(), color=sensor.color();
    auto profile=j.at("profile").get<std::string>();
    bool enabled=sensor.enabled();
    (void)catalog_.profile_mappings(profile);
    std::lock_guard<std::mutex> l(database_.mutex());
    Statement q(database_.handle(), "INSERT INTO devices(deveui,name,profile,enabled,color) VALUES(?,?,?,?,?) "
                     "ON CONFLICT(deveui) DO UPDATE SET name=excluded.name,profile=excluded.profile,enabled=excluded.enabled,"
                     "color=excluded.color");
    q.bind(1,eui); q.bind(2,name); q.bind(3,profile); q.bind(4,enabled ? 1 : 0);
    q.bind(5,color); q.step();
}

std::int64_t LoraWanRepository::device_measurement_count(const std::string& deveui) {
    auto eui=normalize_eui(deveui);
    std::lock_guard<std::mutex> l(database_.mutex());
    return count_device_measurements(database_.handle(),eui);
}

std::int64_t LoraWanRepository::delete_device(const std::string& deveui,bool delete_history) {
    auto eui=normalize_eui(deveui);
    std::lock_guard<std::mutex> l(database_.mutex());
    database_.exec("BEGIN IMMEDIATE");
    try {
        auto count=count_device_measurements(database_.handle(),eui);
        if (count && !delete_history)
            throw std::invalid_argument("Cette sonde possède un historique. Confirmez sa suppression également.");
        if (count) {
            Statement history(database_.handle(),"DELETE FROM measurements WHERE deveui=?");
            history.bind(1,eui); history.step();
        }
        Statement device(database_.handle(),"DELETE FROM devices WHERE deveui=?");
        device.bind(1,eui); device.step();
        database_.exec("COMMIT");
        return count;
    } catch (...) {
        database_.exec("ROLLBACK");
        throw;
    }
}

