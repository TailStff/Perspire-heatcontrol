#pragma once
#include "catalog_repository.hpp"
#include "lorawan/lorawan_repository.hpp"
#include "database/database.hpp"
#include "measurements/lorawan_measurement_store.hpp"
#include "user_repository.hpp"
#include "zigbee/zigbee_repository.hpp"
#include "sensors/sensor.hpp"
#include <vector>
#include <utility>

// Owns the protocol databases and exposes their repositories and sensor models.
class Store {
    Database database_;
    Database lorawan_database_;
    CatalogRepository catalog_;
    LoraWanRepository lorawan_;
    UserRepository accounts_;
    LoraWanMeasurementStore lorawan_measurements_;
    Database zigbee_database_;
    ZigbeeRepository zigbee_;
public:
    explicit Store(const std::string& path)
        : database_(path),
          lorawan_database_(path==":memory:" ? path : path+".lorawan",DatabaseSchema::LoraWan),
          catalog_(database_), lorawan_(lorawan_database_,catalog_), accounts_(database_), lorawan_measurements_(lorawan_database_,catalog_),
          zigbee_database_(path==":memory:" ? path : path+".zigbee",DatabaseSchema::Zigbee), zigbee_(zigbee_database_,catalog_) {}
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;
    const std::string& path() const { return database_.path(); }
    Database& database() { return database_; }
    Database& lorawan_database() { return lorawan_database_; }
    CatalogRepository& catalog() { return catalog_; }
    LoraWanRepository& lorawan() { return lorawan_; }
    UserRepository& accounts() { return accounts_; }
    LoraWanMeasurementStore& lorawan_measurements() { return lorawan_measurements_; }
    Database& zigbee_database() { return zigbee_database_; }
    ZigbeeRepository& zigbee() { return zigbee_; }
    // Both protocols are exposed through the same sensor interface.
    std::vector<std::unique_ptr<Sensor>> sensors() {
        auto result=lorawan_.sensors();
        for (auto& sensor : zigbee_.sensors()) result.push_back(std::move(sensor));
        return result;
    }
};
