#include "measurements/measurement_store.hpp"
#include "measurements/csv.hpp"
#include "common.hpp"
#include "database/database.hpp"
#include "database/sqlite_statement.hpp"
#include <sqlite3.h>
#include <memory>
#include <mutex>
#include <stdexcept>

namespace { using Statement = SqliteStatement; }

std::size_t MeasurementStore::record_measurements(const std::string& eui,const std::string& timestamp,
    const std::function<MeasurementValues(const json&)>& decode) {
    std::lock_guard<std::mutex> l(database_.mutex());
    Statement profile(database_.handle(), "SELECT p.mappings FROM devices d JOIN profiles p ON p.id=d.profile WHERE d.deveui=? AND d.enabled=1");
    profile.bind(1,eui);
    if (!profile.step()) return 0;
    auto values=decode(json::parse(profile.str(0)));
    if (values.empty()) return 0;
    std::size_t recorded=0;
    database_.exec("BEGIN IMMEDIATE");
    try {
        for (const auto& v : values) {
            Statement known(database_.handle(),"SELECT 1 FROM quantities WHERE code=?");
            known.bind(1,v.first);
            if (!known.step()) continue;
            Statement insert(database_.handle(), "INSERT INTO measurements(timestamp_utc,deveui,type,value) VALUES(?,?,?,?)");
            insert.bind(1,timestamp); insert.bind(2,eui); insert.bind(3,v.first); insert.bind(4,v.second); insert.step();
            ++recorded;
        }
        database_.exec("COMMIT");
    } catch (...) { database_.exec("ROLLBACK"); throw; }
    return recorded;
}

json MeasurementStore::recent(int limit,const std::vector<std::string>& codes,const std::vector<std::string>& devices) {
    if (limit < 1 || limit > 100) throw std::invalid_argument("Limite invalide");
    if (codes.size()>100 || devices.size()>500) throw std::invalid_argument("Trop de filtres.");
    for (const auto& code : codes) if (!valid_code(code)) throw std::invalid_argument("Grandeur invalide.");
    for (const auto& device : devices) if (normalize_eui(device)!=device) throw std::invalid_argument("DevEUI invalide.");
    std::lock_guard<std::mutex> l(database_.mutex());
    std::string sql="SELECT m.timestamp_utc,m.deveui,m.type,m.value,d.name FROM measurements m "
                    "JOIN devices d ON d.deveui=m.deveui WHERE 1=1";
    auto filter=[&](const char* column,const std::vector<std::string>& values) {
        if (values.empty()) return;
        sql+=" AND "; sql+=column; sql+=" IN (";
        for (std::size_t i=0;i<values.size();++i) sql+=i ? ",?" : "?";
        sql+=")";
    };
    filter("m.type",codes); filter("m.deveui",devices);
    sql+=" ORDER BY m.timestamp_utc DESC,m.id DESC LIMIT ?";
    Statement q(database_.handle(),sql.c_str());
    int index=1;
    for (const auto& code : codes) q.bind(index++,code);
    for (const auto& device : devices) q.bind(index++,device);
    q.bind(index,limit); json a = json::array();
    while (q.step()) a.push_back({{"timestamp_utc",q.str(0)},{"sensorId",lora_sensor_id(q.str(1))},{"type",q.str(2)},
                                  {"value",q.num(3)},{"device_name",q.str(4)}});
    return a;
}


void MeasurementStore::export_csv(const std::vector<std::string>& codes,const std::vector<std::string>& devices,
                       const std::function<void(const std::string&)>& write) {
    if (codes.empty() || codes.size()>100 || devices.empty() || devices.size()>500)
        throw std::invalid_argument("Sélectionnez des grandeurs et des sondes à exporter.");
    for (const auto& code : codes) if (!valid_code(code)) throw std::invalid_argument("Grandeur invalide.");
    for (const auto& eui : devices) if (normalize_eui(eui)!=eui) throw std::invalid_argument("DevEUI invalide.");
    // A separate read connection keeps ingestion independent of the export.
    sqlite3* raw = nullptr;
    int rc = sqlite3_open_v2(database_.path().c_str(), &raw, SQLITE_OPEN_READONLY, nullptr);
    std::unique_ptr<sqlite3,decltype(&sqlite3_close)> db(raw,sqlite3_close);
    if (rc!=SQLITE_OK) throw std::runtime_error("Ouverture de la base d’export impossible.");
    sqlite3_busy_timeout(raw,5000);
    std::string sql = "SELECT m.timestamp_utc,m.deveui,d.name,m.type,m.value "
                      "FROM measurements m JOIN devices d ON d.deveui=m.deveui "
                      "WHERE m.type IN (";
    for (std::size_t i=0;i<codes.size();i++) sql += i ? ",?" : "?";
    sql += ") AND m.deveui IN (";
    for (std::size_t i=0;i<devices.size();i++) sql += i ? ",?" : "?";
    sql += ") ORDER BY m.id";
    Statement query(raw,sql.c_str());
    int index=1;
    for (const auto& code : codes) query.bind(index++,code);
    for (const auto& eui : devices) query.bind(index++,eui);
    // CSV identifiers retain all 64 bits and use a short protocol prefix.
    write(csv_header);
    while (query.step()) {
        std::string row;
        for (int i=0;i<4;i++) { row += csv_text(i==1 ? lora_sensor_id(query.str(i)) : query.str(i)); row += ';'; }
        auto value=query.str(4);
        std::replace(value.begin(),value.end(),'.',',');
        row += value + "\r\n";
        write(row);
    }
}
