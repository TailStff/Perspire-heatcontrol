#pragma once
#include "common.hpp"
#include "sensors/sensor.hpp"
#include <cstdint>
#include <optional>

class Database;
class CatalogRepository;

// Zigbee settings, devices and writes live in a separate database. LoRaWAN
// tables and identifiers remain untouched.
class ZigbeeRepository {
    Database& database_;
    CatalogRepository& catalog_;
public:
    ZigbeeRepository(Database& database,CatalogRepository& catalog)
        : database_(database), catalog_(catalog) {}
    json settings();
    void save_settings(const json& settings);
    json devices();
    std::vector<std::unique_ptr<Sensor>> sensors();
    void save_device(const json& device);
    std::optional<ZigbeeSensor> device_for_topic(const std::string& topic);
    std::int64_t delete_device(const std::string& ieee,bool delete_history);
    std::size_t record(const std::string& ieee,const std::string& timestamp,const MeasurementValues& values);
};

// Shared by API and backup validation.
json validate_zigbee_settings(const json& settings);
