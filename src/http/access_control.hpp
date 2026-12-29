#pragma once
#include "common.hpp"
#include <httplib.h>

class Auth;

// Applies HTTPS access rules and exposes session routes.
class HttpAccess {
    Auth& auth_;
public:
    explicit HttpAccess(Auth& auth) : auth_(auth) {}
    json current_user(const httplib::Request& req);
    void install(httplib::Server& server);
    void register_routes(httplib::Server& server);
};
