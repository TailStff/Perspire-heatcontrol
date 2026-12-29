#include "self_test.hpp"
#include "store.hpp"
#include "measurements/measurement_rows.hpp"
#include "ingestion.hpp"
#include "measurements/measurement_query_service.hpp"
#include "measurements/sensor_measurements.hpp"
#include "measurements/history_statistics.hpp"
#include "backup/backup_service.hpp"
#include <sqlite3.h>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <unistd.h>

namespace {
// Remove all files created by Store for a temporary SQLite path.
void remove_test_databases(const std::string& path) {
    for (const char* database : {"",".lorawan",".zigbee"})
        for (const char* journal : {"","-wal","-shm","-journal"})
            std::remove((path+database+journal).c_str());
}
// Build complete current-format configuration records for repository tests.
json test_device(json data) {
    if (!data.contains("color")) data["color"]="#176b87";
    if (!data.contains("enabled")) data["enabled"]=true;
    return data;
}
json test_quantity(json data) {
    if (!data.contains("icon")) data["icon"]="other";
    if (!data.contains("display_min")) data["display_min"]=nullptr;
    if (!data.contains("display_max")) data["display_max"]=nullptr;
    return data;
}
void test_zigbee() {
    char directory[]="/tmp/heat-control-zigbee-test-XXXXXX";
    if (!mkdtemp(directory)) throw std::runtime_error("Répertoire de test indisponible.");
    struct Cleanup {
        std::string path;
        ~Cleanup() { std::error_code error; std::filesystem::remove_all(path,error); }
    } cleanup{directory};
    auto source_path=cleanup.path+"/source.sqlite", target_path=cleanup.path+"/target.sqlite";
    const std::string lora="00124b0000000001", ieee="0x00124b0000000001";
    const std::string lora_id="l:"+lora, zigbee="z:"+ieee.substr(2);
    if (normalize_sensor_id(lora_id)!=lora_id || normalize_sensor_id(zigbee)!=zigbee ||
        sensor_address(lora_id,'l')!=lora || sensor_address(zigbee,'z')!=ieee)
        throw std::runtime_error("Normalisation des identifiants incorrecte.");
    for (const auto& invalid : {lora,"zigbee:"+ieee,"z:"+ieee}) {
        bool rejected=false;
        try { (void)normalize_sensor_id(invalid); } catch (const std::invalid_argument&) { rejected=true; }
        if (!rejected) throw std::runtime_error("Identifiant non canonique accepté.");
    }
    bool wrong_source=false;
    try { (void)sensor_address(zigbee,'l'); } catch (const std::invalid_argument&) { wrong_source=true; }
    if (!wrong_source) throw std::runtime_error("Protocole d’identifiant incorrect accepté.");
    auto config=sensor_configuration({{"sensorId",lora_id},{"name","LoRa"}},'l');
    if (config.at("deveui")!=lora || config.contains("sensorId"))
        throw std::runtime_error("Conversion de configuration incorrecte.");
    bool native_rejected=false;
    try { (void)sensor_configuration({{"deveui",lora}},'l'); }
    catch (const std::invalid_argument&) { native_rejected=true; }
    if (!native_rejected) throw std::runtime_error("Adresse native acceptée par l’API.");
    {
        Store source(source_path), target(target_path);
        source.lorawan().save_device(test_device({{"deveui",lora},{"name","LoRa"},{"profile","LHT52"}}));
        source.lorawan_measurements().record_measurements(lora,"2026-01-01T10:00:00.000Z",
            [](const json&){return MeasurementValues{{"TMP",20}};});
        auto device=json{{"ieee",ieee},{"name","Zigbee"},{"topic","salon/sonde"},{"color","#123abc"},{"profile","LHT52"},
            {"enabled",true},{"mappings",json::array({{{"path","/temperature"},{"code","TMP"}}})}};
        bool inline_rejected=false;
        try { source.zigbee().save_device(device); }
        catch (const std::invalid_argument&) { inline_rejected=true; }
        if (!inline_rejected) throw std::runtime_error("Correspondances directes Zigbee acceptées.");
        // Both protocols reference the same profile registry.
        source.catalog().save_profile({{"id","SHARED"},{"name","Profil partagé"},{"description",""},
            {"mappings",device.at("mappings")}});
        device.erase("mappings"); device["profile"]="SHARED";
        source.zigbee().save_device(device);
        const auto lora_json=source.lorawan().devices().at(0), zigbee_json=source.zigbee().devices().at(0);
        if (lora_json.at("sensorId")!=lora_id || lora_json.contains("deveui") ||
            zigbee_json.at("sensorId")!=zigbee || zigbee_json.contains("ieee"))
            throw std::runtime_error("Identifiants publics des sondes incorrects.");
        auto sensors=source.sensors();
        if (sensors.size()!=2 || !dynamic_cast<LoraWanSensor*>(sensors[0].get()) ||
            !dynamic_cast<ZigbeeSensor*>(sensors[1].get()) ||
            sensors[0]->summary().at("sensorId")!=lora_id || sensors[1]->summary().at("sensorId")!=zigbee ||
            sensors[1]->to_json().at("topic")!="salon/sonde")
            throw std::runtime_error("Hiérarchie de sondes incorrecte.");
        auto found=source.zigbee().device_for_topic("salon/sonde");
        if (!found || found->ieee()!=ieee || found->profile()!="SHARED" ||
            source.catalog().profile_mappings(found->profile()).at(0).at("path")!="/temperature")
            throw std::runtime_error("Correspondance Zigbee incorrecte.");
        source.zigbee().record(ieee,"2026-01-01T10:01:00.000Z",{{"TMP",22}});
        auto stats=HistoryStatistics(source).collect();
        if (stats.at("total")!=2 || stats.at("lorawan").at("count")!=1 ||
            stats.at("zigbee").at("count")!=1 ||
            stats.at("lorawan").at("sensors").at(0).at("sensorId")!=lora_id ||
            stats.at("zigbee").at("sensors").at(0).at("sensorId")!=zigbee ||
            stats.at("zigbee").at("sensors").at(0).at("last")!="2026-01-01T10:01:00.000Z")
            throw std::runtime_error("Statistiques d’historisation incorrectes.");
        auto recent=SensorMeasurements(source).recent(10,{"TMP"},{lora_id,zigbee});
        if (recent.size()!=2 || recent.at(0).at("sensorId")!=zigbee || recent.at(1).at("sensorId")!=lora_id)
            throw std::runtime_error("Mesures mixtes incorrectes.");
        MeasurementQueryService query(source_path);
        MeasurementQuery window{"TMP",{lora_id,zigbee},parse_utc_timestamp("2026-01-01T09:59:00Z"),
            parse_utc_timestamp("2026-01-01T10:02:00Z"),60,Aggregation::Average};
        auto series=query.execute(window);
        if (series.size()!=2 || series[0].sensor_id!=lora_id || series[1].sensor_id!=zigbee ||
            series[1].points.at(0).value!=22)
            throw std::runtime_error("Courbes mixtes incorrectes.");
        std::string csv;
        SensorMeasurements(source).export_csv({"TMP"},{lora_id,zigbee},[&](const std::string& part){csv+=part;});
        if (csv.find("\"z:"+ieee.substr(2)+"\"")==std::string::npos ||
            csv.find("\"l:"+lora+"\"")==std::string::npos || csv.find("zigbee:")!=std::string::npos ||
            csv.find("timestamp_utc",csv.find("timestamp_utc")+1)!=std::string::npos)
            throw std::runtime_error("Export mixte incorrect.");
        bool rejected=false;
        try { source.zigbee().delete_device(ieee,false); }
        catch (const std::invalid_argument&) { rejected=true; }
        if (!rejected) throw std::runtime_error("Suppression Zigbee sans confirmation.");
        BackupService exporter(source.database(),source.lorawan_database(),source.zigbee_database(),cleanup.path);
        BackupService importer(target.database(),target.lorawan_database(),target.zigbee_database(),cleanup.path);
        auto file=exporter.create({"quantities","profiles","lorawan_devices","lorawan_history","zigbee_mqtt","zigbee_devices","zigbee_history"});
        {
            std::ifstream archive(file->path());
            std::string line;
            bool saw_lora=false,saw_zigbee=false;
            while (std::getline(archive,line)) {
                auto item=json::parse(line);
                if (!item.contains("section")) continue;
                auto section=item.at("section").get<std::string>();
                if (section!="lorawan_devices" && section!="lorawan_history" && section!="zigbee_devices" && section!="zigbee_history") continue;
                const auto& row=item.at("data");
                auto id=row.at("sensorId").get<std::string>();
                if (row.contains("deveui") || row.contains("ieee")) throw std::runtime_error("Adresse native dans la sauvegarde.");
                saw_lora |= id==lora_id; saw_zigbee |= id==zigbee;
            }
            if (!saw_lora || !saw_zigbee) throw std::runtime_error("Identifiants de sauvegarde incorrects.");
        }
        if (importer.inspect(file->path()).at("sections").at("zigbee_history")!=1)
            throw std::runtime_error("Manifeste Zigbee incorrect.");
        rejected=false;
        try { importer.restore(file->path(),{"zigbee_devices"},"admin"); }
        catch (const std::invalid_argument&) { rejected=true; }
        if (!rejected || !target.zigbee().devices().empty())
            throw std::runtime_error("Profil Zigbee manquant non détecté.");
        rejected=false;
        try { importer.restore(file->path(),{"zigbee_history"},"admin"); }
        catch (const std::runtime_error&) { rejected=true; }
        if (!rejected || !target.zigbee().devices().empty())
            throw std::runtime_error("Dépendance de l’historique Zigbee non vérifiée.");
        importer.restore(file->path(),{"quantities","profiles","lorawan_devices","lorawan_history","zigbee_mqtt","zigbee_devices","zigbee_history"},"admin");
        if (SensorMeasurements(target).recent(10,{"TMP"},{lora_id,zigbee}).size()!=2)
            throw std::runtime_error("Restauration mixte incorrecte.");
        importer.restore(file->path(),{"zigbee_history"},"admin");
        if (SensorMeasurements(target).recent(10,{"TMP"},{lora_id,zigbee}).size()!=2 ||
            HistoryStatistics(target).collect().at("total")!=2)
            throw std::runtime_error("Restauration Zigbee non idempotente.");
    }
    Store reopened(target_path);
    if (reopened.zigbee().devices().size()!=1 || SensorMeasurements(reopened).recent(10,{"TMP"},{lora_id,zigbee}).size()!=2)
        throw std::runtime_error("Données Zigbee non persistées.");
}
void test_backups() {
    char directory[]="/tmp/heat-control-backup-test-XXXXXX";
    if (!mkdtemp(directory)) throw std::runtime_error("Création du répertoire de test impossible.");
    struct Cleanup {
        std::string path;
        ~Cleanup() { std::error_code error; std::filesystem::remove_all(path,error); }
    } cleanup{directory};
    auto source_path=cleanup.path+"/source.sqlite", target_path=cleanup.path+"/target.sqlite";
    const std::string hash="v1$"+std::string(32,'0')+"$"+std::string(64,'0');
    const std::string eui="a840411e1e5b6cb1";
    {
        Store source(source_path), target(target_path);
        source.accounts().bootstrap_admin(hash);
        target.accounts().bootstrap_admin(hash);
        source.catalog().save_quantity(test_quantity({{"code","XYZ"},{"label","Essai"},{"unit","V"}}),true);
        source.catalog().save_profile({{"id","CUSTOM"},{"name","Profil"},{"description","Test"},
            {"mappings",json::array({{{"path","/value"},{"code","XYZ"}}})}});
        source.lorawan().save_device(test_device({{"deveui",eui},{"name","Sonde"},{"profile","CUSTOM"}}));
        source.lorawan_measurements().record_measurements(eui,"2026-01-01T10:00:00.000Z",
            [](const json&){return MeasurementValues{{"XYZ",12.5}};});
        BackupService export_service(source.database(),source.lorawan_database(),source.zigbee_database(),cleanup.path);
        BackupService import_service(target.database(),target.lorawan_database(),target.zigbee_database(),cleanup.path);
        auto file=export_service.create({"lorawan_mqtt","quantities","profiles","lorawan_devices","users","lorawan_history"});
        auto manifest=import_service.inspect(file->path());
        if (manifest.at("version")!=6 || manifest.at("sections").at("lorawan_history")!=1 || manifest.at("sections").at("lorawan_devices")!=1)
            throw std::runtime_error("Manifeste incorrect.");
        // Reject other versions at the manifest, before reading or applying any rows.
        for (int version : {1,2,3,4,5,7}) {
            auto incompatible=import_service.temporary_file();
            { std::ofstream out(incompatible->path());
              out << json{{"format","heat-control-backup"},{"version",version},
                  {"created_utc",manifest.at("created_utc")},{"sections",manifest.at("sections")}}.dump() << '\n'; }
            bool incompatible_rejected=false;
            try { import_service.restore(incompatible->path(),{"lorawan_history"},"admin"); }
            catch (const std::invalid_argument& e) {
                incompatible_rejected=std::string(e.what())=="Format ou version de sauvegarde incompatible.";
            }
            if (!incompatible_rejected) throw std::runtime_error("Version incompatible non rejetée.");
        }
        bool rejected=false;
        try { import_service.restore(file->path(),{"lorawan_devices"},"admin"); }
        catch (const std::runtime_error&) { rejected=true; }
        if (!rejected || !target.lorawan().devices().empty())
            throw std::runtime_error("Dépendance de profil non vérifiée.");
        import_service.restore(file->path(),{"lorawan_mqtt","quantities","profiles","lorawan_devices","users","lorawan_history"},"admin");
        import_service.restore(file->path(),{"lorawan_history"},"admin");
        if (measurement_rows::recent(target.lorawan_database(),measurement_rows::Source::LoraWan,100).size()!=1 || target.lorawan().device_measurement_count(eui)!=1)
            throw std::runtime_error("Restauration de l’historique incorrecte.");
        auto corrupt=import_service.temporary_file();
        std::filesystem::copy_file(file->path(),corrupt->path(),std::filesystem::copy_options::overwrite_existing);
        { std::ofstream out(corrupt->path(),std::ios::app); out << "corruption"; }
        rejected=false;
        try { import_service.restore(corrupt->path(),{"lorawan_history"},"admin"); }
        catch (const std::invalid_argument&) { rejected=true; }
        if (!rejected || measurement_rows::recent(target.lorawan_database(),measurement_rows::Source::LoraWan,100).size()!=1)
            throw std::runtime_error("Sauvegarde corrompue acceptée.");
    }
    Store reopened(target_path);
    if (reopened.lorawan().device_measurement_count(eui)!=1)
        throw std::runtime_error("Restauration non persistée.");
}
std::string icon_for(Store& store,const std::string& code) {
    for (const auto& q : store.catalog().quantities()) if (q.at("code")==code) return q.at("icon").get<std::string>();
    throw std::runtime_error("Grandeur absente");
}
void test_fixed_schema() {
    char name[]="/tmp/heat-control-schema-test-XXXXXX";
    int fd=mkstemp(name);
    if (fd<0) throw std::runtime_error("Création du fichier de test impossible");
    close(fd);
    struct Cleanup {
        std::string path;
        ~Cleanup() { remove_test_databases(path); }
    } cleanup{name};
    {
        Store db(name);
        bool battery=false;
        for (const auto& q : db.catalog().quantities()) {
            if (q.at("code")=="BAT")
                battery=q.at("label")=="Tension batterie" && q.at("unit")=="V" && q.at("icon")=="battery";
        }
        if (!battery) throw std::runtime_error("Grandeur batterie par défaut incorrecte");
        db.lorawan().save_device(test_device({{"deveui","a840411e1e5b6cb1"},{"name","Test"},{"profile","LHT52"},{"color","#123abc"}}));
        db.catalog().save_quantity(test_quantity({{"code","TMP"},{"label","Température"},{"unit","°C"},{"icon","other"},
                          {"display_min",-10.0},{"display_max",40.0}}));
        bool rejected=false;
        try { db.catalog().save_quantity(test_quantity({{"code","TMP"},{"label","Température"},{"unit","°C"},{"display_min",50.0},{"display_max",40.0}})); }
        catch (const std::invalid_argument&) { rejected=true; }
        if (!rejected) throw std::runtime_error("Bornes incohérentes acceptées");
        rejected=false;
        try { db.catalog().save_quantity(test_quantity({{"code","TMP"},{"label","Température"},{"unit","°C"},{"icon","inconnue"}})); }
        catch (const std::invalid_argument&) { rejected=true; }
        if (!rejected) throw std::runtime_error("Icône inconnue acceptée");
    }
    {
        Store db(name);
        if (db.lorawan().devices().at(0).at("color")!="#123abc" || icon_for(db,"TMP")!="other")
            throw std::runtime_error("Paramètres personnalisés perdus");
        bool bounds=false;
        for (const auto& q : db.catalog().quantities()) if (q.at("code")=="TMP")
            bounds=q.at("display_min")==-10.0 && q.at("display_max")==40.0;
        if (!bounds) throw std::runtime_error("Bornes d’affichage perdues");
        db.lorawan().delete_device("a840411e1e5b6cb1",false);
    }
    {
        Store db(name);
        if (!db.lorawan().devices().empty()) throw std::runtime_error("Suppression perdue au redémarrage");
    }
    // An incompatible database must be rejected without altering its contents.
    char old_name[]="/tmp/heat-control-old-schema-test-XXXXXX";
    fd=mkstemp(old_name);
    if (fd<0) throw std::runtime_error("Création de la base de test impossible");
    close(fd);
    Cleanup old_cleanup{old_name};
    sqlite3* raw=nullptr;
    if (sqlite3_open(old_name,&raw)!=SQLITE_OK) {
        if (raw) sqlite3_close(raw);
        throw std::runtime_error("Ouverture SQLite impossible");
    }
    int rc=sqlite3_exec(raw,"CREATE TABLE quantities(code TEXT PRIMARY KEY,label TEXT);"
                            "INSERT INTO quantities VALUES('BAT','Ancienne valeur');",nullptr,nullptr,nullptr);
    sqlite3_close(raw);
    if (rc!=SQLITE_OK) throw std::runtime_error("Création du schéma incompatible impossible");
    bool rejected=false;
    try { Store old(old_name); }
    catch (const std::runtime_error&) { rejected=true; }
    if (!rejected) throw std::runtime_error("Schéma incompatible accepté");
    if (sqlite3_open(old_name,&raw)!=SQLITE_OK) {
        if (raw) sqlite3_close(raw);
        throw std::runtime_error("Ouverture SQLite impossible");
    }
    sqlite3_stmt* statement=nullptr;
    rc=sqlite3_prepare_v2(raw,"SELECT label FROM quantities WHERE code='BAT'",-1,&statement,nullptr);
    bool unchanged=rc==SQLITE_OK && sqlite3_step(statement)==SQLITE_ROW &&
                   std::string(reinterpret_cast<const char*>(sqlite3_column_text(statement,0)))=="Ancienne valeur";
    sqlite3_finalize(statement);
    sqlite3_close(raw);
    if (!unchanged) throw std::runtime_error("Base incompatible modifiée");
}
void test_csv_export() {
    char name[]="/tmp/heat-control-export-test-XXXXXX";
    int fd=mkstemp(name);
    if (fd<0) throw std::runtime_error("Création du test CSV impossible");
    close(fd);
    struct Cleanup {
        std::string path;
        ~Cleanup() { remove_test_databases(path); }
    } cleanup{name};
    Store db(name);
    db.lorawan().save_device(test_device({{"deveui","a840411e1e5b6cb1"},{"name","=Sonde \"A\""},{"profile","LHT52"}}));
    ingest_frame(db,json::parse(R"({"deviceInfo":{"devEui":"a840411e1e5b6cb1"},"object":{"TempC_SHT":21.4,"Hum_SHT":43.7}})"));
    std::string csv;
    measurement_rows::export_csv(db.lorawan_database().path(),measurement_rows::Source::LoraWan,{"TMP"},{"a840411e1e5b6cb1"},[&](const std::string& part){csv+=part;});
    if (csv.rfind("\xEF\xBB\xBF" "timestamp_utc;sensorId;sonde;code;valeur\r\n",0)!=0 ||
        csv.find("\"l:a840411e1e5b6cb1\"")==std::string::npos ||
        csv.find("\"'=Sonde \"\"A\"\"\"")==std::string::npos ||
        csv.find("\"TMP\"")==std::string::npos || csv.find("\"HR\"")!=std::string::npos ||
        csv.find("21,4\r\n")==std::string::npos)
        throw std::runtime_error("Sélection ou échappement CSV incorrect");
    bool rejected=false;
    try { measurement_rows::export_csv(db.lorawan_database().path(),measurement_rows::Source::LoraWan,{},{"a840411e1e5b6cb1"},[](const std::string&){}); }
    catch (const std::invalid_argument&) { rejected=true; }
    if (!rejected) throw std::runtime_error("Export vide accepté");
}
void test_measurement_queries() {
    char name[]="/tmp/heat-control-query-test-XXXXXX";
    int fd=mkstemp(name);
    if (fd<0) throw std::runtime_error("Création du fichier de test impossible");
    close(fd);
    struct Cleanup {
        std::string path;
        ~Cleanup() { remove_test_databases(path); }
    } cleanup{name};
    Store db(name);
    db.lorawan().save_device(test_device({{"deveui","a840411e1e5b6cb1"},{"name","Salon"},{"profile","LHT52"}}));
    db.lorawan().save_device(test_device({{"deveui","a840411e1e5b6cb2"},{"name","Bureau"},{"profile","LHT52"}}));
    auto add=[&](const std::string& device,const std::string& time,double value) {
        db.lorawan_measurements().record_measurements(device,time,[&](const json&){return MeasurementValues{{"TMP",value}};});
    };
    add("a840411e1e5b6cb1","2026-01-01T10:00:00.249Z",100);
    add("a840411e1e5b6cb1","2026-01-01T10:00:00.250Z",20);
    add("a840411e1e5b6cb1","2026-01-01T10:00:59.999Z",24);
    add("a840411e1e5b6cb1","2026-01-01T10:01:00.250Z",10);
    add("a840411e1e5b6cb1","2026-01-01T10:03:00.250Z",100);
    add("a840411e1e5b6cb2","2026-01-01T10:00:30.000Z",5);
    MeasurementQueryService service(name);
    MeasurementQuery query{"TMP",{"l:a840411e1e5b6cb1"},
        parse_utc_timestamp("2026-01-01T10:00:00.250Z"),
        parse_utc_timestamp("2026-01-01T10:03:00.250Z"),60,Aggregation::Average};
    auto average=service.execute(query);
    if (average.size()!=1 || average[0].name!="Salon" || average[0].points.size()!=2 ||
        average[0].points[0].value!=22 || average[0].points[0].count!=2 ||
        average[0].points[1].timestamp!="2026-01-01T10:01:00.250Z")
        throw std::runtime_error("Agrégation moyenne ou frontières incorrectes");
    if (!average[0].previous || average[0].previous->timestamp!="2026-01-01T10:00:00.249Z" ||
        average[0].previous->value!=100)
        throw std::runtime_error("Mesure précédente incorrecte");
    if (average[0].points[0].first_sample!="2026-01-01T10:00:00.250Z")
        throw std::runtime_error("Premier échantillon de l’intervalle incorrect");
    if (average[0].points[0].last_sample!="2026-01-01T10:00:59.999Z" ||
        !average[0].next || average[0].next->timestamp!="2026-01-01T10:03:00.250Z" ||
        average[0].next->value!=100)
        throw std::runtime_error("Raccord à droite incorrect");
    auto shifted=query;
    shifted.from_ms+=250;
    auto shifted_series=service.execute(shifted);
    if (!shifted_series[0].previous || shifted_series[0].previous->value!=20 ||
        shifted_series[0].points[0].first_sample!="2026-01-01T10:00:59.999Z")
        throw std::runtime_error("Raccord au début de la période incorrect");
    shifted.from_ms=parse_utc_timestamp("2026-01-01T10:00:00.249Z");
    if (service.execute(shifted)[0].previous)
        throw std::runtime_error("Une mesure à la borne a été utilisée comme précédente");
    shifted.to_ms=parse_utc_timestamp("2026-01-01T11:00:00.000Z");
    if (service.execute(shifted)[0].next)
        throw std::runtime_error("Mesure suivante inexistante incorrecte");
    auto between=query;
    between.from_ms=parse_utc_timestamp("2026-01-01T10:00:10.000Z");
    between.to_ms=parse_utc_timestamp("2026-01-01T10:00:20.000Z");
    between.devices.clear();
    auto neighbors=service.execute(between);
    if (neighbors.size()!=2 || !neighbors[0].points.empty() || !neighbors[0].previous || !neighbors[0].next ||
        neighbors[0].previous->value!=20 || neighbors[0].next->value!=24 ||
        !neighbors[1].points.empty() || neighbors[1].previous || !neighbors[1].next)
        throw std::runtime_error("Mesures voisines d’une fenêtre vide incorrectes");
    between.to_ms=parse_utc_timestamp("2026-01-01T10:00:59.999Z");
    between.devices={"l:a840411e1e5b6cb1"};
    auto exclusive=service.execute(between);
    if (exclusive.size()!=1 || !exclusive[0].points.empty() || !exclusive[0].next ||
        exclusive[0].next->timestamp!="2026-01-01T10:00:59.999Z")
        throw std::runtime_error("Mesure à la borne exclusive incorrecte");
    query.aggregation=Aggregation::Min;
    if (service.execute(query)[0].points[0].value!=20) throw std::runtime_error("Minimum incorrect");
    query.aggregation=Aggregation::Max;
    if (service.execute(query)[0].points[0].value!=24) throw std::runtime_error("Maximum incorrect");
    query.devices.clear();
    if (service.execute(query).size()!=2) throw std::runtime_error("Filtrage des sondes incorrect");
    query.interval_seconds=0;
    bool rejected=false;
    try { service.execute(query); } catch (const std::invalid_argument&) { rejected=true; }
    if (!rejected) throw std::runtime_error("Intervalle invalide accepté");
    query.interval_seconds=1;
    query.to_ms=query.from_ms+1001000;
    rejected=false;
    try { service.execute(query); } catch (const std::invalid_argument&) { rejected=true; }
    if (!rejected) throw std::runtime_error("Limite d’intervalles ignorée");
    if (format_utc_timestamp(parse_utc_timestamp("2000-02-29T23:59:59.1Z"))!="2000-02-29T23:59:59.100Z")
        throw std::runtime_error("Conversion UTC incorrecte");
    rejected=false;
    try { parse_utc_timestamp("2100-02-29T00:00:00Z"); } catch (const std::invalid_argument&) { rejected=true; }
    if (!rejected) throw std::runtime_error("Date invalide acceptée");
}
}

