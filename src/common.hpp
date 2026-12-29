#pragma once
#include <nlohmann/json.hpp>
#include <chrono>
#include <string>
#include <utility>
#include <vector>

using json = nlohmann::json;
using MeasurementValues = std::vector<std::pair<std::string,double>>;

// Reads a complete binary file or throws if it cannot be opened.
std::string read_file(const std::string& path);

std::string utc_now();
std::string utc_at(std::chrono::system_clock::time_point time);
bool valid_code(const std::string& code);
bool valid_profile(const std::string& profile);
std::string normalize_eui(std::string eui);
std::string normalize_zigbee_ieee(std::string ieee);
// Public sensor identifiers use l:<16 hex digits> or z:<16 hex digits>.
// Native addresses are used only at protocol and storage boundaries.
std::string lora_sensor_id(const std::string& deveui);
std::string zigbee_sensor_id(const std::string& ieee);
std::string normalize_sensor_id(const std::string& id);
// Convert a public ID to the native address for the requested protocol.
std::string sensor_address(const std::string& id,char source);
// Translate a public configuration request into the repository's native format.
json sensor_configuration(json input,char source);
