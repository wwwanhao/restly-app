#pragma once
#include "application.hpp"
namespace restly {
inline Box fieldBox(int id){
    switch(id){
        case Title:return {25,163,444,35};
        case Minutes:return {360,207,76,35};
        case Note:return {25,271,444,52};
        case Duration:return {710,141,76,39};
        case Threshold:return {636,157,76,39};
        case QuietFrom:return {372,417,82,36};
        case QuietTo:return {496,417,82,36};
        case Search:return {370,118,438,36};
    }
    return {};
}
void View::textField(int id,Box outer,const Str& initial,int max,bool numeric,bool multi){
    const int pad=fieldPadding(id,outer);
    Box b{outer.x+9,outer.y+pad,fieldWidth(id,outer),outer.h-2*pad};
    DWORD style=WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_NOHIDESEL|(numeric?ES_NUMBER:0)|
        (multi?ES_MULTILINE|ES_AUTOVSCROLL|ES_WANTRETURN:ES_AUTOHSCROLL);
    if(id==Location)style|=ES_READONLY;
    if(id==Excerpt)style|=WS_VSCROLL;
    HWND edit=CreateWindowExW(0,L"EDIT",initial.c_str(),style,px(b.x),px(b.y),px(b.w),px(b.h),hwnd,
        reinterpret_cast<HMENU>(INT_PTR(id)),app.instance,nullptr);
    if(!edit)return;
    fields.push_back({id,edit,outer});
    SendMessageW(edit,WM_SETFONT,WPARAM(app.art.font(px(id==Location?13:14),400)),TRUE);
    SendMessageW(edit,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,0);
    SendMessageW(edit,EM_SETLIMITTEXT,max,0);
    if(id==Location)fitLocation();
    if(id==Excerpt)fitExcerpt();
    InvalidateRect(edit,nullptr,TRUE);
}
// 仅显示完整行，让原生编辑框滚动时也不会在底边切掉半行正文。
void View::fitExcerpt(){
    HWND edit=input(Excerpt);
    if(!edit)return;
    RECT r{};GetClientRect(edit,&r);
    HDC dc=GetDC(edit);
    auto old=SelectObject(dc,reinterpret_cast<HFONT>(SendMessageW(edit,WM_GETFONT,0,0)));
    TEXTMETRICW tm{};GetTextMetricsW(dc,&tm);
    SelectObject(dc,old);ReleaseDC(edit,dc);
    if(tm.tmHeight<=0||tm.tmHeight>r.bottom)return;
    const int spare=r.bottom%tm.tmHeight;
    r.top=spare/2;r.bottom-=spare-r.top;
    SendMessageW(edit,EM_SETRECT,0,LPARAM(&r));
}
// 普通路径在纸条上居中，较长的路径按实际行数换行，超高时允许滚动和复制。
void View::fitLocation(){
    HWND edit=input(Location);
    if(!edit)return;
    ShowScrollBar(edit,SB_VERT,FALSE);
    RECT rect{};GetClientRect(edit,&rect);
    HDC dc=GetDC(edit);
    auto old=SelectObject(dc,app.art.font(px(13),FW_NORMAL));
    TEXTMETRICW tm{};GetTextMetricsW(dc,&tm);SelectObject(dc,old);ReleaseDC(edit,dc);
    SendMessageW(edit,EM_SETRECTNP,0,LPARAM(&rect));
    const int height=tm.tmHeight*int(SendMessageW(edit,EM_GETLINECOUNT,0,0));
    if(height>rect.bottom){
        ShowScrollBar(edit,SB_VERT,TRUE);
        GetClientRect(edit,&rect);
    }else rect.top=(rect.bottom-height)/2;
    SendMessageW(edit,EM_SETRECT,0,LPARAM(&rect));
}
Str View::value(int id)const {
    HWND f=input(id);
    if(!f)return L"";
    Str text(size_t(GetWindowTextLengthW(f))+1,0);
    int n=GetWindowTextW(f,text.data(),int(text.size()));
    text.resize(n);return text;
}
void View::clearFields(){
    loading=true;
    for(auto f:fields)if(IsWindow(f.h))DestroyWindow(f.h);
    fields.clear();loading=false;
}
void View::searchCue(){
    Str hint=L"在「"+Str(reading::Shelf::tabs[app.shelf.tab])+L"」中搜索正文、作者或篇名";
    if(auto field=input(Search))SendMessageW(field,EM_SETCUEBANNER,TRUE,LPARAM(hint.c_str()));
}
void View::buildFields(){
    clearFields();
    if(!hwnd)return;
    loading=true;
    auto addInput=[&](int id,Str initial,int count=5,bool numeric=false,bool multi=false){
        textField(id,fieldBox(id),initial,count,numeric,multi);
    };
    auto& prefs=app.prefs;
    if(kind==Kind::Editor){
        addInput(Title,app.draft.name,14);
        addInput(Minutes,num(app.draft.interval),3,true);
        if(app.editDaily)ShowWindow(input(Minutes),SW_HIDE);
        addInput(Note,app.draft.note,100,false,true);
        SendMessageW(input(Title),EM_SETCUEBANNER,TRUE,LPARAM(L"例如，放松肩颈"));
        SendMessageW(input(Note),EM_SETCUEBANNER,TRUE,LPARAM(L"写一句提醒自己的话"));
    }else if(kind==Kind::Main){
        if(app.page==Page::Shelf){
            addInput(Search,app.shelf.query,80);
            searchCue();
        }
        if(app.page==Page::Look)addInput(Duration,num(prefs.seconds),3,true);
        if(app.page==Page::Quiet){
            if(prefs.idle)addInput(Threshold,num(prefs.idleMinutes),3,true);
        }
    }
    loading=false;redraw();
}
void View::acceptField(int id){
    if(loading||app.closing||kind!=Kind::Main||!input(id)||(id!=Duration&&id!=Threshold))return;
    auto& opt=app.prefs;
    auto field=[id](Options& p)->int&{
        return id==Duration?p.seconds:p.idleMinutes;
    };
    int val=parseNumber(value(id),id==Duration?3:1,120);
    if(val<0)app.flash(id==Duration?L"停留时间可选 3 到 120 秒":L"空闲时间可选 1 到 120 分钟");
    else if(val!=field(opt)){
        Config next=app.config;field(next.options)=val;
        if(app.commitSettings(std::move(next)))app.tick();
    }
    loading=true;
    SetWindowTextW(input(id),num(field(opt)).c_str());
    loading=false;redraw();
}
void App::edit(int id,bool interval){
    menu.close();
    if(editor.hwnd||!main.hwnd)return;
    if(id){
        auto t=tasks.find(id);
        if(!t)return;
        draft=*t;
    }else{
        if(tasks.items.size()>=1024){flash(L"已达到可保存的提醒数量上限");return;}
        draft={0,L"",L"",30,4,true};
    }
    editDaily=draft.fixed();timePage=0;editorError.clear();confirmRemoval=0;
    auto mon=MonitorFromWindow(main.hwnd,MONITOR_DEFAULTTONEAREST);
    auto area=workArea(mon);
    auto s=editor.layoutScale(area,monitorDpi(mon));
    RECT r{};GetWindowRect(main.hwnd,&r);
    POINT pos{LONG((r.left+r.right-editor.w*s)/2),LONG((r.top+r.bottom-editor.h*s)/2)};
    editor.open(id?L"编辑提醒":L"添加提醒",mon,pos,main.hwnd,false);
    if(!editor.hwnd)return;
    editor.buildFields();
    EnableWindow(main.hwnd,FALSE);
    editor.show();
    if(interval&&editDaily){
        SetFocus(editor.hwnd);editor.focus={Act::PickTime,DailyTimes};editor.redraw();
    }else{
        auto f=editor.input(interval?Minutes:Title);
        SetFocus(f);SendMessageW(f,EM_SETSEL,0,-1);
    }
}
void App::cancelEdit(){
    if(main.hwnd)EnableWindow(main.hwnd,TRUE);
    editor.close();
    if(main.hwnd)SetForegroundWindow(main.hwnd);
    main.redraw();
}
void App::saveEdit(){
    auto reject=[&](const Str& text,int field){
        editorError=text;editor.redraw();SetFocus(editor.input(field));
    };
    draft.name=trim(editor.value(Title));
    draft.note=trim(editor.value(Note));
    if(draft.name.empty()||draft.name.size()>14||utf8(draft.name).empty())return reject(L"请输入 1 到 14 个字的名称",Title);
    if(draft.note.empty()||draft.note.size()>100||utf8(draft.note).empty())return reject(L"请输入 1 到 100 个字的提醒文案",Note);
    if(editDaily){
        if(draft.daily.empty()){
            editorError=L"请至少添加一个时间";editor.focus={Act::PickTime,DailyTimes};editor.redraw();return;
        }
    }else{
        int value=parseNumber(editor.value(Minutes),1,720);
        if(value<1)return reject(L"提醒间隔可选 1 到 720 分钟",Minutes);
        draft.interval=value;
    }
    int nextId=5;
    for(auto& t:tasks.items){
        if(t.id!=draft.id&&t.name==draft.name)return reject(L"已有同名提醒，请换个名称",Title);
    }
    Config next=config;
    auto& schedule=next.schedule;
    const auto daily=editDaily?draft.daily:std::vector<int>{};
    if(auto old=schedule.find(draft.id)){
        if(old->daily!=daily){
            schedule.invalidate(old->id);old->daily=daily;old->interval=draft.interval;
            old->reset(now(),wall);
        }else if(!editDaily&&old->interval!=draft.interval){
            schedule.invalidate(old->id);old->due=now()+draft.interval*minute;
        }
        old->name=draft.name;old->note=draft.note;old->icon=draft.icon;old->interval=draft.interval;
        old->respectSnooze();
    }else{
        while(schedule.find(nextId))++nextId;
        auto item=draft;item.daily=daily;item.id=nextId;item.reset(now(),wall);
        schedule.items.push_back(std::move(item));
    }
    if(!commitSettings(std::move(next)))return;
    if(!draft.id)main.scroll=int(tasks.items.size())-4;
    cancelEdit();
    if(toast.hwnd){sizeCard();syncCat();}
    refresh();tick();
}
// 每页三个时间，输入再多也不会遮挡文案和保存按钮。
void App::paintTimes(Canvas& c){
    int count=int(draft.daily.size());
    int end=std::min(count,timePage+3);
    const int y=fieldBox(Minutes).y,mid=y+18;
    c.text({25,y,56,35},L"每天",13);
    int x=81;
    for(int i=timePage;i<end;++i,x+=91){
        int at=draft.daily[i];
        Box chip{x,y,84,35};
        editor.add({x,y,56,35},Act::EditTime,at);
        editor.add({x+56,y,28,35},Act::DeleteTime,at);
        bool over=editor.hot(Act::EditTime,at);
        c.rounded(chip,controlRadius,over?mistHover:foam);
        c.text({x+4,y,53,35},hm(at),14,ink,FW_NORMAL,center,Face::number);
        if(editor.hot(Act::DeleteTime,at))c.circle(x+69,mid,10,0xd3e6da);
        c.closeIcon(x+69,mid,muted);
    }
    if(count<1440){
        editor.button(c,{x,y,110,35},Act::PickTime,L"　 添加时间",DailyTimes,Button::Secondary);
        c.line(x+16,mid,x+26,mid,ink,1.25f);c.line(x+21,mid-5,x+21,mid+5,ink,1.25f);
    }
    if(count>3){
        auto range=timePage+1==end?num(end):num(timePage+1)+L" – "+num(end);
        c.text({303,244,135,26},range+L"  /  "+num(count),12,muted,400,center,Face::number);
        for(int dir:{-1,1}){
            bool enabled=dir<0?timePage>0:end<count;
            int cx=dir<0?293:455;
            if(enabled){
                editor.add({cx-14,243,28,27},Act::TimePage,dir);
                if(editor.hot(Act::TimePage,dir))c.circle(cx,257,12,foam);
            }
            c.chevron(cx,257,enabled?green:edge,dir);
        }
    }else c.text({202,244,267,26},L"错过的提醒不补发",12,muted,400,right);
}
void App::paintEditor(Canvas& c){
    c.text({25,13,190,36},draft.id?L"编辑提醒":L"添加提醒",22,ink,FW_NORMAL,left,Face::title,false,2);
    c.rounded({218,12,202,36},13,surface);
    for(int i=0;i<2;i++){
        Box b{221+i*98,15,98,30};
        c.segment(b,editDaily==bool(i),editor.hot(Act::Timing,i));
        c.text(b,i?L"每天定时":L"按间隔",13,editDaily==bool(i)?green:muted,editDaily==bool(i)?FW_BOLD:400,center);
        editor.add(b,Act::Timing,i);
    }
    if(editor.hot(Act::Close))c.rounded({438,14,32,32},controlRadius,0xfbeae5);
    c.closeIcon(454,30);editor.add({437,13,34,34},Act::Close);
    c.rounded({25,56,444,81},panelRadius,surface);
    c.spot(draft.icon,37,64,65);
    c.text({115,60,340,18},L"提醒预览",12,muted);
    auto title=trim(editor.value(Title)),note=trim(editor.value(Note));
    c.text({115,78,340,21},title.empty()?L"提醒名称":title,16,ink,FW_BOLD);
    c.text({115,99,340,36},note.empty()?L"写一句提醒自己的话":note,13,muted,400,left,Face::ui,true);
    c.text({25,139,190,22},L"提醒名称",13);
    if(editDaily){
        paintTimes(c);
    }else{
        const int y=fieldBox(Minutes).y;
        c.text({25,y,62,35},L"提醒间隔",13);
        c.rounded({88,y,260,35},13,surface);
        int minutes=parseNumber(editor.value(Minutes),1,720);
        for(int n=1;n<=4;n++){
            int value=n*15;Box b{91+(n-1)*64,y+3,62,29};
            c.segment(b,minutes==value,editor.hot(Act::Shortcut,value));
            c.text(b,num(value),13,minutes==value?green:ink,minutes==value?FW_BOLD:400,center,Face::number);
            editor.add(b,Act::Shortcut,value);
        }
        c.text({442,y,36,35},L"分钟",13);
    }
    c.text({25,244,170,26},L"提醒文案",13);
    c.text({25,326,154,24},L"选择图标",13);
    for(int i=0;i<10;i++){
        const Box icon{25+45*i,352,41,42};
        if(i==draft.icon||editor.hot(Act::SelectIcon,i))c.rounded(icon,9,foam,i==draft.icon?green:0);
        c.spot(i,icon.x,icon.y,icon.w);editor.add(icon,Act::SelectIcon,i);
    }
    const int bottom=editor.h-57;
    c.text({25,bottom-28,444,25},editorError,13,warning);
    if(draft.id>4)editor.button(c,{25,bottom,85,37},Act::Remove,confirmRemoval>Ms(GetTickCount64())?L"确认删除":L"删除此项",0,Button::Destructive);
    editor.button(c,{312,bottom,74,37},Act::Cancel,L"取消",0,Button::Secondary);
    editor.button(c,{395,bottom,74,37},Act::Save,L"保存",0,Button::Primary);
}
} // namespace restly