int run_self_test() {
    test_zigbee();
    test_backups();
    test_csv_export();
    test_fixed_schema();
    test_measurement_queries();
    {
        Store devices(":memory:");
        const std::string first="a840411e1e5b6cb1", second="a840411e1e5b6cb2";
        devices.lorawan().save_device(test_device({{"deveui",first},{"name","Salon"},{"profile","LHT52"}}));
        devices.lorawan().save_device(test_device({{"deveui",second},{"name","Bureau"},{"profile","LHT52"}}));
        for (const auto& eui : {first,second})
            devices.lorawan_measurements().record_measurements(eui,"2026-01-01T10:00:00.000Z",
                [](const json&){return MeasurementValues{{"TMP",20}};});
        if (devices.lorawan().device_measurement_count(first)!=1)
            throw std::runtime_error("Nombre de mesures incorrect");
        bool rejected=false;
        try { devices.lorawan().delete_device(first,false); }
        catch (const std::invalid_argument&) { rejected=true; }
        if (!rejected || devices.lorawan().device_measurement_count(first)!=1)
            throw std::runtime_error("Suppression sans confirmation de l’historique");
        if (devices.lorawan().delete_device(first,true)!=1 || devices.lorawan().devices().size()!=1 ||
            measurement_rows::recent(devices.lorawan_database(),measurement_rows::Source::LoraWan,100).size()!=1 || devices.lorawan().device_measurement_count(second)!=1)
            throw std::runtime_error("Suppression de sonde incorrecte");
        devices.lorawan().save_device(test_device({{"deveui",first},{"name","Vide"},{"profile","LHT52"}}));
        if (devices.lorawan().delete_device(first,false)!=0)
            throw std::runtime_error("Suppression de sonde vide incorrecte");
        rejected=false;
        try { devices.lorawan().delete_device(first,true); }
        catch (const std::invalid_argument&) { rejected=true; }
        if (!rejected) throw std::runtime_error("Suppression de sonde inconnue acceptée");
    }
    Store db(":memory:");
    auto profile=json::parse(R"({"id":"TEST","name":"Profil de test","description":"Sonde du salon","mappings":[]})");
    db.catalog().save_profile(profile);
    profile.erase("description");
    bool missing_description_rejected=false;
    try { db.catalog().save_profile(profile); }
    catch (const json::exception&) { missing_description_rejected=true; }
    if (!missing_description_rejected) throw std::runtime_error("Profil incomplet accepté.");
    bool description_ok=false;
    for (const auto& p : db.catalog().profiles()) if (p.at("id")=="TEST") description_ok=p.at("description")=="Sonde du salon";
    if (!description_ok) throw std::runtime_error("Description de profil perdue");
    db.lorawan().save_device(test_device({{"deveui","A840411E1E5B6CB1"},{"name","Test"},{"profile","LHT52"}}));
    auto n=ingest_frame(db,json::parse(R"({"deviceInfo":{"devEui":"a840411e1e5b6cb1"},"object":{"TempC_SHT":21.4,"Hum_SHT":43.7,"PRS":1013,"XYZ":7}})"));
    if (n!=3 || measurement_rows::recent(db.lorawan_database(),measurement_rows::Source::LoraWan,100).size()!=3) throw std::runtime_error("Échec du test d’historisation");
    if (measurement_rows::recent(db.lorawan_database(),measurement_rows::Source::LoraWan,2).size()!=2 || measurement_rows::recent(db.lorawan_database(),measurement_rows::Source::LoraWan,1).at(0).at("device_name")!="Test")
        throw std::runtime_error("Noms ou limite des mesures incorrects");
    auto filtered=measurement_rows::recent(db.lorawan_database(),measurement_rows::Source::LoraWan,1,{"TMP"},{"a840411e1e5b6cb1"});
    if (filtered.size()!=1 || filtered.at(0).at("type")!="TMP" || filtered.at(0).at("value")!=21.4 ||
        !measurement_rows::recent(db.lorawan_database(),measurement_rows::Source::LoraWan,10,{"TMP"},{"0000000000000000"}).empty())
        throw std::runtime_error("Filtrage des mesures récentes incorrect");
    for (auto& q : db.catalog().quantities()) if (q.at("code")=="XYZ")
        throw std::runtime_error("Grandeur inconnue créée automatiquement");
    db.catalog().save_quantity(test_quantity({{"code","XYZ"},{"label","Essai"},{"unit",""}}),true);
    if (ingest_frame(db,json::parse(R"({"deviceInfo":{"devEui":"a840411e1e5b6cb1"},"object":{"XYZ":7}})"))!=1)
        throw std::runtime_error("Grandeur créée manuellement non historisée");
    bool duplicate=false;
    try { db.catalog().save_quantity(test_quantity({{"code","XYZ"},{"label","Essai"},{"unit",""}}),true); }
    catch (const std::invalid_argument&) { duplicate=true; }
    if (!duplicate) throw std::runtime_error("Grandeur dupliquée acceptée");
    bool rejected=false;
    try { db.catalog().save_quantity(test_quantity({{"code","ZZZ"},{"label","Inconnue"},{"unit",""}})); }
    catch (const std::invalid_argument&) { rejected=true; }
    if (!rejected) throw std::runtime_error("Modification d’une grandeur inconnue acceptée");
    rejected=false;
    try { db.catalog().save_profile(json::parse(R"({"id":"TEST","name":"Test","description":"","mappings":[{"path":"/value","code":"ZZZ"}]})")); }
    catch (const std::invalid_argument&) { rejected=true; }
    if (!rejected) throw std::runtime_error("Profil avec une grandeur inconnue accepté");
    if (ingest_frame(db,json::parse(R"({"deviceInfo":{"devEui":"0000000000000000"},"object":{"TMP":1}})"))!=0)
        throw std::runtime_error("Sonde inconnue acceptée");
    std::cout << "Tests SQLite et décodage réussis\n";
    return 0;
}
