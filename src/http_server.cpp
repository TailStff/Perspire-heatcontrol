#include "http_server.hpp"
#include "store.hpp"
#include "mqtt.hpp"
#include "mqtt_sources.hpp"
#include "auth.hpp"
#include "icons.hpp"
#include "usb_export.hpp"
#include "http/measurement_routes.hpp"
#include "http/http_utils.hpp"
#include "http/access_control.hpp"
#include "http/resource_routes.hpp"
#include "http/lorawan_routes.hpp"
#include "http/zigbee_routes.hpp"
#include "http/backup_routes.hpp"
#include "backup/backup_service.hpp"
#include "common.hpp"
#include "measurements/measurement_query_service.hpp"
#include "measurements/sensor_measurements.hpp"
#include "measurements/history_statistics.hpp"
#include <httplib.h>
#include <charconv>
#include <iostream>
#include <stdexcept>
#include <utility>
#include <vector>

using http_util::handle;
using http_util::send_json;
using http_util::integer_parameter;

struct HttpServer::Impl {
    Store& store;
    httplib::SSLServer server;
    Auth auth;
    HttpAccess access;
    MeasurementQueryService measurements;
    BackupService backups;

    Impl(Store& db,MqttService& mqtt_service,ZigbeeMqttService& zigbee_mqtt)
        : store(db), server("/data/server.crt","/data/server.key"), auth(db.accounts()), access(auth),
          measurements(db.path()), backups(db.database(),db.lorawan_database(),db.zigbee_database()) {
        if (!server.is_valid()) throw std::runtime_error("Certificat HTTPS invalide");
        server.set_payload_max_length(512ULL*1024*1024);
        access.install(server);
        server.Get("/health",[](const auto&,auto& res){send_json(res,{{"ok",true}});});
        access.register_routes(server);
        register_resource_routes(server,store,auth,access);
        register_lorawan_routes(server,store,mqtt_service);
        register_zigbee_routes(server,store,zigbee_mqtt);
        register_backup_routes(server,backups,auth,access,mqtt_service,zigbee_mqtt);
        for (const auto& item : std::vector<std::pair<std::string,std::string>>{
                 {"/","index.html"},{"/app[.]js","app.js"},{"/core[.]js","core.js"},
                 {"/ui-components[.]js","ui-components.js"},{"/devices-common[.]js","devices-common.js"},
                 {"/pretty-selectbox[.]js","pretty-selectbox.js"},{"/pretty-selectbox[.]css","pretty-selectbox.css"},
                 {"/profiles[.]js","profiles.js"},{"/quantities[.]js","quantities.js"},
                 {"/lorawan-devices[.]js","lorawan-devices.js"},{"/zigbee-devices[.]js","zigbee-devices.js"},
                 {"/lorawan-mqtt[.]js","lorawan-mqtt.js"},{"/zigbee-mqtt[.]js","zigbee-mqtt.js"},
                 {"/users[.]js","users.js"},{"/usb-export[.]js","usb-export.js"},
                 {"/charts[.]js","charts.js"},{"/chart-adapter[.]js","chart-adapter.js"},{"/chart-navigation[.]js","chart-navigation.js"},
                 {"/chart-controller[.]js","chart-controller.js"},{"/chart-view[.]js","chart-view.js"},
                 {"/locale[.]js","locale.js"},{"/backups[.]js","backups.js"},{"/style[.]css","style.css"}}) {
            server.Get(item.first,[file=item.second](const httplib::Request&,httplib::Response& res) {
                auto type=file=="index.html" ? "text/html; charset=utf-8" :
                          file.size()>=3 && file.substr(file.size()-3)==".js" ? "application/javascript; charset=utf-8" : "text/css; charset=utf-8";
                res.set_header("Cache-Control","no-store");
                res.set_content(read_file("/app/web/"+file),type);
            });
        }
        server.Get("/icons/([a-z-]+)[.]svg",[](const httplib::Request& req,httplib::Response& res) {
            std::string id=req.matches[1];
            if (!valid_icon(id)) { res.status=404; return; }
            res.set_content(read_file("/app/web/icons/"+id+".svg"),"image/svg+xml");
        });
        server.Get("/menu-icons/(history|devices|export|administration|logout)[.]svg",[](const httplib::Request& req,httplib::Response& res) {
            res.set_content(read_file("/app/web/menu-icons/"+req.matches[1].str()+".svg"),"image/svg+xml");
        });
        server.Get("/interface-icon/(select-all|deselect-all)[.]svg",[](const httplib::Request& req,httplib::Response& res) {
            res.set_content(read_file("/app/web/interface-icon/"+req.matches[1].str()+".svg"),"image/svg+xml");
        });
        server.Get("/api/icons",[](const auto&,auto& res) {
            json icons=json::array();
            for (const auto& icon : available_icons()) icons.push_back({{"id",icon.id},{"label",icon.label}});
            send_json(res,icons);
        });
        server.Get("/api/measurements",[this](const auto& req,auto& res){handle(res,[&]{
            auto values=[&](const char* key,std::size_t maximum) {
                std::vector<std::string> result;
                auto count=req.get_param_value_count(key);
                if (count>maximum) throw std::invalid_argument("Trop de filtres.");
                for (std::size_t i=0;i<count;++i) result.push_back(req.get_param_value(key,i));
                return result;
            };
            return SensorMeasurements(store).recent(integer_parameter(req,"limit",100),values("code",100),values("device",500));
        });});
        register_measurement_routes(server,measurements);
        server.Get("/api/history/statistics",[this](const auto&,auto& res){handle(res,[&]{
            return HistoryStatistics(store).collect();
        });});
        server.Get("/api/usb",[ ](const auto&,auto& res){handle(res,[&]{return usb_devices();});});
        server.Post("/api/usb/eject",[](const auto& req,auto& res){handle(res,[&]{
            return usb_eject(json::parse(req.body));
        });});
        server.Post("/api/usb/export",[this](const auto& req,auto& res){handle(res,[&]{
            return usb_export(store,json::parse(req.body));
        });});
    }
};

HttpServer::HttpServer(Store& store,MqttService& mqtt,ZigbeeMqttService& zigbee_mqtt)
    : impl_(std::make_unique<Impl>(store,mqtt,zigbee_mqtt)) {}
HttpServer::~HttpServer() = default;
bool HttpServer::listen() { return impl_->server.listen("0.0.0.0",4443); }
void HttpServer::stop() { impl_->server.stop(); }

int http_healthcheck() {
    httplib::SSLClient client("127.0.0.1",4443);
    client.enable_server_certificate_verification(false);
    client.set_connection_timeout(2);
    client.set_read_timeout(2);
    auto result=client.Get("/health");
    return result && result->status==200 ? 0 : 1;
}
