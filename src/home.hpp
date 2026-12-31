#pragma once
#include "application.hpp"
namespace restly {
Str App::names(const Ids& ids,size_t limit)const{
    Str result;
    for(size_t i=0;i<ids.size()&&i<limit;++i)if(auto t=tasks.find(ids[i])){
        if(!result.empty())result+=L"、";
        result+=t->name;
    }
    if(ids.size()>limit)result+=L"等 "+num(ids.size())+L" 项";
    return result;
}
Str App::pauseLabel()const{
    if(time.stopped&Locked)return L"锁屏期间暂停";
    if(time.stopped&Asleep)return L"睡眠期间暂停";
    if(time.stopped&Full)return L"全屏免打扰";
    if(time.stopped&Idle)return L"离开电脑期间暂停";
    if(time.stopped&Manual){
        const Ms resume=resumeTime(prefs,prefs.until);
        return (resume>prefs.until?L"含安静时段 · ":L"")+wallLabel(resume,wall)+L" 继续计时";
    }
    if(time.stopped&Quiet)return L"安静时段 · "+wallLabel(resumeTime(prefs,wall),wall)+L" 继续计时";
    return L"提醒已暂停";
}
void App::drawHero(Canvas& c){
    auto next=tasks.next();
    bool paused=time.stopped,empty=next.ids.empty();
    Str title=paused?(time.stopped&Manual?L"手动暂停剩余时间":L"提醒已暂停"):empty?(hasEnabled()?L"暂无提醒":L"提醒已关闭"):L"距离下次提醒";
    Str counter=time.stopped&Manual?duration(prefs.until-wall):empty?L"--:--":duration(next.at-now());
    Str desc=paused?pauseLabel():empty?L"请开启至少一项提醒":(next.later?L"延后至 ":L"")+dueLabel(next.at)+L"　"+names(next.ids);
    if(!paused&&empty&&hasEnabled())desc=L"定时时间都在安静时段内";
#ifdef RESTLY_TRIAL
    if(!paused&&empty&&!hasEnabled()){
        title=L"本地时间";counter=hm(minuteOfDay(wall));desc=L"体验版的健康提醒已关闭";
    }
#endif
    c.text({0,49,337,27},title,13,blue,400,center,Face::ui,false,2);
    c.text({0,67,337,83},counter,counter.size()>5?55:63,blue,300,center,Face::counter);
    c.text({9,151,319,24},desc,12,0x215065,400,center);
    bool manual=time.stopped&Manual;
    const Box b{manual?117:109,190,manual?103:119,33};
    c.lift(b,17);
    c.rounded(b,17,manual?0xe7f4ee:white,paper,main.hot(Act::Pause)?238:manual?213:152);
    if(manual)c.triangle(b.x+20,206,blue);else c.pause(b.x+21,206,blue);
    c.text({b.x+30,190,58,33},manual?L"恢复提醒":L"暂停提醒",12,blue,400,center);
    if(!manual)c.chevron(208,206,blue);
    main.add(b,Act::Pause);
}
void App::paintMain(Canvas& c){
    auto state=c.clip({0,0,337,540});
    animation.paintSky(c);
    if(motion()&&prefs.scene)main.add({100,316,237,190},Act::Pet);
    c.restore(state);
    drawHero(c);
    const bool settings=isSettings(page);
    if(page==Page::Home||page==Page::Reading){
        for(int i=0;i<2;++i){
            const int id=int(i?Page::Reading:Page::Home);
            const Box b{367+69*i,14,69,31};
            bool on=int(page)==id;
            main.add(b,Act::Nav,id);
            if(main.hot(Act::Nav,id))c.rounded(b,9,foam);
            if(on)c.fill({b.x+16,b.y+b.h+1,b.w-32,2},green);
            c.text(b,i?L"拾句":L"提醒",14,on?green:muted,on?FW_BOLD:FW_NORMAL,center);
        }
    }
    if(settings||page==Page::Plan||page==Page::Shelf){
        const Box back{364,13,settings?66:94,34};
        const bool over=main.hot(Act::Back);
        main.add(back,Act::Back);
        if(over)c.rounded(back,controlRadius,surface);
        const auto color=over?ink:muted;
        c.line(374,30,387,30,color,1.1f);
        c.line(374,30,380,24.5f,color,1.1f);c.line(374,30,380,35.5f,color,1.1f);
        c.text({395,13,back.w-32,34},settings?L"返回":page==Page::Shelf?L"返回拾句":L"返回提醒",13,color);
    }
    if(page==Page::Reading){
        const bool paired=comparingQuote(),open=card.previewingQuote()||paired,over=main.hot(Act::QuotePreview);
        Box b{564,11,102,33};
        main.add(b,Act::QuotePreview);
        if(over&&main.pressed.type==Act::QuotePreview&&motion())++b.y;
        c.rounded(b,controlRadius,over?mistHover:foam);
        if(open)c.fill({b.x+15,b.y+13,7,7},green);
        else c.triangle(b.x+19,b.y+16,green);
        c.text({b.x+31,b.y,59,b.h},paired?L"收起弹窗":open?L"收起预览":L"弹窗预览",13,green,400,center);
    }
    if(!settings){
        Box b{676,11,69,33};
        main.add(b,Act::Settings);
        const bool over=main.hot(Act::Settings);
        if(over&&main.pressed.type==Act::Settings&&motion())++b.y;
        c.rounded(b,controlRadius,over?mistHover:foam);
        c.gear(b.x+18,b.y+16,over?ink:muted);
        c.text({b.x+30,b.y,33,b.h},L"设置",13,over?ink:muted,FW_NORMAL,center);
        c.fill({755,20,1,15},rule);
    }
    if(main.hot(Act::Minimize))c.rounded({766,12,31,31},controlRadius,surface);
    if(main.hot(Act::Close))c.rounded({798,12,31,31},controlRadius,0xfbeae5);
    c.line(777,27,785,27,muted,1.2f);c.closeIcon(813,27);
    main.add({766,12,31,31},Act::Minimize);main.add({798,12,31,31},Act::Close);
    if(page==Page::Plan)paintPlan(c);
    else if(page==Page::Home)paintList(c);
    else if(page==Page::Reading)paintReading(c);
    else if(page==Page::Shelf)paintShelf(c);
    else paintSettings(c);
    if(!notice.empty()&&!soundNotice){
        bool compact=page==Page::Reading||page==Page::Shelf||page==Page::Books;
        const int y=compact?49:479,h=compact?26:39;
        c.rounded({368,y,444,h},9,saveWarning?0xfff1ea:foam);
        c.text({375,y,430,h},notice,13,saveWarning?warning:green,400,center);
    }
}
static constexpr Box reminderRow(int slot){return {370,127+slot*87,442,87};}
void App::hoverReminder(int x,int y){
    // 整行共用一个提示，经过控件间隙时不闪烁，也不增加点击或 Tab 区域。
    int id=0;
    if(page==Page::Home&&x>=0){
        for(int i=0;i<4&&main.scroll+i<int(tasks.items.size());++i)
            if(reminderRow(i).contains(x,y)){id=tasks.items[main.scroll+i].id;break;}
    }
    if(editHint==id)return;
    editHint=id;
    hintStart=id&&motion()&&windowScene()?GetTickCount64():0;
    if(hintStart)updateAnimation();
    main.redraw();
}
void App::paintList(Canvas& c){
    c.text({371,77,260,36},L"日常提醒",22,ink,FW_NORMAL,left,Face::title,false,2);
    main.button(c,{709,79,99,32},Act::New,L"　 添加提醒",0,Button::Secondary);
    c.line(722,95,732,95,ink,1.1f);c.line(727,90,727,100,ink,1.1f);
    int count=int(tasks.items.size());
    main.limit=std::max(0,count-4);main.scroll=std::clamp(main.scroll,0,main.limit);
    for(int j=0;j<4&&main.scroll+j<count;++j){
        auto& t=tasks.items[main.scroll+j];int y=reminderRow(j).y;
        if(j)c.fill({371,y,437,1},rule);
        c.spot(t.icon,371,y+11,66,t.on?255:115);
        main.add({370,y+9,68,69},Act::Test,t.id);
        if(main.hot(Act::Test,t.id)||main.focus==Action{Act::Test,t.id}){
            c.circle(425,y+62,13,paper);c.circle(425,y+62,11,green);c.triangle(425,y+62,white);
        }
        const bool focused=main.focus==Action{Act::Edit,t.id};
        const bool hint=editHint==t.id||focused;
        const bool over=main.hot(Act::Edit,t.id)||focused;
        c.text({450,y+19,hint?181:201,24},t.name,15,over?green:t.on?ink:subtle,t.on?FW_BOLD:FW_NORMAL);
        if(hint){
            const int x=450+std::min(181,c.textWidth(t.name,15,t.on?FW_BOLD:FW_NORMAL))+13;
            const float f=hintStart&&!focused&&motion()?std::min(1.f,float(GetTickCount64()-hintStart)/hintFade):1.f;
            c.pencil(x,y+31,green,int((over?215:150)*f*(2-f)));
        }
        const bool later=t.on&&t.snooze;
        auto summary=t.fixed()&&t.daily.size()>1?dailyLabel(t.daily):t.note;
        c.text({450,y+43,202,24},later?L"延后至 "+laterLabel(t,t.snooze):summary,13,later?amber:t.on?muted:subtle);
        main.add({443,y+5,207,77},Act::Edit,t.id);
        if(main.hot(Act::Interval,t.id))c.rounded({658,y+26,98,35},8,foam);
        Str timing=t.fixed()?(t.daily.size()==1?L"每天 "+hm(t.daily[0]):L"每天 "+num(t.daily.size())+L" 次"):L"每 "+num(t.interval)+L" 分钟";
        c.text({653,y+26,80,35},timing,13,t.on?muted:subtle,400,right);
        c.chevron(744,y+43,t.on?0x749386:0x96a7a0,0);
        main.add({658,y+26,98,35},Act::Interval,t.id);
        main.toggle(c,768,y+32,Act::Toggle,t.id,t.on);
    }
    if(main.limit){
        int span=std::max(18,1128/count);
        c.rounded({826,158+main.scroll*(282-span)/main.limit,4,span},2,0xb8d2c7);
        for(int sign:{-1,1}){
            auto act=sign<0?Act::ScrollUp:Act::ScrollDown;
            int y=sign<0?142:456;
            if(sign<0?main.scroll==0:main.scroll==main.limit)continue;
            main.add({815,y-14,25,28},act);
            if(main.hot(act))c.circle(827,y,11,foam);
            c.line(823,y-sign*2,827,y+sign*2,green);c.line(827,y+sign*2,831,y-sign*2,green);
        }
    }
    c.fill({371,477,437,1},rule);
    auto rounds=tasks.forecast();
    if(rounds.empty()){
        c.text({375,479,420,50},hasEnabled()?L"请调整定时时间或安静时段。":L"开启一项提醒，就能看到接下来的时间。",13,muted);
        return;
    }
    main.add({371,479,437,51},Act::Plan);
    c.clock(383,504,muted);c.text({398,478,60,52},time.stopped?L"恢复后":L"接下来",13,muted);
    Ms lastDay=localFromUtc(wall)/day;
    for(int i=0;i<int(rounds.size());++i){
        int cx=482+i*135;
        if(i){
            c.fill({cx-87,504,39,1},0xc6d8d0);c.circle(cx-68,504,2,0x9bbcaf);
        }
        Ms at=when(rounds[i].at);
        Ms d=localFromUtc(at)/day;
        auto text=wallLabel(at,wall,d!=lastDay);
        if(text.size()>5)c.fill({cx-37,491,76,25},paper);
        c.text({cx-40,478,80,52},text,14,i&&!main.hot(Act::Plan)?muted:green,i?400:FW_BOLD,center,Face::number);
        lastDay=d;
    }
    c.chevron(797,504,main.hot(Act::Plan)?green:muted);
}
void App::paintPlan(Canvas& c){
    c.text({371,77,300,36},L"接下来的提醒",22,ink,FW_NORMAL,left,Face::title,false,2);
    auto rounds=tasks.forecast();
    Ms undo=tasks.undoTime(now());
    for(int i=0;i<int(rounds.size());i++){
        auto& r=rounds[i];
        int y=167+112*i;
        if(i+1<int(rounds.size()))c.fill({380,y+9,1,95},0xb9d3c8);
        if(!i){ c.circle(381,y,8,0xdaeee7);c.circle(381,y,4,green); }
        else c.circle(381,y,4.5f,0x8fb5a7,1.5f);
        c.text({401,y-18,128,36},dueLabel(r.at),21,i?ink:green,i?400:FW_BOLD,left,Face::number);
        if(r.later)c.text({535,y-17,150,34},L"包含延后提醒",13,amber);
        if(!i&&!undo&&!time.stopped){
            main.button(c,{712,y-17,96,34},Act::SkipAhead,L"　 跳过本轮",0,Button::Secondary);
            c.triangle(730,y,ink,true);
        }
        int x=397;
        for(int id:r.ids){
            if(x>=553)break;
            if(auto t=tasks.find(id))c.spot(t->icon,x,y+20,39);
            x+=39;
        }
        c.text({x+9,y+20,796-x,39},names(r.ids),14,ink);
    }
    c.fill({371,477,437,1},rule);
    if(time.stopped)c.text({375,478,430,51},pauseLabel(),13,muted);
    else if(undo){
        c.text({375,478,336,51},L"已跳过 "+dueLabel(undo)+L" 这轮",13,green);
        main.button(c,{738,488,70,32},Act::Undo,L"撤销");
    }else c.text({375,478,433,51},L"跳过一轮，后面的提醒仍按原时间进行。",13,muted);
}
} // namespace restly
