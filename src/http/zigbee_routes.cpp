#include "http/zigbee_routes.hpp"
#include "http/http_utils.hpp"
#include "mqtt_sources.hpp"
#include "decoder.hpp"
#include "store.hpp"

using http_util::handle;

void register_zigbee_routes(httplib::Server& server,Store& store,ZigbeeMqttService& mqtt) {
    server.Get("/api/zigbee/settings",[&](const auto&,auto& res){handle(res,[&]{return store.zigbee().settings();});});
    server.Put("/api/zigbee/settings",[&](const auto& req,auto& res){handle(res,[&]{
        store.zigbee().save_settings(json::parse(req.body)); mqtt.reconnect(); return json{{"ok",true}};
    });});
    server.Get("/api/zigbee/status",[&](const auto&,auto& res){handle(res,[&]{
        auto s=mqtt.status();
        return json{{"connected",s.connected},{"last_message",s.last_message},{"error",s.error}};
    });});
    server.Get("/api/zigbee/discovered",[&](const auto&,auto& res){handle(res,[&]{return mqtt.discovered();});});
    server.Get("/api/zigbee/devices",[&](const auto&,auto& res){handle(res,[&]{return store.zigbee().devices();});});
    server.Put("/api/zigbee/devices",[&](const auto& req,auto& res){handle(res,[&]{
        store.zigbee().save_device(sensor_configuration(json::parse(req.body),'z')); return json{{"ok",true}};
    });});
    server.Post("/api/zigbee/devices/delete",[&](const auto& req,auto& res){handle(res,[&]{
        auto d=json::parse(req.body);
        auto count=store.zigbee().delete_device(sensor_address(d.at("sensorId").template get<std::string>(),'z'),
                                               d.at("delete_history").template get<bool>());
        return json{{"ok",true},{"deleted_measurements",count}};
    });});
    server.Post("/api/zigbee/preview",[](const auto& req,auto& res){handle(res,[&]{
        auto input=json::parse(req.body);
        json result=json::array();
        for (const auto& v : decode_object(input.at("frame"),input.at("mappings"),false))
            result.push_back({{"code",v.first},{"value",v.second}});
        return result;
    });});
}
