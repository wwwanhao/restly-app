#pragma once
#include "application.hpp"
namespace restly {
void App::flash(Str text,bool inlineSound){
    saveWarning=false;
    soundNotice=inlineSound;
    notice=std::move(text);
    noticeUntil=GetTickCount64()+3000;
    main.redraw();
}
// 只在磁盘替换成功后提交新状态。next 是当前运行态的副本，保留截止点和撤销信息。
bool App::commitSettings(Config next){
    if(!writing||!saveConfig(configFile,next)){
        main.switching={};
        const Str message=writing?L"未保存，请检查目录权限或文件占用后重试":L"原配置无法读取，请解除占用后重启小憩";
        if(editor.hwnd){
            editorError=message;
            editor.redraw();
        }else if(menu.hwnd&&flyout==Flyout::Tray){
            menuError=writing?L"请检查目录权限或文件占用后重试":L"请先解除配置占用并重启小憩";
            menu.redraw();
        }else{
            flash(message);saveWarning=true;
            noticeUntil=GetTickCount64()+6500;
        }
        return false;
    }
    config=std::move(next);
    menuError.clear();
    if(saveWarning){notice.clear();noticeUntil=0;saveWarning=false;main.redraw();}
    return true;
}
unsigned App::reasons()const{
    unsigned flags=0;
    if(prefs.until>wall)flags|=Manual;
    if(locked&&prefs.lock)flags|=Locked;
    if(sleeping)flags|=Asleep;
    if(prefs.idle&&idleFor()>=prefs.idleMinutes*minute)flags|=Idle;
    if(prefs.quiet&&quietAt(prefs.from,prefs.to,minuteOfDay(wall)))flags|=Quiet;
    if(prefs.full&&inFullscreen())flags|=Full;
    return flags;
}
void App::sample(){
    const Ms previousWall=wall;
    wall=utcTime();
    const unsigned why=reasons();
    sampleActivity(time,tasks,prefs,awakeTime(),previousWall,wall,why,(why&Idle)?idleFor():0,locked);
    if(prefs.until&&prefs.until<=wall){
        prefs.until=0;
        // 过期的绝对时间重启后仍然无效，清理失败也不能阻止恢复。
        if(writing)saveConfig(configFile,config);
    }
}
bool App::audioAllowed(){
    if(locked||sleeping||time.stopped||reasons()||inFullscreen())return false;
    QUERY_USER_NOTIFICATION_STATE state{};
    return SUCCEEDED(SHQueryUserNotificationState(&state))&&state==QUNS_ACCEPTS_NOTIFICATIONS&&focusCheck.allows();
}
void App::playTone(bool preview,bool finish,bool automaticPreview){
    if(!preview&&!prefs.sound)return;
    if(preview&&soundNotice){notice.clear();soundNotice=false;main.redraw();}
    if(!prefs.volume){
        if(preview&&!automaticPreview)flash(L"调高音量即可试听",true);
        return;
    }
    if(!audioAllowed()){
        if(preview&&!automaticPreview)flash(time.stopped?L"暂停期间保持静音":L"免打扰期间保持静音",true);
        return;
    }
    if(!chime.play(prefs.tone,finish?std::max(1,prefs.volume*2/3):prefs.volume)&&preview&&!automaticPreview)
        flash(L"请检查音频设备",true);
}
void App::refresh(){
    main.redraw();menu.redraw();toast.redraw();editor.redraw();panel.redraw();
    updateTray(true);
}
void App::tick(){
    if(closing||!host)return;
    auto prev=reportedStops;
    const Ms undo=tasks.undoTime(now());
    sample();
    const Ms clock=GetTickCount64();
    if(chime.ends&&(clock>=chime.ends||!audioAllowed()))chime.stop();
    if(confirmRemoval && clock>=confirmRemoval){confirmRemoval=0;editorError.clear();editor.redraw();}
    if(noticeUntil && clock>=noticeUntil){notice.clear();noticeUntil=0;saveWarning=false;main.redraw();}
    if(bookNoticeUntil&&clock>=bookNoticeUntil){bookNoticeUntil=0;bookNotice.clear();toast.redraw();main.redraw();}
    if(prev!=time.stopped){
        reportedStops=time.stopped;
        if(time.stopped)hideCard(true);
        if(menu.hwnd&&flyout==Flyout::Tray)sizeMenu(true);
        refresh();
    }
    if(!time.stopped){
        const auto next=tasks.next();
        const Ms left=next.at-now();
        bool hold=false;
        if(!next.ids.empty()&&left<=2*second){
            LASTINPUTINFO info{sizeof(info),0};
            const Ms stamp=GetTickCount64();
            const Ms input=GetLastInputInfo(&info)?stamp-(DWORD(stamp)-info.dwTime):-1;
            hold=gate.hold(stamp,input,left);
        }else gate={};
        if(!hold&&!next.ids.empty()&&left<=0&&!readingBusy(clock)){
            auto ids=tasks.collect(now());
            if(!ids.empty()){notify(ids,false,true);refresh();}
        }
    }else gate={};
    quoteTick();
    if(undo&&!tasks.undoTime(now()))refresh();
    bool hidden=main.visible()&&obscured(main.hwnd);
    if(covered!=hidden){covered=hidden;main.redraw();toast.redraw();}
    if(windowScene())main.redraw();
    if(menu.visible())menu.redraw();
    if(panel.hwnd&&dialog.field==Until)panel.redraw();
    if(!trayAdded)addTray();
    else if(clock<tipUntil || clock-lastTip>=30000)updateTray();
    updateAnimation();
    // 接近到期、手动恢复和安静时段边界时，按实际剩余毫秒唤醒。
    Ms wait=main.visible()||menu.visible()||clock<tipUntil?1000:10000;
    if(toast.visible())wait=std::min<Ms>(wait,1000);
    if(bookNoticeUntil>clock)wait=std::min(wait,bookNoticeUntil-clock);
    if(readingClock.due>wall)wait=std::min(wait,readingClock.due-wall);
    else if(readingClock.due)wait=std::min<Ms>(wait,250); // 只有等待输入停顿时才保留已到期的时刻
    if(chime.ends)wait=std::min<Ms>(wait,200);
    if(time.stopped&(Idle|Full))wait=std::min<Ms>(wait,1500);
    if(noticeUntil>clock)wait=std::min(wait,noticeUntil-clock);
    if(prefs.until>wall)wait=std::min(wait,prefs.until-wall);
    if(prefs.quiet)wait=std::min(wait,minute-wall%minute);
    if(prefs.idle&&!(time.stopped&Idle))wait=std::min(wait,prefs.idleMinutes*minute-idleFor());
    if(!time.stopped){
        auto next=tasks.next();
        if(!next.ids.empty()){
            Ms left=next.at-now();
            Ms step=left>2*second?left-2*second:left>0?std::min<Ms>(200,left):200;
            wait=std::min(wait,step);
            if(left>0&&(main.visible()||menu.visible()))wait=std::min(wait,(left-1)%second+1);
        }
    }
    SetTimer(host,coreTimer,UINT(std::max<Ms>(15,wait)),nullptr);
}
void App::pauseUntil(Ms end){
    sample();
    Config next=config;next.options.until=end;
    if(!commitSettings(std::move(next)))return;
    menu.close();sample();
    if(end>wall)hideCard(true);
    refresh();tick();
}
void App::refit(){
    if(panel.hwnd&&dialog.field==Until)closePanel();
    menu.close();
    for(auto v:{&main,&editor,&panel})if(v->hwnd){
        RECT pos{};GetWindowRect(v->hwnd,&pos);
        auto mon=MonitorFromRect(&pos,MONITOR_DEFAULTTONEAREST);
        v->fit(mon,pos,monitorDpi(mon));
    }
    if(toast.hwnd)sizeCard(true);
}
void App::changePage(PageState target){
    // Esc 也会离开数字输入框，先走与鼠标点击相同的校验和保存路径。
    if(main.hwnd&&IsChild(main.hwnd,GetFocus()))SetFocus(main.hwnd);
    hoverReminder();
#ifndef RESTLY_TRIAL
    if(target.page==Page::General)loginState=login::inspect(login::shortcut()).state;
#endif
    setDeepReading(false);
    page=target.page;
    if(page==Page::Reading)shelf.remember(shelf.active(library));
    else readingPaper.clear();
    if(page==Page::Shelf)shelf.filter(library);
    main.scroll=target.scroll;main.limit=0;main.focus=target.focus;main.hover={};
    main.hits.clear();
    main.buildFields();
}
void App::navigate(Page target){
    if(page==target)return;
    const PageState origin{page,deepReading?passageScroll:main.scroll,main.focus};
    // 只有首页 → 日程 → 设置两层。设置分组互切时保留最初的来源。
    if(target==Page::Plan)beforePlan=origin;
    if(isSettings(target)&&!isSettings(page))beforeSettings=origin;
    Action focus{};
    if(main.focus)focus=(isSettings(page)&&isSettings(target))||target==Page::Reading||target==Page::Home
                          ?Action{Act::Nav,int(target)}:Action{Act::Back};
    changePage({target,0,focus});
}
void App::goBack(){
    if(isSettings(page))changePage(beforeSettings);
    else if(page==Page::Plan)changePage(beforePlan);
    else if(page==Page::Reading&&deepReading)bookAction(main,{Act::DeepRead});
    else if(page==Page::Reading&&shelf.returnScroll>=0)bookAction(main,{Act::Shelf});
    else if(page==Page::Reading)changePage({Page::Home});
    else if(page==Page::Shelf)changePage({Page::Reading});
}
void App::openMain(Act target){
    if(panel.hwnd){SetForegroundWindow(panel.hwnd);return;}
    if(editor.hwnd){SetForegroundWindow(editor.hwnd);return;}
    const bool opening=!main.hwnd;
    if(opening){
        sample();
        main.open(L"小憩 Restly",nearCursor(),{CW_USEDEFAULT,CW_USEDEFAULT},nullptr,false);
        if(!main.hwnd)return;
        covered=false;
        beforePlan={};beforeSettings={};
        toast.redraw();
    }
    // 在主窗首次绘制前选好内容，避免从托盘点开深读时先闪过首页。
    if(target==Act::Read||target==Act::DeepRead){
        changePage({Page::Reading});
        setDeepReading(target==Act::DeepRead);
        passageScroll=0;
        main.redraw();
    }else if(opening)changePage({target==Act::Settings?Page::Look:Page::Home});
    else if(target==Act::Settings&&!isSettings(page))navigate(Page::Look);
    main.show();
    tick();
}
void App::closeMain(){
    if(editor.hwnd||panel.hwnd)return;
    menu.close();
    setDeepReading(false);
    main.close();toast.redraw();
    tick();
}
static NOTIFYICONDATAW trayData(App& app){
    NOTIFYICONDATAW n{};
    n.cbSize=sizeof(n);n.hWnd=app.host;n.uID=1;
    n.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP|NIF_SHOWTIP;
    n.uCallbackMessage=trayEvent;n.hIcon=app.time.stopped?app.pausedIcon:app.icon;
#ifdef RESTLY_TRIAL
    Str content=L"小憩 · 桌面体验版\n";
#else
    Str content=L"小憩 · ";
#endif
    if(app.time.stopped){
        if(!(app.time.stopped&(Locked|Asleep|Full|Idle)))content+=L"已暂停\n";
        content+=app.pauseLabel();
    }else if(const auto next=app.tasks.next();!next.ids.empty()){
        const Ms left=std::max<Ms>(0,next.at-app.now()),due=app.when(next.at);
        const Str at=wallLabel(due,app.wall);
        // 安静时段会冻结倒计时，不能把剩余计时误报为实际等待时长。
        if(due>app.wall+left)
            content+=at+L" 提醒\n含安静时段 · 剩余计时 "+duration(left)+L"\n";
        else
            content+=duration(left)+(next.later?L" 后再提醒\n":L" 后提醒\n")+at+L"  ";
        content+=app.names(next.ids,3);
    }else content+=app.hasEnabled()?L"定时均在安静时段内":L"暂未开启提醒";
    wcsncpy_s(n.szTip,content.c_str(),_TRUNCATE);
    return n;
}
void App::addTray(){
    if(!host||closing)return;
    auto n=trayData(*this);
    trayAdded=Shell_NotifyIconW(NIM_ADD,&n)!=FALSE;
    if(trayAdded){
        n.uVersion=NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION,&n);
        lastTip=GetTickCount64();
    }
}
void App::updateTray(bool force){
    if(!trayAdded||closing)return;
    const Ms clock=GetTickCount64();
    if(!force&&clock-lastTip<800)return;
    auto n=trayData(*this);
    if(!Shell_NotifyIconW(NIM_MODIFY,&n))trayAdded=false;
    lastTip=clock;
}
void App::shutdown(){
    if(closing)return;
    closing=true;
    chime.stop();
    if(!host)return;
    if(trayAdded){
        NOTIFYICONDATAW n{};n.cbSize=sizeof(n);n.hWnd=host;n.uID=1;
        Shell_NotifyIconW(NIM_DELETE,&n);trayAdded=false;
    }
    KillTimer(host,coreTimer);KillTimer(host,frameTimer);
    WTSUnRegisterSessionNotification(host);
    panel.close();menu.close();editor.close();toast.close();main.close();
    DestroyWindow(host);host=nullptr;
    if(icon)DestroyIcon(icon);
    if(pausedIcon)DestroyIcon(pausedIcon);
    if(bigIcon)DestroyIcon(bigIcon);
}
LRESULT CALLBACK App::owner(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    auto app=reinterpret_cast<App*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if(msg==WM_NCCREATE){
        app=static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        app->host=h;SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(app));
    }
    return app?app->event(msg,wp,lp):DefWindowProcW(h,msg,wp,lp);
}
LRESULT App::event(UINT msg,WPARAM wp,LPARAM lp){
    if(msg==explorer&&explorer){trayAdded=false;addTray();return 0;}
    switch(msg){
      case WM_TIMER:
        if(wp==coreTimer)tick();
        if(wp==frameTimer)animate();
        return 0;
      case WM_CLOSE:shutdown();return 0;
      case WM_DESTROY:PostQuitMessage(0);return 0;
      case WM_QUERYENDSESSION:return TRUE;
      case WM_ENDSESSION:if(wp)shutdown();return 0;
      case showMain:openMain();return 0;
      case trayStatus:return trayAdded?1:0;
      case WM_DISPLAYCHANGE:refit();tick();return 0;
      case WM_TIMECHANGE:case WM_SETTINGCHANGE:
        if(msg==WM_TIMECHANGE){
            wall=0;gate={};
            if(library.fixed){
                auto stamp=utcTime();
                readingClock.start(library,stamp,localFromUtc(stamp)/day,false);
            }
        }
        if(msg==WM_SETTINGCHANGE && wp==SPI_SETWORKAREA)refit();
        allowMotion=animationsAllowed();tick();return 0;
      case WM_WTSSESSION_CHANGE:
        if(wp==WTS_SESSION_LOCK||wp==WTS_CONSOLE_DISCONNECT||wp==WTS_REMOTE_DISCONNECT)locked=true;
        if(wp==WTS_SESSION_UNLOCK||wp==WTS_CONSOLE_CONNECT||wp==WTS_REMOTE_CONNECT)locked=false;
        tick();return 0;
      case WM_POWERBROADCAST:
        if(wp==PBT_APMSUSPEND)sleeping=true;
        if(wp==PBT_APMRESUMEAUTOMATIC||wp==PBT_APMRESUMESUSPEND||wp==PBT_APMRESUMECRITICAL)sleeping=false;
        tick();return TRUE;
      case trayEvent:{
        auto code=LOWORD(lp);
        if(code==WM_MOUSEMOVE||code==NIN_POPUPOPEN){
            if(Ms(GetTickCount64())>=tipUntil){
                tipUntil=GetTickCount64()+6000;tick();
            }
        }else if(code==NIN_POPUPCLOSE)tipUntil=0;
        else if(code==NIN_SELECT||code==NIN_KEYSELECT||code==WM_LBUTTONUP)openMain();
        else if(code==WM_CONTEXTMENU||code==WM_RBUTTONUP)openMenu(Flyout::Tray);
        return 0;
      }
    }
    return DefWindowProcW(host,msg,wp,lp);
}
void App::start(bool silent){
    const auto status=loadConfig(configFile,config);
#ifdef RESTLY_TRIAL
    // 与旧版并行试用时，避免重复推送。已经保存的试用偏好优先。
    for(auto name:{L"Local\\Restly.Seaside.1.BF12DAB9",L"Local\\Restly.Seaside.ReadTrial.1"}){
        auto live=OpenMutexW(SYNCHRONIZE,FALSE,name);
        if(!live)continue;
        CloseHandle(live);
        if(status==Load::missing)for(auto& task:tasks.items)task.on=false;
        // 提醒和拾句分文件保存。下方 load 只在有有效拾句设置时覆盖此默认值。
        library.enabled=false;
        break;
    }
#endif
    if(status==Load::invalid){
        const Str backup=configFile+L".bak-"+num(utcTime());
        writing=MoveFileExW(configFile.c_str(),backup.c_str(),MOVEFILE_WRITE_THROUGH)!=FALSE;
        flash(writing?L"配置损坏，原件已备份，暂用默认设置":L"配置无法读取，原件已保留");
    }
    if(status==Load::unavailable){writing=false;flash(L"无法打开配置，本次使用临时设置");}
    allowMotion=animationsAllowed();
    auto getIcon=[&](int id,int size){return static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(id),IMAGE_ICON,size,size,0));};
    icon=getIcon(APP_ICON,GetSystemMetrics(SM_CXSMICON));
    pausedIcon=getIcon(PAUSED_ICON,GetSystemMetrics(SM_CXSMICON));
    bigIcon=getIcon(APP_ICON,48);
    WNDCLASSEXW cls{};cls.cbSize=sizeof(cls);cls.hInstance=instance;
    cls.hIcon=bigIcon;cls.hIconSm=icon;cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    cls.lpfnWndProc=View::proc;cls.lpszClassName=windowClass;
    if(!RegisterClassExW(&cls))return;
    cls.lpfnWndProc=owner;cls.lpszClassName=hostClass;cls.style=0;
    if(!RegisterClassExW(&cls))return;
    explorer=RegisterWindowMessageW(L"TaskbarCreated");
    host=CreateWindowExW(WS_EX_TOOLWINDOW,hostClass,L"Restly.Host",WS_POPUP,0,0,0,0,nullptr,nullptr,instance,this);
    if(!host)return;
    WTSRegisterSessionNotification(host,NOTIFY_FOR_THIS_SESSION);
    sample();
    auto books=reading::load(readingPath,library);
    readingWritable=books==Load::missing||books==Load::ok;
    if(!readingWritable)flash(L"拾句文件无法读取，已保留原件，本次仅可阅读");
    readingClock.start(library,wall,localFromUtc(wall)/day,silent);
    addTray();
    if(!silent||!writing)openMain();else tick();
}
} // namespace restly
