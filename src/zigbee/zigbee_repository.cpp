#include "zigbee/zigbee_repository.hpp"
#include "configuration_repository.hpp"
#include "database/database.hpp"
#include "database/sqlite_statement.hpp"
#include "database/sqlite_reader.hpp"
#include "measurements/csv.hpp"
#include "mqtt.hpp"
#include "sensors/sensor.hpp"
#include <mutex>
#include <algorithm>
#include <regex>
#include <set>
#include <stdexcept>

namespace {
void append_filter(std::string& sql,const char* column,const std::vector<std::string>& values) {
    if (values.empty()) return;
    sql+=" AND "; sql+=column; sql+=" IN (";
    for (std::size_t i=0;i<values.size();++i) sql+=i ? ",?" : "?";
    sql+=")";
}
void bind_filters(SqliteStatement& q,const std::vector<std::string>& codes,const std::vector<std::string>& addresses) {
    int index=1;
    for (const auto& code : codes) q.bind(index++,code);
    for (const auto& address : addresses) q.bind(index++,address);
}
}

json validate_zigbee_settings(const json& settings) {
    auto result=validate_mqtt_settings(settings);
    auto topic=result.at("topic").get<std::string>();
    static const std::regex pattern("^[A-Za-z0-9_-]+(/[A-Za-z0-9_-]+)*$");
    if (topic.size()>128 || !std::regex_match(topic,pattern))
        throw std::invalid_argument("Préfixe MQTT Zigbee invalide.");
    return result;
}

json ZigbeeRepository::settings() {
    std::lock_guard<std::mutex> lock(database_.mutex());
    SqliteStatement q(database_.handle(),"SELECT value FROM settings WHERE id=1");
    if (!q.step()) throw std::runtime_error("Configuration Zigbee absente.");
    return json::parse(q.str(0));
}
void ZigbeeRepository::save_settings(const json& settings) {
    auto validated=validate_zigbee_settings(settings);
    std::lock_guard<std::mutex> lock(database_.mutex());
    SqliteStatement q(database_.handle(),"UPDATE settings SET value=? WHERE id=1");
    q.bind(1,validated.dump()); q.step();
}
json ZigbeeRepository::devices() {
    json result=json::array();
    for (const auto& sensor : sensors()) {
        result.push_back(sensor->to_json());
    }
    return result;
}
std::vector<std::unique_ptr<Sensor>> ZigbeeRepository::sensors() {
    std::lock_guard<std::mutex> lock(database_.mutex());
    SqliteStatement q(database_.handle(),"SELECT ieee,name,topic,enabled,color,mappings FROM devices ORDER BY name,ieee");
    std::vector<std::unique_ptr<Sensor>> result;
    while (q.step()) {
        result.push_back(std::make_unique<ZigbeeSensor>(ZigbeeSensor::from_storage(
            {{"ieee",q.str(0)},{"name",q.str(1)},{"topic",q.str(2)},{"enabled",q.integer(3)!=0},{"color",q.str(4)}},
            json::parse(q.str(5)))));
    }
    return result;
}
void ZigbeeRepository::save_device(const json& device) {
    ZigbeeSensor sensor(device);
    auto d=sensor.to_json();
    auto mappings=configuration_.profile_mappings(sensor.profile());
    auto quantities=configuration_.quantities();
    std::set<std::string> codes;
    for (const auto& q : quantities) codes.insert(q.at("code").get<std::string>());
    for (const auto& m : mappings)
        if (!codes.count(m.at("code").get<std::string>())) throw std::invalid_argument("Grandeur Zigbee inconnue.");
    std::lock_guard<std::mutex> lock(database_.mutex());
    SqliteStatement existing(database_.handle(),"SELECT ieee FROM devices WHERE topic=?");
    existing.bind(1,d.at("topic").get<std::string>());
    if (existing.step() && existing.str(0)!=sensor.ieee())
        throw std::invalid_argument("Ce topic est déjà associé à une autre sonde Zigbee.");
    SqliteStatement q(database_.handle(),"INSERT INTO devices(ieee,name,topic,enabled,color,mappings) VALUES(?,?,?,?,?,?) "
        "ON CONFLICT(ieee) DO UPDATE SET name=excluded.name,topic=excluded.topic,enabled=excluded.enabled,"
        "color=excluded.color,mappings=excluded.mappings");
    q.bind(1,sensor.ieee()); q.bind(2,d.at("name").get<std::string>());
    q.bind(3,d.at("topic").get<std::string>()); q.bind(4,d.at("enabled").get<bool>() ? 1 : 0);
    q.bind(5,d.at("color").get<std::string>()); q.bind(6,sensor.storage_configuration().dump()); q.step();
}
std::optional<ZigbeeSensor> ZigbeeRepository::device_for_topic(const std::string& topic) {
    std::lock_guard<std::mutex> lock(database_.mutex());
    SqliteStatement q(database_.handle(),"SELECT ieee,name,topic,color,mappings FROM devices WHERE topic=? AND enabled=1");
    q.bind(1,topic);
    if (!q.step()) return std::nullopt;
    return ZigbeeSensor::from_storage({{"ieee",q.str(0)},{"name",q.str(1)},{"topic",q.str(2)},
        {"color",q.str(3)},{"enabled",true}},json::parse(q.str(4)));
}
std::size_t ZigbeeRepository::record(const std::string& address,const std::string& timestamp,const MeasurementValues& values) {
    auto ieee=normalize_zigbee_ieee(address);
    if (values.empty()) return 0;
    std::lock_guard<std::mutex> lock(database_.mutex());
    SqliteStatement enabled(database_.handle(),"SELECT 1 FROM devices WHERE ieee=? AND enabled=1");
    enabled.bind(1,ieee);
    if (!enabled.step()) return 0;
    database_.exec("BEGIN IMMEDIATE");
    try {
        SqliteStatement insert(database_.handle(),"INSERT INTO measurements(timestamp_utc,ieee,type,value) VALUES(?,?,?,?)");
        for (const auto& value : values) {
            insert.bind(1,timestamp); insert.bind(2,ieee); insert.bind(3,value.first); insert.bind(4,value.second);
            insert.step(); insert.reset();
        }
        database_.exec("COMMIT");
    } catch (...) { database_.exec("ROLLBACK"); throw; }
    return values.size();
}
std::int64_t ZigbeeRepository::delete_device(const std::string& address,bool delete_history) {
    auto ieee=normalize_zigbee_ieee(address);
    std::lock_guard<std::mutex> lock(database_.mutex());
    database_.exec("BEGIN IMMEDIATE");
    try {
        SqliteStatement count(database_.handle(),"SELECT (SELECT COUNT(*) FROM measurements WHERE ieee=devices.ieee) FROM devices WHERE ieee=?");
        count.bind(1,ieee);
        if (!count.step()) throw std::invalid_argument("Sonde Zigbee introuvable.");
        auto n=count.int64(0);
        if (n && !delete_history) throw std::invalid_argument("Confirmez aussi la suppression de l’historique.");
        SqliteStatement history(database_.handle(),"DELETE FROM measurements WHERE ieee=?");
        history.bind(1,ieee); history.step();
        SqliteStatement device(database_.handle(),"DELETE FROM devices WHERE ieee=?");
        device.bind(1,ieee); device.step();
        database_.exec("COMMIT");
        return n;
    } catch (...) { database_.exec("ROLLBACK"); throw; }
}

