#pragma once
#include "common.hpp"
#include <chrono>
#include <map>
#include <mutex>
#include <string>
#include <utility>

class UserRepository;
class Auth {
    using Clock=std::chrono::steady_clock;
    struct Session { json user; Clock::time_point expires; };
    struct Attempts { int count; Clock::time_point until; };
    UserRepository& users_;
    std::mutex mutex_;
    std::map<std::string,Session> sessions_;
    std::map<std::string,Attempts> attempts_;
    void prune();
    void revoke(const std::string& username);
public:
    explicit Auth(UserRepository& users) : users_(users) {}
    std::pair<std::string,json> login(const std::string& username,const std::string& password,const std::string& address);
    json session(const std::string& token);
    void logout(const std::string& token);
    void invalidate_sessions();
    void save_user(const std::string& actor,const json& user);
    void delete_user(const std::string& actor,const std::string& username);
};
std::string session_cookie_token(const std::string& cookie);
