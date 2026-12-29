#pragma once
#include <memory>

class Store;
class MqttService;
class ZigbeeMqttService;

class HttpServer {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    HttpServer(Store& store,MqttService& mqtt,ZigbeeMqttService& zigbee_mqtt);
    ~HttpServer();
    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;
    bool listen();
    void stop();
};

int http_healthcheck();
