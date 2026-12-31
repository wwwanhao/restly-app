// 在一个专用子目录启动本次构建的副本，不连接用户已经运行的小憩。
#include <windows.h>
#include <psapi.h>
#include <shellapi.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>
#include "config.hpp"
using namespace std;
using Clock=chrono::steady_clock;
static wstring dir,exe,desktop;
static DWORD cores;
static void check(bool v,const char* why){if(!v)throw runtime_error(why);}
static double ms(Clock::time_point t){return chrono::duration<double,milli>(Clock::now()-t).count();}
static double cpuTime(HANDLE h){
    FILETIME created,exited,k,u;
    check(GetProcessTimes(h,&created,&exited,&k,&u)!=0,"times");
    auto toTicks=[](FILETIME t){return (ULONGLONG(t.dwHighDateTime)<<32)+t.dwLowDateTime;};
    return (toTicks(k)+toTicks(u))/1e4;
}
static size_t privatePages(HANDLE h){
    static vector<ULONG_PTR> storage(65536);
    for(int i=0;i<4;i++){
        auto p=reinterpret_cast<PSAPI_WORKING_SET_INFORMATION*>(storage.data());
        if(QueryWorkingSet(h,p,DWORD(storage.size()*sizeof(ULONG_PTR)))){
            size_t pages=0;
            for(size_t n=0;n<p->NumberOfEntries;n++)pages+=!p->WorkingSetInfo[n].Shared;
            SYSTEM_INFO sys{};GetSystemInfo(&sys);return pages*sys.dwPageSize;
        }
        check(GetLastError()==ERROR_BAD_LENGTH,"working set");
        storage.resize(max<size_t>(p->NumberOfEntries+4096,storage.size()*2));
    }
    throw runtime_error("working set too large");
}
struct Instance {
    PROCESS_INFORMATION pi{};
    HWND host=nullptr;
    HANDLE handle()const{return pi.hProcess;}
    HWND window(const wchar_t* caption)const{
        HWND h=nullptr;
        while((h=FindWindowExW(nullptr,h,nullptr,caption))){
            DWORD owner{};GetWindowThreadProcessId(h,&owner);
            if(owner==pi.dwProcessId)return h;
        }
        return nullptr;
    }
    double launch(bool silent){
        STARTUPINFOW st{};st.cb=sizeof(st);
        if(!desktop.empty())st.lpDesktop=desktop.data();
        wstring args=L"\""+exe+L"\""+(silent?L" --tray":L"");
        auto start=Clock::now();
        check(CreateProcessW(exe.c_str(),args.data(),nullptr,nullptr,FALSE,0,nullptr,dir.c_str(),&st,&pi),"CreateProcess");
        while(ms(start)<8000){
            host=window(L"Restly.Host");
            if(host){
                DWORD_PTR ok=0;
                if(SendMessageTimeoutW(host,WM_APP+4,0,0,SMTO_ABORTIFHUNG,2000,&ok) && (ok||!desktop.empty()))
                    return ms(start);
            }
            check(WaitForSingleObject(handle(),1)==WAIT_TIMEOUT,"another instance or early exit");
        }
        throw runtime_error("host/tray readiness timeout");
    }
    void close(){
        if(!handle())return;
        if(!host)host=window(L"Restly.Host");
        if(host)PostMessageW(host,WM_CLOSE,0,0);
        bool ok=WaitForSingleObject(handle(),6000)==WAIT_OBJECT_0;
        if(!ok){TerminateProcess(handle(),1);WaitForSingleObject(handle(),3000);}
        DWORD code{};GetExitCodeProcess(handle(),&code);
        CloseHandle(pi.hThread);CloseHandle(handle());pi={};host=nullptr;
        check(ok&&!code,"application exit");
    }
    ~Instance(){try{close();}catch(...){}}
    HWND show(){
        SendMessageW(host,WM_APP+1,0,0);
        HWND w=window(L"小憩 Restly");
        check(w&&IsWindowVisible(w),"settings did not open");return w;
    }
};
struct Record {
    double elapsed,cpu,ws,priv,commit;
    DWORD handles,gdi,user;
};
struct Log {
    HANDLE h;
    FILE* out=nullptr;
    Clock::time_point born=Clock::now();
    Log(HANDLE process,const wstring& name):h(process){
        out=_wfopen((dir+name+L".csv").c_str(),L"wb");
        check(out,"csv");
        fputs("phase,index,elapsed_ms,cpu_ms,private_working_set_MiB,working_set_MiB,private_bytes_MiB,handles,gdi,user,logical_cpu_count\n",out);
    }
    Record take(const char* phase,int i=0,bool print=true){
        PROCESS_MEMORY_COUNTERS_EX info{};info.cb=sizeof(info);
        DWORD handles{};
        check(GetProcessMemoryInfo(h,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&info),sizeof(info))&&GetProcessHandleCount(h,&handles),"memory");
        Record r{ms(born),cpuTime(h),info.WorkingSetSize/1048576.,privatePages(h)/1048576.,info.PrivateUsage/1048576.,handles,
            GetGuiResources(h,GR_GDIOBJECTS),GetGuiResources(h,GR_USEROBJECTS)};
        fprintf(out,"%s,%d,%.3f,%.4f,%.4f,%.4f,%.4f,%lu,%lu,%lu,%lu\n",phase,i,r.elapsed,r.cpu,r.priv,r.ws,r.commit,
            r.handles,r.gdi,r.user,cores);fflush(out);
        if(print)printf("%s %d  privateWS %.2f  WS %.2f  committed %.2f MiB   handles %lu GDI %lu USER %lu\n",
            phase,i,r.priv,r.ws,r.commit,r.handles,r.gdi,r.user);
        return r;
    }
    ~Log(){if(out)fclose(out);}
};
static void delta(const char* name,Record a,Record b){
    printf("%s: %.2f ms process / %.2f ms real, %.5f%% total CPU (%.3f%% of a core)\n",name,b.cpu-a.cpu,b.elapsed-a.elapsed,
        100*(b.cpu-a.cpu)/(b.elapsed-a.elapsed)/cores,100*(b.cpu-a.cpu)/(b.elapsed-a.elapsed));
}
static void idle(Instance& app){
    Log log(app.handle(),L"idle");
    Record start{};
    for(int i=0;i<=720;i++){
        auto due=log.born+chrono::seconds(i);
        while(Clock::now()<due){
            auto left=chrono::duration_cast<chrono::milliseconds>(due-Clock::now()).count();
            check(WaitForSingleObject(app.handle(),DWORD(max<long long>(1,left)))==WAIT_TIMEOUT,"idle exit");
        }
        auto r=log.take(i<120?"warm":"idle",i,i%60==0);
        if(i==120)start=r;
        if(i==720)delta("10 min tray",start,r);
    }
}
static void warm(){
    vector<double> values;
    FILE* f=_wfopen((dir+L"startup.csv").c_str(),L"wb");
    check(f,"startup.csv");fputs("trial,milliseconds,icon_rectangle\n",f);
    for(int i=0;i<=20;++i){
        Instance app;
        double time=app.launch(true);
        NOTIFYICONIDENTIFIER id{};id.cbSize=sizeof(id);id.hWnd=app.host;id.uID=1;
        RECT r{};bool icon=SUCCEEDED(Shell_NotifyIconGetRect(&id,&r));
        fprintf(f,"%d,%.3f,%d\n",i,time,int(icon));fflush(f);
        if(i)values.push_back(time);else printf("First run %.2f ms, tray rectangle %s\n",time,icon?"yes":"not available");
        check(!app.window(L"小憩 Restly"),"tray should not open settings");
        app.close();Sleep(200);
    }
    fclose(f);sort(values.begin(),values.end());
    printf("20 launches: median %.3f ms, p95 %.3f ms\n",(values[9]+values[10])/2,values[18]);
}
static HWND trayMenu(Instance& app){
    SendMessageW(app.host,WM_APP+2,0,WM_CONTEXTMENU);
    HWND h=app.window(L"小憩 · 托盘");
    check(h&&IsWindowVisible(h),"tray menu");
    return h;
}
static void menuClick(HWND menu,int y){
    RECT r{};GetClientRect(menu,&r);
    const auto xy=MAKELPARAM(MulDiv(100,r.right,300),MulDiv(y,r.right,300));
    SendMessageW(menu,WM_LBUTTONDOWN,MK_LBUTTON,xy);
    SendMessageW(menu,WM_LBUTTONUP,0,xy);
}
static void pauseTest(Instance& app){
    // 真实一分钟周期。只给测试桌面的小憩发送菜单点击，手动提前恢复。
    Log log(app.handle(),L"pause");
    auto pending=[&](){return app.window(L"小憩 · 提醒")!=nullptr;};
    auto period=[&](const char* phase,int seconds){
        const auto start=Clock::now();
        auto a=log.take(phase);
        for(int i=1;i<=seconds;++i){
            while(ms(start)<i*1000.){
                DWORD left=DWORD(max(1.,i*1000.-ms(start)));
                check(WaitForSingleObject(app.handle(),left)==WAIT_TIMEOUT,"process exited early");
            }
            check(!pending(),"early notification");
            auto b=log.take(phase,i,i==seconds);
            if(i==seconds)delta(phase,a,b);
        }
    };
    period("active",15);
    HWND menu=trayMenu(app);
    auto paused=Clock::now();
    menuClick(menu,103);
    restly::Config config;
    check(restly::loadConfig(dir+restly::configName,config)==restly::Load::ok&&config.options.until>0,"pause failed");
    check(!app.window(L"小憩 · 托盘"),"pause menu still open");
    period("paused",30);
    menu=trayMenu(app);
    double frozen=ms(paused);
    menuClick(menu,103);
    check(restly::loadConfig(dir+restly::configName,config)==restly::Load::ok&&!config.options.until,"resume failed");
    check(!app.window(L"小憩 · 托盘"),"resume menu still open");
    period("resumed",40);
    while(!pending()&&ms(log.born)<frozen+62000)Sleep(6);
    const double elapsed=ms(log.born);
    check(pending(),"missed first notification after resume");
    printf("Pause %.2f ms, arrival %.2f ms since ready, active %.2f ms\n",frozen,elapsed,elapsed-frozen);
    check(elapsed-frozen>=59500&&elapsed-frozen<=61500,"timer did not freeze during pause");
    log.take("arrived");
    puts("PASS manual pause, resume and remaining active time");
}
static void notification(Instance& app){
    Log log(app.handle(),L"notification");
    auto a=log.take("before");
    menuClick(trayMenu(app),183);
    HWND card=app.window(L"小憩 · 提醒");check(card,"immediate card");
    auto b=log.take("open");
    for(int i=1;i<=13;++i){
        Sleep(1000);
        auto n=log.take("card",i,i==1||i==6||i==12);
        if(i==6)delta("cat on card",b,n);
    }
    check(!app.window(L"小憩 · 提醒"),"timeout");
    auto c=log.take("dismissed");delta("complete notification",a,c);
    Sleep(3000);log.take("after");
}
static void routine(Instance& app){
    // 先打开设置再收起。缩短测试副本的周期，按真实时钟等待十轮卡片自动收起。
    HWND win=app.show();
    Log log(app.handle(),L"routine");
    bool visible=false;
    int count=0,closed=0;
    double appeared=0;
    Record first{};
    for(int i=0;i<=655;++i){
        while(ms(log.born)<i*1000.){
            const DWORD left=DWORD(max(1.,i*1000.-ms(log.born)));
            check(WaitForSingleObject(app.handle(),left)==WAIT_TIMEOUT,"routine exit");
        }
        if(i==5){
            SendMessageW(win,WM_CLOSE,0,0);
            check(!app.window(L"小憩 Restly"),"routine settings did not close");
        }
        HWND card=app.window(L"小憩 · 提醒");
        const bool showing=card && IsWindowVisible(card);
        auto r=log.take(i<5?"settings":i<55?"settling":showing?"alert":"tray",i,i==0||i%60==55);
        if(i==55)first=r;
        if(showing&&!visible){
            appeared=r.elapsed;
            ++count;
            const double lag=appeared-count*60000.;
            check(lag>=-1500 && lag<=2500,"unexpected regular reminder time");
        }else if(!showing&&visible){
            ++closed;
            const double duration=r.elapsed-appeared;
            printf("Round %d first seen %.2f s, gone by %.2f s (1 s samples)\n",count,appeared/1000.,r.elapsed/1000.);
            check(duration>=10500 && duration<=14500,"automatic dismissal time");
        }
        visible=showing;
        if(i==655)delta("10 min routine",first,r);
    }
    check(count==10 && closed==10,"routine reminder count");
    puts("PASS 10 scheduled notifications and automatic dismissals");
}
static void windows(Instance& app,bool quick){
    Log log(app.handle(),quick?L"quick":L"windows");
    Sleep(250);log.take("before");
    auto begin=Clock::now();
    auto win=app.show();
    printf("First settings %.2f ms\n",ms(begin));
    Sleep(600);
    auto a=log.take("window");Sleep(quick?6000:30000);
    auto b=log.take("animated");delta("home",a,b);
    SendMessageW(win,WM_CLOSE,0,0);Sleep(150);
    check(!app.window(L"小憩 Restly"),"window did not close");
    auto c=log.take("closed");
    Sleep(quick?1800:60000);
    auto d=log.take("after");delta("tray after closing",c,d);
    if(quick)return;
    for(int i=1;i<=50;i++){
        auto main=app.show();Sleep(320);
        log.take("reopen",i,false);
        SendMessageW(main,WM_CLOSE,0,0);
        Sleep(210);
        log.take("reclose",i,i%10==0);
    }
    Sleep(60000);log.take("settled");
}
int wmain(int argc,wchar_t** argv){
    setvbuf(stdout,nullptr,_IONBF,0);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const wstring mode=argc>1?argv[1]:L"quick";
    const bool preview=argc>2&&wstring(argv[argc-1])==L"--preview";
    if(preview)--argc;
    const wchar_t* sourceExe=preview?L"work\\native\\preview\\Restly.exe":L"work\\native\\Restly.exe";
    if(argc>=4&&wstring(argv[argc-2])==L"--source"){sourceExe=argv[argc-1];argc-=2;}
    const bool isolate=mode==L"windows"||mode==L"quick"||mode==L"notification"||mode==L"pause"||mode==L"routine";
    if(!isolate && mode!=L"startup" && mode!=L"idle"){puts("measure [quick | startup | idle | windows | notification | pause | routine]");return 2;}
    if(auto mutex=OpenMutexW(SYNCHRONIZE,FALSE,preview?L"Local\\Restly.Seaside.DesktopTrial.1":L"Local\\Restly.Seaside.1.BF12DAB9")){
        CloseHandle(mutex);puts("An existing instance was left untouched.");return 2;
    }
    cores=GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    wchar_t buf[4096]{};
    GetFullPathNameW(preview?L"work\\native\\bench-preview\\":L"work\\native\\bench\\",4096,buf,nullptr);
    dir=buf;CreateDirectoryW(dir.c_str(),nullptr);
    exe=dir+L"Restly.exe";
    auto original=GetThreadDesktop(GetCurrentThreadId());HDESK desk{};
    int error=0;
    try{
        check(CopyFileW(sourceExe,exe.c_str(),FALSE),"test copy");
        const wstring settings=dir+restly::configName;
        if(isolate){
            desktop=L"RestlyBench-"+to_wstring(GetCurrentProcessId());
            desk=CreateDesktopW(desktop.c_str(),nullptr,nullptr,0,GENERIC_ALL,nullptr);
            check(desk&&SetThreadDesktop(desk),"isolation");
            restly::Config opts;opts.options.idle=opts.options.full=false;
            if(mode==L"pause")opts.schedule.find(1)->interval=1;
            if(mode==L"routine"){
                opts.schedule.find(1)->interval=opts.schedule.find(2)->interval=1;
                opts.schedule.find(3)->interval=2;
            }
            check(restly::saveConfig(settings,opts),"test settings");
        }else{
            check(DeleteFileW(settings.c_str())||GetLastError()==ERROR_FILE_NOT_FOUND,"remove dedicated test preferences");
        }
        printf("%lu logical processors; monitors %d; DPI %u\n",cores,GetSystemMetrics(SM_CMONITORS),GetDpiForSystem());
        if(mode==L"startup")warm();
        else{
            Instance app;double time=app.launch(true);
            printf("Ready %.3f ms\n",time);
            if(mode==L"notification")notification(app);
            else if(mode==L"pause")pauseTest(app);
            else if(mode==L"routine")routine(app);
            else if(isolate)windows(app,mode==L"quick");else idle(app);
            app.close();
        }
        if(!isolate)check(GetFileAttributesW(settings.c_str())==INVALID_FILE_ATTRIBUTES,"first run wrote configuration");
    }catch(const exception& ex){fprintf(stderr,"FAIL %s, last error %lu\n",ex.what(),GetLastError());error=1;}
    if(desk){SetThreadDesktop(original);CloseDesktop(desk);}
    return error;
}
