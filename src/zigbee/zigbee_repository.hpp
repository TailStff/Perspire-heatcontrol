#pragma once
#include "common.hpp"
#include "sensors/sensor.hpp"
#include <cstdint>
#include <functional>
#include <optional>

class Database;
class ConfigurationRepository;

// Zigbee configuration and history live in a separate database. LoRaWAN
// tables and identifiers remain untouched.
class ZigbeeRepository {
    Database& database_;
    ConfigurationRepository& configuration_;
public:
    ZigbeeRepository(Database& database,ConfigurationRepository& configuration)
        : database_(database), configuration_(configuration) {}
    json settings();
    void save_settings(const json& settings);
    json devices();
    std::vector<std::unique_ptr<Sensor>> sensors();
    void save_device(const json& device);
    std::optional<ZigbeeSensor> device_for_topic(const std::string& topic);
    std::int64_t delete_device(const std::string& ieee,bool delete_history);
    std::size_t record(const std::string& ieee,const std::string& timestamp,const MeasurementValues& values);
    json recent(int limit,const std::vector<std::string>& codes,const std::vector<std::string>& addresses);
    void export_csv(const std::vector<std::string>& codes,const std::vector<std::string>& addresses,
                    const std::function<void(const std::string&)>& write);
};

// Shared by API and backup validation.
json validate_zigbee_settings(const json& settings);
