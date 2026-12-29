#include <string>
#include "icons.hpp"

const std::array<IconDefinition,6>& available_icons() {
    static const std::array<IconDefinition,6> icons{{
        {"temperature","Température"},
        {"pressure","Pression"},
        {"air-quality","Qualité de l’air"},
        {"humidity","Humidité"},
        {"battery","Tension batterie"},
        {"other","Divers"}
    }};
    return icons;
}

bool valid_icon(const std::string& id) {
    for (const auto& icon : available_icons()) if (id==icon.id) return true;
    return false;
}
