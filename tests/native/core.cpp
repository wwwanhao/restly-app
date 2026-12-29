#include "config.hpp"
#include "schedule.hpp"
#include <cstdio>
#include <cstdlib>
using namespace restly;
#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#condition); return 1; } } while(false)
int main() {
    const Options initial;
    CHECK(!initial.sound&&initial.tone==1&&initial.volume==45);
    Schedule s;
    CHECK(s.collect(30*minute-1).empty());
    CHECK(s.collect(30*minute)==Ids({1,2}));
    CHECK(s.collect(30*minute).empty());
    CHECK(s.collect(60*minute)==Ids({1,2,3}));
    CHECK(s.collect(301*minute)==Ids({1,2,3}));
    CHECK(s.collect(301*minute).empty());
    s.restart(0);
    s.collect(60*minute);
    s.defer({1,2},60*minute);
    CHECK(s.collect(65*minute-1).empty());
    CHECK(s.collect(65*minute)==Ids({1,2}));
    CHECK(s.collect(90*minute)==Ids({1,2}));
    s.defer({1,4},115*minute);
    CHECK(s.collect(120*minute)==Ids({1,2,3}));
    CHECK(s.collect(120*minute).empty());
    {
        // 同组 1 / 5 / 30 分钟，15:00:10 整体延后，不在 15:01 或 15:05 提前弹。
        Schedule mixed;
        mixed.find(1)->interval=1;
        mixed.find(2)->interval=5;
        mixed.find(3)->interval=30;
        mixed.restart(0);
        CHECK(mixed.collect(30*minute)==Ids({1,2,3}));
        mixed.defer({1,2,3},30*minute+10*second);
        auto plan=mixed.forecast();
        CHECK(plan.front().at==35*minute+10*second && plan.front().ids==Ids({1,2,3}));
        CHECK(mixed.collect(35*minute).empty());
        CHECK(mixed.collect(35*minute+10*second)==Ids({1,2,3}));
        CHECK(mixed.next().at==36*minute && mixed.find(2)->due==40*minute && mixed.find(3)->due==60*minute);
        mixed.defer({1},35*minute+11*second);
        mixed.defer({1},35*minute+58*second);
        CHECK(mixed.collect(40*minute+11*second)==Ids({2}));
        CHECK(mixed.collect(40*minute+58*second)==Ids({1}));
        CHECK(mixed.collect(41*minute).empty()); // 两秒后的同项常规拍并入，不重复响。
        CHECK(mixed.next().at==42*minute);
    }
    {
        // 6 分钟项比延后落点晚 30 秒时并入，晚 30 秒零 1 毫秒时保留。
        for(Ms delta:{0,1}){
            Schedule adjacent;
            adjacent.find(1)->interval=6;
            adjacent.restart(0);
            CHECK(adjacent.collect(6*minute)==Ids({1}));
            const Ms request=6*minute+30*second-delta;
            adjacent.defer({1},request);
            CHECK(adjacent.collect(request+5*minute-1).empty());
            CHECK(adjacent.collect(request+5*minute)==Ids({1}));
            CHECK(adjacent.next().at==(delta?12:18)*minute);
        }
        // 跳过下一轮后延后当前项，撤销不能使被覆盖的原节点复活。
        Schedule skip;
        skip.find(1)->interval=1;
        skip.restart(0);
        skip.skipNext(0);
        skip.defer({1},second);
        CHECK(!skip.undo(2*second));
        CHECK(skip.next().at==5*minute+second);
    }
    // 穷举全部可设置周期和多个点击时刻，逐个节点算出第一个有效常规时刻。
    for(int period=1;period<=720;period++){
        const Ms step=period*minute;
        for(Ms lag:{0,1,10000,29999,30000,30001,59999,119999}){
            Schedule single;
            single.items.resize(1);
            single.items[0].interval=period;
            single.restart(0);
            CHECK(single.collect(step)==Ids({1}));
            const Ms click=step+lag,promise=click+5*minute;
            single.collect(click);
            single.defer({1},click);
            Ms next=2*step;
            while(next<=promise+30*second)next+=step;
            const auto plan=single.forecast();
            CHECK(plan[0].at==promise && plan[0].later && plan[1].at==next && plan[2].at==next+step);
            CHECK(single.collect(promise-1).empty() && single.collect(promise)==Ids({1}));
            CHECK(single.collect(next-1).empty() && single.collect(next)==Ids({1}));
        }
    }
    s.restart(0);
    const auto rounds=s.forecast();
    CHECK(rounds.size()==3 && rounds[0].at==30*minute && rounds[1].ids==Ids({1,2,3}));
    CHECK(rounds[2].at==90*minute && s.next().at==30*minute);
    s.collect(30*minute); s.defer({2},30*minute);
    CHECK(s.next().later && s.next().ids==Ids({2}));
    for(auto& t:s.items)t.on=false;
    CHECK(s.forecast().empty());
    s=Schedule();
    s.skipNext(0);
    CHECK(s.next().at==60*minute);
    CHECK(s.undo(25*minute));
    CHECK(s.next().at==30*minute);
    s.skipNext(0);
    s.setEnabled(2,false,10*minute);
    CHECK(s.undo(15*minute));
    CHECK(s.collect(30*minute)==Ids({1}));
    s.defer({1},30*minute);
    s.skipNext(30*minute);
    CHECK(s.next().at==60*minute);
    CHECK(!s.undo(35*minute));
    CHECK(s.collect(60*minute)==Ids({1,3}));
    Timeline time;
    time.sample(1500,0);
    time.sample(1500+minute,Idle);
    time.sample(1500+2*minute,Idle|Locked);
    time.sample(1500+5*minute,Locked);
    time.sample(1500+7*minute,0);
    CHECK(time.active==minute);
    time.sample(1500+8*minute,0);
    CHECK(time.active==2*minute);
    CHECK(quietAt(22*60,8*60,1439) && quietAt(22*60,8*60,0));
    CHECK(!quietAt(22*60,8*60,8*60) && quietAt(600,690,601));
    CHECK(!quietAt(600,600,600));
    Config original;
    original.schedule.items.push_back({5,L"茶 & = \"☕\"",L"带=等号\n再写一行 %42。",17,5,true});
    original.options.quiet=true;
    original.options.ambient=false;
    original.options.until=12587600000;
    original.options.seconds=55;
    original.options.tone=5;original.options.volume=75;original.options.resetAfterAway=false;
    original.schedule.find(3)->daily={0,630,930,1439};
    const auto path=L"work/native/roundtrip.ini";
    CHECK(saveConfig(path,original));
    Config restored;
    CHECK(loadConfig(path,restored)==Load::ok);
    CHECK(restored.schedule.items.size()==5 && restored.schedule.find(5)->name==original.schedule.items[4].name);
    CHECK(restored.schedule.find(5)->note==original.schedule.items[4].note);
    CHECK(restored.schedule.next().at==17*minute);
    CHECK(!restored.options.ambient && restored.options.quiet && restored.options.seconds==55);
    CHECK(restored.options.until==12587600000);
    CHECK(restored.options.tone==5&&restored.options.volume==75&&!restored.options.resetAfterAway);
    CHECK(restored.schedule.find(3)->daily==original.schedule.find(3)->daily);
    for(int v:{-1,0,1,4,5,45,100,101}){
        Config test=original,read;
        test.options.volume=v;
        bool valid=v>=0&&v<=100;
        CHECK(file::unpack(file::pack(test),read)==valid);
        if(valid)CHECK(read.options.volume==v);
    }
    {
        auto tmp=original;
        for(auto invalid:std::vector<Ids>{{-1},{1440},{3,3},{3,1}}){
            tmp.schedule.find(3)->daily=invalid;
            CHECK(!saveConfig(path,tmp));
        }
        auto v1=file::pack(Config{});
        v1.replace(v1.find("version=2"),9,"version=1");
        v1.erase(v1.find("tone="),v1.find("idle=")-v1.find("tone="));
        while(v1.find("daily=")!=std::string::npos)v1.erase(v1.find("daily="),8);
        CHECK(file::unpack(v1,tmp)&&tmp.options.volume==45&&tmp.options.tone==1&&tmp.schedule.next().at==30*minute);
    }
    original.schedule.items[0].interval=0;
    CHECK(!saveConfig(path,original));
    CHECK(loadConfig(path,restored)==Load::ok && restored.schedule.items[0].interval==30);
    CHECK(loadConfig(L"work/native/no-such-config-7af2.ini",restored)==Load::missing);
    { FILE* f=std::fopen("work/native/corrupt.ini","wb"); CHECK(f);std::fputs("[Restly]\nversion=1\nbad:data\n",f);std::fclose(f); }
    CHECK(loadConfig(L"work/native/corrupt.ini",restored)==Load::invalid);
    CHECK(restored.schedule.items.size()==5);
    std::puts("PASS native schedule and storage");
}
