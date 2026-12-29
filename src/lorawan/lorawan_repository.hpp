#pragma once
#include "common.hpp"
#include "sensors/sensor.hpp"
#include <cstdint>
#include <vector>

class Database;
class CatalogRepository;

// LoRaWAN settings and devices use their own database. Profiles are shared.
class LoraWanRepository {
    Database& database_;
    CatalogRepository& catalog_;
public:
    LoraWanRepository(Database& database,CatalogRepository& catalog)
        : database_(database),catalog_(catalog) {}
    json settings();
    void save_settings(const json& settings);
    json devices();
    std::vector<std::unique_ptr<Sensor>> sensors();
    void save_device(const json& device);
    std::int64_t device_measurement_count(const std::string& deveui);
    std::int64_t delete_device(const std::string& deveui,bool delete_history);
};
