#pragma once
#include "config.hpp"
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <dwmapi.h>
#include <wtsapi32.h>
#include <mmsystem.h>
#include <string>
#include <cwchar>
#include <cstring>
#include <cmath>
#include <algorithm>
namespace restly {
using Str=std::wstring;
inline int parseNumber(const Str& text,int lower,int upper){
    auto s=trim(text);
    if(s.empty() || s.size()>5)return -1;
    int v=0;
    for(auto c:s){if(c<L'0'||c>L'9')return -1;v=v*10+c-L'0';}
    return v>=lower&&v<=upper?v:-1;
}
inline int parseTime(const Str& text){
    Str s=trim(text);
    std::replace(s.begin(),s.end(),L'：',L':');
    auto i=s.find(L':');
    if(i==Str::npos && (s.size()==3||s.size()==4)){i=s.size()-2;s.insert(i,1,L':');}
    if((i!=1&&i!=2)||s.size()!=i+3)return -1;
    int h=parseNumber(s.substr(0,i),0,23),m=parseNumber(s.substr(i+1),0,59);
    return h<0||m<0?-1:60*h+m;
}
inline Str num(Ms n){return std::to_wstring(n);}
inline Str two(int n){return (n<10?L"0":L"")+num(n);}
inline Str hm(int m){return two((m/60)%24)+L":"+two(m%60);}
inline Str dailyLabel(const std::vector<int>& times){
    Str s;
    for(int at:times){if(!s.empty())s+=L"  ";s+=hm(at);}
    return s;
}
inline bool parseDaily(const Str& text,std::vector<int>& out){
    constexpr auto split=L" \t\r\n　,，;；、";
    std::vector<int> times;
    for(auto i=text.find_first_not_of(split);i!=Str::npos;){
        auto end=text.find_first_of(split,i);
        int v=parseTime(text.substr(i,end-i));
        if(v<0||times.size()>=1440)return false;
        times.push_back(v);
        if(end==Str::npos)break;
        i=text.find_first_not_of(split,end);
    }
    std::sort(times.begin(),times.end());
    if(times.empty()||std::adjacent_find(times.begin(),times.end())!=times.end())return false;
    out=std::move(times);return true;
}
inline Str duration(Ms n){
    const int secs=int((std::max<Ms>(0,n)+999)/1000);
    return (secs>=3600?two(secs/3600)+L":":L"")+two(secs/60%60)+L":"+two(secs%60);
}
inline Ms awakeTime(){
    ULONGLONG ticks=0;
    return QueryUnbiasedInterruptTime(&ticks)?Ms(ticks/10000):Ms(GetTickCount64());
}
inline Str wallLabel(Ms at,Ms now,bool showDay=true){
    Ms local=localFromUtc(at),d=local/day-localFromUtc(now)/day;
    if(d>=3&&showDay){
        auto date=toTime(local);
        return two(date.wMonth)+L"/"+two(date.wDay)+L" "+hm(int(local/minute%1440));
    }
    return (!showDay||d<1?L"":d==1?L"明天 ":L"后天 ")+hm(int(local/minute%1440));
}
inline Ms resumeTime(const Options& prefs,Ms base){
    return prefs.quiet?projectTime(base,0,prefs.from,prefs.to):base;
}
inline void sampleActivity(Timeline& clock,Schedule& tasks,const Options& prefs,
                           Ms awake,Ms previousWall,Ms wall,unsigned reasons,Ms idleAge=0,bool locked=false){
    const bool entering=!clock.stopped&&reasons;
    Ms limit=INT64_MAX;
    if(entering&&(reasons&Quiet)&&previousWall>0&&wall>=previousWall){
        // WM_TIMER 可能迟到。用当地的安静边界截断本次增量，不能吃掉次日的剩余时间。
        const Ms boundary=localEnd(previousWall,prefs.from);
        if(boundary<=wall)limit=boundary-previousWall;
    }
    const bool suppressed=clock.stopped||reasons;
    const bool rebase=!previousWall||wall<previousWall||
        (clock.last>=0&&std::abs((wall-previousWall)-(awake-clock.last))>2*second);
    const bool away=(reasons&(Idle|Locked|Asleep))||locked;
    if(away&&!clock.awaySince)clock.awaySince=wall-((reasons&Idle)?idleAge:0);
    // 已知的自动恢复边界包含该钟点。手动提前恢复和解锁则从实际恢复时刻算。
    Ms eligibleFrom=0;
    if(!reasons&&!locked&&clock.stopped&&!(clock.stopped&~(Manual|Quiet))&&!rebase){
        auto end=tasks.calendar.atWall(tasks.calendar.active);
        if(end>previousWall&&end<=wall)eligibleFrom=end;
    }
    clock.sample(awake,reasons,limit);
    tasks.sync({wall,clock.active,prefs.until,prefs.quiet?prefs.from:0,prefs.quiet?prefs.to:0},
               suppressed||locked||clock.awaySince,rebase,eligibleFrom);
    if(!away&&clock.awaySince){
        if(prefs.resetAfterAway&&wall-clock.awaySince>=10*minute)tasks.resetHealth(clock.active);
        clock.awaySince=0;
    }
    // 仅略过暂停前已经错过的轮次。恰好落在边界的一组留给恢复时交付。
    if(entering&&clock.active>0)tasks.collect(clock.active-1);
}
inline Str modulePath(){
    std::vector<wchar_t> buffer(32768);
    DWORD n=GetModuleFileNameW(nullptr,buffer.data(),DWORD(buffer.size()));
    return Str(buffer.data(),n);
}
inline Str configPath(){auto p=modulePath();return p.substr(0,p.find_last_of(L"\\/")+1)+configName;}
inline bool animationsAllowed(){
    BOOL enabled=TRUE;
    return !SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&enabled,0)||enabled;
}
inline RECT workArea(HMONITOR monitor){
    MONITORINFO mi{ };mi.cbSize=sizeof(mi);
    if(GetMonitorInfoW(monitor,&mi))return mi.rcWork;
    RECT r{};SystemParametersInfoW(SPI_GETWORKAREA,0,&r,0);return r;
}
inline POINT cursor(){POINT p{};GetCursorPos(&p);return p;}
inline HMONITOR nearCursor(){return MonitorFromPoint(cursor(),MONITOR_DEFAULTTONEAREST);}
inline HMONITOR activeDisplay(){
    HWND fg=GetForegroundWindow();
    if(!fg||fg==GetDesktopWindow()||IsIconic(fg))return nearCursor();
    return MonitorFromWindow(fg,MONITOR_DEFAULTTONEAREST);
}
inline int monitorDpi(HMONITOR m){
    using GetDpi=HRESULT (WINAPI*)(HMONITOR,int,UINT*,UINT*);
    static auto shcore=LoadLibraryExW(L"shcore.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    static GetDpi dpi=[](){auto proc=shcore?GetProcAddress(shcore,"GetDpiForMonitor"):nullptr;GetDpi fn=nullptr;
        std::memcpy(&fn,&proc,sizeof(fn));return fn;}();
    UINT x=96,y=96;
    return dpi && SUCCEEDED(dpi(m,0,&x,&y))?int(x):96;
}
inline bool fillsMonitor(const RECT& r,const RECT& bounds){
    return r.left<=bounds.left+1&&r.top<=bounds.top+1&&r.right>=bounds.right-1&&r.bottom>=bounds.bottom-1;
}
inline bool obscured(HWND win){
    // 只判断虚拟桌面隐藏或被前台应用的非透明客户区完全挡住的情况。
    DWORD cloaked=0;
    if(SUCCEEDED(DwmGetWindowAttribute(win,DWMWA_CLOAKED,&cloaked,sizeof(cloaked)))&&cloaked)return true;
    auto fg=GetForegroundWindow();
    if(!fg||fg==win||!IsWindowVisible(fg)||IsIconic(fg)||fg==GetShellWindow()||fg==GetDesktopWindow())return false;
    if(GetWindowLongPtrW(fg,GWL_EXSTYLE)&(WS_EX_TRANSPARENT|WS_EX_LAYERED))return false;
    RECT r{},bounds{};
    if(!GetClientRect(fg,&r)||!GetWindowRect(win,&bounds))return false;
    MapWindowPoints(fg,nullptr,reinterpret_cast<POINT*>(&r),2);
    return fillsMonitor(r,bounds);
}
inline bool inFullscreen(){
    HWND fg=GetForegroundWindow();
    if(!fg || !IsWindowVisible(fg) || IsIconic(fg))return false;
    DWORD pid=0;GetWindowThreadProcessId(fg,&pid);
    if(pid==GetCurrentProcessId())return false;
    wchar_t cls[96]{};GetClassNameW(fg,cls,96);
    if(!wcscmp(cls,L"Progman")||!wcscmp(cls,L"WorkerW")||!wcscmp(cls,L"Shell_TrayWnd")||!wcscmp(cls,L"Shell_SecondaryTrayWnd"))return false;
    QUERY_USER_NOTIFICATION_STATE state{};
    if(SUCCEEDED(SHQueryUserNotificationState(&state)) &&
        (state==QUNS_BUSY||state==QUNS_RUNNING_D3D_FULL_SCREEN||state==QUNS_PRESENTATION_MODE))return true;
    MONITORINFO mi{};mi.cbSize=sizeof(mi);
    RECT r{};GetClientRect(fg,&r);
    MapWindowPoints(fg,nullptr,reinterpret_cast<POINT*>(&r),2);
    return GetMonitorInfoW(MonitorFromWindow(fg,MONITOR_DEFAULTTONEAREST),&mi)&&fillsMonitor(r,mi.rcMonitor);
}
inline Ms idleFor(){
    LASTINPUTINFO info{sizeof(info),0};
    if(!GetLastInputInfo(&info))return 0;
    const DWORD diff=GetTickCount()-info.dwTime;
    return diff>0x7fffffffU?0:Ms(diff);
}
inline double fitScale(RECT area,int w,int h,int dpi){
    return std::min({dpi/96.,(area.right-area.left-16.)/w,(area.bottom-area.top-16.)/h});
}
inline POINT anchorBottom(RECT area,int width,int height,int margin){
    return {std::max<LONG>(area.left,area.right-width-margin),std::max<LONG>(area.top,area.bottom-height-margin)};
}
} // namespace restly
