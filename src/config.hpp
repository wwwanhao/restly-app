#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <charconv>
#include <map>
#include <utility>
#include "schedule.hpp"

namespace restly {
inline constexpr wchar_t configName[]=L"Restly.ini";
struct Options {
    bool motion=true,scene=true,ambient=true,sound=false;
    bool idle=true,lock=true,full=true,quiet=false,resetAfterAway=true;
    int tone=1,volume=45; // 按试听页顺序从 0 编号，首选第 2 段风铃。
    int seconds=12,idleMinutes=10,from=22*60,to=8*60;
    Ms until=0; // UTC 文件时间（毫秒），手动暂停才用墙钟
};
struct Config { Schedule schedule; Options options; };
enum class Load {missing,ok,invalid,unavailable};

inline std::string utf8(const std::wstring& w) {
    int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,w.data(),int(w.size()),nullptr,0,nullptr,nullptr);
    std::string result(n,'\0');
    if(n) WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,w.data(),int(w.size()),result.data(),n,nullptr,nullptr);
    return result;
}
inline std::wstring wide(const std::string& s) {
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),nullptr,0);
    std::wstring result(n,L'\0');
    if(n) MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),result.data(),n);
    return result;
}
inline std::wstring trim(std::wstring s) {
    const auto start=s.find_first_not_of(L" \r\n\t\u3000");
    return start==std::wstring::npos ? L"" : s.substr(start,s.find_last_not_of(L" \r\n\t\u3000")-start+1);
}
namespace file {
inline std::string encode(const std::wstring& w) {
    std::string result;
    for(char c:utf8(w)){
        if(c=='\\')result+="\\\\";
        else if(c=='\n')result+="\\n";
        else if(c=='\r')result+="\\r";
        else result+=c;
    }
    return result;
}
inline std::wstring decode(const std::string& s) {
    std::string result;
    for(size_t i=0;i<s.size();++i){
        if(s[i]=='\\' && i+1<s.size()){
            char c=s[++i];
            if(c=='r')result+='\r';
            else if(c=='n') result+='\n';
            else if(c=='\\')result+='\\';
            else return L"";
        } else result+=s[i];
    }
    return wide(result);
}
inline std::string pack(const Config& c) {
    std::string out="[Restly]\r\nversion=2\r\n";
    auto field=[&](const char* name,Ms n){out+=name;out+='=';out+=std::to_string(n);out+="\r\n";};
    auto &p=c.options;
    field("motion",p.motion);field("scene",p.scene);field("ambient",p.ambient);field("sound",p.sound);
    field("tone",p.tone);field("volume",p.volume);field("resetAfterAway",p.resetAfterAway);
    field("idle",p.idle);field("lock",p.lock);field("full",p.full);field("quiet",p.quiet);
    field("seconds",p.seconds);field("idleMinutes",p.idleMinutes);field("from",p.from);field("to",p.to);
    field("until",p.until);field("count",c.schedule.items.size());
    for(auto &t:c.schedule.items){
        out+="\r\n[task"+std::to_string(t.id)+"]\r\nname="+encode(t.name)+"\r\nnote="+encode(t.note)+"\r\n";
        field("interval",t.interval);field("icon",t.icon);field("on",t.on);
        out+="daily=";
        for(size_t i=0;i<t.daily.size();++i){if(i)out+=',';out+=std::to_string(t.daily[i]);}
        out+="\r\n";
    }
    return out;
}
inline bool unpack(const std::string& bytes,Config& dst) {
    if(bytes.empty() || bytes.find('\0')!=std::string::npos)return false;
    Config c;
    using Fields=std::map<std::string,std::string>;
    Fields general;
    std::vector<std::pair<int,Fields>> records;
    Fields* target=nullptr;
    auto number=[](const std::string& s,Ms lo,Ms hi,auto& result) {
        Ms value=0;
        auto r=std::from_chars(s.data(),s.data()+s.size(),value);
        if(r.ec!=std::errc() || r.ptr!=s.data()+s.size() || value<lo || value>hi)return false;
        result=value;
        return true;
    };
    size_t pos=bytes.compare(0,3,"\xef\xbb\xbf")==0 ? 3 : 0;
    while(pos<bytes.size()) {
        auto end=bytes.find('\n',pos);
        if(end==std::string::npos)end=bytes.size();
        auto line=bytes.substr(pos,end-pos);
        pos=end+1;
        if(!line.empty() && line.back()=='\r')line.pop_back();
        if(line.empty() || line[0]==';') continue;
        if(line=="[Restly]" && !target) {target=&general; continue;}
        if(line.rfind("[task",0)==0 && line.back()==']') {
            int id=0;
            if(!target||!number(line.substr(5,line.size()-6),1,1000000000,id))return false;
            records.emplace_back(id,Fields{});
            target=&records.back().second;
            continue;
        }
        auto eq=line.find('=');
        if(!target||!eq||eq==std::string::npos||!target->emplace(line.substr(0,eq),line.substr(eq+1)).second)return false;
    }
    Options& p=c.options;
    int count=0;
    const bool v2=general["version"]=="2";
    if((!v2&&general["version"]!="1")||!number(general["count"],4,1024,count)||int(records.size())!=count)return false;
    auto flag=[&](const char* k,bool& value){return number(general[k],0,1,value);};
    if(v2&&(!flag("resetAfterAway",p.resetAfterAway)||!number(general["tone"],0,5,p.tone)||
            !number(general["volume"],0,100,p.volume)))return false;
    if(!flag("motion",p.motion)||!flag("scene",p.scene)||!flag("ambient",p.ambient)||!flag("sound",p.sound)||
        !flag("idle",p.idle)||!flag("lock",p.lock)||!flag("full",p.full)||!flag("quiet",p.quiet)||
        !number(general["seconds"],3,120,p.seconds)||!number(general["idleMinutes"],1,120,p.idleMinutes)||
        !number(general["from"],0,1439,p.from)||!number(general["to"],0,1439,p.to)||p.from==p.to||
        !number(general["until"],0,900000000000000LL,p.until))return false;
    c.schedule.items.clear();
    for(auto &[id,f]:records){
        Task t{id,decode(f["name"]),decode(f["note"]),0,0,false};
        if(c.schedule.find(id)||trim(t.name).empty()||trim(t.note).empty()||t.name.size()>14||t.note.size()>100||
            t.name.find_first_of(L"\r\n")!=std::wstring::npos||
            !number(f["interval"],1,720,t.interval)||!number(f["icon"],0,9,t.icon)||!number(f["on"],0,1,t.on))return false;
        if(v2){
            if(!f.count("daily"))return false;
            const auto& s=f.at("daily");
            for(size_t i=0;!s.empty();){
                auto end=s.find(',',i);
                int value;
                if(!number(s.substr(i,end-i),0,1439,value)||(!t.daily.empty()&&t.daily.back()>=value))return false;
                t.daily.push_back(value);
                if(end==std::string::npos)break;
                i=end+1;
            }
        }
        for(const auto& old:c.schedule.items) if(old.name==t.name)return false;
        c.schedule.items.push_back(std::move(t));
    }
    for(int id=1;id<=4;id++)if(!c.schedule.find(id))return false;
    c.schedule.restart(0);
    dst=std::move(c);
    return true;
}
} // namespace file

