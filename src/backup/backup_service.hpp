#pragma once
#include "common.hpp"
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

class Database;

// Owns a private temporary file, removed when the last owner releases it.
class BackupFile {
    std::string path_;
    std::size_t limit_;
public:
    explicit BackupFile(const std::string& directory);
    ~BackupFile();
    BackupFile(const BackupFile&) = delete;
    BackupFile& operator=(const BackupFile&) = delete;
    const std::string& path() const { return path_; }
    std::size_t limit() const { return limit_; }
};

// Creates and restores versioned, checksummed JSON Lines archives.
class BackupService {
    Database& database_;
    Database& lorawan_;
    Database& zigbee_;
    std::string temporary_directory_;
public:
    BackupService(Database& database,Database& lorawan,Database& zigbee,std::string temporary_directory="/data");
    std::shared_ptr<BackupFile> temporary_file() const;
    std::shared_ptr<BackupFile> create(const std::vector<std::string>& sections) const;
    json inspect(const std::string& path) const;
    json restore(const std::string& path,const std::vector<std::string>& sections,const std::string& actor);
};
