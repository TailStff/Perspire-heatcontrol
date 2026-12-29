#pragma once
#include <mutex>
#include <string>

struct sqlite3;
enum class DatabaseSchema { HeatControl, LoraWan, Zigbee };

// Owns the SQLite connection and serializes access to it.
class Database {
    sqlite3* db_ = nullptr;
    std::string path_;
    std::mutex mutex_;
public:
    explicit Database(const std::string& path,DatabaseSchema schema=DatabaseSchema::HeatControl);
    ~Database();
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;
    sqlite3* handle() const { return db_; }
    const std::string& path() const { return path_; }
    std::mutex& mutex() { return mutex_; }
    void exec(const char* sql);
};
