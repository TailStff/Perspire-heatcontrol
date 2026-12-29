#include "decoder.hpp"
#include <algorithm>

std::vector<std::pair<std::string,double>> decode_object(const json& object,const json& mappings,bool include_direct) {
    std::vector<std::pair<std::string,double>> values;
    if (!object.is_object() || !mappings.is_array()) return values;
    for (const auto& m : mappings) {
        try {
            auto code=m.at("code").get<std::string>();
            if (!valid_code(code)) continue;
            const auto& v=object.at(json::json_pointer(m.at("path").get<std::string>()));
            if (v.is_number() && std::none_of(values.begin(),values.end(),[&](const auto& x){ return x.first==code; }))
                values.emplace_back(code,v.get<double>());
        } catch (const json::exception&) { /* Missing field or invalid JSON path. */ }
    }
    if (include_direct) for (auto it=object.begin(); it!=object.end(); ++it) {
        if (valid_code(it.key()) && it.value().is_number() &&
            std::none_of(values.begin(),values.end(),[&](const auto& x){ return x.first==it.key(); }))
            values.emplace_back(it.key(),it.value().get<double>());
    }
    return values;
}
