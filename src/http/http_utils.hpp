#pragma once
#include "common.hpp"
#include <httplib.h>
#include <charconv>
#include <iostream>
#include <stdexcept>

namespace http_util {
inline int integer_parameter(const httplib::Request& req,const char* key,int fallback) {
    if (!req.has_param(key)) return fallback;
    auto value=req.get_param_value(key);
    int number=0;
    auto parsed=std::from_chars(value.data(),value.data()+value.size(),number);
    if (parsed.ec!=std::errc{} || parsed.ptr!=value.data()+value.size())
        throw std::invalid_argument("Paramètre numérique invalide");
    return number;
}
inline void send_json(httplib::Response& res, const json& body, int status=200) {
    res.status=status;
    res.set_header("Cache-Control","no-store");
    res.set_content(body.dump(),"application/json; charset=utf-8");
}
template<class F> void handle(httplib::Response& res, F fn) {
    try { send_json(res,fn()); }
    catch (const std::invalid_argument& e) { send_json(res,{{"error",e.what()}},400); }
    catch (const json::exception& e) { send_json(res,{{"error","JSON invalide ou champ manquant"}},400); }
    catch (const std::exception& e) {
        std::cerr << "API : " << e.what() << '\n';
        send_json(res,{{"error","Opération impossible. Vérifiez les références et les paramètres."}},400);
    }
}
}
