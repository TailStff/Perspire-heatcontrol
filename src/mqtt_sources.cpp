#include "mqtt_sources.hpp"
#include "store.hpp"
#include "ingestion.hpp"
#include "decoder.hpp"

json LoraWanMqttService::connection_settings() { return store_.configuration().settings(); }
bool LoraWanMqttService::ingest(const std::string&,const std::string&,const json& payload,bool) {
    return ingest_frame(store_,payload)!=0;
}

json ZigbeeMqttService::connection_settings() { return store_.zigbee().settings(); }
std::string ZigbeeMqttService::subscription(const json& settings) const {
    return settings.at("topic").get<std::string>()+"/#";
}
json ZigbeeMqttService::discovered() const {
    std::lock_guard<std::mutex> lock(discovery_mutex_);
    return discovered_;
}
void ZigbeeMqttService::reconnect() {
    {
        std::lock_guard<std::mutex> lock(discovery_mutex_);
        discovered_=json::array();
    }
    MqttService::reconnect();
}
bool ZigbeeMqttService::ingest(const std::string& filter,const std::string& topic,const json& payload,bool retained) {
    // Zigbee2MQTT publishes its device list on bridge/devices. Friendly names
    // can contain slashes, so compare the entire remaining topic.
    const auto prefix=filter.substr(0,filter.size()-1);
    if (topic.rfind(prefix,0)!=0) return false;
    auto relative=topic.substr(prefix.size());
    if (relative=="bridge/devices") {
        if (!payload.is_array()) return false;
        json devices=json::array();
        for (const auto& item : payload) {
            if (!item.is_object() || !item.contains("ieee_address") || !item.contains("friendly_name") ||
                !item.at("ieee_address").is_string() || !item.at("friendly_name").is_string()) continue;
            if (item.value("type",std::string{})=="Coordinator") continue;
            try {
                auto ieee=normalize_zigbee_ieee(item.at("ieee_address").get<std::string>());
                auto name=item.at("friendly_name").get<std::string>();
                if (name.empty() || name.size()>200) continue;
                devices.push_back({{"sensorId",zigbee_sensor_id(ieee)},{"topic",name}});
            } catch (const std::invalid_argument&) { /* Ignore malformed entries. */ }
            if (devices.size()>=1000) break;
        }
        std::lock_guard<std::mutex> lock(discovery_mutex_);
        discovered_=std::move(devices);
        return false;
    }
    // A retained state can be old. Never record it as a new observation.
    if (retained || relative.rfind("bridge/",0)==0 || !payload.is_object()) return false;
    auto device=store_.zigbee().device_for_topic(relative);
    if (!device) return false;
    const auto mappings=store_.configuration().profile_mappings(device->profile());
    auto values=decode_object(payload,mappings,false);
    return store_.zigbee().record(device->ieee(),utc_now(),values)!=0;
}
