#include "database/database.hpp"
#include "database/sqlite_statement.hpp"
#include <sqlite3.h>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

namespace { using Statement = SqliteStatement; }

void Database::exec(const char* sql) {
    if (sqlite3_exec(db_, sql, nullptr, nullptr, nullptr) != SQLITE_OK)
        throw std::runtime_error(sqlite3_errmsg(db_));
}


namespace {
void validate_schema(sqlite3* db, const std::set<std::string>& tables,DatabaseSchema kind) {
    using Schema=std::vector<std::pair<std::string,std::set<std::string>>>;
    const Schema heat_control={
        {"profiles",{"id","name","mappings","description"}},
        {"users",{"username","role","enabled","password_hash"}},
        {"quantities",{"code","label","unit","icon","display_min","display_max"}}
    };
    const Schema lorawan={
        {"settings",{"id","value"}},
        {"devices",{"deveui","name","profile","enabled","color"}},
        {"measurements",{"id","timestamp_utc","deveui","type","value"}}
    };
    const Schema zigbee={
        {"settings",{"id","value"}},
        {"devices",{"ieee","name","topic","enabled","color","mappings"}},
        {"measurements",{"id","timestamp_utc","ieee","type","value"}}
    };
    const auto& schema=kind==DatabaseSchema::Zigbee ? zigbee :
        kind==DatabaseSchema::LoraWan ? lorawan : heat_control;
    auto incompatible=[] { throw std::runtime_error("Schéma SQLite incompatible avec cette version."); };
    if (tables.size()!=schema.size()) incompatible();
    for (const auto& [table,expected] : schema) {
        if (!tables.count(table)) incompatible();
        Statement columns(db,("PRAGMA table_info("+table+")").c_str());
        std::set<std::string> actual;
        while (columns.step()) actual.insert(columns.str(1));
        if (actual!=expected) {
            for (const auto& column : expected) if (!actual.count(column))
                throw std::runtime_error("Schéma SQLite incompatible : colonne manquante "+table+"."+column+".");
            for (const auto& column : actual) if (!expected.count(column))
                throw std::runtime_error("Schéma SQLite incompatible : colonne inattendue "+table+"."+column+".");
        }
    }
}
}

Database::Database(const std::string& path,DatabaseSchema schema) : path_(path) {
    if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK) {
        std::string error = db_ ? sqlite3_errmsg(db_) : "SQLite";
        if (db_) sqlite3_close(db_);
        throw std::runtime_error(error);
    }
    try {
        sqlite3_busy_timeout(db_, 5000);
        std::set<std::string> tables;
        {
            Statement existing(db_,"SELECT name FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%'");
            while (existing.step()) tables.insert(existing.str(0));
        }
        if (!tables.empty()) validate_schema(db_,tables,schema);
        exec("PRAGMA foreign_keys=ON; PRAGMA journal_mode=WAL;");
        if (tables.empty()) {
            exec("BEGIN IMMEDIATE");
            try {
                if (schema==DatabaseSchema::Zigbee) {
                    exec("CREATE TABLE settings(id INTEGER PRIMARY KEY CHECK(id=1), value TEXT NOT NULL);"
                         "CREATE TABLE devices(ieee TEXT PRIMARY KEY NOT NULL, name TEXT NOT NULL, topic TEXT NOT NULL UNIQUE, "
                         "enabled INTEGER NOT NULL CHECK(enabled IN (0,1)), color TEXT NOT NULL, mappings TEXT NOT NULL);"
                         "CREATE TABLE measurements(id INTEGER PRIMARY KEY, timestamp_utc TEXT NOT NULL, "
                         "ieee TEXT NOT NULL REFERENCES devices(ieee), type TEXT NOT NULL, value REAL NOT NULL);"
                         "CREATE INDEX idx_zigbee_device_time ON measurements(ieee,timestamp_utc);"
                         "CREATE INDEX idx_zigbee_type_time ON measurements(type,timestamp_utc);"
                         R"SQL(INSERT INTO settings VALUES(1,'{"host":"127.0.0.1","port":1883,"username":"","password":"","topic":"zigbee2mqtt"}');)SQL");
                } else if (schema==DatabaseSchema::LoraWan) exec(
                     "CREATE TABLE settings(id INTEGER PRIMARY KEY CHECK(id=1), value TEXT NOT NULL);"
                     "CREATE TABLE devices(deveui TEXT PRIMARY KEY, name TEXT NOT NULL, profile TEXT NOT NULL, "
                     "enabled INTEGER NOT NULL, color TEXT NOT NULL DEFAULT '#176b87');"
                     "CREATE TABLE measurements(id INTEGER PRIMARY KEY, timestamp_utc TEXT NOT NULL, deveui TEXT NOT NULL REFERENCES devices(deveui), "
                     "type TEXT NOT NULL, value REAL NOT NULL);"
                     "CREATE INDEX idx_measurements_device_time ON measurements(deveui,timestamp_utc);"
                     "CREATE INDEX idx_measurements_type_time ON measurements(type,timestamp_utc);"
                     R"SQL(INSERT INTO settings VALUES(1,'{"host":"127.0.0.1","port":1883,"username":"","password":"","topic":"application/+/device/+/event/up"}');)SQL");
                else exec(
                     "CREATE TABLE profiles(id TEXT PRIMARY KEY, name TEXT NOT NULL, mappings TEXT NOT NULL, description TEXT NOT NULL DEFAULT '');"
                     "CREATE TABLE users(username TEXT PRIMARY KEY, role TEXT NOT NULL CHECK(role IN ('admin','user')), "
                     "enabled INTEGER NOT NULL CHECK(enabled IN (0,1)), password_hash TEXT NOT NULL);"
                     "CREATE TABLE quantities(code TEXT PRIMARY KEY, label TEXT NOT NULL, unit TEXT NOT NULL, "
                     "icon TEXT NOT NULL DEFAULT 'other' CHECK(icon IN ('temperature','pressure','air-quality','humidity','battery','other')), "
                     "display_min REAL, display_max REAL);"
                     R"SQL(INSERT INTO profiles(id,name,mappings,description) VALUES('LHT52','Dragino LHT52','[{"path":"/TempC_SHT","code":"TMP"},{"path":"/Hum_SHT","code":"HR"}]','');)SQL"
                     "INSERT INTO quantities(code,label,unit,icon) VALUES('TMP','Température','°C','temperature');"
                     "INSERT INTO quantities(code,label,unit,icon) VALUES('HR','Humidité relative','%HR','humidity');"
                     "INSERT INTO quantities(code,label,unit,icon) VALUES('BAT','Tension batterie','V','battery');"
                     "INSERT INTO quantities(code,label,unit,icon) VALUES('CO2','CO₂','ppm','air-quality');"
                     "INSERT INTO quantities(code,label,unit,icon) VALUES('PRS','Pression','Pa','pressure');");
                exec("COMMIT");
            } catch (...) { exec("ROLLBACK"); throw; }
        }
    } catch (...) {
        sqlite3_close(db_);
        db_=nullptr;
        throw;
    }
}

Database::~Database() { if (db_) sqlite3_close(db_); }

