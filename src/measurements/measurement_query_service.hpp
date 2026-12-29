#pragma once
#include "measurements/measurement_repository.hpp"

class MeasurementQueryService {
    MeasurementRepository lora_;
    MeasurementRepository zigbee_;
    std::string zigbee_path_;
public:
    explicit MeasurementQueryService(const std::string& path);
    std::vector<MeasurementSeries> execute(MeasurementQuery query) const;
};
