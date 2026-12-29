#include "configuration_repository.hpp"
#include "database/database.hpp"
#include "database/sqlite_statement.hpp"
#include "icons.hpp"
#include "sensors/sensor.hpp"
#include <algorithm>
#include <cmath>
#include <mutex>
#include <optional>
#include <stdexcept>

namespace {
using Statement = SqliteStatement;
// The caller holds the database mutex. Missing devices must never be treated as empty.
std::int64_t count_device_measurements(sqlite3* db,const std::string& eui) {
    Statement q(db,"SELECT (SELECT COUNT(*) FROM measurements WHERE deveui=d.deveui) FROM devices d WHERE deveui=?");
    q.bind(1,eui);
    if (!q.step()) throw std::invalid_argument("Sonde introuvable.");
    return q.int64(0);
}
}

json ConfigurationRepository::settings() {
    std::lock_guard<std::mutex> l(lorawan_database_.mutex());
    Statement q(lorawan_database_.handle(), "SELECT value FROM settings WHERE id=1"); q.step();
    return json::parse(q.str(0));
}

void ConfigurationRepository::save_settings(const json& j) {
    std::lock_guard<std::mutex> l(lorawan_database_.mutex());
    Statement q(lorawan_database_.handle(), "UPDATE settings SET value=? WHERE id=1"); q.bind(1, j.dump()); q.step();
}

json ConfigurationRepository::profiles() {
    std::lock_guard<std::mutex> l(database_.mutex());
    Statement q(database_.handle(), "SELECT id,name,mappings,description FROM profiles ORDER BY id"); json a = json::array();
    while (q.step()) a.push_back({{"id",q.str(0)},{"name",q.str(1)},{"mappings",json::parse(q.str(2))},{"description",q.str(3)}});
    return a;
}
json ConfigurationRepository::profile_mappings(const std::string& id) {
    if (!valid_profile(id)) throw std::invalid_argument("Profil JSON invalide.");
    std::lock_guard<std::mutex> lock(database_.mutex());
    Statement q(database_.handle(),"SELECT mappings FROM profiles WHERE id=?");
    q.bind(1,id);
    if (!q.step()) throw std::invalid_argument("Profil JSON introuvable : "+id);
    return json::parse(q.str(0));
}

void ConfigurationRepository::save_profile(const json& j) {
    auto id = j.at("id").get<std::string>(), name = j.at("name").get<std::string>();
    auto description = j.at("description").get<std::string>();
    auto mappings = j.at("mappings");
    if (!valid_profile(id) || name.empty() || name.size() > 120 || description.size() > 4000 || !mappings.is_array() || mappings.size() > 100)
        throw std::invalid_argument("Profil invalide");
    std::vector<std::string> codes, paths;
    for (const auto& m : mappings) {
        auto path = m.at("path").get<std::string>(), code = m.at("code").get<std::string>();
        if (path.empty() || path.size() > 256 || path[0] != '/' || !valid_code(code) ||
            std::find(codes.begin(),codes.end(),code) != codes.end() ||
            std::find(paths.begin(),paths.end(),path) != paths.end())
            throw std::invalid_argument("Correspondance JSON invalide ou dupliquée");
        try { json::json_pointer p(path); (void)p; } catch (...) { throw std::invalid_argument("Chemin JSON invalide"); }
        codes.push_back(code); paths.push_back(path);
    }
    std::lock_guard<std::mutex> l(database_.mutex());
    for (const auto& code : codes) {
        Statement quantity(database_.handle(),"SELECT 1 FROM quantities WHERE code=?");
        quantity.bind(1,code);
        if (!quantity.step()) throw std::invalid_argument("Grandeur inconnue : "+code);
    }
    Statement q(database_.handle(), "INSERT INTO profiles(id,name,mappings,description) VALUES(?,?,?,?) ON CONFLICT(id) DO UPDATE SET "
                     "name=excluded.name,mappings=excluded.mappings,description=excluded.description");
    q.bind(1,id); q.bind(2,name); q.bind(3,mappings.dump()); q.bind(4,description); q.step();
}

json ConfigurationRepository::devices() {
    json result=json::array();
    for (const auto& sensor : sensors()) result.push_back(sensor->to_json());
    return result;
}

std::vector<std::unique_ptr<Sensor>> ConfigurationRepository::sensors() {
    std::lock_guard<std::mutex> l(lorawan_database_.mutex());
    Statement q(lorawan_database_.handle(), "SELECT deveui,name,profile,enabled,color FROM devices ORDER BY deveui");
    std::vector<std::unique_ptr<Sensor>> result;
    while (q.step()) {
        result.push_back(std::make_unique<LoraWanSensor>(json{{"deveui",q.str(0)},{"name",q.str(1)},
            {"profile",q.str(2)},{"enabled",q.integer(3)!=0},{"color",q.str(4)}}));
    }
    return result;
}