json ZigbeeRepository::recent(int limit,const std::vector<std::string>& codes,const std::vector<std::string>& addresses) {
    std::lock_guard<std::mutex> lock(database_.mutex());
    std::string sql="SELECT m.timestamp_utc,m.ieee,m.type,m.value,d.name FROM measurements m "
                    "JOIN devices d ON d.ieee=m.ieee WHERE 1=1";
    append_filter(sql,"m.type",codes); append_filter(sql,"m.ieee",addresses);
    sql+=" ORDER BY m.timestamp_utc DESC,m.id DESC LIMIT ?";
    SqliteStatement q(database_.handle(),sql.c_str());
    bind_filters(q,codes,addresses);
    q.bind(static_cast<int>(codes.size()+addresses.size()+1),limit);
    json rows=json::array();
    while (q.step()) rows.push_back({{"timestamp_utc",q.str(0)},{"sensorId",zigbee_sensor_id(q.str(1))},
        {"type",q.str(2)},{"value",q.num(3)},{"device_name",q.str(4)}});
    return rows;
}

void ZigbeeRepository::export_csv(const std::vector<std::string>& codes,const std::vector<std::string>& addresses,
                                 const std::function<void(const std::string&)>& write) {
    SqliteReader reader(database_.path());
    std::string sql="SELECT m.timestamp_utc,m.ieee,d.name,m.type,m.value FROM measurements m "
                    "JOIN devices d ON d.ieee=m.ieee WHERE 1=1";
    append_filter(sql,"m.type",codes); append_filter(sql,"m.ieee",addresses);
    sql+=" ORDER BY m.id";
    SqliteStatement q(reader.get(),sql.c_str());
    bind_filters(q,codes,addresses);
    write(csv_header);
    while (q.step()) {
        auto value=q.str(4);
        std::replace(value.begin(),value.end(),'.',',');
        // IEEE addresses are stored as 0x followed by 16 hexadecimal digits.
        write(csv_text(q.str(0))+";"+csv_text(zigbee_sensor_id(q.str(1)))+";"+csv_text(q.str(2))+";"+
              csv_text(q.str(3))+";"+value+"\r\n");
    }
}
