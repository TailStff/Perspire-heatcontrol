#include "sensors/sensor.hpp"
#include <regex>
#include <stdexcept>
#include <utility>

Sensor::Sensor(std::string name,std::string color,bool enabled)
    : name_(std::move(name)),color_(std::move(color)),enabled_(enabled) {
    static const std::regex color_pattern("^#[0-9a-fA-F]{6}$");
    if (name_.empty() || name_.size()>120 || !std::regex_match(color_,color_pattern))
        throw std::invalid_argument("Nom ou couleur de sonde invalide.");
}
json Sensor::common_json() const { return {{"name",name_},{"color",color_},{"enabled",enabled_}}; }
json Sensor::summary() const {
    auto result=common_json();
    result["sensorId"]=sensor_id();
    result["source"]=source();
    return result;
}

LoraWanSensor::LoraWanSensor(const json& data)
    : Sensor(data.at("name").get<std::string>(),data.at("color").get<std::string>(),data.at("enabled").get<bool>()),
      deveui_(normalize_eui(data.at("deveui").get<std::string>())),profile_(data.at("profile").get<std::string>()) {
    if (!valid_profile(profile_)) throw std::invalid_argument("Profil de sonde LoRaWAN invalide.");
}
json LoraWanSensor::to_json() const {
    auto result=summary();
    result["profile"]=profile_;
    return result;
}

ZigbeeSensor::ZigbeeSensor(const json& data)
    : Sensor(data.at("name").get<std::string>(),data.at("color").get<std::string>(),data.at("enabled").get<bool>()),
      ieee_(normalize_zigbee_ieee(data.at("ieee").get<std::string>())),
      topic_(data.at("topic").get<std::string>()),profile_(data.at("profile").get<std::string>()) {
    if (!valid_profile(profile_) || data.contains("mappings"))
        throw std::invalid_argument("Un profil JSON est requis pour la sonde Zigbee.");
    if (name().find('\0')!=std::string::npos || topic_.empty() || topic_.size()>200 ||
        topic_.front()=='/' || topic_.back()=='/' || topic_=="bridge" || topic_.rfind("bridge/",0)==0 ||
        topic_.find_first_of("+#\r\n\t")!=std::string::npos || topic_.find('\0')!=std::string::npos)
        throw std::invalid_argument("Sonde Zigbee invalide.");
}
json ZigbeeSensor::to_json() const {
    auto result=summary();
    result["topic"]=topic_;
    result["profile"]=profile_;
    return result;
}
ZigbeeSensor ZigbeeSensor::from_storage(json data,const json& configuration) {
    if (configuration.is_object() && configuration.size()==1 && configuration.contains("profile"))
        data["profile"]=configuration.at("profile");
    else throw std::invalid_argument("Configuration Zigbee invalide : un profil JSON est requis.");
    return ZigbeeSensor(data);
}
json ZigbeeSensor::storage_configuration() const {
    return json{{"profile",profile_}};
}
