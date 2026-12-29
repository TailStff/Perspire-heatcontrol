#include "http/measurement_routes.hpp"
#include "measurements/measurement_query_service.hpp"
#include "http/http_utils.hpp"
#include <httplib.h>
#include <charconv>
#include <iostream>
#include <stdexcept>

namespace {
std::string required(const httplib::Request& req,const char* key) {
    if (req.get_param_value_count(key)!=1)
        throw std::invalid_argument(std::string("Paramètre obligatoire et unique : ")+key);
    auto value=req.get_param_value(key);
    if (value.empty()) throw std::invalid_argument(std::string("Paramètre vide : ")+key);
    return value;
}
}

void register_measurement_routes(httplib::Server& server,const MeasurementQueryService& service) {
    server.Get("/api/series",[&service](const httplib::Request& req,httplib::Response& res) {
        try {
            MeasurementQuery query;
            query.code=required(req,"code");
            query.from_ms=parse_utc_timestamp(required(req,"from"));
            query.to_ms=parse_utc_timestamp(required(req,"to"));
            auto interval=required(req,"interval");
            auto parsed=std::from_chars(interval.data(),interval.data()+interval.size(),query.interval_seconds);
            if (parsed.ec!=std::errc{} || parsed.ptr!=interval.data()+interval.size())
                throw std::invalid_argument("Intervalle invalide, en secondes entières.");
            query.aggregation=parse_aggregation(required(req,"aggregation"));
            auto count=req.get_param_value_count("device");
            if (count>500) throw std::invalid_argument("Maximum 500 sondes par requête.");
            for (std::size_t i=0;i<count;++i) query.devices.push_back(req.get_param_value("device",i));
            auto series=service.execute(query);
            json rows=json::array();
            for (const auto& s : series) {
                json points=json::array();
                for (const auto& p : s.points)
                    points.push_back({{"timestamp",p.timestamp},{"value",p.value},{"count",p.count},
                                      {"first_sample",p.first_sample},{"last_sample",p.last_sample}});
                json previous=nullptr;
                if (s.previous) previous={{"timestamp",s.previous->timestamp},{"value",s.previous->value},{"count",1}};
                json next=nullptr;
                if (s.next) next={{"timestamp",s.next->timestamp},{"value",s.next->value},{"count",1}};
                json row={{"sensorId",s.sensor_id},{"name",s.name},{"points",std::move(points)},
                          {"previous",std::move(previous)},{"next",std::move(next)}};
                rows.push_back(std::move(row));
            }
            http_util::send_json(res,{{"code",query.code},{"from",format_utc_timestamp(query.from_ms)},
                         {"to",format_utc_timestamp(query.to_ms)},{"interval",query.interval_seconds},
                         {"aggregation",aggregation_name(query.aggregation)},{"series",std::move(rows)}});
        } catch (const MeasurementQueryTimeout& e) {
            http_util::send_json(res,{{"error",e.what()}},503);
        } catch (const std::invalid_argument& e) {
            http_util::send_json(res,{{"error",e.what()}},400);
        } catch (const std::exception& e) {
            std::cerr << "Interrogation des mesures : " << e.what() << '\n';
            http_util::send_json(res,{{"error","Interrogation des mesures impossible."}},500);
        }
    });
}
