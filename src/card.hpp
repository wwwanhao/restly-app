#pragma once
#include "application.hpp"
namespace restly {
// 多行编辑器中的空白段不应把卡片撑出工作区，配置里保留用户的原文。
inline Str cardText(const Str& text){
    Str copy;
    bool newline=false;int breaks=0;
    for(auto ch:text){
        if(ch==L'\r'||ch==L'\n'){newline=true;continue;}
        if(newline){
            if(ch==L' '||ch==L'\t')continue;
            copy+=++breaks<=4?L'\n':L' ';newline=false;
        }
        copy+=ch;
    }
    return copy;
}
void App::remindNow(){
    menu.close();
    if(toast.hwnd&&!card.preview&&!card.leaving&&card.receipt.empty()){
        // 真实卡仍在，保留已处理的行、展开状态和焦点所在的应用。
        card.renew(GetTickCount64());
        sizeCard();
        return;
    }
    const auto round=tasks.next();
    if(round.ids.empty())return;
    notify(round.ids);
    if(!toast.hwnd)return;
    // 提前展示即交付本轮，和自然到期一样处理超时，不能把现在当作新周期起点。
    tasks.consume(round);
    for(int id:round.ids)tasks.invalidate(id);
    refresh();tick();
}
void App::removeCardItem(int id){
    if(!toast.hwnd||card.leaving||!card.receipt.empty())return;
    auto& rows=card.rows;
    auto it=std::find_if(rows.begin(),rows.end(),[id](const Row& r){return r.id==id;});
    if(it==rows.end())return;
    rows.erase(it);
    if(card.pending().empty()){hideCard(true);return;}
    if(id==2)card.eyeUntil=0;
    sizeCard();syncCat();
}
void App::notify(const Ids& ids,bool preview,bool automatic){
    if(ids.empty()){flash(L"请先开启一项提醒");return;}
    if(preview&&toast.hwnd&&!card.preview&&!card.leaving&&card.receipt.empty()){
        flash(L"请先处理右下角的提醒，再试播");return;
    }
    const bool extend=automatic && toast.hwnd&&!card.preview&&!card.leaving&&card.receipt.empty();
    if(!extend){
        hideCard(true);
        card=Card{};
    }
    for(int id:ids){
        if(!tasks.find(id))continue;
        auto found=std::find_if(card.rows.begin(),card.rows.end(),[id](auto& r){return r.id==id;});
        if(found==card.rows.end())card.rows.push_back({id});
        else *found={id};
    }
    if(card.rows.empty())return;
    std::stable_partition(card.rows.begin(),card.rows.end(),[&](auto& row){
        auto t=tasks.find(row.id);return t&&t->fixed();
    });
    card.preview=preview;
    card.total=prefs.seconds*second;
    card.renew(GetTickCount64());
    if(!extend)card.born=card.last;
    if(!panel.hwnd)menu.close();
    sizeCard(!extend);
    if(!toast.hwnd)return;
    syncCat();
    if(!extend)toast.show();
    if(!extend||card.last-card.born>2*second)playTone();
    updateAnimation();
    main.redraw();
}
void App::sizeCard(bool newMonitor){
    HMONITOR display=(newMonitor||!toast.hwnd)?activeDisplay():MonitorFromWindow(toast.hwnd,MONITOR_DEFAULTTONEAREST);
    auto area=workArea(display);
    card.area=area;
    int body=185;
    toast.w=392;
    if(!card.receipt.empty()){
        body=54;
        toast.w=std::clamp(80+int(card.receipt.size())*14,154,280);
    }
    else{
        const auto pending=card.pending();
        if(pending.size()==1){
            if(auto t=tasks.find(pending.front())){
                art.begin();
                HDC dc=GetDC(nullptr);
                Canvas canvas{dc,art,monitorDpi(display)/96.};
                int textHeight=canvas.height(cardText(t->note),224)+canvas.height(t->name,224,19,FW_NORMAL,Face::title);
                ReleaseDC(nullptr,dc);
                body+=std::max(0,textHeight-58);
            }
        }
        card.maxRows=std::max(1,std::min(4,int(((area.bottom-area.top-60)*96/monitorDpi(display)-body-12)/45)));
        if(card.multiple())body+=std::min(int(card.rows.size()),card.maxRows)*45+12;
    }
    toast.limit=card.multiple()&&card.receipt.empty()?std::max(0,int(card.rows.size())-card.maxRows):0;
    toast.scroll=std::clamp(toast.scroll,0,toast.limit);
    card.body=body-(card.multiple()&&card.receipt.empty()?std::min(int(card.rows.size()),card.maxRows)*45+12:0);
    toast.h=body;
    toast.scale=fitScale(area,toast.w,toast.h,monitorDpi(display));
    const int margin=std::min({toast.px(18),int(area.right-area.left-toast.px(toast.w)),int(area.bottom-area.top-toast.px(body))});
    card.pos=anchorBottom(area,toast.px(toast.w),toast.px(body),margin);
    if(!toast.hwnd)toast.open(L"小憩 · 提醒",display,card.pos,nullptr,false);
    if(!toast.hwnd)return;
    SetWindowPos(toast.hwnd,HWND_TOPMOST,card.pos.x,card.pos.y,toast.px(toast.w),toast.px(body),SWP_NOACTIVATE);
    toast.shape();toast.redraw();
}
void App::hideCard(bool instant){
    if(!toast.hwnd)return;
    if(!instant&&motion()){
        if(!card.leaving){card.leaving=true;card.closing=GetTickCount64();updateAnimation();}
        return;
    }
    toast.close();card=Card{};toast.scroll=0;
    animation.stop();main.redraw();updateAnimation();
}
// 原位点击或窗口重新排版时，不能只依赖先前是否收到过 WM_MOUSEMOVE。
static bool pointerOnToast(const View& toast,POINT origin){
    if(toast.tracking||toast.pressed)return true;
    POINT p{};
    RECT bounds{origin.x,origin.y,origin.x+toast.px(toast.w),origin.y+toast.px(toast.h)};
    return toast.hwnd&&GetCursorPos(&p)&&PtInRect(&bounds,p)&&WindowFromPoint(p)==toast.hwnd;
}
void App::cardFrame(Ms stamp){
    const Ms age=stamp-card.born;
    double f=1;
    if(card.leaving){
        double elapsed=(stamp-card.closing)/235.;
        if(!motion()||elapsed>=1){hideCard(true);return;}
        f=1-elapsed*elapsed;
    }else if(!card.receipt.empty()){
        if(stamp>=card.receiptUntil){hideCard();return;}
    }else if(motion()&&age<290){
        f=1-std::pow(1-age/290.,3);
    }else if(card.eyeUntil){
        if(stamp>=card.eyeUntil){
            card.eyeUntil=0;card.left=card.total;
            playTone(false,true);toast.redraw();
        }else if(card.last/100!=stamp/100)toast.redraw();
    }else{
        const Ms before=card.left;
        card.countDown(stamp-card.last,pointerOnToast(toast,card.pos));
        if(card.left<=0){hideCard();return;}
        if(card.left/100!=before/100)toast.redraw();
    }
    if(f<1||age<420||card.last-card.born<300){
        int offset=toast.px((card.leaving?9:18)*(1-f));
        toast.fade(BYTE(255*f));
        SetWindowPos(toast.hwnd,nullptr,card.pos.x,card.pos.y+offset,0,0,SWP_NOZORDER|SWP_NOSIZE|SWP_NOACTIVATE);
    }
    card.last=stamp;
}
void App::decide(Act act,int id){
    if(!toast.hwnd||card.leaving||!card.receipt.empty())return;
    sample();
    Ids changed;
    for(auto& r:card.rows){
        if(r.result!=Act::None||(id&&r.id!=id))continue;
        changed.push_back(r.id);r.result=act;
        if(r.id==2)card.eyeUntil=0;
        if(act==Act::Later)r.later=tasks.find(r.id)->fixed()?wall+5*minute:when(now()+5*minute);
    }
    if(changed.empty())return;
    if(!card.preview&&act==Act::Later)tasks.defer(changed,now());
    const auto left=card.pending();
    if(left.empty()){
        card.lastAction=act;
        bool anyFixed=false,anyInterval=false;
        for(int i:changed)(tasks.find(i)->fixed()?anyFixed:anyInterval)=true;
        bool split=anyFixed&&anyInterval&&when(now()+5*minute)!=wall+5*minute;
        card.receipt=act==Act::Done?L"已完成，辛苦啦":act==Act::Skip?L"已跳过本次":split?L"已分别延后 5 分钟":
            L"已延后至 "+(anyFixed?wallLabel(wall+5*minute,wall):dueLabel(now()+5*minute));
        if(card.preview)card.receipt=L"预览结束";
        card.receiptUntil=GetTickCount64()+760;
    }else{
        card.renew(GetTickCount64());
    }
    sizeCard();
    if(card.multiple()&&left.size()==1){
        auto row=std::find_if(card.rows.begin(),card.rows.end(),[&](auto& item){return item.id==left.front();});
        int i=int(row-card.rows.begin());
        toast.scroll=std::clamp(toast.scroll,std::max(0,i-card.maxRows+1),std::min(i,toast.limit));
    }
    syncCat();refresh();tick();
}
void App::paintToast(Canvas& c){
    if(!card.receipt.empty()){
        bool later=!card.preview&&card.lastAction==Act::Later;
        auto iconColor=later?amber:green;
        int width=c.textWidth(card.receipt,14,FW_NORMAL);
        int x=std::max(15,(toast.w-38-width)/2);
        c.circle(x+14,27,14,later?0xf9efdc:0xe1f0e6);
        if(later)c.clock(x+14,27,iconColor);
        else c.check(x+14,27,iconColor);
        c.text({x+38,0,toast.w-x-48,54},card.receipt,14,ink);
        return;
    }
    auto pending=card.pending();
    if(pending.empty())return;
    auto first=tasks.find(pending.front());
    if(!first)return;
    const bool single=card.rows.size()==1;
    const bool standard=pending==Ids({1,2,3})&&names(pending)==L"喝水、远眺护眼、起身活动";
    int body=card.body;
    auto count=int(pending.size());
    Str heading=count==1?first->name:standard?L"起身接杯水，看看远处":L"休息一下";
    Str detail=standard?L"慢慢来，给自己留一点时间。":cardText(first->note);
    if(!windowScene()&&animation.cat.frames)animation.paintPostcard(c,{15,(body-162)/2,110,110});
    else c.spot(standard?2:first->icon,20,(body-152)/2,100);
    auto label=single?Str(first->fixed()?L"每天定时":L"小憩"):num(count)+L" 项提醒";
    if(card.preview)label=L"预览 · "+label;
    c.text({142,21,109,29},label,12,muted);
    if(std::find(pending.begin(),pending.end(),2)!=pending.end()){
        Box b{245,20,96,30};
        bool hot=toast.hot(Act::LookAway);
        c.rounded(b,controlRadius,hot?mistHover:foam);
        Str text=card.eyeUntil?((hot?L"停止 · ":L"还剩 ")+num(std::max<Ms>(0,card.eyeUntil-Ms(GetTickCount64())+999)/1000)+L" 秒"):
            prefs.sound&&prefs.volume?L"听声远眺 20 秒":L"远眺 20 秒";
        c.text(b,text,12,card.eyeUntil?green:ink,400,center);
        toast.add(b,Act::LookAway);
    }
    if(toast.hot(Act::Close))c.rounded({347,20,30,30},controlRadius,0xfbeae5);
    c.closeIcon(362,35);toast.add({345,17,34,36},Act::Close);
    int hh=std::max(24,c.height(heading,224,19,FW_NORMAL,Face::title));
    c.text({142,56,227,hh+4},heading,19,ink,FW_NORMAL,left,Face::title,true);
    c.text({142,60+hh,227,body-116-hh},detail,13,muted,400,left,Face::ui,true);
    if(card.multiple())for(int i=0;i<card.maxRows&&i+toast.scroll<int(card.rows.size());i++){
        auto& r=card.rows[i+toast.scroll];auto t=tasks.find(r.id);if(!t)continue;
        int y=body-49+i*45;
        const bool pendingRow=r.result==Act::None,done=r.result==Act::Done;
        const bool over=toast.hot(Act::Done,t->id);
        c.fill({17,y,358,1},rule);
        if(pendingRow){
            toast.add({14,y+3,38,39},Act::Done,t->id);
            c.circle(32,y+22,9,over?green:0xbacac4,over?1.8f:1.4f);
        }else if(done){
            c.circle(32,y+22,10,green);
            c.check(32,y+22,white);
        }else if(r.result==Act::Later)c.clock(32,y+22,muted);
        else c.triangle(32,y+22,subtle,true);
        c.spot(t->icon,49,y+7,30,pendingRow?255:125);
        const int weight=pendingRow?FW_BOLD:FW_NORMAL;
        const int available=t->fixed()?134:175;
        c.text({84,y,available,44},t->name,13,pendingRow?ink:subtle,weight);
        if(t->fixed()){
            int x=90+std::min(available,c.textWidth(t->name,13,weight));
            c.rounded({x,y+12,34,21},7,0xf3f1ea);
            c.text({x,y+11,34,22},L"定时",11,ghost,400,center);
        }
        if(pendingRow){
            toast.button(c,{262,y+6,72,33},Act::Later,L"延后 5 分钟",t->id);
            toast.button(c,{334,y+6,41,33},Act::Skip,L"跳过",t->id);
        }else{
            auto tag=done?L"已完成":r.result==Act::Skip?L"已跳过":L"延后至 "+wallLabel(r.later,wall);
            c.text({260,y,110,44},tag,12,muted,400,right);
        }
    }
    if(card.multiple()&&toast.limit){
        int top=body-49,end=top+45*card.maxRows;
        for(int d:{-1,1}){
            auto type=d<0?Act::ScrollUp:Act::ScrollDown;
            bool enabled=d<0?toast.scroll>0:toast.scroll<toast.limit;
            int row=d<0?top+11:end-11;
            if(enabled){
                toast.add({376,row-11,16,22},type);
                if(toast.hot(type))c.circle(383,row,8,foam);
            }
            Color tone=enabled?green:0xcfded9;
            c.line(380,row-d*2,383,row+d,tone,1.2f);
            c.line(383,row+d,386,row-d*2,tone,1.2f);
        }
        int range=end-top-46;
        if(range>0){
            int bar=std::max(12,range*card.maxRows/int(card.rows.size()));
            int y=top+23+toast.scroll*(range-bar)/toast.limit;
            c.rounded({381,y,4,bar},2,0xb8d2c7);
        }
    }
    int y=toast.h-51;
    Str done=single?L"完成":pending.size()==card.rows.size()?L"全部完成":L"完成余下 "+num(count)+L" 项";
    toast.button(c,{16,y,116,36},Act::Done,done,0,Button::Primary);
    Str snooze=!card.preview&&toast.hot(Act::Later)&&when(now()+5*minute)==wall+5*minute?
        dueLabel(now()+5*minute)+L" 再提醒":L"5 分钟后提醒";
    toast.button(c,{139,y,128,36},Act::Later,snooze,0,Button::Secondary);
    toast.button(c,{274,y,101,36},Act::Skip,L"跳过本次");
    if(card.total>0){
        // 进度条与按钮组对齐，最后几秒也不会被窗口圆角裁掉。
        const int span=toast.w-32;
        const Ms total=card.eyeUntil?20*second:card.total;
        const Ms left=card.eyeUntil?card.eyeUntil-Ms(GetTickCount64()):card.left;
        const int remaining=int(std::clamp<Ms>(left,0,total)*span/total);
        c.fill({16,toast.h-9,span,3},0xe3eee9);
        c.fill({16,toast.h-9,remaining,3},0x579884);
    }
}
} // namespace restly
