#include "backup/backup_service.hpp"
#include "database/database.hpp"
#include "database/sqlite_reader.hpp"
#include "database/sqlite_statement.hpp"
#include "icons.hpp"
#include "measurements/measurement_query.hpp"
#include "mqtt.hpp"
#include "zigbee/zigbee_repository.hpp"
#include <openssl/evp.h>
#include <sqlite3.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <regex>
#include <set>
#include <stdexcept>
#include <unistd.h>

namespace {
constexpr std::size_t max_file = 512ULL*1024*1024;
constexpr std::size_t max_line = 131072;
constexpr std::uintmax_t reserve_space = 32ULL*1024*1024;
constexpr int backup_version = 6;
enum class Kind { Text, Integer, Real, NullableReal };
struct Field { const char* name; Kind kind; };
struct Section {
    const char* name;
    const char* table;
    std::vector<Field> fields;
    const char* key;
};
// Order also defines the foreign-key dependency order during restoration.
const std::vector<Section>& definitions() {
    static const std::vector<Section> sections={
        {"lorawan_mqtt","lorawan.settings",{{"id",Kind::Integer},{"value",Kind::Text}},"id"},
        {"quantities","quantities",{{"code",Kind::Text},{"label",Kind::Text},{"unit",Kind::Text},
          {"icon",Kind::Text},{"display_min",Kind::NullableReal},{"display_max",Kind::NullableReal}},"code"},
        {"profiles","profiles",{{"id",Kind::Text},{"name",Kind::Text},{"mappings",Kind::Text},{"description",Kind::Text}},"id"},
        {"lorawan_devices","lorawan.devices",{{"deveui",Kind::Text},{"name",Kind::Text},{"profile",Kind::Text},{"enabled",Kind::Integer},{"color",Kind::Text}},"deveui"},
        {"users","users",{{"username",Kind::Text},{"role",Kind::Text},{"enabled",Kind::Integer},{"password_hash",Kind::Text}},"username"},
        {"lorawan_history","lorawan.measurements",{{"timestamp_utc",Kind::Text},{"deveui",Kind::Text},{"type",Kind::Text},{"value",Kind::Real}},nullptr},
        {"zigbee_mqtt","zigbee.settings",{{"id",Kind::Integer},{"value",Kind::Text}},"id"},
        {"zigbee_devices","zigbee.devices",{{"ieee",Kind::Text},{"name",Kind::Text},{"topic",Kind::Text},
          {"enabled",Kind::Integer},{"color",Kind::Text},{"mappings",Kind::Text}},"ieee"},
        {"zigbee_history","zigbee.measurements",{{"timestamp_utc",Kind::Text},{"ieee",Kind::Text},
          {"type",Kind::Text},{"value",Kind::Real}},nullptr}
    };
    return sections;
}
// Archive sensor IDs are translated to native SQLite addresses at the boundary.
const char* sensor_column(std::size_t section) {
    if (section==3 || section==5) return "deveui";
    if (section==7 || section==8) return "ieee";
    return nullptr;
}
json archive_row(std::size_t section,json row) {
    if (const char* column=sensor_column(section)) {
        auto address=row.at(column).get<std::string>();
        row["sensorId"]=(section==3 || section==5) ? lora_sensor_id(address) : zigbee_sensor_id(address);
        row.erase(column);
    }
    return row;
}
json storage_row(std::size_t section,json row) {
    const char* column=sensor_column(section);
    if (!column) return row;
    if (!row.is_object() || row.contains(column) || !row.contains("sensorId"))
        throw std::invalid_argument("Identifiant de sonde de sauvegarde invalide.");
    auto id=row.at("sensorId").get<std::string>();
    auto address=sensor_address(id,(section==3 || section==5) ? 'l' : 'z');
    if (normalize_sensor_id(id)!=id) throw std::invalid_argument("Identifiant de sonde non canonique.");
    row.erase("sensorId"); row[column]=address;
    return row;
}
std::size_t section_index(const std::string& name) {
    const auto& defs=definitions();
    for (std::size_t i=0;i<defs.size();++i) if (name==defs[i].name) return i;
    throw std::invalid_argument("Section de sauvegarde inconnue.");
}
std::set<std::size_t> selected_sections(const std::vector<std::string>& names) {
    std::set<std::size_t> result;
    for (const auto& name : names)
        if (!result.insert(section_index(name)).second) throw std::invalid_argument("Section dupliquée.");
    if (result.empty()) throw std::invalid_argument("Sélectionnez au moins une section.");
    return result;
}
std::string columns(const Section& section) {
    std::string result;
    for (const auto& field : section.fields) {
        if (!result.empty()) result+=",";
        result+=field.name;
    }
    return result;
}
std::string insert_sql(const Section& section) {
    std::string sql="INSERT INTO "+std::string(section.table)+"("+columns(section)+") VALUES(";
    for (std::size_t i=0;i<section.fields.size();++i) sql+=i ? ",?" : "?";
    sql+=")";
    if (section.key) {
        sql+=" ON CONFLICT("+std::string(section.key)+") DO UPDATE SET ";
        for (std::size_t i=1;i<section.fields.size();++i) {
            if (i>1) sql+=",";
            std::string field=section.fields[i].name;
            sql+=field+"=excluded."+field;
        }
    }
    return sql;
}
void execute(sqlite3* db,const char* sql) {
    if (sqlite3_exec(db,sql,nullptr,nullptr,nullptr)!=SQLITE_OK) throw std::runtime_error(sqlite3_errmsg(db));
}
class Digest {
    std::unique_ptr<EVP_MD_CTX,decltype(&EVP_MD_CTX_free)> ctx_{EVP_MD_CTX_new(),EVP_MD_CTX_free};
public:
    Digest() {
        if (!ctx_ || EVP_DigestInit_ex(ctx_.get(),EVP_sha256(),nullptr)!=1)
            throw std::runtime_error("Initialisation SHA-256 impossible.");
    }
    void line(const std::string& value) {
        if (EVP_DigestUpdate(ctx_.get(),value.data(),value.size())!=1 ||
            EVP_DigestUpdate(ctx_.get(),"\n",1)!=1) throw std::runtime_error("Calcul SHA-256 impossible.");
    }
    std::string finish() {
        unsigned char bytes[EVP_MAX_MD_SIZE]; unsigned int size=0;
        if (EVP_DigestFinal_ex(ctx_.get(),bytes,&size)!=1) throw std::runtime_error("Calcul SHA-256 impossible.");
        constexpr char hex[]="0123456789abcdef";
        std::string result;
        for (unsigned int i=0;i<size;++i) { result+=hex[bytes[i]>>4]; result+=hex[bytes[i]&15]; }
        return result;
    }
};
bool read_line(std::istream& input,std::string& line) {
    static thread_local std::vector<char> buffer(max_line+2);
    input.getline(buffer.data(),static_cast<std::streamsize>(buffer.size()));
    if (input.eof() && input.gcount()==0) return false;
    if (!input || input.eof()) throw std::invalid_argument("Ligne trop longue ou sauvegarde incomplète.");
    line=buffer.data();
    if (line.size()+1!=static_cast<std::size_t>(input.gcount())) throw std::invalid_argument("Ligne invalide.");
    return true;
}
void check_shape(const Section& section,const json& row) {
    if (!row.is_object() || row.size()!=section.fields.size()) throw std::invalid_argument("Ligne de sauvegarde invalide.");
    for (const auto& field : section.fields) {
        const auto& v=row.at(field.name);
        bool valid=false;
        switch (field.kind) {
            case Kind::Text: valid=v.is_string() && v.get_ref<const std::string&>().size()<=65536 &&
                v.get_ref<const std::string&>().find('\0')==std::string::npos; break;
            case Kind::Integer: valid=v.is_number_integer() && (v==0 || v==1); break;
            case Kind::Real: valid=v.is_number() && std::isfinite(v.get<double>()); break;
            case Kind::NullableReal: valid=v.is_null() || (v.is_number() && std::isfinite(v.get<double>())); break;
        }
        if (!valid) throw std::invalid_argument("Champ de sauvegarde invalide.");
    }
}
using RowVisitor=std::function<void(std::size_t,const json&)>;
json scan(const std::string& path,const RowVisitor& visit={}) {
    if (std::filesystem::file_size(path)>max_file) throw std::invalid_argument("Sauvegarde trop volumineuse.");
    std::ifstream input(path,std::ios::binary);
    if (!input) throw std::runtime_error("Ouverture de la sauvegarde impossible.");
    std::string line;
    if (!read_line(input,line)) throw std::invalid_argument("Sauvegarde vide.");
    json manifest=json::parse(line);
    if (!manifest.is_object() || manifest.size()!=4 || manifest.at("format")!="heat-control-backup" ||
        manifest.at("version")!=backup_version ||
        !manifest.at("sections").is_object() || manifest.at("sections").empty())
        throw std::invalid_argument("Format ou version de sauvegarde incompatible.");
    auto date=manifest.at("created_utc").get<std::string>();
    if (format_utc_timestamp(parse_utc_timestamp(date))!=date) throw std::invalid_argument("Date de sauvegarde invalide.");
    std::vector<std::uint64_t> counts(definitions().size());
    const auto& sections=manifest.at("sections");
    for (auto it=sections.begin();it!=sections.end();++it) {
        (void)section_index(it.key());
        if (!it.value().is_number_integer() || it.value()<0 || it.value()>20000000)
            throw std::invalid_argument("Nombre de lignes invalide.");
    }
    Digest digest; digest.line(line);
    std::size_t previous=0;
    while (read_line(input,line)) {
        auto item=json::parse(line);
        if (item.is_object() && item.size()==1 && item.contains("sha256")) {
            if (item.at("sha256")!=digest.finish() || input.peek()!=std::char_traits<char>::eof())
                throw std::invalid_argument("Somme de contrôle incorrecte ou données supplémentaires.");
            for (std::size_t i=0;i<counts.size();++i) {
                const char* name=definitions()[i].name;
                if (sections.contains(name) && sections.at(name)!=counts[i])
                    throw std::invalid_argument("Nombre de lignes différent du manifeste.");
            }
            return manifest;
        }
        if (!item.is_object() || item.size()!=2) throw std::invalid_argument("Enregistrement invalide.");
        auto index=section_index(item.at("section").get<std::string>());
        if (index<previous || !sections.contains(definitions()[index].name))
            throw std::invalid_argument("Ordre ou section de sauvegarde invalide.");
        previous=index;
        const auto row=storage_row(index,item.at("data"));
        check_shape(definitions()[index],row);
        if (++counts[index]>20000000) throw std::invalid_argument("Trop de lignes.");
        digest.line(line);
        if (visit) visit(index,row);
    }
    throw std::invalid_argument("Somme de contrôle absente.");
}

bool hexadecimal(const std::string& s) {
    return std::all_of(s.begin(),s.end(),[](char c) { return (c>='0' && c<='9') || (c>='a' && c<='f'); });
}
void validate_row(sqlite3* db,std::size_t section,const json& row) {
    auto text=[&](const char* key) { return row.at(key).get<std::string>(); };
    auto flag=[&](const char* key) { return row.at(key).get<int>()!=0; };
    switch (section) {
        case 0:
            if (row.at("id")!=1) throw std::invalid_argument("Paramètres MQTT invalides.");
            (void)validate_mqtt_settings(json::parse(text("value")));
            break;
        case 1: {
            auto label=text("label"), unit=text("unit");
            if (!valid_code(text("code")) || label.empty() || label.size()>120 || unit.size()>32 || !valid_icon(text("icon")))
                throw std::invalid_argument("Grandeur invalide.");
            if (!row.at("display_min").is_null() && !row.at("display_max").is_null() &&
                row.at("display_min").get<double>()>=row.at("display_max").get<double>())
                throw std::invalid_argument("Bornes de grandeur invalides.");
            break;
        }
        case 2: {
            auto name=text("name"), description=text("description");
            auto mappings=json::parse(text("mappings"));
            if (!valid_profile(text("id")) || name.empty() || name.size()>120 || description.size()>4000 ||
                !mappings.is_array() || mappings.size()>100) throw std::invalid_argument("Profil invalide.");
            std::set<std::string> codes,paths;
            for (const auto& mapping : mappings) {
                auto code=mapping.at("code").get<std::string>(), path=mapping.at("path").get<std::string>();
                if (!valid_code(code) || path.empty() || path.size()>256 || path[0]!='/' ||
                    !codes.insert(code).second || !paths.insert(path).second)
                    throw std::invalid_argument("Correspondance de profil invalide.");
                json::json_pointer pointer(path); (void)pointer;
                SqliteStatement exists(db,"SELECT 1 FROM quantities WHERE code=?");
                exists.bind(1,code);
                if (!exists.step()) throw std::invalid_argument("Grandeur absente pour le profil : "+code);
            }
            break;
        }
        case 3: {
            auto eui=text("deveui"), name=text("name"), color=text("color");
            static const std::regex color_pattern("^#[0-9a-fA-F]{6}$");
            if (normalize_eui(eui)!=eui || name.empty() || name.size()>120 || !valid_profile(text("profile")) ||
                !std::regex_match(color,color_pattern)) throw std::invalid_argument("Sonde invalide.");
            SqliteStatement exists(db,"SELECT 1 FROM profiles WHERE id=?");
            exists.bind(1,text("profile"));
            if (!exists.step()) throw std::runtime_error("Profil LoRaWAN absent.");
            break;
        }
        case 4: {
            static const std::regex username_pattern("^[a-z0-9][a-z0-9._-]{2,47}$");
            auto role=text("role"), hash=text("password_hash");
            if (!std::regex_match(text("username"),username_pattern) || (role!="admin" && role!="user") ||
                hash.size()!=100 || hash.substr(0,3)!="v1$" || hash[35]!='$' ||
                !hexadecimal(hash.substr(3,32)) || !hexadecimal(hash.substr(36)))
                throw std::invalid_argument("Compte utilisateur invalide.");
            (void)flag("enabled");
            break;
        }
        case 5: {
            auto timestamp=text("timestamp_utc"), eui=text("deveui");
            if (format_utc_timestamp(parse_utc_timestamp(timestamp))!=timestamp ||
                normalize_eui(eui)!=eui || !valid_code(text("type")))
                throw std::invalid_argument("Mesure historique invalide.");
            SqliteStatement exists(db,"SELECT 1 FROM quantities WHERE code=?");
            exists.bind(1,text("type"));
            if (!exists.step()) throw std::runtime_error("Grandeur LoRaWAN absente.");
            break;
        }
        case 6:
            if (row.at("id")!=1) throw std::invalid_argument("Paramètres Zigbee invalides.");
            (void)validate_zigbee_settings(json::parse(text("value")));
            break;
        case 7: {
            auto sensor=ZigbeeSensor::from_storage({{"ieee",text("ieee")},{"name",text("name")},{"topic",text("topic")},
                {"color",text("color")},{"enabled",flag("enabled")}},json::parse(text("mappings")));
            if (sensor.ieee()!=text("ieee")) throw std::invalid_argument("Adresse Zigbee invalide.");
            SqliteStatement exists(db,"SELECT 1 FROM profiles WHERE id=?");
            exists.bind(1,sensor.profile());
            if (!exists.step()) throw std::invalid_argument("Profil Zigbee absent : "+sensor.profile());
            break;
        }
        case 8: {
            auto timestamp=text("timestamp_utc"), ieee=text("ieee"), code=text("type");
            if (format_utc_timestamp(parse_utc_timestamp(timestamp))!=timestamp ||
                normalize_zigbee_ieee(ieee)!=ieee || !valid_code(code))
                throw std::invalid_argument("Mesure Zigbee invalide.");
            SqliteStatement exists(db,"SELECT 1 FROM quantities WHERE code=?");
            exists.bind(1,code);
            if (!exists.step()) throw std::invalid_argument("Grandeur Zigbee absente.");
            break;
        }
    }
}
void bind_row(SqliteStatement& statement,const Section& section,const json& row) {
    int index=1;
    for (const auto& field : section.fields) {
        const auto& value=row.at(field.name);
        if (value.is_null()) statement.bind_null(index);
        else if (field.kind==Kind::Text) statement.bind(index,value.get<std::string>());
        else if (field.kind==Kind::Integer) statement.bind(index,value.get<int>());
        else statement.bind(index,value.get<double>());
        ++index;
    }
}
}

