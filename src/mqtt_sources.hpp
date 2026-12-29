#pragma once
#include "mqtt.hpp"

class Store;

// Protocol-specific subscriptions share the connection and reconnect loop.
class LoraWanMqttService final : public MqttService {
    Store& store_;
    json connection_settings() override;
    bool ingest(const std::string&,const std::string&,const json&,bool) override;
public:
    explicit LoraWanMqttService(Store& store) : store_(store) {}
    ~LoraWanMqttService() override { stop(); }
};

class ZigbeeMqttService final : public MqttService {
    Store& store_;
    mutable std::mutex discovery_mutex_;
    json discovered_=json::array();
    json connection_settings() override;
    std::string subscription(const json& settings) const override;
    bool ingest(const std::string&,const std::string&,const json&,bool) override;
public:
    explicit ZigbeeMqttService(Store& store) : store_(store) {}
    ~ZigbeeMqttService() override { stop(); }
    void reconnect() override;
    json discovered() const;
};
