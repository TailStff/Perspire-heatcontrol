#include "auth.hpp"
#include "security.hpp"
#include "user_repository.hpp"
#include <algorithm>
#include <cctype>
#include <stdexcept>

namespace {
std::string canonical(std::string name) {
    std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
    return name;
}
}
void Auth::prune() {
    auto now=Clock::now();
    for (auto i=sessions_.begin();i!=sessions_.end();) {
        if (i->second.expires<=now) i=sessions_.erase(i); else ++i;
    }
    for (auto i=attempts_.begin();i!=attempts_.end();) {
        if (i->second.until<=now) i=attempts_.erase(i); else ++i;
    }
}
void Auth::revoke(const std::string& username) {
    for (auto i=sessions_.begin();i!=sessions_.end();) {
        if (i->second.user.at("username")==username) i=sessions_.erase(i); else ++i;
    }
}
std::pair<std::string,json> Auth::login(const std::string& input,const std::string& password,const std::string& address) {
    auto username=canonical(input);
    {
        std::lock_guard<std::mutex> l(mutex_); prune();
        if (attempts_.size()>=1024 && !attempts_.count(address))
            throw std::invalid_argument("Connexion temporairement indisponible.");
        auto& attempt=attempts_[address];
        if (!attempt.count) attempt.until=Clock::now()+std::chrono::minutes(1);
        if (attempt.count>=5) throw std::invalid_argument("Trop de tentatives. Réessayez dans une minute.");
        ++attempt.count;
    }
    auto credentials=users_.user_credentials(username);
    static const std::string dummy="v1$"+std::string(32,'0')+"$"+std::string(64,'0');
    bool valid=verify_password(password,credentials.is_null() ? dummy : credentials.at("password_hash").get<std::string>());
    if (!valid || credentials.is_null() || !credentials.at("enabled").get<bool>())
        throw std::invalid_argument("Identifiant ou mot de passe incorrect.");
    std::lock_guard<std::mutex> l(mutex_); prune();
    auto current=users_.user_credentials(username);
    if (current!=credentials) throw std::invalid_argument("Compte modifié. Reconnectez-vous.");
    if (sessions_.size()>=256) throw std::invalid_argument("Nombre maximal de sessions atteint.");
    attempts_.erase(address);
    json user={{"username",username},{"role",current.at("role")}};
    auto token=random_hex(32);
    sessions_.emplace(token,Session{user,Clock::now()+std::chrono::hours(8)});
    return {token,user};
}
json Auth::session(const std::string& token) {
    std::lock_guard<std::mutex> l(mutex_);
    auto i=sessions_.find(token);
    if (i==sessions_.end()) return nullptr;
    if (i->second.expires<=Clock::now()) { sessions_.erase(i); return nullptr; }
    return i->second.user;
}
void Auth::logout(const std::string& token) {
    std::lock_guard<std::mutex> l(mutex_); sessions_.erase(token);
}
void Auth::invalidate_sessions() {
    std::lock_guard<std::mutex> l(mutex_); sessions_.clear();
}
void Auth::save_user(const std::string& actor,const json& user) {
    std::string password=user.value("password",std::string());
    auto hash=password.empty() ? std::string() : hash_password(password);
    std::lock_guard<std::mutex> l(mutex_);
    auto administrator=users_.user_credentials(actor);
    if (administrator.is_null() || !administrator.at("enabled").get<bool>() || administrator.at("role")!="admin")
        throw std::invalid_argument("Compte administrateur inactif.");
    users_.save_user(actor,user,hash);
    revoke(user.at("username").get<std::string>());
}
void Auth::delete_user(const std::string& actor,const std::string& username) {
    std::lock_guard<std::mutex> l(mutex_);
    auto administrator=users_.user_credentials(actor);
    if (administrator.is_null() || !administrator.at("enabled").get<bool>() || administrator.at("role")!="admin")
        throw std::invalid_argument("Compte administrateur inactif.");
    users_.delete_user(actor,username); revoke(username);
}
std::string session_cookie_token(const std::string& cookie) {
    std::size_t start=0;
    while (start<cookie.size()) {
        auto end=cookie.find(';',start);
        auto part=cookie.substr(start,end==std::string::npos ? end : end-start);
        auto first=part.find_first_not_of(" \t");
        if (first!=std::string::npos) part.erase(0,first);
        if (part.compare(0,11,"hc_session=")==0) {
            auto token=part.substr(11);
            if (token.size()==64 && std::all_of(token.begin(),token.end(),[](char c){return (c>='0' && c<='9') || (c>='a' && c<='f');}))
                return token;
            return {};
        }
        if (end==std::string::npos) break;
        start=end+1;
    }
    return {};
}
