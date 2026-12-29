cmake_minimum_required(VERSION 3.16)
project(heat_control VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(PkgConfig REQUIRED)
pkg_check_modules(MOSQUITTO REQUIRED IMPORTED_TARGET libmosquitto)
pkg_check_modules(HTTP REQUIRED IMPORTED_TARGET cpp-httplib)
find_package(SQLite3 REQUIRED)
find_package(nlohmann_json REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)
add_executable(heat-control
    src/main.cpp
    src/common.cpp
    src/sensors/sensor.cpp
    src/icons.cpp
    src/decoder.cpp
    src/ingestion.cpp
    src/database/database.cpp
    src/catalog_repository.cpp
    src/lorawan/lorawan_repository.cpp
    src/user_repository.cpp
    src/measurements/lorawan_measurement_store.cpp
    src/measurements/measurement_rows.cpp
    src/mqtt.cpp
    src/mqtt_sources.cpp
    src/zigbee/zigbee_repository.cpp
    src/measurements/sensor_measurements.cpp
    src/measurements/history_statistics.cpp
    src/security.cpp
    src/auth.cpp
    src/http_server.cpp
    src/usb_export.cpp
    src/database/sqlite_reader.cpp
    src/measurements/measurement_query.cpp
    src/measurements/measurement_repository.cpp
    src/measurements/measurement_query_service.cpp
    src/http/resource_routes.cpp
    src/http/lorawan_routes.cpp
    src/http/zigbee_routes.cpp
    src/http/access_control.cpp
    src/http/measurement_routes.cpp
    src/backup/backup_service.cpp
    src/backup/backup_format.cpp
    src/backup/backup_validation.cpp
    src/http/backup_routes.cpp
    tests/self_test.cpp
)
target_include_directories(heat-control PRIVATE src tests)
target_compile_definitions(heat-control PRIVATE CPPHTTPLIB_OPENSSL_SUPPORT)
target_compile_options(heat-control PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(heat-control PRIVATE PkgConfig::MOSQUITTO PkgConfig::HTTP SQLite::SQLite3 nlohmann_json::nlohmann_json OpenSSL::SSL OpenSSL::Crypto Threads::Threads)
enable_testing()
add_test(NAME self-test COMMAND heat-control --self-test)
