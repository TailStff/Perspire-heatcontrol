#include "http/lorawan_routes.hpp"
#include "http/http_utils.hpp"
#include "decoder.hpp"
#include "mqtt.hpp"
#include "store.hpp"

using http_util::handle;

void register_lorawan_routes(httplib::Server& server,Store& store,MqttService& mqtt) {
    // Both paths address the LoRaWAN configuration; sensor IDs use l: on both.
    for (const char* base : {"/api/lorawan","/api"}) {
        const std::string prefix=base;
        server.Get(prefix+"/status",[&mqtt](const auto&,auto& res){handle(res,[&]{
            auto s=mqtt.status();
            return json{{"connected",s.connected},{"last_message",s.last_message},{"error",s.error},{"version","0.1.0"}};
        });});
        server.Get(prefix+"/settings",[&store](const auto&,auto& res){handle(res,[&]{return store.configuration().settings();});});
        server.Put(prefix+"/settings",[&store,&mqtt](const auto& req,auto& res){handle(res,[&]{
            store.configuration().save_settings(validate_mqtt_settings(json::parse(req.body)));
            mqtt.reconnect(); return json{{"ok",true}};
        });});
        server.Get(prefix+"/devices",[&store](const auto&,auto& res){handle(res,[&]{return store.configuration().devices();});});
        server.Put(prefix+"/devices",[&store](const auto& req,auto& res){handle(res,[&]{
            store.configuration().save_device(sensor_configuration(json::parse(req.body),'l')); return json{{"ok",true}};
        });});
        server.Get(prefix+"/devices/deletion-info",[&store](const auto& req,auto& res){handle(res,[&]{
            if (req.get_param_value_count("sensorId")!=1) throw std::invalid_argument("sensorId requis.");
            auto address=sensor_address(req.get_param_value("sensorId"),'l');
            return json{{"measurement_count",store.configuration().device_measurement_count(address)}};
        });});
        server.Post(prefix+"/devices/delete",[&store](const auto& req,auto& res){handle(res,[&]{
            auto input=json::parse(req.body);
            auto count=store.configuration().delete_device(sensor_address(input.at("sensorId").template get<std::string>(),'l'),
                                                           input.at("delete_history").template get<bool>());
            return json{{"ok",true},{"deleted_measurements",count}};
        });});
        server.Post(prefix+"/preview",[](const auto& req,auto& res){handle(res,[&]{
            auto input=json::parse(req.body);
            auto object=input.at("frame");
            if (object.contains("object")) object=object.at("object");
            json result=json::array();
            for (const auto& v : decode_object(object,input.at("mappings")))
                result.push_back({{"code",v.first},{"value",v.second}});
            return result;
        });});
    }
}
