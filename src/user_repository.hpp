#pragma once
#include "common.hpp"

class Database;

// Persists accounts and enforces account-level integrity rules.
class UserRepository {
    Database& database_;
public:
    explicit UserRepository(Database& database) : database_(database) {}
    bool has_users();
    void bootstrap_admin(const std::string& hash);
    json users();
    json user_credentials(const std::string& username);
    void save_user(const std::string& actor,const json& user,const std::string& password_hash);
    void delete_user(const std::string& actor,const std::string& username);
};
