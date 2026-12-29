#pragma once
#include <httplib.h>

class Store;
class MqttService;
void register_lorawan_routes(httplib::Server& server,Store& store,MqttService& mqtt);