inline Load readLocal(const std::wstring& path,std::string& data) {
    HANDLE f=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(f==INVALID_HANDLE_VALUE)return GetLastError()==ERROR_FILE_NOT_FOUND?Load::missing:Load::unavailable;
    LARGE_INTEGER n{};
    if(!GetFileSizeEx(f,&n)||n.QuadPart<1||n.QuadPart>1024*1024){ CloseHandle(f); return Load::invalid; }
    data.assign(size_t(n.QuadPart),'\0');
    DWORD got=0;
    const bool ok=ReadFile(f,data.data(),DWORD(data.size()),&got,nullptr)&&got==data.size();
    CloseHandle(f);
    if(!ok)return Load::unavailable;
    return Load::ok;
}
inline bool writeLocal(const std::wstring& path,const std::string& data){
    if(data.empty()||data.size()>1024*1024)return false;
    // 由本进程新建独占临时文件。刷盘成功后再替换，失败时保留上次设置。
    const auto part=path+L"."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetTickCount64())+L".tmp";
    HANDLE f=CreateFileW(part.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(f==INVALID_HANDLE_VALUE)return false;
    DWORD done=0;
    bool ok=WriteFile(f,data.data(),DWORD(data.size()),&done,nullptr)&&done==data.size()&&FlushFileBuffers(f);
    CloseHandle(f);
    if(ok&&MoveFileExW(part.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return true;
    DeleteFileW(part.c_str());
    return false;
}
inline Load loadConfig(const std::wstring& path,Config& dst){
    std::string data;
    auto status=readLocal(path,data);
    if(status!=Load::ok)return status;
    return file::unpack(data,dst)?Load::ok:Load::invalid;
}
inline bool saveConfig(const std::wstring& path,const Config& c){
    auto data=file::pack(c);
    Config check;
    return data.size()<=1024*1024&&file::unpack(data,check)&&writeLocal(path,data);
}
} // namespace restly
