#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

enum class Aggregation { Average, Min, Max };

struct MeasurementQuery {
    std::string code;
    std::vector<std::string> devices;
    std::int64_t from_ms;
    std::int64_t to_ms;
    std::int64_t interval_seconds;
    Aggregation aggregation;
};
struct MeasurementPoint {
    std::string timestamp;
    double value;
    std::int64_t count;
    // First observation in the aggregation bucket, when available.
    std::string first_sample = {};
    std::string last_sample = {};
};
struct MeasurementSeries {
    std::string sensor_id;
    std::string name;
    std::vector<MeasurementPoint> points;
    // Last raw observation strictly before the requested window.
    std::optional<MeasurementPoint> previous = std::nullopt;
    // First raw observation at or after the exclusive end of the window.
    std::optional<MeasurementPoint> next = std::nullopt;
};

// UTC only, with millisecond precision. No dependence on the host's time zone.
std::int64_t parse_utc_timestamp(const std::string& value);
std::string format_utc_timestamp(std::int64_t milliseconds);
Aggregation parse_aggregation(const std::string& value);
std::string aggregation_name(Aggregation aggregation);
