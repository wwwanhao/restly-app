#pragma once
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <vector>

namespace restly {
using Ms = std::int64_t;
using Ids = std::vector<int>;
constexpr Ms second=1000, minute=60*second, day=1440*minute;
inline bool quietAt(int from,int to,int current) {
    return from<to ? current>=from && current<to : from>to && (current>=from || current<to);
}
inline Ms fromFileTime(FILETIME f){return Ms((ULONGLONG(f.dwHighDateTime)<<32|f.dwLowDateTime)/10000);}
inline Ms utcTime(){ FILETIME f;GetSystemTimeAsFileTime(&f);return fromFileTime(f); }
inline SYSTEMTIME toTime(Ms value){
    ULONGLONG q=ULONGLONG(value)*10000;
    FILETIME f{DWORD(q),DWORD(q>>32)};
    SYSTEMTIME s{}; FileTimeToSystemTime(&f,&s);return s;
}
inline Ms fromTime(const SYSTEMTIME& s){
    FILETIME f{};SystemTimeToFileTime(&s,&f);return fromFileTime(f);
}
inline Ms localFromUtc(Ms value){
    SYSTEMTIME utc=toTime(value),local{};
    if(!SystemTimeToTzSpecificLocalTime(nullptr,&utc,&local))return value;
    return fromTime(local);
}
inline Ms localEnd(Ms utc,int minuteOfDay){
    const Ms local=localFromUtc(utc);
    Ms goal=local/day*day+minuteOfDay*minute;
    if(goal<=local)goal+=day;
    SYSTEMTIME to=toTime(goal),converted{};
    if(TzSpecificLocalTimeToSystemTime(nullptr,&to,&converted)&&fromTime(converted)>utc)return fromTime(converted);
    return utc+goal-local;
}
inline int minuteOfDay(Ms utc){return int(localFromUtc(utc)/minute%1440);}
// 从最近一个已知的恢复时刻开始，只消耗安静时段以外的时间。
inline Ms projectTime(Ms base,Ms left,int from,int to){
    if(from==to)return base+left;
    if(quietAt(from,to,minuteOfDay(base)))base=localEnd(base,to);
    while(left>0){
        Ms next=localEnd(base,from);
        if(next-base>left)return base+left;
        left-=next-base;
        base=localEnd(next,to);
    }
    return base;
}
// 每天的锚点按当地钟点查找。跨日重新换算，不能把一天固定当成 24 小时。
inline Ms nextDaily(const std::vector<int>& times,Ms after,int from=0,int to=0){
    const int m=minuteOfDay(after);
    int first=-1;
    for(int at:times){
        if(quietAt(from,to,at))continue;
        if(first<0)first=at;
        if(at>m)return localEnd(after,at);
    }
    return first<0?INT64_MAX:localEnd(after,first);
}
struct Calendar {
    Ms wall=0,active=0,until=0;
    int from=0,to=0;
    Ms resume()const{return std::max(wall,until);}
    Ms atWall(Ms at)const{return projectTime(resume(),std::max<Ms>(0,at-active),from,to);}
    // 将未被静音的一个钟点投影到间隔计时轴上，方便比较、合并和预览。
    Ms atActive(Ms at)const{
        if(at==INT64_MAX)return INT64_MAX;
        Ms cursor=resume(),elapsed=0;
        if(from==to||at<=cursor)return active+at-cursor;
        if(quietAt(from,to,minuteOfDay(cursor)))cursor=localEnd(cursor,to);
        while(cursor<at){
            Ms end=localEnd(cursor,from);
            elapsed+=std::min(end,at)-cursor;
            if(end>=at)break;
            cursor=localEnd(end,to);
        }
        return active+elapsed;
    }
    bool excluded(Ms at)const{
        return at<until||(from!=to&&quietAt(from,to,minuteOfDay(at)));
    }
};
} // namespace restly
