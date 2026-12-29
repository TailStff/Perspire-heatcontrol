#pragma once
#include "common.hpp"
#include "sensors/sensor.hpp"
#include <vector>
#include <cstdint>

class Database;

// Persists MQTT settings, JSON profiles, devices and quantities.
class ConfigurationRepository {
    Database& database_;
    Database& lorawan_database_;
public:
    ConfigurationRepository(Database& database,Database& lorawan) : database_(database),lorawan_database_(lorawan) {}
    json settings();
    void save_settings(const json& settings);
    json profiles();
    json profile_mappings(const std::string& id);
    void save_profile(const json& profile);
    json devices();
    std::vector<std::unique_ptr<Sensor>> sensors();
    void save_device(const json& device);
    std::int64_t device_measurement_count(const std::string& deveui);
    std::int64_t delete_device(const std::string& deveui,bool delete_history);
    json quantities();
    bool has_quantity(const std::string& code);
    void save_quantity(const json& quantity,bool create = false);
};
