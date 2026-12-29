#pragma once
#include "measurements/measurement_query.hpp"
#include <stdexcept>

class MeasurementQueryTimeout : public std::runtime_error {
public:
    MeasurementQueryTimeout() : std::runtime_error("Interrogation trop longue. Réduisez la période ou le nombre de sondes.") {}
};

class MeasurementRepository {
    std::string path_;
    bool zigbee_;
public:
    explicit MeasurementRepository(std::string path,bool zigbee=false);
    std::vector<MeasurementSeries> aggregate(const MeasurementQuery& query) const;
};
