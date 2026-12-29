#pragma once
#include <sqlite3.h>
#include <chrono>
#include <string>

class SqliteReader {
    sqlite3* db_ = nullptr;
    std::chrono::steady_clock::time_point deadline_;
public:
    explicit SqliteReader(const std::string& path);
    ~SqliteReader();
    SqliteReader(const SqliteReader&) = delete;
    SqliteReader& operator=(const SqliteReader&) = delete;
    sqlite3* get() const { return db_; }
    void limit_execution(std::chrono::seconds timeout);
};
