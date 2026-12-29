#include "measurements/measurement_rows.hpp"
#include "measurements/csv.hpp"
#include "database/database.hpp"
#include "database/sqlite_reader.hpp"
#include "database/sqlite_statement.hpp"
#include <algorithm>
#include <mutex>
#include <stdexcept>

namespace measurement_rows {
namespace {
// Only these two fixed column names can enter SQL.
const char* address_column(Source source) {
    return source==Source::LoraWan ? "deveui" : "ieee";
}
std::string sensor_id(Source source,const std::string& address) {
    return source==Source::LoraWan ? lora_sensor_id(address) : zigbee_sensor_id(address);
}
void validate_filters(Source source,const std::vector<std::string>& codes,const std::vector<std::string>& addresses) {
    if (codes.size()>100 || addresses.size()>500) throw std::invalid_argument("Trop de filtres.");
    for (const auto& code : codes) if (!valid_code(code)) throw std::invalid_argument("Grandeur invalide.");
    for (const auto& address : addresses) {
        auto normalized=source==Source::LoraWan ? normalize_eui(address) : normalize_zigbee_ieee(address);
        if (normalized!=address) throw std::invalid_argument("Adresse de sonde invalide.");
    }
}
void filter(std::string& sql,const std::string& column,const std::vector<std::string>& values) {
    if (values.empty()) return;
    sql+=" AND "+column+" IN (";
    for (std::size_t i=0;i<values.size();++i) sql+=i ? ",?" : "?";
    sql+=")";
}
int bind_filters(SqliteStatement& q,const std::vector<std::string>& codes,const std::vector<std::string>& addresses) {
    int index=1;
    for (const auto& code : codes) q.bind(index++,code);
    for (const auto& address : addresses) q.bind(index++,address);
    return index;
}
}
json recent(Database& database,Source source,int limit,const std::vector<std::string>& codes,
            const std::vector<std::string>& addresses) {
    if (limit<1 || limit>100) throw std::invalid_argument("Limite invalide.");
    validate_filters(source,codes,addresses);
    const std::string column=address_column(source);
    std::string sql="SELECT m.timestamp_utc,m."+column+",m.type,m.value,d.name FROM measurements m "
                    "JOIN devices d ON d."+column+"=m."+column+" WHERE 1=1";
    filter(sql,"m.type",codes); filter(sql,"m."+column,addresses);
    sql+=" ORDER BY m.timestamp_utc DESC,m.id DESC LIMIT ?";
    std::lock_guard<std::mutex> lock(database.mutex());
    SqliteStatement q(database.handle(),sql.c_str());
    q.bind(bind_filters(q,codes,addresses),limit);
    json rows=json::array();
    while (q.step()) rows.push_back({{"timestamp_utc",q.str(0)},{"sensorId",sensor_id(source,q.str(1))},
        {"type",q.str(2)},{"value",q.num(3)},{"device_name",q.str(4)}});
    return rows;
}
void export_csv(const std::string& path,Source source,const std::vector<std::string>& codes,
                const std::vector<std::string>& addresses,const std::function<void(const std::string&)>& write) {
    if (codes.empty() || addresses.empty()) throw std::invalid_argument("Sélectionnez des grandeurs et des sondes à exporter.");
    validate_filters(source,codes,addresses);
    const std::string column=address_column(source);
    std::string sql="SELECT m.timestamp_utc,m."+column+",d.name,m.type,m.value FROM measurements m "
                    "JOIN devices d ON d."+column+"=m."+column+" WHERE 1=1";
    filter(sql,"m.type",codes); filter(sql,"m."+column,addresses); sql+=" ORDER BY m.id";
    // Read through a separate connection so exporting does not hold the ingestion mutex.
    SqliteReader reader(path);
    SqliteStatement q(reader.get(),sql.c_str());
    bind_filters(q,codes,addresses);
    write(csv_header);
    while (q.step()) {
        auto value=q.str(4);
        std::replace(value.begin(),value.end(),'.',',');
        write(csv_text(q.str(0))+";"+csv_text(sensor_id(source,q.str(1)))+";"+csv_text(q.str(2))+";"+
              csv_text(q.str(3))+";"+value+"\r\n");
    }
}
}
