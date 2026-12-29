#pragma once
#include "common.hpp"
#include <utility>
#include <vector>

// Decode numeric fields from a ChirpStack object using JSON Pointer mappings.
std::vector<std::pair<std::string,double>> decode_object(const json& object,const json& mappings,bool include_direct=true);
