#include "database/sqlite_reader.hpp"
#include <stdexcept>

SqliteReader::SqliteReader(const std::string& path) {
    if (sqlite3_open_v2(path.c_str(),&db_,SQLITE_OPEN_READONLY,nullptr)!=SQLITE_OK) {
        std::string message=db_ ? sqlite3_errmsg(db_) : "Ouverture SQLite impossible";
        if (db_) sqlite3_close(db_);
        db_=nullptr;
        throw std::runtime_error(message);
    }
    sqlite3_busy_timeout(db_,5000);
}
SqliteReader::~SqliteReader() { if (db_) sqlite3_close(db_); }
void SqliteReader::limit_execution(std::chrono::seconds timeout) {
    deadline_=std::chrono::steady_clock::now()+timeout;
    sqlite3_progress_handler(db_,10000,[](void* context) {
        auto* reader=static_cast<SqliteReader*>(context);
        return std::chrono::steady_clock::now()>=reader->deadline_ ? 1 : 0;
    },this);
}
