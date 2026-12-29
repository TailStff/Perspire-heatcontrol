#include "mqtt.hpp"
#include <mosquitto.h>
#include <chrono>
#include <iostream>
#include <memory>
#include <stdexcept>

struct MqttService::Context {
    MqttService* service;
    std::string topic;
};

namespace {
// libmosquitto initialization is process-wide. Keep it alive while either
// protocol has a client, including during shutdown and failed startup.
std::mutex library_mutex;
unsigned library_users=0;
void acquire_mqtt_library() {
    std::lock_guard<std::mutex> lock(library_mutex);
    if (!library_users && mosquitto_lib_init()!=MOSQ_ERR_SUCCESS)
        throw std::runtime_error("Initialisation MQTT impossible");
    ++library_users;
}
void release_mqtt_library() {
    std::lock_guard<std::mutex> lock(library_mutex);
    if (--library_users==0) mosquitto_lib_cleanup();
}
}

json validate_mqtt_settings(const json& j) {
    auto host=j.at("host").get<std::string>(), topic=j.at("topic").get<std::string>();
    auto user=j.at("username").get<std::string>(), pass=j.at("password").get<std::string>();
    int port=j.at("port").get<int>();
    if (host.empty() || host.size()>253 || topic.empty() || topic.size()>512 ||
        port<1 || port>65535 || user.size()>256 || pass.size()>1024 ||
        host.find_first_of("\r\n /")!=std::string::npos ||
        mosquitto_sub_topic_check(topic.c_str())!=MOSQ_ERR_SUCCESS)
        throw std::invalid_argument("Paramètres MQTT invalides");
    return {{"host",host},{"port",port},{"topic",topic},{"username",user},{"password",pass}};
}

MqttService::~MqttService() { stop(); }
std::string MqttService::subscription(const json& settings) const { return settings.at("topic").get<std::string>(); }

void MqttService::start() {
    if (initialized_) return;
    acquire_mqtt_library();
    initialized_=true;
    stopping_=false;
    try { worker_=std::thread([this]{ run(); }); }
    catch (...) { initialized_=false; release_mqtt_library(); throw; }
}

void MqttService::stop() {
    stopping_=true;
    if (worker_.joinable()) worker_.join();
    if (initialized_) {
        release_mqtt_library();
        initialized_=false;
    }
}

void MqttService::reconnect() { ++generation_; }
MqttStatus MqttService::status() const {
    std::lock_guard<std::mutex> lock(status_mutex_);
    return status_;
}
void MqttService::set_error(const std::string& error) {
    std::lock_guard<std::mutex> lock(status_mutex_);
    status_.error=error;
}
void MqttService::set_connected(bool connected) {
    std::lock_guard<std::mutex> lock(status_mutex_);
    status_.connected=connected;
}

void MqttService::on_connect(mosquitto* client,void* context,int rc) {
    auto& ctx=*static_cast<Context*>(context);
    if (rc!=0) { ctx.service->set_error(mosquitto_connack_string(rc)); return; }
    int result=mosquitto_subscribe(client,nullptr,ctx.topic.c_str(),1);
    ctx.service->set_error(result==MOSQ_ERR_SUCCESS ? "" : mosquitto_strerror(result));
}
void MqttService::on_subscribe(mosquitto*,void* context,int,int count,const int* granted) {
    auto* service=static_cast<Context*>(context)->service;
    bool accepted=count>0 && granted[0]!=128;
    service->set_connected(accepted);
    service->set_error(accepted ? "" : "Abonnement MQTT refusé");
}
void MqttService::on_disconnect(mosquitto*,void* context,int) {
    static_cast<Context*>(context)->service->set_connected(false);
}
void MqttService::on_message(mosquitto*,void* context,const mosquitto_message* message) {
    if (!message || !message->payload || message->payloadlen<=0) return;
    auto* service=static_cast<Context*>(context)->service;
    try {
        const char* start=static_cast<const char*>(message->payload);
        auto frame=json::parse(start,start+message->payloadlen);
        auto& ctx=*static_cast<Context*>(context);
        if (message->topic && service->ingest(ctx.topic,message->topic,frame,message->retain)) {
            std::lock_guard<std::mutex> lock(service->status_mutex_);
            service->status_.last_message=utc_now();
        }
    } catch (const std::exception& e) {
        std::cerr << "Trame MQTT ignorée : " << e.what() << '\n';
    }
}

void MqttService::run() {
    while (!stopping_) {
        auto version=generation_.load();
        try {
            auto cfg=connection_settings();
            Context ctx{this,subscription(cfg)};
            std::unique_ptr<mosquitto,decltype(&mosquitto_destroy)> client(
                mosquitto_new(nullptr,true,&ctx),&mosquitto_destroy);
            if (!client) throw std::runtime_error("Création du client MQTT impossible");
            mosquitto_connect_callback_set(client.get(),on_connect);
            mosquitto_subscribe_callback_set(client.get(),on_subscribe);
            mosquitto_disconnect_callback_set(client.get(),on_disconnect);
            mosquitto_message_callback_set(client.get(),on_message);
            auto user=cfg.at("username").get<std::string>(), pass=cfg.at("password").get<std::string>();
            if (!user.empty()) mosquitto_username_pw_set(client.get(),user.c_str(),pass.c_str());
            int rc=mosquitto_connect(client.get(),cfg.at("host").get<std::string>().c_str(),cfg.at("port").get<int>(),30);
            while (rc==MOSQ_ERR_SUCCESS && !stopping_ && version==generation_)
                rc=mosquitto_loop(client.get(),500,1);
            set_connected(false);
            if (rc!=MOSQ_ERR_SUCCESS) set_error(mosquitto_strerror(rc));
            mosquitto_disconnect(client.get());
        } catch (const std::exception& e) {
            set_connected(false);
            set_error(e.what());
        }
        for (int i=0;i<20 && !stopping_ && version==generation_;++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}
