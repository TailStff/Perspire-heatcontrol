#include "catalog_repository.hpp"
#include "database/database.hpp"
#include "database/sqlite_statement.hpp"
#include <mutex>
#include <stdexcept>
#include "icons.hpp"
#include <algorithm>
#include <cmath>
#include <optional>

using Statement = SqliteStatement;

json CatalogRepository::profiles() {
    std::lock_guard<std::mutex> l(database_.mutex());
    Statement q(database_.handle(), "SELECT id,name,mappings,description FROM profiles ORDER BY id"); json a = json::array();
    while (q.step()) a.push_back({{"id",q.str(0)},{"name",q.str(1)},{"mappings",json::parse(q.str(2))},{"description",q.str(3)}});
    return a;
}
json CatalogRepository::profile_mappings(const std::string& id) {
    if (!valid_profile(id)) throw std::invalid_argument("Profil JSON invalide.");
    std::lock_guard<std::mutex> lock(database_.mutex());
    Statement q(database_.handle(),"SELECT mappings FROM profiles WHERE id=?");
    q.bind(1,id);
    if (!q.step()) throw std::invalid_argument("Profil JSON introuvable : "+id);
    return json::parse(q.str(0));
}

void CatalogRepository::save_profile(const json& j) {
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

bool CatalogRepository::has_quantity(const std::string& code) {
    std::lock_guard<std::mutex> l(database_.mutex());
    Statement q(database_.handle(),"SELECT 1 FROM quantities WHERE code=?");
    q.bind(1,code);
    return q.step();
}

json CatalogRepository::quantities() {
    std::lock_guard<std::mutex> l(database_.mutex());
    Statement q(database_.handle(), "SELECT code,label,unit,icon,display_min,display_max FROM quantities ORDER BY code"); json a = json::array();
    while (q.step()) a.push_back({{"code",q.str(0)},{"label",q.str(1)},{"unit",q.str(2)},
                                  {"icon",q.str(3)},{"display_min",q.is_null(4) ? json(nullptr) : json(q.num(4))},
                                  {"display_max",q.is_null(5) ? json(nullptr) : json(q.num(5))}});
    return a;
}

void CatalogRepository::save_quantity(const json& j,bool create) {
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

