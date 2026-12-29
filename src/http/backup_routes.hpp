#pragma once
#include <httplib.h>

class BackupService;
class Auth;
class HttpAccess;
class MqttService;

void register_backup_routes(httplib::Server& server,BackupService& backups,Auth& auth,HttpAccess& access,MqttService& mqtt,MqttService& zigbee_mqtt);
