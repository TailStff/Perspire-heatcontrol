#pragma once
namespace httplib { class Server; }
class MeasurementQueryService;
void register_measurement_routes(httplib::Server& server,const MeasurementQueryService& service);
