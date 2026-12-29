#include "user_repository.hpp"
#include "database/database.hpp"
#include "database/sqlite_statement.hpp"
#include <mutex>
#include <regex>
#include <stdexcept>

namespace { using Statement = SqliteStatement; }

namespace {
bool valid_username(const std::string& name) {
    static const std::regex pattern("^[a-z0-9][a-z0-9._-]{2,47}$");
    return std::regex_match(name,pattern);
}
}
bool UserRepository::has_users() {
    std::lock_guard<std::mutex> l(database_.mutex());
    Statement q(database_.handle(),"SELECT 1 FROM users LIMIT 1"); return q.step();
}
void UserRepository::bootstrap_admin(const std::string& hash) {
    std::lock_guard<std::mutex> l(database_.mutex());
    Statement q(database_.handle(),"INSERT OR IGNORE INTO users(username,role,enabled,password_hash) VALUES('admin','admin',1,?)");
    q.bind(1,hash); q.step();
}
json UserRepository::users() {
    std::lock_guard<std::mutex> l(database_.mutex());
    Statement q(database_.handle(),"SELECT username,role,enabled FROM users ORDER BY username"); json result=json::array();
    while (q.step()) result.push_back({{"username",q.str(0)},{"role",q.str(1)},{"enabled",q.integer(2)!=0}});
    return result;
}
json UserRepository::user_credentials(const std::string& username) {
    std::lock_guard<std::mutex> l(database_.mutex());
    Statement q(database_.handle(),"SELECT username,role,enabled,password_hash FROM users WHERE username=?"); q.bind(1,username);
    if (!q.step()) return nullptr;
    return {{"username",q.str(0)},{"role",q.str(1)},{"enabled",q.integer(2)!=0},{"password_hash",q.str(3)}};
}
void UserRepository::save_user(const std::string& actor,const json& user,const std::string& hash) {
    auto username=user.at("username").get<std::string>(), role=user.at("role").get<std::string>();
    bool enabled=user.at("enabled").get<bool>();
    if (!valid_username(username) || (role!="admin" && role!="user"))
        throw std::invalid_argument("Identifiant ou niveau invalide.");
    if (username==actor && (role!="admin" || !enabled))
        throw std::invalid_argument("Vous ne pouvez pas désactiver ou rétrograder votre propre compte.");
    std::lock_guard<std::mutex> l(database_.mutex());
    Statement exists(database_.handle(),"SELECT role,enabled FROM users WHERE username=?"); exists.bind(1,username);
    bool present=exists.step();
    if (present && user.value("create",false)) throw std::invalid_argument("Cet identifiant existe déjà.");
    if (present && exists.str(0)=="admin" && exists.integer(1) && (role!="admin" || !enabled)) {
        Statement count(database_.handle(),"SELECT count(*) FROM users WHERE role='admin' AND enabled=1"); count.step();
        if (count.integer(0)<=1) throw std::invalid_argument("Le dernier administrateur actif doit être conservé.");
    }
    if (!present && hash.empty()) throw std::invalid_argument("Un mot de passe est requis pour créer un compte.");
    Statement q(database_.handle(),"INSERT INTO users(username,role,enabled,password_hash) VALUES(?,?,?,?) "
                    "ON CONFLICT(username) DO UPDATE SET role=excluded.role,enabled=excluded.enabled,"
                    "password_hash=CASE WHEN ? THEN excluded.password_hash ELSE users.password_hash END");
    q.bind(1,username); q.bind(2,role); q.bind(3,enabled ? 1 : 0); q.bind(4,hash);
    q.bind(5,hash.empty() ? 0 : 1); q.step();
}
void UserRepository::delete_user(const std::string& actor,const std::string& username) {
    if (!valid_username(username) || username==actor) throw std::invalid_argument("Suppression de ce compte interdite.");
    std::lock_guard<std::mutex> l(database_.mutex());
    Statement q(database_.handle(),"SELECT role,enabled FROM users WHERE username=?"); q.bind(1,username);
    if (!q.step()) throw std::invalid_argument("Compte introuvable.");
    if (q.str(0)=="admin" && q.integer(1)) {
        Statement count(database_.handle(),"SELECT count(*) FROM users WHERE role='admin' AND enabled=1"); count.step();
        if (count.integer(0)<=1) throw std::invalid_argument("Le dernier administrateur actif doit être conservé.");
    }
    Statement remove(database_.handle(),"DELETE FROM users WHERE username=?"); remove.bind(1,username); remove.step();
}