void ConfigurationRepository::save_device(const json& j) {
    LoraWanSensor sensor(j);
    auto eui=sensor.deveui(), name=sensor.name(), color=sensor.color();
    auto profile=j.at("profile").get<std::string>();
    bool enabled=sensor.enabled();
    (void)profile_mappings(profile);
    std::lock_guard<std::mutex> l(lorawan_database_.mutex());
    Statement q(lorawan_database_.handle(), "INSERT INTO devices(deveui,name,profile,enabled,color) VALUES(?,?,?,?,?) "
                     "ON CONFLICT(deveui) DO UPDATE SET name=excluded.name,profile=excluded.profile,enabled=excluded.enabled,"
                     "color=excluded.color");
    q.bind(1,eui); q.bind(2,name); q.bind(3,profile); q.bind(4,enabled ? 1 : 0);
    q.bind(5,color); q.step();
}

std::int64_t ConfigurationRepository::device_measurement_count(const std::string& deveui) {
    auto eui=normalize_eui(deveui);
    std::lock_guard<std::mutex> l(lorawan_database_.mutex());
    return count_device_measurements(lorawan_database_.handle(),eui);
}

std::int64_t ConfigurationRepository::delete_device(const std::string& deveui,bool delete_history) {
    auto eui=normalize_eui(deveui);
    std::lock_guard<std::mutex> l(lorawan_database_.mutex());
    lorawan_database_.exec("BEGIN IMMEDIATE");
    try {
        auto count=count_device_measurements(lorawan_database_.handle(),eui);
        if (count && !delete_history)
            throw std::invalid_argument("Cette sonde possède un historique. Confirmez sa suppression également.");
        if (count) {
            Statement history(lorawan_database_.handle(),"DELETE FROM measurements WHERE deveui=?");
            history.bind(1,eui); history.step();
        }
        Statement device(lorawan_database_.handle(),"DELETE FROM devices WHERE deveui=?");
        device.bind(1,eui); device.step();
        lorawan_database_.exec("COMMIT");
        return count;
    } catch (...) {
        lorawan_database_.exec("ROLLBACK");
        throw;
    }
}

bool ConfigurationRepository::has_quantity(const std::string& code) {
    std::lock_guard<std::mutex> l(database_.mutex());
    Statement q(database_.handle(),"SELECT 1 FROM quantities WHERE code=?");
    q.bind(1,code);
    return q.step();
}

json ConfigurationRepository::quantities() {
    std::lock_guard<std::mutex> l(database_.mutex());
    Statement q(database_.handle(), "SELECT code,label,unit,icon,display_min,display_max FROM quantities ORDER BY code"); json a = json::array();
    while (q.step()) a.push_back({{"code",q.str(0)},{"label",q.str(1)},{"unit",q.str(2)},
                                  {"icon",q.str(3)},{"display_min",q.is_null(4) ? json(nullptr) : json(q.num(4))},
                                  {"display_max",q.is_null(5) ? json(nullptr) : json(q.num(5))}});
    return a;
}

void ConfigurationRepository::save_quantity(const json& j,bool create) {
    auto code = j.at("code").get<std::string>(), label = j.at("label").get<std::string>(), unit = j.at("unit").get<std::string>();
    auto icon=j.at("icon").get<std::string>();
    if (!valid_code(code) || label.empty() || label.size()>120 || unit.size()>32 || !valid_icon(icon))
        throw std::invalid_argument("Grandeur ou icône invalide");
    std::lock_guard<std::mutex> l(database_.mutex());
    bool present=false;
    {
        Statement existing(database_.handle(),"SELECT 1 FROM quantities WHERE code=?");
        existing.bind(1,code);
        present=existing.step();
        if (create && present) throw std::invalid_argument("Ce code de grandeur existe déjà.");
        if (!create && !present) throw std::invalid_argument("Grandeur introuvable.");
    }
    auto read_bound=[&](const char* key) -> std::optional<double> {
        const auto& value=j.at(key);
        if (value.is_null()) return std::nullopt;
        if (!value.is_number() || !std::isfinite(value.get<double>()))
            throw std::invalid_argument("Borne d’affichage invalide.");
        return value.get<double>();
    };
    auto minimum=read_bound("display_min"), maximum=read_bound("display_max");
    if (minimum && maximum && *minimum>=*maximum)
        throw std::invalid_argument("Le minimum doit être inférieur au maximum.");
    Statement q(database_.handle(),"INSERT INTO quantities(code,label,unit,icon,display_min,display_max) VALUES(?,?,?,?,?,?) "
                     "ON CONFLICT(code) DO UPDATE SET label=excluded.label,unit=excluded.unit,"
                     "icon=excluded.icon,"
                     "display_min=excluded.display_min,display_max=excluded.display_max");
    q.bind(1,code); q.bind(2,label); q.bind(3,unit); q.bind(4,icon);
    if (minimum) q.bind(5,*minimum); else q.bind_null(5);
    if (maximum) q.bind(6,*maximum); else q.bind_null(6);
    q.step();
}

