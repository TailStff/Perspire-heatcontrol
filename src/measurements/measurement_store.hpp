#pragma once
#include "common.hpp"
#include <cstddef>
#include <functional>

class Database;
class ConfigurationRepository;

// Writes measurements and streams historical rows for recent views and CSV export.
class MeasurementStore {
    Database& database_;
    ConfigurationRepository& configuration_;
public:
    MeasurementStore(Database& database,ConfigurationRepository& configuration)
        : database_(database),configuration_(configuration) {}
    std::size_t record_measurements(const std::string& eui,const std::string& timestamp,
        const std::function<MeasurementValues(const json&)>& decode);
    json recent(int limit = 100,const std::vector<std::string>& codes = {},
                const std::vector<std::string>& devices = {});
    void export_csv(const std::vector<std::string>& codes,const std::vector<std::string>& devices,
                    const std::function<void(const std::string&)>& write);
};
