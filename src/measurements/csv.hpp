#pragma once
#include <string>

// Quote text and prevent spreadsheet formula execution.
inline std::string csv_text(const std::string& value) {
    auto first=value.find_first_not_of(" \t\r\n");
    bool formula=(!value.empty() && (value[0]=='\t' || value[0]=='\r' || value[0]=='\n')) ||
                 (first!=std::string::npos && std::string("=+-@").find(value[first])!=std::string::npos);
    std::string out="\"";
    if (formula) out+="'";
    for (char c : value) { if (c=='"') out+='"'; out+=c; }
    return out+'"';
}
inline const std::string csv_header="\xEF\xBB\xBF" "timestamp_utc;sensorId;sonde;code;valeur\r\n";
