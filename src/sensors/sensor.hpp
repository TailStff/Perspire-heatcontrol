#pragma once
#include "common.hpp"
#include <memory>

// Protocol-independent sensor properties and dashboard representation.
// The derived types own their addressing and configuration formats.
class Sensor {
    std::string name_,color_;
    bool enabled_;
protected:
    Sensor(std::string name,std::string color,bool enabled);
    json common_json() const;
public:
    virtual ~Sensor() = default;
    virtual std::string sensor_id() const = 0;
    virtual const char* source() const = 0;
    virtual json to_json() const = 0;
    json summary() const;
    const std::string& name() const { return name_; }
    const std::string& color() const { return color_; }
    bool enabled() const { return enabled_; }
};

class LoraWanSensor final : public Sensor {
    std::string deveui_,profile_;
public:
    explicit LoraWanSensor(const json& data);
    std::string sensor_id() const override { return lora_sensor_id(deveui_); }
    const char* source() const override { return "lora"; }
    json to_json() const override;
    const std::string& deveui() const { return deveui_; }
    const std::string& profile() const { return profile_; }
};

class ZigbeeSensor final : public Sensor {
    std::string ieee_,topic_,profile_;
public:
    explicit ZigbeeSensor(const json& data);
    std::string sensor_id() const override { return zigbee_sensor_id(ieee_); }
    const char* source() const override { return "zigbee"; }
    json to_json() const override;
    const std::string& ieee() const { return ieee_; }
    const std::string& topic() const { return topic_; }
    const std::string& profile() const { return profile_; }
    // The SQLite configuration stores a shared profile reference.
    static ZigbeeSensor from_storage(json data,const json& configuration);
    json storage_configuration() const;
};
