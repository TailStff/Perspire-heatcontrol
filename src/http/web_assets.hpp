#pragma once
#include <string_view>

// Static files required by the login page and the application.
inline constexpr std::string_view web_assets[] = {
    "app.js", "core.js", "ui-components.js", "pretty-selectbox.js", "pretty-selectbox.css",
    "devices-common.js", "profiles.js", "quantities.js", "lorawan-devices.js", "zigbee-devices.js",
    "lorawan-mqtt.js", "zigbee-mqtt.js", "users.js", "usb-export.js", "charts.js", "chart-adapter.js",
    "chart-navigation.js", "chart-controller.js", "chart-view.js", "locale.js", "backups.js", "style.css"
};

inline bool is_public_web_asset(std::string_view path) {
    if (path=="/") return true;
    if (path.empty() || path.front()!='/') return false;
    path.remove_prefix(1);
    for (auto asset : web_assets) if (path==asset) return true;
    return false;
}
