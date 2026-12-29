#include "http/resource_routes.hpp"
#include "http/http_utils.hpp"
#include "http/access_control.hpp"
#include "auth.hpp"
#include "store.hpp"
#include "sensors/sensor.hpp"

using http_util::handle;

void register_resource_routes(httplib::Server& server,Store& store,Auth& auth,HttpAccess& access) {
    server.Get("/api/users",[&store](const auto&,auto& res){handle(res,[&]{return store.accounts().users();});});
    server.Put("/api/users",[&auth,&access](const auto& req,auto& res){handle(res,[&]{
        auth.save_user(access.current_user(req).at("username").template get<std::string>(),json::parse(req.body));
        return json{{"ok",true}};
    });});
    server.Post("/api/users/delete",[&auth,&access](const auto& req,auto& res){handle(res,[&]{
        auth.delete_user(access.current_user(req).at("username").template get<std::string>(),
                         json::parse(req.body).at("username").template get<std::string>());
        return json{{"ok",true}};
    });});
    server.Get("/api/dashboard",[&store](const auto&,auto& res){handle(res,[&]{
        json devices=json::array();
        for (const auto& sensor : store.sensors()) devices.push_back(sensor->summary());
        return json{{"quantities",store.configuration().quantities()},{"devices",std::move(devices)}};
    });});
    server.Get("/api/profiles",[&store](const auto&,auto& res){handle(res,[&]{return store.configuration().profiles();});});
    server.Put("/api/profiles",[&store](const auto& req,auto& res){handle(res,[&]{
        store.configuration().save_profile(json::parse(req.body)); return json{{"ok",true}};
    });});
    server.Get("/api/quantities",[&store](const auto&,auto& res){handle(res,[&]{return store.configuration().quantities();});});
    server.Post("/api/quantities",[&store](const auto& req,auto& res){handle(res,[&]{
        store.configuration().save_quantity(json::parse(req.body),true); return json{{"ok",true}};
    });});
    server.Put("/api/quantities",[&store](const auto& req,auto& res){handle(res,[&]{
        store.configuration().save_quantity(json::parse(req.body)); return json{{"ok",true}};
    });});
}
