#include "backup/backup_format.hpp"
#include "database/sqlite_statement.hpp"
#include "measurements/measurement_query.hpp"
#include <openssl/evp.h>
#include <sqlite3.h>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>

namespace backup_detail {
constexpr std::size_t max_line = 131072;
constexpr int backup_version = 6;
// Order also defines the foreign-key dependency order during restoration.
const std::vector<Section>& definitions() {
    static const std::vector<Section> sections={
        {"lorawan_mqtt",DatabaseOwner::LoraWan,"lorawan.settings",{{"id",Kind::Integer},{"value",Kind::Text}},"id"},
        {"quantities",DatabaseOwner::Shared,"quantities",{{"code",Kind::Text},{"label",Kind::Text},{"unit",Kind::Text},
          {"icon",Kind::Text},{"display_min",Kind::NullableReal},{"display_max",Kind::NullableReal}},"code"},
        {"profiles",DatabaseOwner::Shared,"profiles",{{"id",Kind::Text},{"name",Kind::Text},{"mappings",Kind::Text},{"description",Kind::Text}},"id"},
        {"lorawan_devices",DatabaseOwner::LoraWan,"lorawan.devices",{{"deveui",Kind::Text},{"name",Kind::Text},{"profile",Kind::Text},{"enabled",Kind::Integer},{"color",Kind::Text}},"deveui"},
        {"users",DatabaseOwner::Shared,"users",{{"username",Kind::Text},{"role",Kind::Text},{"enabled",Kind::Integer},{"password_hash",Kind::Text}},"username"},
        {"lorawan_history",DatabaseOwner::LoraWan,"lorawan.measurements",{{"timestamp_utc",Kind::Text},{"deveui",Kind::Text},{"type",Kind::Text},{"value",Kind::Real}},nullptr},
        {"zigbee_mqtt",DatabaseOwner::Zigbee,"zigbee.settings",{{"id",Kind::Integer},{"value",Kind::Text}},"id"},
        {"zigbee_devices",DatabaseOwner::Zigbee,"zigbee.devices",{{"ieee",Kind::Text},{"name",Kind::Text},{"topic",Kind::Text},
          {"enabled",Kind::Integer},{"color",Kind::Text},{"mappings",Kind::Text}},"ieee"},
        {"zigbee_history",DatabaseOwner::Zigbee,"zigbee.measurements",{{"timestamp_utc",Kind::Text},{"ieee",Kind::Text},
          {"type",Kind::Text},{"value",Kind::Real}},nullptr}
    };
    if (sections.size()!=SectionCount) throw std::logic_error("Nombre de sections de sauvegarde invalide.");
    return sections;
}
bool uses_database(const std::set<SectionId>& selected,DatabaseOwner owner) {
    for (auto id : selected) if (definitions()[id].owner==owner) return true;
    return false;
}
// Archive sensor IDs are translated to native SQLite addresses at the boundary.
const char* sensor_column(SectionId section) {
    if (section==LoraDevices || section==LoraHistory) return "deveui";
    if (section==ZigbeeDevices || section==ZigbeeHistory) return "ieee";
    return nullptr;
}
json archive_row(SectionId section,json row) {
    if (const char* column=sensor_column(section)) {
        auto address=row.at(column).get<std::string>();
        row["sensorId"]=(section==LoraDevices || section==LoraHistory) ? lora_sensor_id(address) : zigbee_sensor_id(address);
        row.erase(column);
    }
    return row;
}
json storage_row(SectionId section,json row) {
    const char* column=sensor_column(section);
    if (!column) return row;
    if (!row.is_object() || row.contains(column) || !row.contains("sensorId"))
        throw std::invalid_argument("Identifiant de sonde de sauvegarde invalide.");
    auto id=row.at("sensorId").get<std::string>();
    auto address=sensor_address(id,(section==LoraDevices || section==LoraHistory) ? 'l' : 'z');
    if (normalize_sensor_id(id)!=id) throw std::invalid_argument("Identifiant de sonde non canonique.");
    row.erase("sensorId"); row[column]=address;
    return row;
}
SectionId section_index(const std::string& name) {
    const auto& defs=definitions();
    for (std::size_t i=0;i<defs.size();++i) if (name==defs[i].name) return static_cast<SectionId>(i);
    throw std::invalid_argument("Section de sauvegarde inconnue.");
}
std::set<SectionId> selected_sections(const std::vector<std::string>& names) {
    std::set<SectionId> result;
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
std::string table_for(const Section& section) {
    std::string table=section.table;
    auto dot=table.find('.');
    return dot==std::string::npos ? table : table.substr(dot+1);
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

json scan(const std::string& path,const RowVisitor& visit) {
    if (std::filesystem::file_size(path)>max_archive_bytes) throw std::invalid_argument("Sauvegarde trop volumineuse.");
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
void write_archive(const std::string& path,std::size_t limit,const std::set<SectionId>& selected,
                   const std::function<sqlite3*(SectionId)>& connection) {
    json sections=json::object();
    const auto& defs=definitions();
    for (auto index : selected) {
        auto sql="SELECT COUNT(*) FROM "+table_for(defs[index]);
        SqliteStatement count(connection(index),sql.c_str()); count.step();
        sections[defs[index].name]=count.int64(0);
    }
    json manifest={{"format","heat-control-backup"},{"version",backup_version},{"created_utc",utc_now()},{"sections",sections}};
    std::ofstream output(path,std::ios::binary|std::ios::trunc);
    if (!output) throw std::runtime_error("Écriture de la sauvegarde impossible.");
    std::size_t written=0;
    auto write_line=[&](const std::string& line) {
        if (line.size()>max_line || line.size()+1>limit-written)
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
}
}
