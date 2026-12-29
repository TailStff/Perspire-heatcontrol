#include "http/access_control.hpp"
#include "http/http_utils.hpp"
#include "auth.hpp"
#include <charconv>
#include <cstdint>

using http_util::send_json;

json HttpAccess::current_user(const httplib::Request& req) {
    return auth_.session(session_cookie_token(req.get_header_value("Cookie")));
}

void HttpAccess::install(httplib::Server& server) {
    server.set_pre_routing_handler([this](const httplib::Request& req,httplib::Response& res) {
        res.set_header("X-Content-Type-Options","nosniff");
        res.set_header("X-Frame-Options","DENY");
        res.set_header("Content-Security-Policy","default-src 'self'; frame-ancestors 'none'; base-uri 'none'");
        if (req.method=="POST" || req.method=="PUT" || req.method=="DELETE") {
            auto origin=req.get_header_value("Origin");
            auto type=req.get_header_value("Content-Type");
            bool upload=req.method=="POST" && (req.path=="/api/backups/inspect" || req.path=="/api/backups/restore");
            if ((!origin.empty() && origin!="https://"+req.get_header_value("Host")) ||
                (upload ? type!="application/octet-stream" : type.find("application/json")!=0)) {
                send_json(res,{{"error","Requête refusée"}},403);
                return httplib::Server::HandlerResponse::Handled;
            }
            if (!upload) {
                auto length=req.get_header_value("Content-Length");
                std::uint64_t size=0;
                auto parsed=std::from_chars(length.data(),length.data()+length.size(),size);
                if (req.has_header("Transfer-Encoding") || (!length.empty() &&
                    (parsed.ec!=std::errc{} || parsed.ptr!=length.data()+length.size() || size>1024*1024))) {
                    send_json(res,{{"error","Requête trop volumineuse."}},413);
                    return httplib::Server::HandlerResponse::Handled;
                }
            }
        }
        if (req.method=="GET" && (req.path=="/" || req.path=="/app.js" || req.path=="/core.js" ||
            req.path=="/ui-components.js" || req.path=="/devices-common.js" || req.path=="/profiles.js" || req.path=="/quantities.js" ||
            req.path=="/lorawan-devices.js" || req.path=="/zigbee-devices.js" || req.path=="/lorawan-mqtt.js" || req.path=="/zigbee-mqtt.js" ||
            req.path=="/users.js" || req.path=="/usb-export.js" ||
            req.path=="/charts.js" || req.path=="/chart-adapter.js" || req.path=="/chart-navigation.js" ||
            req.path=="/chart-controller.js" || req.path=="/chart-view.js" || req.path=="/locale.js" || req.path=="/backups.js" ||
            req.path=="/style.css" || req.path=="/health" || req.path.rfind("/icons/",0)==0 ||
            req.path.rfind("/menu-icons/",0)==0 || req.path.rfind("/interface-icon/",0)==0))
            return httplib::Server::HandlerResponse::Unhandled;
        if (req.method=="POST" && req.path=="/api/login") return httplib::Server::HandlerResponse::Unhandled;
        auto user=current_user(req);
        if (user.is_null()) {
            send_json(res,{{"error","Connexion requise."}},401);
            return httplib::Server::HandlerResponse::Handled;
        }
        bool viewer_route=(req.method=="GET" && (req.path=="/api/session" || req.path=="/api/dashboard" ||
                           req.path=="/api/series")) || (req.method=="POST" && req.path=="/api/logout");
        if (user.at("role")!="admin" && !viewer_route) {
            send_json(res,{{"error","Accès réservé aux administrateurs."}},403);
            return httplib::Server::HandlerResponse::Handled;
        }
        return httplib::Server::HandlerResponse::Unhandled;
    });
}

void HttpAccess::register_routes(httplib::Server& server) {
    server.Post("/api/login",[this](const httplib::Request& req,httplib::Response& res) {
        try {
            auto input=json::parse(req.body);
            auto [token,user]=auth_.login(input.at("username").get<std::string>(),
                                         input.at("password").get<std::string>(),req.remote_addr);
            res.set_header("Set-Cookie","hc_session="+token+"; Path=/; Secure; HttpOnly; SameSite=Strict; Max-Age=28800");
            send_json(res,user);
        } catch (const json::exception&) { send_json(res,{{"error","Requête de connexion invalide."}},400); }
          catch (const std::invalid_argument& e) { send_json(res,{{"error",e.what()}},401); }
    });
    server.Get("/api/session",[this](const auto& req,auto& res){send_json(res,current_user(req));});
    server.Post("/api/logout",[this](const auto& req,auto& res) {
        auth_.logout(session_cookie_token(req.get_header_value("Cookie")));
        res.set_header("Set-Cookie","hc_session=; Path=/; Secure; HttpOnly; SameSite=Strict; Max-Age=0");
        send_json(res,{{"ok",true}});
    });
}
