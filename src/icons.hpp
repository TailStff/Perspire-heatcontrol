#pragma once
#include <array>
#include <string>

struct IconDefinition {
    const char* id;
    const char* label;
};

const std::array<IconDefinition,6>& available_icons();
bool valid_icon(const std::string& id);
