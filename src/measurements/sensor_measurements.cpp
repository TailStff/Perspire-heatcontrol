#include "measurements/sensor_measurements.hpp"
#include "measurements/csv.hpp"
#include "measurements/measurement_rows.hpp"
#include "store.hpp"
#include <algorithm>
#include <set>
#include <stdexcept>

namespace {
struct Selection {
    std::vector<std::string> lora,zigbee;
    explicit Selection(const std::vector<std::string>& sensors) {
        if (sensors.size()>500) throw std::invalid_argument("Trop de sondes.");
        std::set<std::string> seen;
        for (const auto& sensor : sensors) {
            auto id=normalize_sensor_id(sensor);
            if (!seen.insert(id).second) throw std::invalid_argument("Sonde sélectionnée plusieurs fois.");
            if (id.rfind("z:",0)==0) zigbee.push_back("0x"+id.substr(2));
            else lora.push_back(id.substr(2));
        }
    }
};
}
json SensorMeasurements::recent(int limit,const std::vector<std::string>& codes,const std::vector<std::string>& sensors) {
    if (limit<1 || limit>100 || codes.size()>100) throw std::invalid_argument("Limite ou filtres invalides.");
    for (const auto& code : codes) if (!valid_code(code)) throw std::invalid_argument("Grandeur invalide.");
    Selection selection(sensors);
    json rows=json::array();
    if (sensors.empty() || !selection.lora.empty()) rows=measurement_rows::recent(store_.lorawan_database(),measurement_rows::Source::LoraWan,limit,codes,selection.lora);
    if (sensors.empty() || !selection.zigbee.empty())
        for (auto& row : measurement_rows::recent(store_.zigbee_database(),measurement_rows::Source::Zigbee,limit,codes,selection.zigbee)) rows.push_back(std::move(row));
    std::stable_sort(rows.begin(),rows.end(),[](const auto& a,const auto& b) {
        return a.at("timestamp_utc").template get<std::string>()>b.at("timestamp_utc").template get<std::string>();
    });
    if (rows.size()>static_cast<std::size_t>(limit)) rows.erase(rows.begin()+limit,rows.end());
    return rows;
}
void SensorMeasurements::export_csv(const std::vector<std::string>& codes,const std::vector<std::string>& sensors,
                                    const std::function<void(const std::string&)>& write) {
    if (codes.empty() || codes.size()>100 || sensors.empty()) throw std::invalid_argument("Sélection d’export invalide.");
    for (const auto& code : codes) if (!valid_code(code)) throw std::invalid_argument("Grandeur invalide.");
    Selection selection(sensors);
    write(csv_header);
    // Each store streams the same CSV format; emit the header only once.
    auto stream=[&](Database& database,measurement_rows::Source source,const auto& ids) {
        bool header=true;
        measurement_rows::export_csv(database.path(),source,codes,ids,[&](const std::string& part) {
            if (header) { header=false; return; }
            write(part);
        });
    };
    if (!selection.lora.empty()) stream(store_.lorawan_database(),measurement_rows::Source::LoraWan,selection.lora);
    if (!selection.zigbee.empty()) stream(store_.zigbee_database(),measurement_rows::Source::Zigbee,selection.zigbee);
}
