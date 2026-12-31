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
    if(card.soloEyes())return;
    if(liveReminder()){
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
void App::restEyes(){
    menu.close();
    const Ms stamp=GetTickCount64();
    if(toast.hwnd&&!card.leaving&&card.eyeUntil){
        if(card.soloEyes()){hideCard(true);return;}
        card.eyeUntil=0;
        card.renew(stamp);
        toast.redraw();updateAnimation();
        return;
    }
    // 可在没有任何定时任务时单独使用。有真实卡片时沿用原卡，不提前取下一轮。
    const bool standalone=!toast.hwnd||card.leaving||card.quote||!card.receipt.empty();
    if(standalone){
        hideCard(true);
        card={};card.born=stamp;
    }
    card.renew(stamp);
    card.eyeUntil=stamp+20*second;
    if(standalone){
        sizeCard(true);
        if(!toast.hwnd){card={};return;}
        toast.show();
        playTone();
    }else toast.redraw();
    updateAnimation();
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
    POINT cursor{};
    const bool avoid=card.quote&&card.healthWaiting&&GetCursorPos(&cursor);
    if(card.quote)hideCard(true);
    if(preview&&toast.hwnd&&!card.preview&&!card.leaving&&card.receipt.empty()){
        flash(L"请先处理右下角的提醒，再试播");return;
    }
    const bool extend=automatic && toast.hwnd&&!card.preview&&!card.leaving&&card.receipt.empty();
    if(!extend){
        hideCard(true);
        card=Card{};
        card.avoidCursor=avoid;card.handover=cursor;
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
    if(!preview)lastHealth=wall;
    syncCat();
    if(!extend)toast.show();
    if(!card.eyeUntil&&(!extend||card.last-card.born>2*second))playTone();
    updateAnimation();
    main.redraw();
}
// 若光标一直留在拾句上，交接后将健康卡放在光标旁，避免同一落点变成「完成」。
inline POINT healthPosition(RECT area,int w,int h,int margin,POINT pointer){
    auto pos=anchorBottom(area,w,h,margin);
    RECT bounds{pos.x,pos.y,pos.x+w,pos.y+h};
    if(PtInRect(&bounds,pointer)){
        if(pointer.x-w-margin>=area.left)pos.x=pointer.x-w-margin;
        else if(pointer.y-h-margin>=area.top)pos.y=pointer.y-h-margin;
        else {pos.x=area.left+margin;pos.y=area.top+margin;}
    }
    return pos;
}
// 标题和说明的换行边界在窗口测高与实际绘制时保持一致。
constexpr int cardTextWidth=224;
// 自定义提醒名称最长 14 个字符。遇到子集以外的字时，整行回退，测量与绘制用同一字体。
inline Face cardTitleFont(Canvas& c,const Str& name,Face preferred=reminderTitleFace){
    WORD glyphs[14];
    if(name.empty()||name.size()>std::size(glyphs))return Face::title;
    auto previous=SelectObject(c.dc,c.art.font(c.px(reminderTitleSize),FW_NORMAL,preferred));
    auto count=GetGlyphIndicesW(c.dc,name.data(),int(name.size()),glyphs,GGI_MARK_NONEXISTING_GLYPHS);
    SelectObject(c.dc,previous);
    if(count!=name.size()||std::find(glyphs,glyphs+count,0xffff)!=glyphs+count)return Face::title;
    return preferred;
}
void App::sizeCard(bool newMonitor){
    // 对照时先确定主窗所在屏，再按那块屏幕的 DPI 测字、计算位置。
    const HMONITOR display=comparingQuote()?MonitorFromWindow(main.hwnd,MONITOR_DEFAULTTONEAREST):
        (newMonitor||!toast.hwnd)?activeDisplay():MonitorFromWindow(toast.hwnd,MONITOR_DEFAULTTONEAREST);
    auto area=workArea(display);
    card.area=area;
    int body=185;
    toast.w=392;
    if(card.quote){
        body=quoteHeight(card.quote,monitorDpi(display)/96.);
    }else if(card.soloEyes()){
        body=106;toast.w=300;
    }else if(!card.receipt.empty()){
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
                int textHeight=canvas.height(cardText(t->note),cardTextWidth)+
                    canvas.height(t->name,cardTextWidth,reminderTitleSize,FW_NORMAL,cardTitleFont(canvas,t->name));
                ReleaseDC(nullptr,dc);
                body+=std::max(0,textHeight-58);
            }
        }
        card.maxRows=std::max(1,std::min(4,int(((area.bottom-area.top-60)*96/monitorDpi(display)-body-12)/45)));
        if(card.multiple())body+=std::min(int(card.rows.size()),card.maxRows)*45+12;
    }
    // 拾句的可见行数由正文排版决定，不能在对照和常规位置切换时清零。
    if(!card.quote){
        toast.limit=card.multiple()&&card.receipt.empty()?std::max(0,int(card.rows.size())-card.maxRows):0;
        toast.scroll=std::clamp(toast.scroll,0,toast.limit);
    }
    card.body=body-(card.multiple()&&card.receipt.empty()?std::min(int(card.rows.size()),card.maxRows)*45+12:0);
    toast.h=body;
    toast.scale=fitScale(area,toast.w,toast.h,monitorDpi(display));
    const int margin=std::min({toast.px(18),int(area.right-area.left-toast.px(toast.w)),int(area.bottom-area.top-toast.px(body))});
    card.pos=card.avoidCursor?healthPosition(area,toast.px(toast.w),toast.px(body),margin,card.handover)
                             :anchorBottom(area,toast.px(toast.w),toast.px(body),margin);
    if(!toast.hwnd)toast.open(card.quote?L"小憩 · 拾句":L"小憩 · 提醒",display,card.pos,nullptr,false);
    if(!toast.hwnd)return;
    if(comparingQuote())arrangeQuotePair();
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
            const bool finished=card.soloEyes()||card.finishEyes(stamp);
            playTone(false,true);
            toast.pressed=toast.hover=toast.focus={};toast.hits.clear();
            if(finished){hideCard();return;}
            sizeCard();syncCat();updateAnimation();menu.redraw();
        }else if((card.eyeUntil-card.last+999)/second!=(card.eyeUntil-stamp+999)/second)toast.redraw();
    }else if(card.total>0){
        const Ms before=card.left;
        // 对照期间只暂停原文的计时，不占用健康提醒的悬停保护。
        card.countDown(stamp-card.last,comparingQuote()||pointerOnToast(toast,card.pos));
        if(card.left<=0){hideCard();return;}
        const int step=card.quote?500:100;
        if(card.left/step!=before/step)toast.redraw();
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
void App::paintToast(Canvas& c,Face headingFace){
    if(card.quote){paintQuoteCard(c);return;}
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
    auto remaining=[&](){return num(std::max<Ms>(0,card.eyeUntil-Ms(GetTickCount64())+999)/second)+L" 秒";};
    if(card.soloEyes()){
        c.spot(1,13,13,80);
        c.text({106,17,144,33},L"看看远处",reminderTitleSize,ink,FW_NORMAL,left,headingFace);
        c.text({106,52,178,33},L"还剩 "+remaining(),13,muted);
        Box close{254,11,35,35};
        if(toast.hot(Act::Close))c.rounded(close,controlRadius,foam);
        c.closeIcon(271,28);toast.add(close,Act::Close);
        return;
    }
    auto pending=card.pending();
    if(pending.empty())return;
    auto first=tasks.find(pending.front());
    if(!first)return;
    const bool single=card.rows.size()==1;
    const bool partial=pending.size()<card.rows.size();
    const bool hasEye=std::find(pending.begin(),pending.end(),2)!=pending.end();
    // 从托盘临时开始远眺时，其他单项提醒仍需显示自己的名称和说明。
    const bool looking=card.eyeUntil&&(!single||hasEye);
    const bool standard=pending==Ids({1,2,3})&&names(pending)==L"喝水、远眺护眼、起身活动";
    int body=card.body;
    auto count=int(pending.size());
    Str heading=looking?L"看看远处":count==1?first->name:standard?L"起身接杯水，看看远处":L"休息一下";
    Str detail=looking&&!single?L"看看窗外，让眼睛歇一会儿。":
               standard?L"慢慢来，给自己留一点时间。":cardText(first->note);
    if(!looking&&!windowScene()&&animation.cat.frames)animation.paintPostcard(c,{15,(body-162)/2,110,110});
    else c.spot(looking?1:standard?2:first->icon,20,(body-152)/2,100);
    auto label=single?Str(first->fixed()?L"每天定时":L"小憩"):num(count)+L" 项提醒";
    if(partial)label=L"剩 "+label;
    if(card.preview)label=L"预览 · "+label;
    int eyeX=0;
    if(hasEye&&!single){
        auto eye=tasks.find(2);
        auto firstRow=card.rows.begin()+toast.scroll;
        const auto end=firstRow+std::min<int>(card.maxRows,int(card.rows.end()-firstRow));
        if(!eye->fixed()&&std::any_of(firstRow,end,[](const Row& r){return r.id==2;})){
            const int x=92+c.textWidth(eye->name,13,FW_BOLD);
            if(x+82<=258)eyeX=x;
        }
    }
    auto eyeButton=[&](Box b,bool inRow){
        bool hot=toast.hot(Act::LookAway);
        c.rounded(b,controlRadius,hot?mistHover:card.eyeUntil?0xf5faf7:foam,card.eyeUntil?0x79a393:0);
        Str text=card.eyeUntil?(hot?L"停止计时":L"剩 "+remaining()):
                 inRow?L"开始 20 秒":prefs.sound&&prefs.volume?L"听声远眺 20 秒":L"远眺 20 秒";
        const int x=b.x+(b.w-c.textWidth(text,12,FW_NORMAL)-14)/2;
        if(card.eyeUntil)c.fill({x+1,b.y+b.h/2-3,7,7},green);
        else c.triangle(x+4,b.y+b.h/2,green);
        c.text({x+14,b.y,b.x+b.w-x-14,b.h},text,12,green);
        toast.add(b,Act::LookAway);
    };
    const bool topButton=!eyeX&&(hasEye||card.eyeUntil);
    const Box eyeBox{233,20,108,30};
    const int labelWidth=(topButton?eyeBox.x:345)-142-6;
    if(card.preview&&partial&&c.textWidth(label,12,FW_NORMAL)>labelWidth)
        label=L"预览 · 剩 "+num(count)+L" 项";
    c.text({142,21,labelWidth,29},label,12,muted);
    if(topButton)eyeButton(eyeBox,false);
    if(toast.hot(Act::Close))c.rounded({347,20,30,30},controlRadius,0xfbeae5);
    c.closeIcon(362,35);toast.add({345,17,34,36},Act::Close);
    if(count==1)headingFace=cardTitleFont(c,heading,headingFace);
    int hh=std::max(24,c.height(heading,cardTextWidth,reminderTitleSize,FW_NORMAL,headingFace));
    // 内置宋体的字面比系统宋体低，略向上移，保留说明与下方操作区的位置。
    const int titleY=headingFace==Face::title?56:53;
    c.text({142,titleY,cardTextWidth,hh+4},heading,reminderTitleSize,ink,FW_NORMAL,left,headingFace,true);
    c.text({142,60+hh,cardTextWidth,body-116-hh},detail,13,muted,400,left,Face::ui,true);
    if(card.multiple())for(int i=0;i<card.maxRows&&i+toast.scroll<int(card.rows.size());i++){
        auto& r=card.rows[i+toast.scroll];auto t=tasks.find(r.id);if(!t)continue;
        int y=body-49+i*45;
        const bool pendingRow=r.result==Act::None,done=r.result==Act::Done;
        const bool over=toast.hot(Act::Done,t->id);
        c.fill({17,y,358,1},rule);
        if(pendingRow){
            toast.add({14,y+3,38,39},Act::Done,t->id);
            c.circle(32,y+22,9,over?green:0x728780,over?1.8f:1.4f);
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
            if(t->id==2&&eyeX)eyeButton({eyeX,y+8,82,28},true);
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
    Str done=single?L"完成":partial?L"完成余下 "+num(count)+L" 项":L"全部完成";
    toast.button(c,{16,y,116,36},Act::Done,done,0,Button::Primary);
    Str snooze=!card.preview&&toast.hot(Act::Later)&&when(now()+5*minute)==wall+5*minute?
        dueLabel(now()+5*minute)+L" 再提醒":single?L"5 分钟后提醒":
        partial?L"余下延后 5 分钟":L"全部延后 5 分钟";
    toast.button(c,{139,y,128,36},Act::Later,snooze,0,single?Button::Secondary:Button::Ghost);
    toast.button(c,{274,y,101,36},Act::Skip,L"跳过本次");
    if(card.total>0&&!card.eyeUntil){
        // 进度条与按钮组对齐，最后几秒也不会被窗口圆角裁掉。
        const int span=toast.w-32;
        const int remaining=int(std::clamp<Ms>(card.left,0,card.total)*span/card.total);
        c.fill({16,toast.h-9,span,3},0xe3eee9);
        c.fill({16,toast.h-9,remaining,3},0x579884);
    }
}
bool App::readingBusy(Ms stamp){
    if(!card.quote||!toast.hwnd||card.leaving||!pointerOnToast(toast,card.pos))return false;
    if(!card.healthWaiting){card.healthWaiting=stamp;toast.redraw();}
    // 悬停让出 15 秒读完当前句。按住控件时绝不替换窗口。
    return toast.pressed||stamp-card.healthWaiting<15*second;
}
} // namespace restly
#include "reading.hpp"
