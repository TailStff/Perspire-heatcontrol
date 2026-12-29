#include "measurements/measurement_repository.hpp"
#include "database/sqlite_reader.hpp"
#include "database/sqlite_statement.hpp"
#include <algorithm>
#include <set>
#include <stdexcept>
#include <utility>

MeasurementRepository::MeasurementRepository(std::string path,bool zigbee) : path_(std::move(path)),zigbee_(zigbee) {}

std::vector<MeasurementSeries> MeasurementRepository::aggregate(const MeasurementQuery& q) const {
    // Both stores have the same measurement layout; only the source key differs.
    auto source_sql=[this](std::string sql) {
        if (zigbee_) {
            std::size_t pos=0;
            while ((pos=sql.find("deveui",pos))!=std::string::npos) {
                sql.replace(pos,6,"ieee"); pos+=4;
            }
        }
        return sql;
    };
    // Only these fixed SQL expressions may be selected by the caller.
    const char* expression=nullptr;
    switch (q.aggregation) {
        case Aggregation::Average: expression="AVG(value)"; break;
        case Aggregation::Min: expression="MIN(value)"; break;
        case Aggregation::Max: expression="MAX(value)"; break;
        default: throw std::invalid_argument("Agrégation invalide.");
    }
    SqliteReader reader(path_);
    reader.limit_execution(std::chrono::seconds(10));
    // Stored timestamps use YYYY-MM-DDTHH:MM:SS.mmmZ. Integer arithmetic
    // preserves millisecond boundaries and avoids floating point date rounding.
    std::string sql =
        "WITH filtered AS ("
        "SELECT m.deveui,d.name,m.value,m.timestamp_utc,"
        "((CAST(strftime('%s',substr(m.timestamp_utc,1,19)||'Z') AS INTEGER)*1000 "
        "+ CAST(substr(m.timestamp_utc,21,3) AS INTEGER) - ?) / ?) AS bucket "
        "FROM measurements m JOIN devices d ON d.deveui=m.deveui "
        "WHERE m.type=? AND m.timestamp_utc>=? AND m.timestamp_utc<?";
    if (!q.devices.empty()) {
        sql+=" AND m.deveui IN (";
        for (std::size_t i=0;i<q.devices.size();++i) sql+=i ? ",?" : "?";
        sql+=")";
    }
    sql+=") SELECT deveui,name,bucket,";
    sql+=expression;
    sql+=",COUNT(*),MIN(timestamp_utc),MAX(timestamp_utc) FROM filtered GROUP BY deveui,bucket ORDER BY deveui,bucket LIMIT 100001";
    try {
        SqliteStatement statement(reader.get(),source_sql(sql).c_str());
        statement.bind(1,q.from_ms);
        statement.bind(2,q.interval_seconds*1000);
        statement.bind(3,q.code);
        statement.bind(4,format_utc_timestamp(q.from_ms));
        statement.bind(5,format_utc_timestamp(q.to_ms));
        int index=6;
        for (const auto& device : q.devices) statement.bind(index++,device);
        std::vector<MeasurementSeries> result;
        std::size_t count=0;
        while (statement.step()) {
            if (++count>100000) throw std::invalid_argument("Trop de points. Augmentez l’intervalle ou filtrez les sondes.");
            auto eui=statement.str(0);
            if (result.empty() || result.back().sensor_id!=eui)
                result.push_back({eui,statement.str(1),{}});
            auto bucket=statement.int64(2);
            result.back().points.push_back({
                format_utc_timestamp(q.from_ms+bucket*q.interval_seconds*1000),
                statement.num(3),statement.int64(4),statement.str(5),statement.str(6)
            });
        }
        // Keep raw neighbors separate from the requested aggregation buckets.
        SqliteStatement previous(reader.get(),source_sql(
            "SELECT timestamp_utc,value FROM measurements "
            "WHERE deveui=? AND type=? AND timestamp_utc<? "
            "ORDER BY timestamp_utc DESC,id DESC LIMIT 1").c_str());
        SqliteStatement next(reader.get(),source_sql(
            "SELECT timestamp_utc,value FROM measurements "
            "WHERE deveui=? AND type=? AND timestamp_utc>=? "
            "ORDER BY timestamp_utc ASC,id ASC LIMIT 1").c_str());
        const auto from=format_utc_timestamp(q.from_ms);
        const auto to=format_utc_timestamp(q.to_ms);
        auto neighbors=[&](MeasurementSeries& series) {
            previous.bind(1,series.sensor_id);
            previous.bind(2,q.code);
            previous.bind(3,from);
            if (previous.step()) series.previous=MeasurementPoint{previous.str(0),previous.num(1),1};
            previous.reset();
            next.bind(1,series.sensor_id);
            next.bind(2,q.code);
            next.bind(3,to);
            if (next.step()) series.next=MeasurementPoint{next.str(0),next.num(1),1};
            next.reset();
        };
        std::set<std::string> present;
        for (auto& series : result) {
            present.insert(series.sensor_id);
            neighbors(series);
        }
        // A window can fall entirely between two observations. Include such
        // devices with empty points so clients can decide whether to connect
        // the neighboring measurements under their continuity policy.
        std::string device_sql="SELECT deveui,name FROM devices";
        if (!q.devices.empty()) {
            device_sql+=" WHERE deveui IN (";
            for (std::size_t i=0;i<q.devices.size();++i) device_sql+=i ? ",?" : "?";
            device_sql+=")";
        }
        SqliteStatement devices(reader.get(),source_sql(device_sql).c_str());
        int device_index=1;
        for (const auto& device : q.devices) devices.bind(device_index++,device);
        while (devices.step()) {
            auto eui=devices.str(0);
            if (present.count(eui)) continue;
            MeasurementSeries series{eui,devices.str(1),{}};
            neighbors(series);
            if (series.previous || series.next) {
                if (result.size()>=100000) throw std::invalid_argument("Trop de séries. Filtrez les sondes.");
                result.push_back(std::move(series));
            }
        }
        std::sort(result.begin(),result.end(),[](const auto& a,const auto& b) { return a.sensor_id<b.sensor_id; });
        return result;
    } catch (const std::runtime_error&) {
        if (sqlite3_errcode(reader.get())==SQLITE_INTERRUPT) throw MeasurementQueryTimeout();
        throw;
    }
}
