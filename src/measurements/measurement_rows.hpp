#pragma once
#include "common.hpp"
#include <functional>

class Database;

// Read operations shared by the two native measurement stores.
namespace measurement_rows {
enum class Source { LoraWan, Zigbee };
json recent(Database& database,Source source,int limit,const std::vector<std::string>& codes = {},
            const std::vector<std::string>& addresses = {});
void export_csv(const std::string& path,Source source,const std::vector<std::string>& codes,
                const std::vector<std::string>& addresses,const std::function<void(const std::string&)>& write);
}
