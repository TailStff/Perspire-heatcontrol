#include "http/backup_routes.hpp"
#include "http/access_control.hpp"
#include "http/http_utils.hpp"
#include "backup/backup_service.hpp"
#include "auth.hpp"
#include "mqtt.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>

namespace {
std::shared_ptr<BackupFile> receive_file(BackupService& service,const httplib::ContentReader& reader) {
    auto file=service.temporary_file();
    std::ofstream output(file->path(),std::ios::binary|std::ios::trunc);
    if (!output) throw std::runtime_error("Ouverture du fichier temporaire impossible.");
    std::size_t written=0;
    bool ok=reader([&](const char* data,std::size_t size) {
        if (size>file->limit()-written) return false;
        output.write(data,static_cast<std::streamsize>(size));
        written+=size;
        return static_cast<bool>(output);
    });
    output.close();
    if (!ok || !output || !written) throw std::invalid_argument("Transfert incomplet ou sauvegarde trop volumineuse.");
    return file;
}
}

void register_backup_routes(httplib::Server& server,BackupService& backups,Auth& auth,HttpAccess& access,MqttService& mqtt,MqttService& zigbee_mqtt) {
    server.Post("/api/backups/create",[&](const httplib::Request& req,httplib::Response& res) {
        try {
            auto sections=json::parse(req.body).at("sections").get<std::vector<std::string>>();
            auto file=backups.create(sections);
            auto size=std::filesystem::file_size(file->path());
            res.set_header("Cache-Control","no-store");
            res.set_header("Content-Disposition","attachment; filename=heat-control-backup.jsonl");
            res.set_content_provider(size,"application/x-ndjson",
                [file](std::size_t offset,std::size_t length,httplib::DataSink& sink) {
                    std::ifstream input(file->path(),std::ios::binary);
                    if (!input) return false;
                    input.seekg(static_cast<std::streamoff>(offset));
                    char buffer[65536];
                    auto amount=std::min(length,sizeof(buffer));
                    input.read(buffer,static_cast<std::streamsize>(amount));
                    auto count=input.gcount();
                    return count>0 && sink.write(buffer,static_cast<std::size_t>(count));
                });
        } catch (const std::invalid_argument& e) { http_util::send_json(res,{{"error",e.what()}},400); }
          catch (const json::exception&) { http_util::send_json(res,{{"error","Requête invalide."}},400); }
          catch (const std::exception& e) {
            std::cerr << "Création de sauvegarde : " << e.what() << '\n';
            http_util::send_json(res,{{"error","Création de la sauvegarde impossible."}},500);
        }
    });
    server.Post("/api/backups/inspect",[&](const httplib::Request&,httplib::Response& res,const httplib::ContentReader& reader) {
        http_util::handle(res,[&] {
            auto file=receive_file(backups,reader);
            return backups.inspect(file->path());
        });
    });
    server.Post("/api/backups/restore",[&](const httplib::Request& req,httplib::Response& res,const httplib::ContentReader& reader) {
        http_util::handle(res,[&] {
            auto count=req.get_param_value_count("section");
            if (!count || count>9) throw std::invalid_argument("Sélection de restauration invalide.");
            std::vector<std::string> sections;
            for (std::size_t i=0;i<count;++i) sections.push_back(req.get_param_value("section",i));
            auto file=receive_file(backups,reader);
            auto user=access.current_user(req);
            if (user.is_null() || user.at("role")!="admin")
                throw std::invalid_argument("Session administrateur expirée.");
            auto actor=user.at("username").get<std::string>();
            backups.restore(file->path(),sections,actor);
            if (std::find(sections.begin(),sections.end(),"lorawan_mqtt")!=sections.end()) mqtt.reconnect();
            if (std::find(sections.begin(),sections.end(),"zigbee_mqtt")!=sections.end()) zigbee_mqtt.reconnect();
            if (std::find(sections.begin(),sections.end(),"users")!=sections.end()) auth.invalidate_sessions();
            return json{{"ok",true},{"reauthenticate",std::find(sections.begin(),sections.end(),"users")!=sections.end()}};
        });
    });
}
