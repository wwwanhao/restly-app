#pragma once
#include <algorithm>
#include "calendar.hpp"
#include <string>
#include <vector>

namespace restly {
struct Task {
    int id;
    std::wstring name,note;
    int interval,icon;
    bool on;
    // 间隔项使用有效计时，固定项使用 UTC 毫秒。持久化只保留本地分钟列表。
    Ms due=0,snooze=0;
    std::vector<int> daily{};
    bool fixed()const{return !daily.empty();}
    void reset(Ms active,Ms wall){
        due=fixed()?(wall?nextDaily(daily,wall):0):active+interval*minute;
        snooze=0;
    }
    void advancePast(Ms through){
        if(due>through)return;
        if(fixed()){due=nextDaily(daily,through);return;}
        const Ms step=interval*minute;
        due+=((through-due)/step+1)*step;
    }
    // 延后承诺优先，同项在其后半分钟内的常规提醒也合并到这一轮。
    void respectSnooze(Ms margin=30*second){
        if(snooze&&!fixed())advancePast(snooze+margin);
    }
};

class Schedule {
public:
    Calendar calendar;
    std::vector<Task> items{
        {1,L"喝水",L"拿起手边的杯子，喝几口水吧。",30,0,true},
        {2,L"远眺护眼",L"看看窗外，让眼睛歇一会儿。",30,1,true},
        {3,L"起身活动",L"离开椅子，去窗边伸个懒腰吧。",60,2,true},
        {4,L"坐姿提醒",L"坐直一点，轻轻放松双肩。",45,3,false}
    };
    Schedule() { restart(0); }
    void restart(Ms now) {
        skipped.clear();
        for (auto &t:items)t.reset(now,calendar.wall);
    }
    void sync(Calendar next,bool suppressed,bool rebase=false,Ms eligibleFrom=0){
        calendar=next;
        const Ms cutoff=eligibleFrom>0?eligibleFrom-1:calendar.wall;
        for(auto& t:items)if(t.on&&t.fixed()){
            if(!t.due||rebase)t.due=nextDaily(t.daily,calendar.wall);
            if(suppressed||rebase){
                t.advancePast(cutoff);
                if(t.snooze<=cutoff)t.snooze=0;
            }
        }
        if(rebase)skipped.clear();
        if(skippedWall&&calendar.wall>=skippedWall){
            skipped.erase(std::remove_if(skipped.begin(),skipped.end(),[](const Point& p){return p.fixed;}),skipped.end());
        }
    }
    // 时间线以分钟显示。整点到达时，一起带上这一分钟内的常规间隔项，延后承诺不提前。
    bool joinsDaily(const Task& t,Ms activeAt,Ms wallAt)const{
        return t.on&&!t.fixed()&&!t.snooze&&t.due>activeAt&&t.due-activeAt<minute&&
            calendar.atWall(t.due)/minute==wallAt/minute;
    }
    // 只在一次批次中报告一项一次，常规周期从原截止点推进。
    Ids collect(Ms now) {
        Ids ids,intervals;
        const bool dailyNow=std::any_of(items.begin(),items.end(),[&](const Task& t){
            return t.on&&t.fixed()&&t.due&&t.due<=calendar.wall&&t.due/minute==calendar.wall/minute;
        });
        for(auto &t:items) {
            if(!t.on) continue;
            const Ms at=t.fixed()?calendar.wall:now;
            const bool regular=(t.due&&t.due<=at)||(dailyNow&&joinsDaily(t,now,calendar.wall));
            const bool deferred=t.snooze>0 && t.snooze<=at;
            if(regular)t.advancePast(std::max(at,t.due));
            if(deferred) t.snooze=0;
            if(regular||deferred)(t.fixed()?ids:intervals).push_back(t.id);
        }
        ids.insert(ids.end(),intervals.begin(),intervals.end());
        return ids;
    }
    Task* find(int id) {
        for(auto &t:items) if(t.id==id) return &t;
        return nullptr;
    }
    void defer(const Ids& ids, Ms now) {
        // 固定和间隔一起延后时，同一显示分钟内稍晚的间隔拍也并入承诺时刻。
        // 仅推进原有常规截止点，不提前兑现延后，也不从点击时重新起算。
        Ms margin=30*second;
        const Ms promise=calendar.wall+5*minute;
        if(calendar.atWall(now+5*minute)==promise){
            for(int id:ids)if(auto t=find(id);t&&t->on&&t->fixed()){
                margin=std::max(margin,minute-1-promise%minute);break;
            }
        }
        for(int id:ids) if(auto t=find(id); t&&t->on) {
            t->snooze=(t->fixed()?calendar.wall:now)+5*minute;
            t->respectSnooze(margin);
            if(!t->fixed()&&skippedAt<=t->snooze+margin)invalidate(id);
        }
    }
    struct Round {
        Ms at=INT64_MAX;
        Ids ids;
        bool later=false;
    };
    Round next() const {
        Round r,fixed;
        Ms firstDaily=INT64_MAX;
        for(const auto &t:items) {
            if(!t.on) continue;
            Ms at=t.due;
            if(t.fixed()&&(!at||calendar.excluded(at)))
                at=nextDaily(t.daily,std::max({at,calendar.wall,calendar.until-1}),calendar.from,calendar.to);
            if(t.fixed())firstDaily=std::min(firstDaily,at);
            if(t.snooze&&(!t.fixed()||!calendar.excluded(t.snooze)))at=std::min(at,t.snooze);
            if(at==INT64_MAX)continue;
            auto& group=t.fixed()?fixed:r;
            if(at<group.at)group={at,{},false};
            if(group.at==at){
                group.ids.push_back(t.id);
                group.later|=t.snooze==at;
            }
        }
        if(fixed.ids.empty())return r;
        const Ms fixedWall=fixed.at;
        fixed.at=calendar.atActive(fixedWall);
        // 同批延后分别由 UTC 和有效计时驱动。两次系统读数可能相差一个计时器刻度。
        // 统一等到较晚的一项，避免时间线因采样误差拆成两行。
        if(fixed.later&&r.later&&std::abs(fixed.at-r.at)<=15)
            fixed.at=r.at=std::max(fixed.at,r.at);
        if(fixed.at>r.at)return r;
        if(fixed.at==r.at){
            fixed.ids.insert(fixed.ids.end(),r.ids.begin(),r.ids.end());
            fixed.later|=r.later;
        }
        if(fixedWall==firstDaily){
            for(auto& t:items)if(joinsDaily(t,fixed.at,fixedWall))fixed.ids.push_back(t.id);
        }
        return fixed;
    }
    // 预览、提前提醒和跳过只推进这一组。跨安静时段时钟点仍取当地时间。
    void consume(const Round& r){
        for(int id:r.ids)if(auto t=find(id)){
            const Ms at=t->fixed()?calendar.atWall(r.at):r.at;
            t->advancePast(!t->fixed()&&!t->snooze?std::max(at,t->due):at);
            if(t->snooze<=at)t->snooze=0;
        }
    }
    std::vector<Round> forecast(int count=3) const {
        auto copy=*this;
        std::vector<Round> rounds;
        for(int i=0;i<count;++i) {
            auto r=copy.next();
            if(r.ids.empty()) break;
            rounds.push_back(r);
            copy.consume(r);
        }
        return rounds;
    }
    void setEnabled(int id,bool on,Ms now) {
        if(auto t=find(id)) {
            invalidate(id);
            t->on=on;t->reset(now,calendar.wall);
        }
    }
    void invalidate(int id) {
        skipped.erase(std::remove_if(skipped.begin(),skipped.end(),
            [=](const Point& p){return p.id==id;}),skipped.end());
    }
    void resetHealth(Ms now){
        for(int id:{2,3})if(auto t=find(id);t&&t->on&&!t->fixed()){
            invalidate(id);t->due=now+t->interval*minute;t->respectSnooze();
        }
    }
    Ms undoTime(Ms now) const { return !skipped.empty() && now<skippedAt ? skippedAt : 0; }
    void skipNext(Ms now) {
        auto r=next();
        if(undoTime(now) || r.ids.empty() || r.at<=now) return;
        skippedAt=r.at;skippedWall=calendar.atWall(r.at);
        skipped.clear();
        for(int id:r.ids) {
            auto t=find(id);
            skipped.push_back({id,t->due,t->snooze,t->fixed()});
        }
        consume(r);
    }
    bool undo(Ms now) {
        if(!undoTime(now))return false;
        for(auto &p:skipped) if(auto t=find(p.id);t && t->on){
            const Ms at=p.fixed?skippedWall:skippedAt;
            if(!p.fixed&&p.snooze!=at)t->due=p.due;
            if(p.fixed&&p.due<=at)t->due=at;
            if(p.snooze&&p.snooze<=at&&!t->snooze)t->snooze=p.snooze;
        }
        skipped.clear();
        return true;
    }
private:
    struct Point {int id; Ms due,snooze;bool fixed;};
    Ms skippedAt=0,skippedWall=0;
    std::vector<Point> skipped;
};
enum Pause : unsigned { Manual=1, Idle=2, Locked=4, Asleep=8, Full=16, Quiet=32 };
struct Timeline {
    Ms active=0,last=-1,awaySince=0;
    unsigned stopped=0;
    // 系统传入剔除睡眠的单调毫秒。暂停原因叠加时只冻结一次。
    void sample(Ms awake, unsigned reasons, Ms limit=INT64_MAX) {
        if(last>=0 && !stopped && awake>last) active+=std::min(awake-last,limit);
        last=awake;
        stopped=reasons;
    }
};
// 只在到期附近取最近输入时间，不监听键鼠内容。连续操作最多让本轮等 20 秒。
struct InputGate {
    Ms changes[3]{-1,-1,-1},since=-1;
    bool hold(Ms now,Ms lastInput,Ms left){
        if(left>2*second||lastInput<0){*this={};return false;}
        if(lastInput>changes[2]){
            changes[0]=changes[1];changes[1]=changes[2];changes[2]=lastInput;
        }
        if(left>0){since=-1;return false;}
        if(since<0&&changes[0]>=0&&now-changes[0]<=2*second)since=now;
        bool wait=since>=0&&now-since<20*second&&now-changes[2]<600;
        if(!wait)*this={};
        return wait;
    }
};
} // namespace restly
