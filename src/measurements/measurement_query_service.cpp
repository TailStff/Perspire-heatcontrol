#include "measurements/measurement_query_service.hpp"
#include "common.hpp"
#include <set>
#include <stdexcept>
#include <algorithm>
#include <filesystem>

MeasurementQueryService::MeasurementQueryService(const std::string& path)
    : lora_(path+".lorawan"),zigbee_(path+".zigbee",true),zigbee_path_(path+".zigbee") {}

std::vector<MeasurementSeries> MeasurementQueryService::execute(MeasurementQuery q) const {
    if (!valid_code(q.code)) throw std::invalid_argument("Code de grandeur invalide.");
    if (q.from_ms<0 || q.to_ms>253402300799999LL || q.from_ms>=q.to_ms)
        throw std::invalid_argument("La date de début doit précéder la date de fin.");
    if (q.interval_seconds<1 || q.interval_seconds>253402300799LL)
        throw std::invalid_argument("Intervalle invalide, en secondes positives.");
    auto buckets=(q.to_ms-q.from_ms-1)/(q.interval_seconds*1000)+1;
    if (buckets>1000) throw std::invalid_argument("Plus de 1 000 intervalles. Augmentez l’intervalle.");
    if (q.devices.size()>500) throw std::invalid_argument("Maximum 500 sondes par requête.");
    std::set<std::string> seen;
    std::vector<std::string> lora_ids,zigbee_ids;
    for (auto& device : q.devices) {
        device=normalize_sensor_id(device);
        if (!seen.insert(device).second) throw std::invalid_argument("Sonde sélectionnée plusieurs fois.");
        if (device.rfind("z:",0)==0) zigbee_ids.push_back("0x"+device.substr(2));
        else lora_ids.push_back(device.substr(2));
    }
    (void)aggregation_name(q.aggregation);
    const bool all=q.devices.empty();
    std::vector<MeasurementSeries> result;
    if (all || !lora_ids.empty()) {
        auto source=q; source.devices=std::move(lora_ids);
        result=lora_.aggregate(source);
        for (auto& row : result) row.sensor_id=lora_sensor_id(row.sensor_id);
    }
    if ((all || !zigbee_ids.empty()) && std::filesystem::exists(zigbee_path_)) {
        auto source=q; source.devices=std::move(zigbee_ids);
        auto rows=zigbee_.aggregate(source);
        for (auto& row : rows) { row.sensor_id=zigbee_sensor_id(row.sensor_id); result.push_back(std::move(row)); }
    }
    std::sort(result.begin(),result.end(),[](const auto& a,const auto& b) { return a.sensor_id<b.sensor_id; });
    std::size_t count=0;
    for (const auto& row : result) count+=std::max<std::size_t>(1,row.points.size());
    if (count>100000) throw std::invalid_argument("Trop de points. Augmentez l’intervalle ou filtrez les sondes.");
    return result;
}
