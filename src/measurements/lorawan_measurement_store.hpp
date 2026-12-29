#pragma once
#include "common.hpp"
#include <cstddef>
#include <functional>

class Database;
class CatalogRepository;

// Writes LoRaWAN measurements after decoding the configured profile.
class LoraWanMeasurementStore {
    Database& database_;
    CatalogRepository& catalog_;
public:
    LoraWanMeasurementStore(Database& database,CatalogRepository& catalog)
        : database_(database),catalog_(catalog) {}
    std::size_t record_measurements(const std::string& eui,const std::string& timestamp,
        const std::function<MeasurementValues(const json&)>& decode);
};
