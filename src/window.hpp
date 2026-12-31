#pragma once
#include "application.hpp"
#include "panel.hpp"
#include "shadow.hpp"
namespace restly {
double View::layoutScale(RECT area,int dpi)const{
    // 窄屏上主窗可能已缩小。编辑窗沿用相同的布局比例，居中后仍有上下留白。
    const View& frame=kind==Kind::Editor?app.main:*this;
    return fitScale(area,frame.w,frame.h,dpi);
}
void View::shape(){
    if(!hwnd)return;
    const int curve=px(radius());
    HRGN region=CreateRoundRectRgn(0,0,px(w)+1,px(h)+1,curve*2,curve*2);
    if(!SetWindowRgn(hwnd,region,FALSE))DeleteObject(region);
}
void View::open(const wchar_t* name,HMONITOR mon,POINT pos,HWND owner,bool activate) {
    if(hwnd)return;
    const auto area=workArea(mon);
    scale=layoutScale(area,monitorDpi(mon));
    const int width=px(w),height=px(h);
    if(pos.x==CW_USEDEFAULT){
        pos.x=area.left+(area.right-area.left-width)/2;
        pos.y=area.top+(area.bottom-area.top-height)/2;
    }
    pos.x=std::clamp<LONG>(pos.x,area.left,area.right-width);
    pos.y=std::clamp<LONG>(pos.y,area.top,area.bottom-height);
    DWORD flags=WS_POPUP|WS_CLIPCHILDREN;
    DWORD ex=WS_EX_TOOLWINDOW;
    if(kind==Kind::Main){flags|=WS_SYSMENU|WS_MINIMIZEBOX;ex=WS_EX_APPWINDOW;}
    else if(kind==Kind::Toast)ex|=WS_EX_LAYERED|WS_EX_TOPMOST|WS_EX_NOACTIVATE;
    else if(kind==Kind::Menu)ex|=WS_EX_TOPMOST;
    app.art.begin();
    hwnd=CreateWindowExW(ex,windowClass,name,flags,pos.x,pos.y,width,height,owner,nullptr,app.instance,this);
    if(!hwnd)return;
    shape();
    if(kind==Kind::Toast){
        opacity=app.motion()?0:255;
        SetLayeredWindowAttributes(hwnd,0,opacity,LWA_ALPHA);
    }else if(kind==Kind::Main){
        const MARGINS frame{1,1,1,1};
        DwmExtendFrameIntoClientArea(hwnd,&frame);
    }
    if(activate)show();
}
void View::show(){
    if(!hwnd)return;
    ShowWindow(hwnd,kind==Kind::Toast?SW_SHOWNOACTIVATE:IsIconic(hwnd)?SW_RESTORE:SW_SHOW);
    if(kind!=Kind::Toast)SetForegroundWindow(hwnd);
    UpdateWindow(hwnd);
}
void View::paint(HDC target,RECT dirty){
    if(painting)return;
    painting=true;
    RECT client{};GetClientRect(hwnd,&client);
    bool resized=buffer.w!=client.right||buffer.h!=client.bottom;
    if(resized)valid=false;
    if(buffer.ensure(target,client.right,client.bottom)){
        Canvas c{buffer.dc,app.art,scale};
        if(kind==Kind::Main&&(!valid||frameDirty)){
            app.animation.prepareScene(c,!resized&&app.motion()&&app.prefs.scene);
        }
        if(!valid){
            hits.clear();
            c.fill({0,0,w,h},paper);
            content(c);
            if(kind!=Kind::Main)c.rounded({0,0,w,h},radius(),paper,rim,0);
            if(focus){
                auto b=bounds(focus);
                if(b.w && b.h && focus.type==Act::Nav){
                    c.rounded({b.x+1,b.y+1,b.w-2,b.h-2},controlRadius-1,0,green,0,1.8);
                }else if(b.w && b.h){
                    auto r=c.rect(b);
                    DrawFocusRect(c.dc,&r);
                }else focus={};
            }
            valid=true;
        }else if(frameDirty){
            if(kind==Kind::Main){
                int state=c.clip({0,225,337,315});
                app.animation.paintSky(c,true);
                if(focus.type==Act::Pet){auto r=c.rect(bounds(focus));DrawFocusRect(c.dc,&r);}
                c.restore(state);
            }else if(kind==Kind::Toast && !app.windowScene() && app.animation.cat.frames){
                Box box{15,(app.card.body-162)/2,110,110};
                c.fill(box,paper);
                app.animation.paintPostcard(c,box);
            }
        }
        frameDirty=false;
        BitBlt(target,dirty.left,dirty.top,dirty.right-dirty.left,dirty.bottom-dirty.top,
            buffer.dc,dirty.left,dirty.top,SRCCOPY);
    }
    painting=false;
}
void View::button(Canvas& c,Box b,Act type,const Str& text,int id,Button style){
    add(b,type,id);
    const bool over=hot(type,id);
    const bool down=over&&pressed==Action{type,id};
    const bool primary=style==Button::Primary,destructive=style==Button::Destructive;
    const bool row=kind==Kind::Toast&&id&&(type==Act::Skip||type==Act::Later);
    if(down&&app.motion())++b.y;
    Color color=ink;
    if(primary||destructive){
        color=white;
        Color bg=primary?(down?0x155e4f:over?0x22816b:green):(over?0x98392f:warning);
        c.rounded(b,controlRadius,bg);
    }else if(style==Button::Secondary){
        c.rounded(b,controlRadius,over?mistHover:foam);
        if(type==Act::Exit)color=warning;
    }else{
        if(over)c.rounded(b,controlRadius,surface);
        color=over?ink:ghost;
        if(row&&(hoverRow==id||focus==Action{type,id}))color=ink;
    }
    c.text(b,text,row?12:13,color,primary||destructive?FW_BOLD:FW_NORMAL,center);
}
void View::toggle(Canvas& c,int x,int y,Act type,int id,bool on,bool disabled) {
    if(!disabled)add({x-3,y-6,46,35},type,id);
    c.rounded({x,y,40,23},12,disabled?0xe2e6e2:on?(hot(type,id)?0x22816b:green):0xd1d9d4);
    float offset=on?17.f:0.f;
    if(switching==Action{type,id}&&app.motion()){
        float t=std::min(1.f,float(GetTickCount64()-switchAt)/220.f);
        offset+=(on?-17.f:17.f)*(1-t)*(1-t)*(1-t);
    }
    c.knob(x+11.5f+offset,y+11.5f,8.4f,!disabled&&hot(type,id));
}
void View::content(Canvas& c){
    if(kind==Kind::Main)app.paintMain(c);
    else if(kind==Kind::Toast)app.paintToast(c);
    else if(kind==Kind::Menu)app.paintMenu(c);
    else if(kind==Kind::Editor)app.paintEditor(c);
    else if(kind==Kind::Panel)app.paintPanel(c);
    for(auto& f:fields)if(GetWindowLongPtrW(f.h,GWL_STYLE)&WS_VISIBLE){
        c.rounded(f.b,controlRadius,f.id==Location?surface:white,GetFocus()==f.h?green:f.id==Location?0:edge);
        if(f.id==Search){
            Box b{f.b.x+f.b.w-55,f.b.y+2,53,f.b.h-4};
            if(app.shelf.query.empty())c.text(b,L"Ctrl+F",12,muted,400,center);
            else button(c,b,Act::ClearQuery,L"清空");
        }
    }
}
LRESULT CALLBACK View::proc(HWND wnd,UINT msg,WPARAM wp,LPARAM lp){
    auto view=reinterpret_cast<View*>(GetWindowLongPtrW(wnd,GWLP_USERDATA));
    if(msg==WM_NCCREATE){
        view=static_cast<View*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        view->hwnd=wnd;
        SetWindowLongPtrW(wnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(view));
    }
    if(!view)return DefWindowProcW(wnd,msg,wp,lp);
    return view->message(msg,wp,lp);
}
LRESULT View::message(UINT msg,WPARAM wp,LPARAM lp) {
    HWND win=hwnd;
    switch(msg){
        case WM_ERASEBKGND:return 1;
        case WM_CTLCOLORSTATIC:{
            if(kind!=Kind::Panel||HWND(lp)!=input(Location))break;
            HDC dc=reinterpret_cast<HDC>(wp);
            SetTextColor(dc,rgb(ink));SetBkColor(dc,rgb(surface));SetDCBrushColor(dc,rgb(surface));
            return LRESULT(GetStockObject(DC_BRUSH));
        }
        case WM_CTLCOLOREDIT:{
            HDC dc=reinterpret_cast<HDC>(wp);
            SetTextColor(dc,rgb(ink));SetBkColor(dc,rgb(white));
            return LRESULT(GetStockObject(WHITE_BRUSH));
        }
        case WM_COMMAND:
            if(loading||!lp)return 0;
            if(HIWORD(wp)==EN_KILLFOCUS)acceptField(LOWORD(wp));
            if(HIWORD(wp)==EN_SETFOCUS)focus={};
            if(HIWORD(wp)==EN_CHANGE&&kind==Kind::Main&&LOWORD(wp)==Search&&app.page==Page::Shelf){
                app.shelf.query=value(Search);
                app.shelf.filter(app.library);
                scroll=0;hover=focus=pressed={};hits.clear();
            }
            if(HIWORD(wp)==EN_CHANGE&&kind==Kind::Panel&&app.dialog.purpose==Act::QuoteAdd)
                app.dialog.error.clear();
            if(HIWORD(wp)==EN_CHANGE && kind==Kind::Editor){
                app.editorError.clear();app.confirmRemoval=0;
            }
            redraw();return 0;
        case WM_DPICHANGED:
            if(kind==Kind::Main||kind==Kind::Editor||kind==Kind::Panel){
                auto pos=*reinterpret_cast<const RECT*>(lp);
                fit(MonitorFromRect(&pos,MONITOR_DEFAULTTONEAREST),pos,HIWORD(wp));
            }
            return 0;
        case WM_PAINT:{
            PAINTSTRUCT ps{};HDC dc=BeginPaint(win,&ps);
            paint(dc,ps.rcPaint);EndPaint(win,&ps);return 0;
        }
        case WM_PRINTCLIENT:{
            RECT r{};GetClientRect(win,&r);paint(reinterpret_cast<HDC>(wp),r);return 0;
        }
        case WM_ENTERSIZEMOVE:moving=true;break;
        case WM_EXITSIZEMOVE:
            moving=false;
            if(kind==Kind::Main&&app.comparingQuote())app.sizeCard();
            break;
        case WM_MOVE:
            // 拖动时等松手再排版。系统快捷键跨屏没有拖动消息，直接跟随。
            if(kind==Kind::Main&&!moving&&app.comparingQuote()&&!IsIconic(win)&&
               MonitorFromWindow(win,MONITOR_DEFAULTTONEAREST)!=MonitorFromRect(&app.card.area,MONITOR_DEFAULTTONEAREST))
                app.sizeCard();
            break;
        case WM_WINDOWPOSCHANGED:
            castShadow();break;
        case WM_NCDESTROY:{
            if(shadow){DestroyWindow(shadow);shadow=nullptr;}
            halo.clear();opacity=255;tentativeVolume=-1;
            if(kind==Kind::Main){
                app.hoverReminder();
                app.readingPaper.clear();
                app.animation.backdrop.clear();app.animation.previousScene.clear();app.animation.shown=-2;
            }
            buffer.clear();valid=frameDirty=false;hits.clear();fields.clear();hover=focus=pressed={};
            tracking=moving=false;switching={};hoverRow=-1;hwnd=nullptr;
            SetWindowLongPtrW(win,GWLP_USERDATA,0);
            return DefWindowProcW(win,msg,wp,lp);
        }
        case WM_CONTEXTMENU:
            if(kind==Kind::Main&&!IsChild(win,HWND(wp))){app.openMenu(Flyout::Tray);return 0;}
            break;
        case WM_MOUSEACTIVATE:if(kind==Kind::Toast)return MA_NOACTIVATE;break;
        case WM_NCHITTEST:{
            POINT pt{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            ScreenToClient(win,&pt);int x=dip(pt.x),y=dip(pt.y);
            if((kind==Kind::Main||kind==Kind::Editor||kind==Kind::Panel)&&!at(x,y)&&y<60)return HTCAPTION;
            return HTCLIENT;
        }
        case WM_SETCURSOR:
            if(LOWORD(lp)==HTCLIENT){SetCursor(LoadCursorW(nullptr,hover?IDC_HAND:IDC_ARROW));return TRUE;}
            break;
        case WM_MOUSEMOVE:{
            if(!tracking){
                TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,win,0};
                tracking=TrackMouseEvent(&t)!=FALSE;
                if(kind==Kind::Toast)app.card.held=true;
            }
            const int x=dip(GET_X_LPARAM(lp)),y=dip(GET_Y_LPARAM(lp));
            if(pressed.type==Act::ShelfBar){
                scrollBy(ShelfTrack(limit,scroll).offset(y-shelfGrab)-scroll);
                return 0;
            }
            if(pressed.type==Act::Volume){
                int level=volumeAt(x);
                if(tentativeVolume!=level){tentativeVolume=level;redraw();}
                return 0;
            }
            if(kind==Kind::Main&&app.page==Page::Home)app.hoverReminder(x,y);
            if(kind==Kind::Toast&&app.card.multiple()){
                int pos=y-(app.card.body-49),index=scroll+pos/45;
                const auto& card=app.card;
                int id=pos>=0&&pos<45*card.maxRows&&x>=14&&x<376&&index<int(card.rows.size())?
                    card.rows[index].id:-1;
                if(hoverRow!=id){hoverRow=id;redraw();}
            }
            auto item=at(x,y);
            if(item!=hover){hover=item;redraw();}
            return 0;
        }
        case WM_MOUSELEAVE:
            tracking=false;hover={};hoverRow=-1;
            if(kind==Kind::Main)app.hoverReminder();
            if(kind==Kind::Toast)pressed={};
            redraw();return 0;
        case WM_LBUTTONDOWN:
            if(kind!=Kind::Toast&&IsChild(win,GetFocus()))SetFocus(win);
            // 在原位按下时不重新请求 TME_LEAVE，避免延迟到达的移出消息取消本次点击。
            if(kind==Kind::Toast)app.card.held=true;
            focus={};pressed=at(dip(GET_X_LPARAM(lp)),dip(GET_Y_LPARAM(lp)));
            if(pressed)redraw();
            if(pressed&&kind!=Kind::Toast)SetCapture(win);
            if(pressed.type==Act::ShelfBar){
                const ShelfTrack bar(limit,scroll);
                int y=dip(GET_Y_LPARAM(lp));
                shelfGrab=y>=bar.top&&y<bar.top+bar.thumb?y-bar.top:bar.thumb/2;
                if(y-shelfGrab!=bar.top)scrollBy(bar.offset(y-shelfGrab)-scroll);
            }
            if(pressed.type==Act::Volume){
                tentativeVolume=volumeAt(dip(GET_X_LPARAM(lp)));
                app.chime.stop();redraw();
            }
            return 0;
        case WM_LBUTTONUP:{
            Action item=pressed;pressed={};if(item)redraw();
            tentativeVolume=-1;
            if(GetCapture()==win)ReleaseCapture();
            if(item.type==Act::ShelfBar)return 0;
            if(item.type==Act::Volume){
                app.changeVolume(volumeAt(dip(GET_X_LPARAM(lp))));return 0;
            }
            if(item&&item==at(dip(GET_X_LPARAM(lp)),dip(GET_Y_LPARAM(lp))))action(item);
            return 0;
        }
        case WM_CANCELMODE:
            if(kind==Kind::Toast){pressed={};redraw();}
            break;
        case WM_CAPTURECHANGED:
            if(pressed||tentativeVolume>=0){tentativeVolume=-1;redraw();}
            pressed={};return 0;
        case WM_MOUSEWHEEL:
            if(kind==Kind::Panel&&app.dialog.purpose==Act::PickTime)
                app.chooseTime({Act::Adjust,GET_WHEEL_DELTA_WPARAM(wp)>0?1:-1});
            else if(kind==Kind::Editor&&app.editDaily)
                action({Act::TimePage,GET_WHEEL_DELTA_WPARAM(wp)>0?-1:1});
            else if(limit>0)scrollBy(GET_WHEEL_DELTA_WPARAM(wp)>0?-1:1);
            return 0;
        case WM_SIZE:
            if(kind==Kind::Main&&wp==SIZE_MINIMIZED)app.updateAnimation();
            break;
        case WM_SYSCOMMAND:
            if((wp&0xfff0)==SC_MINIMIZE && kind==Kind::Main){app.closeMain();return 0;}
            break;
        case WM_ACTIVATE:
            if(kind==Kind::Menu&&LOWORD(wp)==WA_INACTIVE)PostMessageW(win,dismissMenu,0,0);
            if(kind==Kind::Panel&&app.dialog.field==Until&&LOWORD(wp)==WA_INACTIVE)
                PostMessageW(win,dismissMenu,0,0);
            break;
        case dismissMenu:
            if(GetActiveWindow()!=win){
                if(kind==Kind::Panel){app.closePanel();app.menu.close();}
                else if(!app.panel.hwnd)close();
            }
            return 0;
        case WM_CLOSE:
            if(kind==Kind::Main)app.closeMain();
            else if(kind==Kind::Toast)app.hideCard();
            else if(kind==Kind::Editor)app.cancelEdit();
            else if(kind==Kind::Panel)app.closePanel();
            else close();
            return 0;
    }
    return DefWindowProcW(win,msg,wp,lp);
}
void View::fit(HMONITOR monitor,RECT pos,int dpi){
    if(!hwnd)return;
    auto area=workArea(monitor);
    scale=layoutScale(area,dpi);
    int width=px(w),height=px(h);
    const int x=std::clamp<LONG>(pos.left,area.left,area.right-width);
    const int y=std::clamp<LONG>(pos.top,area.top,area.bottom-height);
    SetWindowPos(hwnd,nullptr,x,y,width,height,SWP_NOACTIVATE|SWP_NOZORDER);
    for(auto& f:fields){
        auto b=f.b;int pad=fieldPadding(f.id,b);
        SetWindowPos(f.h,nullptr,px(b.x+9),px(b.y+pad),px(fieldWidth(f.id,b)),px(b.h-pad*2),SWP_NOACTIVATE|SWP_NOZORDER);
        SendMessageW(f.h,WM_SETFONT,WPARAM(app.art.font(px(f.id==Location?13:14),400)),TRUE);
    }
    if(kind==Kind::Panel){fitLocation();fitExcerpt();}
    shape();redraw();
}
void View::focusStep(int direction){
    auto all=hits;
    all.erase(std::remove_if(all.begin(),all.end(),[](const Hit& h){return h.a.type==Act::ShelfBar;}),all.end());
    for(auto& f:fields)if(IsWindowVisible(f.h))all.push_back({f.b,{Act::Input,f.id}});
    if(all.empty())return;
    std::stable_sort(all.begin(),all.end(),[this](const Hit& a,const Hit& b){
        auto caption=[](Action v){return v.type==Act::Minimize||v.type==Act::Close;};
        if(kind==Kind::Main&&caption(a.a)!=caption(b.a))return !caption(a.a);
        return a.b.y==b.b.y?a.b.x<b.b.x:a.b.y<b.b.y;
    });
    Action old=focus;
    for(auto& f:fields)if(GetFocus()==f.h)old={Act::Input,f.id};
    int j=direction>0?-1:0,n=int(all.size());
    for(int i=0;i<n;i++)if(all[i].a==old)j=i;
    Action next=all[(j+n+direction)%n].a;
    if(next.type==Act::Input){
        auto child=input(next.id);SetFocus(child);SendMessageW(child,EM_SETSEL,0,-1);
    }else {SetFocus(hwnd);focus=next;redraw();}
}
bool View::shelfKey(HWND target,UINT key){
    const auto& items=app.shelf.results;
    const int n=int(items.size()),rows=reading::Shelf::pageSize;
    const bool search=target==input(Search);
    if(search&&key==VK_RETURN){
        if(n)action({Act::QuoteSelect,items[std::min(scroll,n-1)]});
        return true;
    }
    const bool page=key==VK_PRIOR||key==VK_NEXT;
    if(!n||(!page&&key!=VK_DOWN&&key!=VK_UP&&key!=VK_HOME&&key!=VK_END))return false;
    // 从搜索框按下进入首条结果。上键留给编辑框，不绕到本页末行。
    if(search&&(key==VK_UP||key==VK_HOME||key==VK_END))return false;
    bool row=!search&&(focus.type==Act::QuoteSelect||focus.type==Act::Star||
             (focus.id&&(focus.type==Act::QuoteAdd||focus.type==Act::QuoteDelete)));
    if(!row&&!search&&focus&&!page)return false;
    int index=row?int(std::find(items.begin(),items.end(),focus.id)-items.begin()):scroll;
    if(key==VK_UP&&row&&index==0){
        SetFocus(input(Search));return true;
    }
    int next=key==VK_HOME?0:key==VK_END?n-1:page?index+(key==VK_NEXT?rows:-rows):
             row?index+(key==VK_DOWN?1:-1):key==VK_DOWN?scroll:scroll+rows-1;
    next=std::clamp(next,0,n-1);
    limit=std::max(0,n-rows);
    if(page)scroll=std::clamp(scroll+(key==VK_NEXT?rows:-rows),0,limit);
    scroll=std::clamp(scroll,std::max(0,next-rows+1),std::min(limit,next));
    SetFocus(hwnd);
    focus={row?focus.type:Act::QuoteSelect,items[next]};
    hover={};redraw();UpdateWindow(hwnd);
    return true;
}
bool View::dispatchKey(HWND target,UINT key){
    if(pressed.type==Act::ShelfBar){
        if(key==VK_ESCAPE){ReleaseCapture();pressed={};redraw();}
        return true;
    }
    if(kind==Kind::Main&&(app.page==Page::Reading||app.page==Page::Shelf)){
        if(key=='F'&&GetKeyState(VK_CONTROL)<0){
            if(app.page==Page::Reading)action({Act::Shelf,reading::Shelf::All});
            if(auto field=input(Search)){SetFocus(field);SendMessageW(field,EM_SETSEL,0,-1);}
            return true;
        }
        if(key==VK_ESCAPE&&app.page==Page::Shelf&&!app.shelf.query.empty()){
            action({Act::ClearQuery});return true;
        }
        if(app.page==Page::Shelf&&shelfKey(target,key))return true;
    }
    if(pressed.type==Act::Volume){
        if(key==VK_ESCAPE){ReleaseCapture();pressed={};tentativeVolume=-1;redraw();}
        return true;
    }
    if(key==VK_ESCAPE){
        if(kind==Kind::Main && app.page!=Page::Home)app.goBack();
        else if(kind==Kind::Menu && app.expandedMenu){app.expandedMenu=false;app.sizeMenu();}
        else SendMessageW(hwnd,WM_CLOSE,0,0);
        return true;
    }
    if(key==VK_TAB){focusStep(GetKeyState(VK_SHIFT)<0?-1:1);return true;}
    if(kind==Kind::Main&&target==hwnd&&focus.type==Act::Shelf&&app.page==Page::Shelf&&
       (key==VK_LEFT||key==VK_RIGHT)){
        int n=reading::Shelf::TabCount;
        action({Act::Shelf,(app.shelf.tab+(key==VK_LEFT?n-1:1))%n});return true;
    }
    if(kind==Kind::Main&&target==hwnd&&focus.type==Act::Nav&&!isSettings(app.page)&&
       (key==VK_LEFT||key==VK_RIGHT)){
        action({Act::Nav,int(app.page==Page::Reading?Page::Home:Page::Reading)});return true;
    }
    if(kind==Kind::Main&&target==hwnd&&focus.type==Act::Nav&&isSettings(app.page)&&
       (key==VK_LEFT||key==VK_RIGHT)){
        const int first=int(Page::Look),last=int(Page::Books);
        int next=focus.id+(key==VK_RIGHT?1:-1);
        action({Act::Nav,next>last?first:next<first?last:next});
        return true;
    }
    if(kind==Kind::Panel&&app.dialog.purpose==Act::PickTime){
        int delta=key==VK_RIGHT?60:key==VK_LEFT?-60:key==VK_UP?1:key==VK_DOWN?-1:0;
        if(delta){focus={};app.chooseTime({Act::Adjust,delta});return true;}
    }
    if(focus.type==Act::Volume){
        int level=app.prefs.volume;
        if(key==VK_HOME)level=0;
        else if(key==VK_END)level=100;
        else if(key==VK_LEFT||key==VK_DOWN)--level;
        else if(key==VK_RIGHT||key==VK_UP)++level;
        else if(key!=VK_RETURN&&key!=VK_SPACE)return false;
        app.changeVolume(std::clamp(level,0,100));return true;
    }
    if(target!=hwnd){
        if(key==VK_RETURN){
            if(target==input(Excerpt)&&GetKeyState(VK_CONTROL)>=0)return false;
            if(target==input(Note)&&GetKeyState(VK_SHIFT)<0)return false;
            if(kind==Kind::Panel){app.closePanel(true);return true;}
            if(kind==Kind::Editor)action({Act::Save});
            else if(GetFocus()==target)SetFocus(hwnd);
            else acceptField(GetDlgCtrlID(target));
            return true;
        }
        if(key=='A'&&GetKeyState(VK_CONTROL)<0){SendMessageW(target,EM_SETSEL,0,-1);return true;}
        return false;
    }
    if(key==VK_RETURN||key==VK_SPACE){
        if(focus&&bounds(focus).w)action(focus);
        else if(key==VK_RETURN&&kind==Kind::Editor)action({Act::Save});
        else if(key==VK_RETURN&&kind==Kind::Panel)app.closePanel(true);
        return true;
    }
    if(kind==Kind::Menu && (key==VK_UP||key==VK_DOWN)){focusStep(key==VK_UP?-1:1);return true;}
    if(limit&&(key==VK_UP||key==VK_DOWN)&&kind==Kind::Main&&(app.page==Page::Reading||app.page==Page::Shelf)){
        scrollBy(key==VK_UP?-1:1);return true;
    }
    if(limit&&(key==VK_PRIOR||key==VK_NEXT)){scrollBy(key==VK_PRIOR?-4:4);return true;}
    return false;
}
void View::scrollBy(int amount){
    if(kind==Kind::Main)app.hoverReminder();
    const int next=std::clamp(scroll+amount,0,limit);
    if(kind==Kind::Toast&&next!=scroll)app.card.renew(GetTickCount64());
    scroll=next;hover={};focus={};hoverRow=-1;redraw();
}
void View::action(Action a){
    app.sample();
    if(a.type>=Act::Read){app.bookAction(*this,a);return;}
    auto t=app.tasks.find(a.id);
    if((a.type==Act::Toggle||a.type==Act::TogglePref)&&app.motion()){switching=a;switchAt=GetTickCount64();}
    switch(a.type){
        case Act::Minimize:case Act::Close:SendMessageW(hwnd,WM_CLOSE,0,0);return;
        case Act::Settings:
            if(kind==Kind::Menu){close();app.openMain(Act::Settings);return;}
            app.navigate(app.page==Page::Reading||app.page==Page::Shelf?Page::Books:Page::Look);break;
        case Act::Exit:app.shutdown();return;
        case Act::Plan:app.navigate(Page::Plan);break;
        case Act::Back:app.goBack();break;
        case Act::Nav:app.navigate(Page(a.id));break;
        case Act::SkipAhead:app.tasks.skipNext(app.now());break;
        case Act::Undo:app.tasks.undo(app.now());break;
        case Act::Toggle:
            if(t){
                const bool enable=!t->on;
                Config next=app.config;
                next.schedule.setEnabled(a.id,enable,app.now());
                if(!app.commitSettings(std::move(next)))return;
                if(!enable)app.removeCardItem(a.id);
            }
            break;
        case Act::Pet:app.animation.touch();app.updateAnimation();return;
        case Act::TogglePref:app.setPref(a.id);return;
        case Act::Defaults:case Act::Startup:case Act::Info:
        case Act::PickTime:app.openPanel(a.type,a.id);return;
        case Act::Browse:app.chooseStartup();return;
        case Act::Reveal:
            if(!login::reveal(hwnd,app.dialog.path)){
                app.dialog.error=L"无法打开文件夹，请检查路径或访问权限";redraw();
            }
            return;
        case Act::EditTime:app.openPanel(Act::PickTime,DailyTimes,a.id);return;
        case Act::QuickTime:case Act::Adjust:case Act::Hour:case Act::Minute:app.chooseTime(a);return;
        case Act::Accept:case Act::Discard:app.closePanel(a.type==Act::Accept);return;
        case Act::DeleteTime:case Act::TimePage:{
            auto& times=app.draft.daily;
            if(a.type==Act::DeleteTime){
                times.erase(std::remove(times.begin(),times.end(),a.id),times.end());
                app.confirmRemoval=0;app.editorError.clear();
            }else app.timePage+=3*a.id;
            app.timePage=std::clamp(app.timePage,0,(std::max(0,int(times.size())-1)/3)*3);
            focus=hover={};redraw();return;
        }
        case Act::Test:app.notify({a.id},true);return;
        case Act::Preview:app.notify({1,2,3},true);return;
        case Act::Immediate:app.remindNow();return;
        case Act::RestEyes:app.restEyes();return;
        case Act::LookAway:
            if(app.card.leaving||!app.card.receipt.empty())return;
            app.restEyes();return;
        case Act::Mute:{
            auto next=app.config;next.options.sound=!app.prefs.sound;
            if(!app.commitSettings(std::move(next)))return;
            if(!app.prefs.sound)app.chime.stop();
            close();break;
        }
        case Act::Listen:app.playTone(true);return;
        case Act::ToneMenu:app.openMenu(Flyout::Tone);return;
        case Act::ChooseTone:{
            auto next=app.config;
            next.options.tone=a.id;close();
            if(!app.commitSettings(std::move(next)))return;
            app.chime.stop();break;
        }
        case Act::Done:case Act::Skip:case Act::Later:app.decide(a.type,a.id);return;
        case Act::QuickPause:app.pauseUntil(app.wall+30*minute);return;
        case Act::Pause:
            if(app.time.stopped&Manual)app.pauseUntil(0);
            else app.openMenu(Flyout::Pause);
            return;
        case Act::Interval:
            if(t&&t->fixed())app.edit(a.id,true);
            else app.openMenu(Flyout::Interval,a.id);
            return;
        case Act::Timing:
            if(app.editDaily!=bool(a.id)){
                app.editDaily=a.id!=0;app.editorError.clear();app.confirmRemoval=0;
                ShowWindow(input(Minutes),app.editDaily?SW_HIDE:SW_SHOWNA);
                SetFocus(app.editDaily?hwnd:input(Minutes));
                focus={};redraw();
            }
            return;
        case Act::PauseMenu:app.expandedMenu=!app.expandedMenu;app.sizeMenu();return;
        case Act::Timed:app.pauseUntil(a.id?app.wall+a.id*minute:localEnd(app.wall,0));return;
        case Act::New:case Act::Edit:app.edit(a.id);return;
        case Act::CustomInterval:app.edit(a.id,true);return;
        case Act::SelectIcon:app.draft.icon=a.id;redraw();return;
        case Act::Shortcut:SetWindowTextW(input(Minutes),num(a.id).c_str());redraw();return;
        case Act::Cancel:app.cancelEdit();return;
        case Act::Save:app.saveEdit();return;
        case Act::Remove:{
            if(app.draft.id<=4)return;
            if(app.confirmRemoval<=Ms(GetTickCount64())){
                app.confirmRemoval=GetTickCount64()+5000;
                app.editorError=L"再点一次「确认删除」将移除此提醒";redraw();return;
            }
            app.confirmRemoval=0;
            Config next=app.config;
            next.schedule.invalidate(app.draft.id);
            auto& all=next.schedule.items;
            all.erase(std::remove_if(all.begin(),all.end(),[&](auto& x){return x.id==app.draft.id;}),all.end());
            if(!app.commitSettings(std::move(next)))return;
            app.removeCardItem(app.draft.id);app.cancelEdit();break;
        }
        case Act::ScrollUp:case Act::ScrollDown:{
            int step=kind==Kind::Main&&app.page==Page::Shelf?reading::Shelf::pageSize:1;
            scrollBy(a.type==Act::ScrollUp?-step:step);return;
        }
        case Act::SetInterval:close();app.changeInterval(app.intervalId,a.id);return;
        default:break;
    }
    app.refresh();app.tick();
}
} // namespace restly
