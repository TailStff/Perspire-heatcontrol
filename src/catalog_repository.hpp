#pragma once
#include "common.hpp"

class Database;

// Profiles and quantities are shared by all sensor protocols.
class CatalogRepository {
    Database& database_;
public:
    explicit CatalogRepository(Database& database) : database_(database) {}
    json profiles();
    json profile_mappings(const std::string& id);
    void save_profile(const json& profile);
    json quantities();
    bool has_quantity(const std::string& code);
    void save_quantity(const json& quantity,bool create = false);
};
