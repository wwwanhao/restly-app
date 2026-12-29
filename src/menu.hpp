#pragma once
#include "application.hpp"
namespace restly {
inline std::vector<int> intervals(Task& t){
    std::vector<int> v{15,30,45,60};
    if(std::find(v.begin(),v.end(),t.interval)==v.end())v.push_back(t.interval);
    std::sort(v.begin(),v.end());return v;
}
void App::changeInterval(int id,int minutes){
    Config next=config;
    if(auto t=next.schedule.find(id);t&&!t->fixed()&&t->interval!=minutes){
        next.schedule.invalidate(id);t->interval=minutes;t->due=now()+minutes*minute;
        t->respectSnooze();
        if(commitSettings(std::move(next))){refresh();tick();}
    }
}
void App::openMenu(Flyout kind,int id){
    if(panel.hwnd){SetForegroundWindow(panel.hwnd);return;}
    if(editor.hwnd){SetForegroundWindow(editor.hwnd);return;}
    menu.close();
    sample();flyout=kind;expandedMenu=false;intervalId=id;menuError.clear();
    sizeMenu();
    tick();
}
void App::sizeMenu(bool reflow){
    bool tray=flyout==Flyout::Tray;
    auto mon=reflow?MonitorFromWindow(menu.hwnd,MONITOR_DEFAULTTONEAREST):
        tray?nearCursor():MonitorFromWindow(main.hwnd,MONITOR_DEFAULTTONEAREST);
    auto area=workArea(mon);
    const auto next=tasks.next();
    const bool skip=!time.stopped&&!next.ids.empty();
    int count=4;
    if(auto t=tasks.find(intervalId))count=int(intervals(*t).size());
    menu.w=tray?300:264;
    menu.h=tray?(294+(skip?40:0)+(expandedMenu?221:0)):flyout==Flyout::Pause?216:flyout==Flyout::Tone?284:91+40*count;
    menu.scale=fitScale(area,menu.w,menu.h,monitorDpi(mon));
    POINT p=cursor();
    int width=menu.px(menu.w),height=menu.px(menu.h);
    if(tray){
        if(menu.hwnd){RECT r{};GetWindowRect(menu.hwnd,&r);p.x=r.right;p.y=r.bottom;}
        p.x-=width;p.y-=height;
    }else{
        bool pause=flyout==Flyout::Pause;
        Box b=main.bounds({pause?Act::Pause:flyout==Flyout::Tone?Act::ToneMenu:Act::Interval,intervalId});
        p={main.px(b.x+b.w),main.px(b.y)};
        ClientToScreen(main.hwnd,&p);
        if(pause){p.x+=main.px(14);p.y-=main.px(6);}
        else{
            p.x+=main.px(8)-width;
            if(p.y+main.px(b.h+8)+height<area.bottom)p.y+=main.px(b.h+8);
            else p.y-=height+main.px(8);
        }
    }
    p.x=std::clamp<LONG>(p.x,area.left+4,area.right-width-4);
    p.y=std::clamp<LONG>(p.y,area.top+4,area.bottom-height-4);
    if(reflow){
        // 托盘自动恢复时只调整已有窗口的位置。
        menu.fit(mon,{p.x,p.y,p.x+width,p.y+height},monitorDpi(mon));
        menuError.clear();
        return;
    }
    if(!menu.hwnd){
        menu.open(tray?L"小憩 · 托盘":flyout==Flyout::Pause?L"暂停提醒":flyout==Flyout::Tone?L"选择提示音":L"提醒间隔",mon,p,tray?nullptr:main.hwnd,false);
    }else{
        SetWindowPos(menu.hwnd,HWND_TOPMOST,p.x,p.y,width,height,SWP_NOACTIVATE);
        menu.shape();menu.redraw();
    }
    menu.buildFields();menu.show();
}
void App::paintMenu(Canvas& c){
    bool tray=flyout==Flyout::Tray;
    auto next=tasks.next();
    auto choose=[&](int y,Act a,int id,const Str& name,const Str& rightText,bool checked=false){
        const int x=tray?16:8;
        const Box b{x,y,menu.w-2*x,39};
        menu.add(b,a,id);
        if(menu.hot(a,id)||checked)c.rounded(b,controlRadius,tray?mistHover:foam);
        if(checked)c.check(x+17,y+19);
        int offset=flyout==Flyout::Interval||flyout==Flyout::Tone?33:12;
        c.text({x+offset,y,120,39},name,13,checked?green:ink,checked?FW_BOLD:FW_NORMAL);
        c.text({menu.w-x-113,y,101,39},rightText,13,muted,400,right);
    };
    int y=7;
    if(flyout==Flyout::Tone){
        c.text({20,8,225,28},L"选择提示音",12,muted);
        for(int i=0;i<int(std::size(tones));i++){
            Blob b(TONE_FIRST+i);
            int tenths=int((b.bytes+2400)/4800);
            choose(36+i*40,Act::ChooseTone,i,tones[i],num(tenths/10)+L"."+num(tenths%10)+L" 秒",prefs.tone==i);
        }
        return;
    }
    if(flyout==Flyout::Interval){
        if(auto t=tasks.find(intervalId)){
            c.text({20,8,112,28},L"提醒间隔",12,muted);
            if(t->on)c.text({120,8,124,28},L"下次常规提醒",12,muted,400,right);
            y=36;
            for(int value:intervals(*t)){
                bool same=value==t->interval;
                choose(y,Act::SetInterval,value,L"每 "+num(value)+L" 分钟",t->on?dueLabel(same?t->due:now()+value*minute):L"",same);
                y+=40;
            }
            c.fill({15,y+2,234,1},rule);
            menu.button(c,{8,y+6,248,39},Act::CustomInterval,L"自定义间隔或每天定时…",t->id);
        }
        return;
    }
    if(tray){
        auto entry=[&](Act a,Str name,Str tail=L""){
            Box b{10,y,280,39};
            bool disabled=a==Act::Immediate&&next.ids.empty();
            if(!disabled)menu.add(b,a);
            if(menu.hot(a))c.rounded(b,controlRadius,surface);
            const Color tone=menu.hot(a)||a==Act::Immediate||
                (a==Act::PauseMenu&&expandedMenu)?green:ghost;
            if(a==Act::SkipAhead)c.triangle(32,y+19,tone,true);
            if(a==Act::Immediate)c.triangle(32,y+19,disabled?0xa8b6b2:tone);
            if(a==Act::PauseMenu)c.pause(32,y+19,tone);
            if(a==Act::Pause)c.triangle(32,y+19,tone);
            if(a==Act::Mute){
                c.line(29,y+16,35,y+11,tone,1.5f);c.line(35,y+11,35,y+27,tone,1.5f);
                c.line(35,y+27,29,y+22,tone,1.5f);c.fill({25,y+16,5,7},tone);
                if(!prefs.sound)c.line(24,y+11,40,y+27,tone,1.5f);
            }
            if(a==Act::Undo)c.text({23,y,19,39},L"↶",18,tone,400,center,Face::number);
            if(a==Act::Settings)c.gear(32,y+19,tone);
            if(a==Act::Exit)c.closeIcon(32,y+19,tone);
            c.text({53,y,139,39},name,14,disabled?subtle:ink);
            if(a==Act::PauseMenu)c.chevron(267,y+19,tone,expandedMenu?0:1);
            else c.text({168,y,107,39},tail,13,muted,400,right);
            y+=40;
        };
        bool empty=next.ids.empty();
        c.spot(time.stopped?9:empty?4:tasks.find(next.ids[0])->icon,15,13,53);
        if(!menuError.empty()){
            c.text({80,12,204,25},L"未保存，状态未更改",14,warning,FW_BOLD);
            c.text({80,38,210,24},menuError,12,warning);
        }else{
            // 直接选用雅黑 UI 的粗体，避免 125% 下合成字重时粘连「醒」的笔画。
            c.text({80,12,204,25},time.stopped?L"提醒已暂停":empty?L"暂无提醒":L"下次提醒    "+duration(next.at-now()),14,ink,FW_BOLD);
            c.text({80,38,206,24},time.stopped?pauseLabel():empty?(hasEnabled()?L"定时均在安静时段内":L"请开启至少一项提醒"):dueLabel(next.at)+L"　"+names(next.ids),12,muted);
        }
        c.fill({11,77,278,1},rule);
        y=83;
        entry(Act::Immediate,L"立即提醒");
        if(!time.stopped&&!empty){
            auto undo=tasks.undoTime(now());
            entry(undo?Act::Undo:Act::SkipAhead,undo?L"撤销跳过":L"跳过下一轮",dueLabel(undo?undo:next.at));
        }
        if(time.stopped&Manual)entry(Act::Pause,L"恢复提醒");
        else entry(Act::PauseMenu,L"暂停提醒");
        int top=y;
        if(expandedMenu){c.rounded({11,y,278,215},controlRadius,surface);y+=221;}
        entry(Act::Mute,prefs.sound?L"静音":L"开启声音",prefs.sound?tones[prefs.tone]:L"已静音");
        c.fill({15,y+5,270,1},rule);y+=11;
        entry(Act::Settings,L"打开设置");
        entry(Act::Exit,L"退出小憩");
        if(!expandedMenu)return;
        y=top+8;
    }
    int x=tray?27:20;
    c.text({x,y,110,27},L"暂停时长",12,muted);
    c.text({menu.w-x-110,y,110,27},L"恢复计时",12,muted,400,right);
    y+=27;
    auto resume=[&](Ms end){return wallLabel(resumeTime(prefs,end),wall);};
    choose(y,Act::Timed,30,L"30 分钟",resume(wall+30*minute));y+=40;
    choose(y,Act::Timed,60,L"1 小时",resume(wall+60*minute));y+=40;
    choose(y,Act::Timed,0,L"今天剩余时间",resume(localEnd(wall,0)));y+=40;
    c.fill({x,y,menu.w-x*2,1},rule);
    Box b{x,y+8,menu.w-x*2,35};
    c.rounded(b,controlRadius,menu.hot(Act::PickTime,Until)?mistHover:foam);
    c.clock(x+17,y+25,ink);
    c.text({x+33,y+8,94,35},L"暂停到…",13,ink);
    c.chevron(menu.w-x-16,y+25,ink);
    menu.add(b,Act::PickTime,Until);
}
} // namespace restly