BackupFile::BackupFile(const std::string& directory) {
    auto space=std::filesystem::space(directory).available;
    if (space<=reserve_space) throw std::runtime_error("Espace disque insuffisant pour la sauvegarde.");
    limit_=static_cast<std::size_t>(std::min<std::uintmax_t>(max_file,space-reserve_space));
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
    if (selected.count(0) || selected.count(3) || selected.count(5)) {
        lorawan_reader=std::make_unique<SqliteReader>(lorawan_.path());
        execute(lorawan_reader->get(),"BEGIN");
    }
    std::unique_ptr<SqliteReader> zigbee_reader;
    if (*selected.rbegin()>=6) {
        zigbee_reader=std::make_unique<SqliteReader>(zigbee_.path());
        execute(zigbee_reader->get(),"BEGIN");
    }
    auto connection=[&](std::size_t index) {
        if (index>=6) return zigbee_reader->get();
        if (index==0 || index==3 || index==5) return lorawan_reader->get();
        return reader.get();
    };
    auto table_for=[](const Section& section) {
        std::string table=section.table;
        auto dot=table.find('.');
        return dot==std::string::npos ? table : table.substr(dot+1);
    };
    json sections=json::object();
    const auto& defs=definitions();
    for (auto index : selected) {
        auto sql="SELECT COUNT(*) FROM "+table_for(defs[index]);
        SqliteStatement count(connection(index),sql.c_str()); count.step();
        sections[defs[index].name]=count.int64(0);
    }
    json manifest={{"format","heat-control-backup"},{"version",backup_version},{"created_utc",utc_now()},{"sections",sections}};
    std::ofstream output(file->path(),std::ios::binary|std::ios::trunc);
    if (!output) throw std::runtime_error("Écriture de la sauvegarde impossible.");
    std::size_t written=0;
    auto write_line=[&](const std::string& line) {
        if (line.size()>max_line || line.size()+1>file->limit()-written)
            throw std::invalid_argument("Sauvegarde trop volumineuse pour l’espace disponible.");
        output.write(line.data(),static_cast<std::streamsize>(line.size())); output.put('\n');
        if (!output) throw std::runtime_error("Écriture de la sauvegarde impossible.");
        written+=line.size()+1;
    };
    Digest digest;
    auto line=manifest.dump(); write_line(line); digest.line(line);
    for (auto index : selected) {
        const auto& section=defs[index];
        auto sql="SELECT "+columns(section)+" FROM "+table_for(section)+" ORDER BY "+(section.key ? section.key : "id");
        SqliteStatement query(connection(index),sql.c_str());
        while (query.step()) {
            json row=json::object();
            for (std::size_t i=0;i<section.fields.size();++i) {
                const auto& field=section.fields[i];
                int col=static_cast<int>(i);
                if (query.is_null(col)) row[field.name]=nullptr;
                else if (field.kind==Kind::Text) row[field.name]=query.str(col);
                else if (field.kind==Kind::Integer) row[field.name]=query.int64(col);
                else row[field.name]=query.num(col);
            }
            check_shape(section,row);
            line=json{{"section",section.name},{"data",archive_row(index,std::move(row))}}.dump();
            write_line(line); digest.line(line);
        }
    }
    write_line(json{{"sha256",digest.finish()}}.dump());
    output.close();
    if (!output) throw std::runtime_error("Finalisation de la sauvegarde impossible.");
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
    bool has_lora=selected.count(0) || selected.count(3) || selected.count(5);
    bool has_zigbee=*selected.rbegin()>=6;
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
        if (selected.count(5)) database_.exec("DELETE FROM lorawan.measurements");
        if (selected.count(8)) database_.exec("DELETE FROM zigbee.measurements");
        std::vector<std::unique_ptr<SqliteStatement>> statements(definitions().size());
        scan(path,[&](std::size_t index,const json& row) {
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
        if (selected.count(4)) {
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
