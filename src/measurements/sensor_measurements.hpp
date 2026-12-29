#pragma once
#include "common.hpp"
#include <functional>
class Store;

// Combines both sources for the dashboard and USB export.
class SensorMeasurements {
    Store& store_;
public:
    explicit SensorMeasurements(Store& store) : store_(store) {}
    json recent(int limit,const std::vector<std::string>& codes,const std::vector<std::string>& sensors);
    void export_csv(const std::vector<std::string>& codes,const std::vector<std::string>& sensors,
                    const std::function<void(const std::string&)>& write);
};
