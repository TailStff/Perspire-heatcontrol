#pragma once
#include <httplib.h>

class Store;
class Auth;
class HttpAccess;

// Registers account and configuration endpoints.
void register_resource_routes(httplib::Server& server,Store& store,Auth& auth,HttpAccess& access);
