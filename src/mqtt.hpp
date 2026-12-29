#pragma once
#include "common.hpp"
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

struct mosquitto;
struct mosquitto_message;

struct MqttStatus {
    bool connected = false;
    std::string last_message;
    std::string error;
};

json validate_mqtt_settings(const json& settings);

class MqttService {
    struct Context;
    std::atomic<bool> stopping_{false};
    std::atomic<unsigned> generation_{0};
    mutable std::mutex status_mutex_;
    MqttStatus status_;
    std::thread worker_;
    bool initialized_ = false;

    void run();
    void set_error(const std::string& error);
    void set_connected(bool connected);
    static void on_connect(mosquitto*,void*,int);
    static void on_subscribe(mosquitto*,void*,int,int,const int*);
    static void on_disconnect(mosquitto*,void*,int);
    static void on_message(mosquitto*,void*,const mosquitto_message*);
protected:
    virtual json connection_settings() = 0;
    virtual std::string subscription(const json& settings) const;
    virtual bool ingest(const std::string& subscription,const std::string& topic,const json& payload,bool retained) = 0;
public:
    MqttService() = default;
    virtual ~MqttService();
    MqttService(const MqttService&) = delete;
    MqttService& operator=(const MqttService&) = delete;
    void start();
    void stop();
    virtual void reconnect();
    MqttStatus status() const;
};
