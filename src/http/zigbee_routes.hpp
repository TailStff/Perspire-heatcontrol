#pragma once
#include <httplib.h>

class Store;
class ZigbeeMqttService;
void register_zigbee_routes(httplib::Server& server,Store& store,ZigbeeMqttService& mqtt);
