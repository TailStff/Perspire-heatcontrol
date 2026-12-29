#include "http_server.hpp"
#include "mqtt.hpp"
#include "mqtt_sources.hpp"
#include "store.hpp"
#include "security.hpp"
#include "self_test.hpp"
#include <atomic>
#include <chrono>
#include <csignal>
#include <iostream>
#include <string>
#include <thread>

namespace {
volatile std::sig_atomic_t interrupted=0;
void on_signal(int) { interrupted=1; }
}

int main(int argc,char** argv) {
    try {
        if (argc>1 && std::string(argv[1])=="--self-test") return run_self_test();
        if (argc>1 && std::string(argv[1])=="--healthcheck") return http_healthcheck();
        if (argc>1 && std::string(argv[1])=="--reset-admin-password") {
            std::string password;
            if (!std::getline(std::cin,password)) throw std::invalid_argument("Mot de passe absent.");
            if (!password.empty() && password.back()=='\r') password.pop_back();
            auto hash=hash_password(password);
            Store store("/data/heat-control.sqlite");
            store.accounts().save_user("",{{"username","admin"},{"role","admin"},{"enabled",true}},hash);
            std::cout << "Compte admin réinitialisé. Redémarrez Heat Control pour invalider les sessions.\n";
            return 0;
        }

        std::signal(SIGINT,on_signal);
        std::signal(SIGTERM,on_signal);
        Store store("/data/heat-control.sqlite");
        if (!store.accounts().has_users()) store.accounts().bootstrap_admin(hash_password(admin_password()));
        LoraWanMqttService mqtt(store);
        ZigbeeMqttService zigbee_mqtt(store);
        HttpServer server(store,mqtt,zigbee_mqtt);
        mqtt.start();
        zigbee_mqtt.start();

        std::atomic<bool> stopping{false};
        std::thread monitor([&] {
            while (!stopping && !interrupted)
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
            if (interrupted) server.stop();
        });
        std::cout << "Heat Control HTTPS : 4443\n";
        bool ok=false;
        try { ok=server.listen(); }
        catch (...) {
            stopping=true;
            monitor.join();
            throw;
        }
        stopping=true;
        monitor.join();
        zigbee_mqtt.stop();
        mqtt.stop();
        return ok ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << "Heat Control : " << e.what() << '\n';
        return 1;
    }
}
