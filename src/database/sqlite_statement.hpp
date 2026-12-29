#pragma once
#include <sqlite3.h>
#include <cstdint>
#include <stdexcept>
#include <string>

class SqliteStatement {
    sqlite3_stmt* stmt_ = nullptr;
public:
    SqliteStatement(sqlite3* db, const char* sql) {
        if (sqlite3_prepare_v2(db, sql, -1, &stmt_, nullptr) != SQLITE_OK)
            throw std::runtime_error(sqlite3_errmsg(db));
    }
    ~SqliteStatement() { sqlite3_finalize(stmt_); }
    SqliteStatement(const SqliteStatement&) = delete;
    SqliteStatement& operator=(const SqliteStatement&) = delete;
    void reset() {
        if (sqlite3_reset(stmt_)!=SQLITE_OK || sqlite3_clear_bindings(stmt_)!=SQLITE_OK)
            throw std::runtime_error("Réinitialisation SQLite impossible");
    }
    void bind(int i, const std::string& s) {
        if (sqlite3_bind_text(stmt_, i, s.c_str(), -1, SQLITE_TRANSIENT) != SQLITE_OK)
            throw std::runtime_error("Erreur de liaison SQLite");
    }
    void bind(int i, double v) { sqlite3_bind_double(stmt_, i, v); }
    void bind_null(int i) {
        if (sqlite3_bind_null(stmt_,i)!=SQLITE_OK) throw std::runtime_error("Erreur de liaison SQLite");
    }
    void bind(int i, int v) { sqlite3_bind_int(stmt_, i, v); }
    void bind(int i, std::int64_t v) {
        if (sqlite3_bind_int64(stmt_, i, v)!=SQLITE_OK) throw std::runtime_error("Erreur de liaison SQLite");
    }
    bool step() {
        int rc = sqlite3_step(stmt_);
        if (rc == SQLITE_ROW) return true;
        if (rc == SQLITE_DONE) return false;
        throw std::runtime_error(sqlite3_errmsg(sqlite3_db_handle(stmt_)));
    }
    std::string str(int i) const {
        auto p = sqlite3_column_text(stmt_, i);
        return p ? reinterpret_cast<const char*>(p) : "";
    }
    double num(int i) const { return sqlite3_column_double(stmt_, i); }
    int integer(int i) const { return sqlite3_column_int(stmt_, i); }
    std::int64_t int64(int i) const { return sqlite3_column_int64(stmt_, i); }
    bool is_null(int i) const { return sqlite3_column_type(stmt_,i)==SQLITE_NULL; }
};

