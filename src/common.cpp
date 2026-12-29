#include "common.hpp"
#include <algorithm>
#include <fstream>
#include <iterator>
#include <cctype>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <regex>
#include <sstream>
#include <stdexcept>

std::string utc_at(std::chrono::system_clock::time_point now) {
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
    gmtime_r(&t, &tm);
    std::ostringstream s;
    s << std::put_time(&tm, "%Y-%m-%dT%H:%M:%S") << '.' << std::setfill('0') << std::setw(3) << ms << 'Z';
    return s.str();
}

std::string utc_now() { return utc_at(std::chrono::system_clock::now()); }

bool valid_code(const std::string& s) {
    static const std::regex r("^[A-Z0-9]{2,4}$");
    return std::regex_match(s, r);
}
bool valid_profile(const std::string& s) {
    static const std::regex r("^[A-Za-z0-9_-]{1,48}$");
    return std::regex_match(s, r);
}
std::string normalize_eui(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    static const std::regex r("^[0-9a-f]{16}$");
    if (!std::regex_match(s, r)) throw std::invalid_argument("DevEUI invalide (16 caractères hexadécimaux)");
    return s;
}

std::string normalize_zigbee_ieee(std::string s) {
    std::transform(s.begin(),s.end(),s.begin(),[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    static const std::regex r("^0x[0-9a-f]{16}$");
    if (!std::regex_match(s,r)) throw std::invalid_argument("Adresse IEEE Zigbee invalide.");
    return s;
}

std::string lora_sensor_id(const std::string& deveui) { return "l:"+normalize_eui(deveui); }
std::string zigbee_sensor_id(const std::string& ieee) { return "z:"+normalize_zigbee_ieee(ieee).substr(2); }

std::string normalize_sensor_id(const std::string& id) {
    if (id.rfind("l:",0)==0) return lora_sensor_id(id.substr(2));
    if (id.rfind("z:",0)==0) return zigbee_sensor_id("0x"+id.substr(2));
    throw std::invalid_argument("Identifiant de sonde invalide : préfixe l: ou z: requis.");
}

std::string sensor_address(const std::string& id,char source) {
    const auto normalized=normalize_sensor_id(id);
    if ((source!='l' && source!='z') || normalized[0]!=source)
        throw std::invalid_argument("Identifiant de sonde incompatible avec le protocole.");
    return source=='l' ? normalized.substr(2) : "0x"+normalized.substr(2);
}

json sensor_configuration(json input,char source) {
    if (!input.is_object() || input.contains("deveui") || input.contains("ieee"))
        throw std::invalid_argument("Utilisez sensorId pour identifier la sonde.");
    auto address=sensor_address(input.at("sensorId").get<std::string>(),source);
    input.erase("sensorId");
    input[source=='l' ? "deveui" : "ieee"]=address;
    return input;
}

std::string read_file(const std::string& path) {
    std::ifstream f(path,std::ios::binary);
    if (!f) throw std::runtime_error("Fichier inaccessible : "+path);
    return {std::istreambuf_iterator<char>(f),std::istreambuf_iterator<char>()};
}
