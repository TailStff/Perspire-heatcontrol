#include "backup/backup_service.hpp"
#include "backup/backup_format.hpp"
#include "backup/backup_validation.hpp"
#include "database/database.hpp"
#include "database/sqlite_reader.hpp"
#include "database/sqlite_statement.hpp"
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <unistd.h>

namespace {
constexpr std::uintmax_t reserve_space = 32ULL*1024*1024;
}
using namespace backup_detail;

BackupFile::BackupFile(const std::string& directory) {
    auto space=std::filesystem::space(directory).available;
    if (space<=reserve_space) throw std::runtime_error("Espace disque insuffisant pour la sauvegarde.");
    limit_=static_cast<std::size_t>(std::min<std::uintmax_t>(max_archive_bytes,space-reserve_space));
    auto pattern=(std::filesystem::path(directory)/"heat-control-backup-XXXXXX").string();
    std::vector<char> name(pattern.begin(),pattern.end()); name.push_back('\0');
    int fd=mkstemp(name.data());
    if (fd<0) throw std::runtime_error("Création du fichier temporaire impossible.");
    close(fd);
    path_=name.data();
}
BackupFile::~BackupFile() { if (!path_.empty()) std::remove(path_.c_str()); }

BackupService::BackupService(Database& database,Database& lorawan,Database& zigbee,std::string temporary_directory)
    : database_(database),lorawan_(lorawan),zigbee_(zigbee),temporary_directory_(std::move(temporary_directory)) {}
std::shared_ptr<BackupFile> BackupService::temporary_file() const {
    return std::make_shared<BackupFile>(temporary_directory_);
}

std::shared_ptr<BackupFile> BackupService::create(const std::vector<std::string>& names) const {
    auto selected=selected_sections(names);
    auto file=temporary_file();
    SqliteReader reader(database_.path());
    execute(reader.get(),"BEGIN");
    std::unique_ptr<SqliteReader> lorawan_reader;
    if (uses_database(selected,DatabaseOwner::LoraWan)) {
        lorawan_reader=std::make_unique<SqliteReader>(lorawan_.path());
        execute(lorawan_reader->get(),"BEGIN");
    }
    std::unique_ptr<SqliteReader> zigbee_reader;
    if (uses_database(selected,DatabaseOwner::Zigbee)) {
        zigbee_reader=std::make_unique<SqliteReader>(zigbee_.path());
        execute(zigbee_reader->get(),"BEGIN");
    }
    auto connection=[&](SectionId index) -> sqlite3* {
        switch (definitions()[index].owner) {
            case DatabaseOwner::LoraWan: return lorawan_reader->get();
            case DatabaseOwner::Zigbee: return zigbee_reader->get();
            case DatabaseOwner::Shared: return reader.get();
        }
        throw std::logic_error("Base de sauvegarde inconnue.");
    };
    write_archive(file->path(),file->limit(),selected,connection);
    execute(reader.get(),"COMMIT");
    if (lorawan_reader) execute(lorawan_reader->get(),"COMMIT");
    if (zigbee_reader) execute(zigbee_reader->get(),"COMMIT");
    return file;
}

json BackupService::inspect(const std::string& path) const {
    try { return scan(path); }
    catch (const json::exception&) { throw std::invalid_argument("Structure JSON de sauvegarde invalide."); }
}

json BackupService::restore(const std::string& path,const std::vector<std::string>& names,const std::string& actor) {
    auto selected=selected_sections(names);
    auto manifest=inspect(path);
    for (auto index : selected)
        if (!manifest.at("sections").contains(definitions()[index].name))
            throw std::invalid_argument("Section absente de la sauvegarde.");
    bool has_lora=uses_database(selected,DatabaseOwner::LoraWan);
    bool has_zigbee=uses_database(selected,DatabaseOwner::Zigbee);
    std::scoped_lock lock(database_.mutex(),lorawan_.mutex(),zigbee_.mutex());
    auto* db=database_.handle();
    // Attach while the repository locks are held. One transaction rolls back
    // all selected sections on validation or constraint errors.
    struct Attachment {
        sqlite3* db;
        bool lora=false,zigbee=false;
        ~Attachment() {
            if (zigbee) sqlite3_exec(db,"DETACH DATABASE zigbee",nullptr,nullptr,nullptr);
            if (lora) sqlite3_exec(db,"DETACH DATABASE lorawan",nullptr,nullptr,nullptr);
        }
    } attachment{db};
    if (has_lora) {
        SqliteStatement attach(db,"ATTACH DATABASE ? AS lorawan");
        attach.bind(1,lorawan_.path()); attach.step(); attachment.lora=true;
    }
    if (has_zigbee) {
        SqliteStatement attach(db,"ATTACH DATABASE ? AS zigbee");
        attach.bind(1,zigbee_.path()); attach.step(); attachment.zigbee=true;
    }
    database_.exec("BEGIN IMMEDIATE");
    try {
        if (selected.count(LoraHistory)) database_.exec("DELETE FROM lorawan.measurements");
        if (selected.count(ZigbeeHistory)) database_.exec("DELETE FROM zigbee.measurements");
        std::vector<std::unique_ptr<SqliteStatement>> statements(definitions().size());
        scan(path,[&](SectionId index,const json& row) {
            if (!selected.count(index)) return;
            validate_row(db,index,row);
            if (!statements[index]) {
                auto sql=insert_sql(definitions()[index]);
                statements[index]=std::make_unique<SqliteStatement>(db,sql.c_str());
            }
            auto& statement=*statements[index];
            bind_row(statement,definitions()[index],row);
            statement.step(); statement.reset();
        });
        if (selected.count(Users)) {
            SqliteStatement admin(db,"SELECT 1 FROM users WHERE username=? AND role='admin' AND enabled=1");
            admin.bind(1,actor);
            if (!admin.step()) throw std::invalid_argument("Votre compte doit rester administrateur actif.");
        }
        database_.exec("COMMIT");
    } catch (const json::exception&) {
        database_.exec("ROLLBACK");
        throw std::invalid_argument("Structure JSON de sauvegarde invalide.");
    } catch (...) {
        database_.exec("ROLLBACK");
        throw;
    }
    return manifest;
}
