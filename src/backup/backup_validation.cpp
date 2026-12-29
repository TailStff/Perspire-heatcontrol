#include "backup/backup_validation.hpp"
#include "database/sqlite_statement.hpp"
#include "measurements/measurement_query.hpp"
#include "icons.hpp"
#include "mqtt.hpp"
#include "sensors/sensor.hpp"
#include "zigbee/zigbee_repository.hpp"
#include <algorithm>
#include <regex>
#include <stdexcept>

namespace backup_detail {
bool hexadecimal(const std::string& s) {
    return std::all_of(s.begin(),s.end(),[](char c) { return (c>='0' && c<='9') || (c>='a' && c<='f'); });
}
void validate_row(sqlite3* db,SectionId section,const json& row) {
    auto text=[&](const char* key) { return row.at(key).get<std::string>(); };
    auto flag=[&](const char* key) { return row.at(key).get<int>()!=0; };
    switch (section) {
        case LoraMqtt:
            if (row.at("id")!=1) throw std::invalid_argument("Paramètres MQTT invalides.");
            (void)validate_mqtt_settings(json::parse(text("value")));
            break;
        case Quantities: {
            auto label=text("label"), unit=text("unit");
            if (!valid_code(text("code")) || label.empty() || label.size()>120 || unit.size()>32 || !valid_icon(text("icon")))
                throw std::invalid_argument("Grandeur invalide.");
            if (!row.at("display_min").is_null() && !row.at("display_max").is_null() &&
                row.at("display_min").get<double>()>=row.at("display_max").get<double>())
                throw std::invalid_argument("Bornes de grandeur invalides.");
            break;
        }
        case Profiles: {
            auto name=text("name"), description=text("description");
            auto mappings=json::parse(text("mappings"));
            if (!valid_profile(text("id")) || name.empty() || name.size()>120 || description.size()>4000 ||
                !mappings.is_array() || mappings.size()>100) throw std::invalid_argument("Profil invalide.");
            std::set<std::string> codes,paths;
            for (const auto& mapping : mappings) {
                auto code=mapping.at("code").get<std::string>(), path=mapping.at("path").get<std::string>();
                if (!valid_code(code) || path.empty() || path.size()>256 || path[0]!='/' ||
                    !codes.insert(code).second || !paths.insert(path).second)
                    throw std::invalid_argument("Correspondance de profil invalide.");
                json::json_pointer pointer(path); (void)pointer;
                SqliteStatement exists(db,"SELECT 1 FROM quantities WHERE code=?");
                exists.bind(1,code);
                if (!exists.step()) throw std::invalid_argument("Grandeur absente pour le profil : "+code);
            }
            break;
        }
        case LoraDevices: {
            auto eui=text("deveui"), name=text("name"), color=text("color");
            static const std::regex color_pattern("^#[0-9a-fA-F]{6}$");
            if (normalize_eui(eui)!=eui || name.empty() || name.size()>120 || !valid_profile(text("profile")) ||
                !std::regex_match(color,color_pattern)) throw std::invalid_argument("Sonde invalide.");
            SqliteStatement exists(db,"SELECT 1 FROM profiles WHERE id=?");
            exists.bind(1,text("profile"));
            if (!exists.step()) throw std::runtime_error("Profil LoRaWAN absent.");
            break;
        }
        case Users: {
            static const std::regex username_pattern("^[a-z0-9][a-z0-9._-]{2,47}$");
            auto role=text("role"), hash=text("password_hash");
            if (!std::regex_match(text("username"),username_pattern) || (role!="admin" && role!="user") ||
                hash.size()!=100 || hash.substr(0,3)!="v1$" || hash[35]!='$' ||
                !hexadecimal(hash.substr(3,32)) || !hexadecimal(hash.substr(36)))
                throw std::invalid_argument("Compte utilisateur invalide.");
            (void)flag("enabled");
            break;
        }
        case LoraHistory: {
            auto timestamp=text("timestamp_utc"), eui=text("deveui");
            if (format_utc_timestamp(parse_utc_timestamp(timestamp))!=timestamp ||
                normalize_eui(eui)!=eui || !valid_code(text("type")))
                throw std::invalid_argument("Mesure historique invalide.");
            SqliteStatement exists(db,"SELECT 1 FROM quantities WHERE code=?");
            exists.bind(1,text("type"));
            if (!exists.step()) throw std::runtime_error("Grandeur LoRaWAN absente.");
            break;
        }
        case ZigbeeMqtt:
            if (row.at("id")!=1) throw std::invalid_argument("Paramètres Zigbee invalides.");
            (void)validate_zigbee_settings(json::parse(text("value")));
            break;
        case ZigbeeDevices: {
            auto sensor=ZigbeeSensor::from_storage({{"ieee",text("ieee")},{"name",text("name")},{"topic",text("topic")},
                {"color",text("color")},{"enabled",flag("enabled")}},json::parse(text("mappings")));
            if (sensor.ieee()!=text("ieee")) throw std::invalid_argument("Adresse Zigbee invalide.");
            SqliteStatement exists(db,"SELECT 1 FROM profiles WHERE id=?");
            exists.bind(1,sensor.profile());
            if (!exists.step()) throw std::invalid_argument("Profil Zigbee absent : "+sensor.profile());
            break;
        }
        case ZigbeeHistory: {
            auto timestamp=text("timestamp_utc"), ieee=text("ieee"), code=text("type");
            if (format_utc_timestamp(parse_utc_timestamp(timestamp))!=timestamp ||
                normalize_zigbee_ieee(ieee)!=ieee || !valid_code(code))
                throw std::invalid_argument("Mesure Zigbee invalide.");
            SqliteStatement exists(db,"SELECT 1 FROM quantities WHERE code=?");
            exists.bind(1,code);
            if (!exists.step()) throw std::invalid_argument("Grandeur Zigbee absente.");
            break;
        }
        case SectionCount: throw std::invalid_argument("Section de sauvegarde invalide.");
    }
}
}
