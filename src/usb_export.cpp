#include "usb_export.hpp"
#include "store.hpp"
#include "measurements/sensor_measurements.hpp"
#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

namespace {
constexpr const char* socket_path="/run/heat-control-usb/control.sock";
class UsbConnection {
    int fd_=-1;
public:
    UsbConnection() {
        fd_=socket(AF_UNIX,SOCK_STREAM,0);
        if (fd_<0) throw std::invalid_argument("Socket USB indisponible.");
        sockaddr_un address{};
        address.sun_family=AF_UNIX;
        std::strncpy(address.sun_path,socket_path,sizeof(address.sun_path)-1);
        timeval timeout{120,0};
        setsockopt(fd_,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));
        setsockopt(fd_,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout));
        if (connect(fd_,reinterpret_cast<sockaddr*>(&address),sizeof(address))!=0) {
            close(fd_); fd_=-1;
            throw std::invalid_argument("Service USB indisponible sur le Dragino.");
        }
    }
    ~UsbConnection() { if (fd_>=0) close(fd_); }
    UsbConnection(const UsbConnection&)=delete;
    UsbConnection& operator=(const UsbConnection&)=delete;
    void send_bytes(const void* data,std::size_t size) {
        auto p=static_cast<const char*>(data);
        while (size) {
            auto n=send(fd_,p,size,MSG_NOSIGNAL);
            if (n<0 && errno==EINTR) continue;
            if (n<=0) throw std::invalid_argument("Connexion USB interrompue.");
            p+=n; size-=static_cast<std::size_t>(n);
        }
    }
    void request(const json& value) {
        auto line=value.dump()+"\n";
        send_bytes(line.data(),line.size());
    }
    json response() {
        std::string line;
        while (line.size()<65536) {
            char c;
            auto n=recv(fd_,&c,1,0);
            if (n<0 && errno==EINTR) continue;
            if (n<=0) break;
            if (c=='\n') {
                auto result=json::parse(line);
                if (!result.value("ok",false))
                    throw std::invalid_argument(result.value("error",std::string("Erreur USB.")));
                return result;
            }
            line+=c;
        }
        throw std::invalid_argument("Réponse du service USB interrompue.");
    }
    void chunk(const std::string& data) {
        std::uint32_t size=htonl(static_cast<std::uint32_t>(data.size()));
        send_bytes(&size,sizeof(size));
        if (!data.empty()) send_bytes(data.data(),data.size());
    }
};
}

json usb_devices() {
    try {
        UsbConnection connection;
        connection.request({{"action","list"}});
        auto result=connection.response();
        return {{"available",true},{"devices",result.at("devices")}};
    } catch (const std::invalid_argument& e) {
        return {{"available",false},{"devices",json::array()},{"message",e.what()}};
    }
}

json usb_eject(const json& request) {
    UsbConnection connection;
    connection.request({{"action","eject"},{"id",request.at("id")}});
    return connection.response();
}

json usb_export(Store& store,const json& request) {
    auto codes=request.at("codes").get<std::vector<std::string>>();
    auto devices=request.at("devices").get<std::vector<std::string>>();
    UsbConnection connection;
    connection.request({{"action","export"},{"id",request.at("id")}});
    connection.response();
    std::string buffer;
    SensorMeasurements(store).export_csv(codes,devices,[&](const std::string& row) {
        buffer+=row;
        if (buffer.size()>=32768) { connection.chunk(buffer); buffer.clear(); }
    });
    if (!buffer.empty()) connection.chunk(buffer);
    connection.chunk("");
    return connection.response();
}
