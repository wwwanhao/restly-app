#include "platform.hpp"
#include "startup.hpp"
#include <cstdio>
#include <vector>
using namespace restly;
#define CHECK(expr) do{if(!(expr)){std::fprintf(stderr,"FAIL %s at %d\n",#expr,__LINE__);return 1;}}while(0)

int wmain(){
    auto now=utcTime();
    for(int m:{0,1,30,720,1420,1439}){
        Ms at=localEnd(now,m);
        CHECK(at>now&&at<=now+day+2*60*minute);
        CHECK(minuteOfDay(at)==m);
    }
    auto evening=localEnd(now,21*60+45);
    auto morning=localEnd(evening,8*60);
    {
        // 固定两项与每分钟一次的喝水一起到达。整组延后后同分钟不得再次报喝水。
        const Ms at=localEnd(morning,21*60+55);
        for(int sec=0;sec<60;++sec){
            Schedule s;Timeline c;Options p;
            s.find(1)->interval=1;
            s.find(2)->daily=s.find(3)->daily={21*60+55};
            s.restart(0);
            Ms left=minute-sec*second,start=at-left;
            sampleActivity(c,s,p,0,0,start,0);
            sampleActivity(c,s,p,left,start,at,0);
            auto ids=s.collect(c.active);
            CHECK(ids==Ids({2,3,1}));
            sampleActivity(c,s,p,left+second,at,at+second,0);
            s.defer(ids,c.active);
            const Ms promise=at+5*minute+second;
            const auto rounds=s.forecast();
            CHECK(rounds[0].later&&rounds[0].ids==ids&&s.calendar.atWall(rounds[0].at)==promise);
            CHECK(s.calendar.atWall(rounds[1].at)==at+6*minute+sec*second);
            for(int skew:{-1,1}){
                auto probe=s;
                auto later=c;
                sampleActivity(later,probe,p,left+2*second+skew,at+second,at+2*second,0);
                CHECK(probe.next().ids==ids);
                CHECK(probe.forecast()[1].at==7*minute);
                probe.skipNext(later.active);
                CHECK(probe.next().at==7*minute&&probe.undo(later.active)&&probe.next().ids==ids);
            }
            sampleActivity(c,s,p,promise-start-1,at+second,promise-1,0);
            CHECK(s.collect(c.active).empty());
            sampleActivity(c,s,p,promise-start,promise-1,promise,0);
            CHECK(s.collect(c.active)==ids);
            sampleActivity(c,s,p,at+6*minute-1-start,promise,at+6*minute-1,0);
            CHECK(s.collect(c.active).empty());
            sampleActivity(c,s,p,7*minute,at+6*minute-1,start+7*minute,0);
            CHECK(s.collect(c.active)==Ids({1}));
        }
    }
    {
        // 21:38:37 启动，固定 22:08 和两个 22:08:37 的间隔应只显示一次。
        const Ms at=localEnd(morning,22*60+8),start=at-30*minute+37*second;
        Schedule s;Timeline c;Options p;
        s.find(3)->daily={22*60+8,23*60+30};
        sampleActivity(c,s,p,0,0,start,0);
        auto f=s.forecast();
        CHECK(f[0].ids==Ids({3,1,2})&&f[0].at==at-start&&f[1].at==60*minute);
        auto early=s;early.consume(f[0]);
        CHECK(early.next().at==60*minute&&early.find(3)->due==at+82*minute);
        s.skipNext(0);CHECK(s.next().at==60*minute);
        CHECK(s.undo(second)&&s.find(1)->due==30*minute&&s.next().ids==Ids({3,1,2}));
        sampleActivity(c,s,p,at-start+42,start,at+42,0);
        CHECK(s.collect(c.active)==Ids({3,1,2})&&s.find(1)->due==60*minute);
        sampleActivity(c,s,p,30*minute,at+42,at+37*second,0);
        CHECK(s.collect(c.active).empty());
        auto protectedLater=s;
        protectedLater.find(3)->daily={22*60+13};
        protectedLater.find(3)->reset(c.active,at+37*second);
        protectedLater.defer({1},c.active);
        CHECK(protectedLater.next().ids==Ids({3}));
        CHECK(protectedLater.forecast()[1].ids==Ids({1})&&protectedLater.forecast()[1].at==35*minute);
    }
    {
        Schedule s;
        auto &water=*s.find(1);
        water.daily={8*60,8*60+2,8*60+7,8*60+30,22*60+3};
        Options p; Timeline c;
        sampleActivity(c,s,p,0,0,morning-minute,0);
        CHECK(s.next().ids==Ids({1})&&s.next().at==minute);
        sampleActivity(c,s,p,minute,morning-minute,morning,0);
        CHECK(s.collect(c.active)==Ids({1}));
        s.defer({1},c.active);
        auto plan=s.forecast();
        CHECK(plan[0].at==3*minute&&!plan[0].later);
        CHECK(plan[1].at==6*minute&&plan[1].later&&plan[2].at==8*minute);
        s.skipNext(c.active);
        CHECK(s.next().at==6*minute&&s.undo(c.active)&&s.next().at==3*minute);
        sampleActivity(c,s,p,2*minute,morning,morning+minute,Locked);
        sampleActivity(c,s,p,9*minute,morning+minute,morning+8*minute,0);
        CHECK(s.collect(c.active).empty()&&s.next().at==24*minute);
        CHECK(water.snooze==0);
        p.quiet=true;
        s.restart(0);c=Timeline{};
        sampleActivity(c,s,p,0,0,evening,0);
        CHECK(s.next().at==15*minute&&s.next().ids==Ids({1}));
        s.setEnabled(1,false,0);
        CHECK(s.next().ids==Ids({2}));
        s.setEnabled(1,true,0);
        CHECK(s.next().at==15*minute);
        s.restart(0);c=Timeline{};p.quiet=false;
        sampleActivity(c,s,p,0,0,morning,0);
        sampleActivity(c,s,p,30*minute,morning,morning+30*minute,0);
        CHECK(s.collect(c.active)==Ids({1,2}));
        CHECK(s.collect(c.active).empty());
    }
    CHECK(projectTime(evening,30*minute,22*60,8*60)==morning+15*minute);
    {
        Timeline c;Schedule s;Options p;p.quiet=true;
        for(auto &t:s.items)t.on=t.id==3;
        auto &stand=*s.find(3);
        stand.daily={8*60,22*60+15};
        sampleActivity(c,s,p,0,0,evening,0);
        auto f=s.forecast();
        CHECK(f.size()==3&&f[0].at==15*minute&&f[1].at>f[0].at&&f[2].at>f[1].at);
        sampleActivity(c,s,p,15*minute,evening,evening+15*minute,Quiet);
        sampleActivity(c,s,p,615*minute+45,evening+15*minute,morning+45,0);
        CHECK(s.collect(c.active)==Ids({3}));
        CHECK(s.collect(c.active).empty());
        p.quiet=false;p.until=morning+2*minute;
        stand.daily={481,482,483};
        stand.reset(c.active,morning+45);
        sampleActivity(c,s,p,616*minute,morning+45,morning+minute,Manual);
        sampleActivity(c,s,p,617*minute+30,morning+minute,morning+2*minute+30,0);
        CHECK(s.collect(c.active)==Ids({3}));
        CHECK(stand.due==morning+3*minute);
    }
    CHECK(projectTime(evening+30*minute,15*minute,22*60,8*60)==morning+15*minute);
    CHECK(projectTime(morning,5*minute,8*60,9*60)==localEnd(morning,9*60)+5*minute);
    CHECK(projectTime(morning,0,9*60,18*60)==morning);
    CHECK(projectTime(evening,15*minute,22*60,8*60)==morning);
    CHECK(projectTime(evening+15*minute,0,22*60,8*60)==morning);
    // 21:30 起算，最后一次计时器采样比 22:00 安静边界迟 42 ms。
    Timeline atNight;Schedule regular;
    Options night;night.quiet=true;night.resetAfterAway=false;
    const Ms quietStart=evening+15*minute;
    CHECK(resumeTime(night,quietStart)==morning);
    CHECK(resumeTime(night,quietStart+25*minute)==morning);
    CHECK(resumeTime(night,morning)==morning);
    sampleActivity(atNight,regular,night,0,0,evening-15*minute,0);
    sampleActivity(atNight,regular,night,30*minute+42,evening-15*minute,quietStart+42,Quiet);
    CHECK(atNight.active==30*minute);
    sampleActivity(atNight,regular,night,500*minute,quietStart+42,morning-minute,Quiet|Locked);
    sampleActivity(atNight,regular,night,630*minute,morning-minute,morning,Locked);
    sampleActivity(atNight,regular,night,650*minute,morning,morning+20*minute,0);
    CHECK(regular.collect(atNight.active)==Ids({1,2}));
    CHECK(regular.collect(atNight.active).empty() && regular.next().at==60*minute);
    // 21:45 剩 15 分钟时手动暂停，22:15 到期仍处于安静时段。
    Timeline overlap;Schedule remaining;
    sampleActivity(overlap,remaining,night,0,0,evening-15*minute,0);
    sampleActivity(overlap,remaining,night,15*minute,evening-15*minute,evening,Manual);
    sampleActivity(overlap,remaining,night,30*minute,evening,quietStart,Manual|Quiet);
    sampleActivity(overlap,remaining,night,45*minute,quietStart,quietStart+15*minute,Quiet);
    sampleActivity(overlap,remaining,night,630*minute,quietStart+15*minute,morning,0);
    CHECK(overlap.active==15*minute && remaining.collect(overlap.active).empty());
    sampleActivity(overlap,remaining,night,645*minute,morning,morning+15*minute,0);
    CHECK(remaining.collect(overlap.active)==Ids({1,2}));
    // 进入暂停前已错过的旧轮次不可集中补发。凌晨启动也不消耗暂停期间的计时。
    Timeline late;Schedule missed;
    sampleActivity(late,missed,night,0,0,evening-16*minute,0);
    sampleActivity(late,missed,night,31*minute+99,evening-16*minute,quietStart+99,Quiet);
    sampleActivity(late,missed,night,631*minute,quietStart+99,morning,0);
    CHECK(missed.collect(late.active).empty() && missed.next().at==60*minute);
    Timeline startup;Schedule fresh;
    sampleActivity(startup,fresh,night,12345,0,morning-minute,Quiet);
    sampleActivity(startup,fresh,night,minute+12345,morning-minute,morning,0);
    CHECK(startup.active==0 && fresh.next().at==30*minute);
    CHECK(parseTime(L"9:07")==547&&parseTime(L"0907")==547&&parseTime(L"9：07")==547);
    CHECK(parseTime(L"24:00")==-1&&parseTime(L"09:60")==-1&&parseTime(L"9:7")==-1);
    std::vector<int> times;
    CHECK(parseDaily(L"15:30，9：07  0000、23:59",times)&&dailyLabel(times)==L"00:00  09:07  15:30  23:59");
    CHECK(!parseDaily(L"9:07,0907",times)&&!parseDaily(L"24:00",times)&&!parseDaily(L" ",times));
    {
        Timeline c;Schedule s;Options p;
        s.find(3)->daily={8*60+29,8*60+35,10*60};
        sampleActivity(c,s,p,0,0,morning,0);
        sampleActivity(c,s,p,28*minute,morning,morning+28*minute,Idle,10*minute);
        sampleActivity(c,s,p,29*minute,morning+28*minute,morning+29*minute,Idle|Locked,11*minute);
        sampleActivity(c,s,p,40*minute,morning+29*minute,morning+40*minute,0);
        CHECK(s.find(1)->due==30*minute&&s.find(2)->due==58*minute);
        CHECK(s.find(3)->due==morning+120*minute);
        CHECK(s.collect(c.active).empty());
        sampleActivity(c,s,p,41*minute,morning+40*minute,morning+42*minute,Locked);
        sampleActivity(c,s,p,42*minute,morning+42*minute,morning+43*minute,0);
        CHECK(s.find(2)->due==58*minute);
        for(auto& t:s.items)t.on=t.fixed();
        p.quiet=true;p.from=8*60;p.to=12*60;
        sampleActivity(c,s,p,42*minute,morning+43*minute,morning+43*minute,Quiet);
        CHECK(s.next().ids.empty()&&s.forecast().empty());
    }
    {
        InputGate g;
        CHECK(!g.hold(3000,2999,0));
        CHECK(!g.hold(3400,3350,600)&&!g.hold(3700,3680,300));
        CHECK(g.hold(4000,3990,0)&&g.hold(4500,3990,-500)&&!g.hold(4600,3990,-600));
        for(int i=0;i<102;++i)CHECK(g.hold(5000+200*i,4999+200*i,400-200*i)==(i>=2));
        CHECK(!g.hold(25400,25399,-20000));
    }
    CHECK(parseNumber(L"0",1,720)==-1&&parseNumber(L" 720 ",1,720)==720);
    CHECK(duration(1)==L"00:01"&&duration(60000)==L"01:00"&&duration(3600*second)==L"01:00:00");
    // 主屏、副屏在左、上方、右边，含工作区四边的不同任务栏。
    RECT work[]={{0,0,1920,1032},{-2490,-50,0,1390},{32,-1220,1970,0},{1920,48,3310,812},{0,0,1024,688}};
    int total=0;
    for(auto r:work)for(int dpi:{96,120,144,168,192,240,288,384}){
        for(auto size:{SIZE{392,185},SIZE{392,512},SIZE{842,540},SIZE{300,515},SIZE{494,480}}){
            auto scale=fitScale(r,size.cx,size.cy,dpi);
            CHECK(scale>0&&scale<=dpi/96.);
            int w=int(std::round(size.cx*scale)),h=int(std::round(size.cy*scale));
            auto p=anchorBottom(r,w,h,int(std::round(18*scale)));
            CHECK(p.x>=r.left&&p.y>=r.top&&p.x+w<=r.right&&p.y+h<=r.bottom);
            ++total;
        }
    }
    RECT display{-1920,-40,0,1040};
    CHECK(fillsMonitor(display,display));
    CHECK(fillsMonitor({-1921,-41,1,1041},display));
    CHECK(!fillsMonitor({-1920,-40,0,992},display));
    CHECK(!fillsMonitor({0,0,1920,1080},display));
    CHECK(!fillsMonitor({-1700,-5,-10,1020},display));
    std::printf("PASS time fields, local day boundary, fullscreen and %d monitor/DPI placements\n",total);

    CHECK(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)));
    // 仅使用项目测试目录，不访问或更改系统启动目录。
    {
        login::ComPtr<IFileOpenDialog> picker;
        CHECK(login::preparePicker(picker));
        FILEOPENDIALOGOPTIONS flags{};
        DWORD expected=FOS_FORCEFILESYSTEM|FOS_FILEMUSTEXIST|FOS_PATHMUSTEXIST|FOS_NOCHANGEDIR|FOS_DONTADDTORECENT|FOS_NODEREFERENCELINKS;
        CHECK(SUCCEEDED(picker->GetOptions(&flags))&&(flags&expected)==expected);
        std::puts("PASS native file picker setup and flags without showing a dialog");
    }
    const Str base=login::folderOf(modulePath())+L"\\路径 测试 "+num(GetCurrentProcessId());
    auto second=base+L"\\第二份";
    CHECK(CreateDirectoryW(base.c_str(),nullptr)&&CreateDirectoryW(second.c_str(),nullptr));
    const Str file=base+L"\\test.lnk",target=base+L"\\Restly.exe",alternate=second+L"\\Restly.exe";
    CHECK(CopyFileW(modulePath().c_str(),target.c_str(),TRUE));
    CHECK(CopyFileW(target.c_str(),alternate.c_str(),TRUE));
    CHECK(login::validTarget(target)&&login::validTarget(alternate));
    CHECK(!login::validTarget(modulePath())&&!login::validTarget(base));
    auto start=login::inspect(file);
    CHECK(start.state==login::State::Off);
    CHECK(!login::change(file,start,modulePath()));
    CHECK(login::change(file,start,target));
    auto linked=login::inspect(file);
    CHECK(linked.state==login::State::On&&linked.target==target);
    CHECK(!login::change(file,start,target));
    CHECK(login::change(file,linked,alternate));
    auto moved=login::inspect(file);
    CHECK(moved.state==login::State::On&&moved.target==alternate);
    CHECK(!login::change(file,linked,L"")&&!login::change(file,linked,target));
    CHECK(!login::change(file,moved,base+L"\\missing\\Restly.exe")&&login::inspect(file)==moved);
    CHECK(DeleteFileW(alternate.c_str()));
    CHECK(login::inspect(file)==moved);
    HANDLE invalid=CreateFileW(alternate.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    CHECK(invalid!=INVALID_HANDLE_VALUE&&CloseHandle(invalid));
    CHECK(!login::validTarget(alternate)&&!login::change(file,moved,alternate));
    CHECK(DeleteFileW(alternate.c_str()));
    CHECK(login::change(file,moved,L""));
    CHECK(login::inspect(file)==start);
    {
        login::Link other;
        CHECK(other.create()&&SUCCEEDED(other.link->SetPath(target.c_str()))&&
              SUCCEEDED(other.link->SetArguments(L"--tray"))&&SUCCEEDED(other.file->Save(file.c_str(),FALSE)));
    }
    auto foreign=login::inspect(file);
    CHECK(foreign.state==login::State::Other&&!login::change(file,foreign,L"")&&!login::change(file,start,target));
    CHECK(DeleteFileW(file.c_str())&&DeleteFileW(target.c_str()));
    CHECK(RemoveDirectoryW(second.c_str())&&RemoveDirectoryW(base.c_str()));
    CoUninitialize();
    std::puts("PASS binding, replacement, stale confirmation, missing target, foreign shortcut under work/native");
    return 0;
}
