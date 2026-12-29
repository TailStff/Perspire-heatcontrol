#pragma once
#include "common.hpp"
#include <cstddef>
#include <functional>
#include <set>
#include <string>
#include <vector>

struct sqlite3;
class SqliteStatement;

// Values follow archive dependency order. Changing the order changes the format.
namespace backup_detail {
enum SectionId : std::size_t {
    LoraMqtt, Quantities, Profiles, LoraDevices, Users, LoraHistory,
    ZigbeeMqtt, ZigbeeDevices, ZigbeeHistory, SectionCount
};
constexpr std::size_t max_archive_bytes=512ULL*1024*1024;
enum class DatabaseOwner { Shared, LoraWan, Zigbee };
enum class Kind { Text, Integer, Real, NullableReal };
struct Field { const char* name; Kind kind; };
struct Section {
    const char* name;
    DatabaseOwner owner;
    const char* table;
    std::vector<Field> fields;
    const char* key;
};
const std::vector<Section>& definitions();
bool uses_database(const std::set<SectionId>& selected,DatabaseOwner owner);
std::set<SectionId> selected_sections(const std::vector<std::string>& names);
using RowVisitor=std::function<void(SectionId,const json&)>;
json scan(const std::string& path,const RowVisitor& visit = {});
void execute(sqlite3* db,const char* sql);
std::string insert_sql(const Section& section);
void bind_row(SqliteStatement& statement,const Section& section,const json& row);
void write_archive(const std::string& path,std::size_t limit,const std::set<SectionId>& selected,
                   const std::function<sqlite3*(SectionId)>& connection);
}
