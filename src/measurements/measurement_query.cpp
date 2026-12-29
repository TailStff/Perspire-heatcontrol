#include "measurements/measurement_query.hpp"
#include <stdexcept>

namespace {
bool leap(int year) { return year%4==0 && (year%100!=0 || year%400==0); }
// Gregorian civil date conversions, with day zero at 1970-01-01.
std::int64_t days_from_civil(int y,int m,int d) {
    y-=m<=2;
    const int era=y/400, yoe=y-era*400;
    const int doy=(153*(m+(m>2 ? -3 : 9))+2)/5+d-1;
    const int doe=yoe*365+yoe/4-yoe/100+doy;
    return static_cast<std::int64_t>(era)*146097+doe-719468;
}
}

std::int64_t parse_utc_timestamp(const std::string& s) {
    auto invalid=[] { throw std::invalid_argument("Date UTC invalide. Format attendu AAAA-MM-JJTHH:MM:SS[.mmm]Z."); };
    if (s.size()<20 || s.size()>24 || s[4]!='-' || s[7]!='-' || s[10]!='T' ||
        s[13]!=':' || s[16]!=':' || s.back()!='Z') invalid();
    auto digits=[&](std::size_t pos,std::size_t n) {
        int v=0;
        for (std::size_t i=pos;i<pos+n;++i) {
            if (s[i]<'0' || s[i]>'9') invalid();
            v=v*10+s[i]-'0';
        }
        return v;
    };
    int y=digits(0,4), m=digits(5,2), d=digits(8,2);
    int h=digits(11,2), minute=digits(14,2), sec=digits(17,2), ms=0;
    if (s.size()!=20) {
        if (s[19]!='.' || s.size()<22) invalid();
        auto n=s.size()-21;
        ms=digits(20,n);
        for (std::size_t i=n;i<3;++i) ms*=10;
    }
    constexpr int month_days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    if (y<1970 || m<1 || m>12 || d<1 || d>month_days[m-1]+(m==2 && leap(y) ? 1 : 0) ||
        h>23 || minute>59 || sec>59) invalid();
    return ((days_from_civil(y,m,d)*24+h)*3600+minute*60+sec)*1000+ms;
}

std::string format_utc_timestamp(std::int64_t ms) {
    if (ms<0 || ms>253402300799999LL) throw std::invalid_argument("Date UTC hors limites.");
    auto days=ms/86400000+719468;
    auto era=days/146097, doe=days-era*146097;
    auto yoe=(doe-doe/1460+doe/36524-doe/146096)/365;
    int y=static_cast<int>(yoe+era*400);
    auto doy=doe-(365*yoe+yoe/4-yoe/100);
    auto mp=(5*doy+2)/153;
    int d=static_cast<int>(doy-(153*mp+2)/5+1);
    int m=static_cast<int>(mp+(mp<10 ? 3 : -9));
    y+=m<=2;
    auto time=ms%86400000;
    std::string result="0000-00-00T00:00:00.000Z";
    auto digits=[&](std::size_t pos,int count,int value) {
        while (count>0) { result[pos+--count]=static_cast<char>('0'+value%10); value/=10; }
    };
    digits(0,4,y); digits(5,2,m); digits(8,2,d);
    digits(11,2,static_cast<int>(time/3600000)); digits(14,2,static_cast<int>(time/60000%60));
    digits(17,2,static_cast<int>(time/1000%60)); digits(20,3,static_cast<int>(time%1000));
    return result;
}
Aggregation parse_aggregation(const std::string& s) {
    if (s=="average") return Aggregation::Average;
    if (s=="min") return Aggregation::Min;
    if (s=="max") return Aggregation::Max;
    throw std::invalid_argument("Agrégation invalide. Valeurs autorisées : average, min, max.");
}
std::string aggregation_name(Aggregation a) {
    switch (a) {
        case Aggregation::Average: return "average";
        case Aggregation::Min: return "min";
        case Aggregation::Max: return "max";
    }
    throw std::invalid_argument("Agrégation invalide.");
}
