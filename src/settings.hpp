#pragma once
#include "application.hpp"

namespace restly {
enum Pref {Motion=1,Scene,Ambient,Sound,WhenIdle,WhenLocked,WhenFull,QuietHours,ResetHealth};
void App::setPref(int key){
    Config next=config;
    auto& options=next.options;
    switch(key){
        case Motion:options.motion=!prefs.motion;break;
        case Scene:options.scene=!prefs.scene;break;
        case Ambient:options.ambient=!prefs.ambient;break;
        case Sound:options.sound=!prefs.sound;break;
        case WhenIdle:options.idle=!prefs.idle;break;
        case WhenLocked:options.lock=!prefs.lock;break;
        case WhenFull:options.full=!prefs.full;break;
        case QuietHours:options.quiet=!prefs.quiet;break;
        case ResetHealth:options.resetAfterAway=!prefs.resetAfterAway;break;
        default:return;
    }
    if(!commitSettings(std::move(next)))return;
    if(key==Sound&&!prefs.sound)chime.stop();
    if(page==Page::Quiet)main.buildFields();
    refresh();tick();
}
// 拖动时只更新显示，松手时保存一次，成功后试听。
void App::changeVolume(int level){
    if(level!=prefs.volume){
        auto next=config;
        next.options.volume=level;
        if(!commitSettings(std::move(next))){main.redraw();return;}
    }
    chime.stop();
    playTone(true,false,true);
    main.redraw();tick();
}
void App::chooseStartup(){
    Str file=dialog.target;
    auto picked=login::choose(panel.hwnd,file);
    if(!panel.hwnd||picked==login::Pick::Cancel)return;
    dialog.invalidSelection=picked==login::Pick::Error||!login::validTarget(file);
    if(picked==login::Pick::Error)dialog.error=L"无法打开文件选择器，请重试";
    else if(dialog.invalidSelection)dialog.error=L"请选择带有小憩产品信息的 Restly.exe";
    else{
        dialog.target=file;
        SetWindowTextW(panel.input(Location),file.c_str());
        panel.fitLocation();
        dialog.error.clear();
    }
    panel.redraw();
}
bool App::startup(){
    if(dialog.invalidSelection)return false;
    const auto before=login::inspect(dialog.path);
    const auto target=dialog.enable?dialog.target:Str{};
    if(!(before==dialog.previous))dialog.error=L"启动项已变化，请关闭窗口后重新确认";
    else if(dialog.enable&&!login::validTarget(target))dialog.error=L"程序不存在或无法识别，请更改启动程序";
    else{
        const login::Binding expected{dialog.enable?login::State::On:login::State::Off,target};
        if(before==expected||login::change(dialog.path,before,target)){
            auto after=login::inspect(dialog.path);
            loginState=after.state;
            main.redraw();
            if(after==expected)return true;
        }
        dialog.error=L"未能更改启动项，请检查启动文件夹权限";
    }
    loginState=login::inspect(dialog.path).state;
    main.redraw();panel.redraw();return false;
}
void App::restore(){
    sample();Config defaults;defaults.schedule.restart(now());
    if(!commitSettings(std::move(defaults)))return;
    chime.stop();hideCard(true);main.scroll=0;flash(L"已恢复默认设置");refresh();tick();
}
void App::paintSettings(Canvas& c){
    c.text({371,77,125,36},L"设置",22,ink,FW_NORMAL,left,Face::title,false,2);
    c.rounded({452,76,356,39},14,surface);
    int tabX=456;
    auto tab=[&](Page section,const wchar_t* name,int width){
        const bool active=page==section,over=main.hot(Act::Nav,int(section));
        Box b{tabX,80,width,31};
        main.add(b,Act::Nav,int(section));
        c.segment(b,active,over);
        c.text(b,name,13,active?green:over?ink:muted,active?FW_BOLD:FW_NORMAL,center);
        tabX+=width;
    };
    tab(Page::Look,L"弹窗与声音",116);
    tab(Page::Quiet,L"免打扰",84);
    tab(Page::General,L"通用",74);
    tab(Page::Books,L"拾句",74);
    if(page==Page::Books){paintReadingPrefs(c);return;}
    auto row=[&](int y,const Str& name,const Str& note,int x=371,int width=334,bool disabled=false){
        c.text({x,y-23,width,23},name,14,disabled?muted:ink,FW_BOLD);
        c.text({x,y,width,23},note,12,disabled?0x718480:muted);
    };
    auto ruleAt=[&](int y){c.fill({371,y,437,1},rule);};
    auto tickBox=[&](int y,int which,bool on,bool disabled=false){
        main.toggle(c,768,y-11,Act::TogglePref,which,on,disabled);
    };
    if(page==Page::Look){
        row(160,L"弹窗停留时间",L"悬停或远眺时暂停，处理一项后重新计时");
        c.text({789,142,30,37},L"秒",13);
        ruleAt(191);
        row(221,L"界面动效",allowMotion?L"跟随系统的减少动态效果偏好":L"Windows 已关闭动画效果");
        tickBox(221,Motion,prefs.motion);
        c.line(376,250,376,320,edge);c.line(376,273,386,273,edge);c.line(376,320,386,320,edge);
        row(273,L"猫咪与海面",animation.failed?L"当前系统无法解码，已保留静态插画":L"摸猫时慢慢眨眼，提醒时跟着做动作",395,348,!motion());
        tickBox(273,Scene,prefs.scene,!motion());
        auto dim=!motion()||!prefs.scene;
        row(322,L"待机动画",L"猫咪会打盹、甩尾，海上偶尔有帆船经过",395,348,dim);
        tickBox(322,Ambient,prefs.ambient,dim);

        c.rounded({355,356,469,106},panelRadius,surface);
        int volume=main.tentativeVolume>=0?main.tentativeVolume:prefs.volume;
        row(387,L"提示音",soundNotice&&!notice.empty()?notice:!volume?L"当前音量为零":
            prefs.sound?L"免打扰时保持安静":L"仅在试听和调音时播放",371,184);
        main.button(c,{562,370,99,34},Act::ToneMenu,tones[prefs.tone]+Str(L"　"),0,Button::Secondary);
        c.chevron(644,387,ink,0);
        main.button(c,{671,370,67,34},Act::Listen,L"试听",0,Button::Secondary);
        tickBox(387,Sound,prefs.sound);
        c.text({371,413,55,36},L"音量",13,muted);
        Box slider{volumeLeft-12,412,volumeSpan+24,38};
        main.add(slider,Act::Volume);
        int x=volumeLeft+(volumeSpan*volume+50)/100;
        c.line(volumeLeft,431,volumeLeft+volumeSpan,431,0xd4e0d8,4);
        if(volume)c.line(volumeLeft,431,x,431,green,4);
        const bool active=main.hot(Act::Volume)||main.tentativeVolume>=0;
        c.knob(x,431,9,active);
        c.circle(x,431,active?9.7f:8.8f,0xb1cdc2,1);
        c.text({756,413,52,36},num(volume)+L"%",14,ink,FW_NORMAL,right,Face::number);
        main.button(c,{371,480,145,36},Act::Preview,L"　 预览合并提醒",0,Button::Primary);
        c.triangle(395,498,white);
    }else if(page==Page::Quiet){
        row(176,L"离开电脑后暂停",L"只读取系统空闲时长",371,258);
        if(!prefs.idle){
            c.rounded(fieldBox(Threshold),controlRadius,surface);
            c.text(fieldBox(Threshold),num(prefs.idleMinutes),14,muted,400,center);
        }
        c.text({720,157,44,38},L"分钟",13);
        tickBox(176,WhenIdle,prefs.idle);ruleAt(210);
        row(244,L"锁屏时暂停",L"睡眠期间始终暂停，回来后不补发");
        tickBox(244,WhenLocked,prefs.lock);ruleAt(278);
        row(312,L"全屏免打扰",L"演示或观看全屏视频时暂停提醒");
        tickBox(312,WhenFull,prefs.full);ruleAt(346);
        row(380,L"安静时段",L"每天按下方时间暂停计时和提醒");
        tickBox(380,QuietHours,prefs.quiet);
        for(int id:{QuietFrom,QuietTo}){
            auto b=fieldBox(id);
            auto color=prefs.quiet?ink:subtle;
            if(prefs.quiet)main.add(b,Act::PickTime,id);
            c.rounded(b,controlRadius,!prefs.quiet?surface:main.hot(Act::PickTime,id)?mistHover:foam);
            c.clock(b.x+17,b.y+18,prefs.quiet?ink:subtle);
            c.text({b.x+30,b.y,50,b.h},hm(id==QuietFrom?prefs.from:prefs.to),14,color,FW_NORMAL,left,Face::number);
        }
        c.text({458,417,34,36},L"至",13,muted,400,center);
        c.text({591,417,142,36},prefs.from>prefs.to?L"次日结束":L"当日结束",13,muted);
        row(491,L"长时间离开后重新计时",L"离开满 10 分钟，重计护眼和起身的间隔");
        tickBox(491,ResetHealth,prefs.resetAfterAway);
    }else{
#ifdef RESTLY_TRIAL
        row(181,L"开机自启动",L"体验版保留正式版的启动设置",371,338);
        main.toggle(c,768,170,Act::Startup,0,false,true);ruleAt(219);
#else
        bool unavailable=loginState==login::State::Other||loginState==login::State::Error;
        Str info=loginState==login::State::Other?L"已有同名文件，已保留原件":loginState==login::State::Error?
            L"无法读取启动文件夹":L"登录 Windows 后在系统托盘运行";
        row(181,L"开机自启动",info,371,290);
        if(loginState==login::State::On)
            main.button(c,{671,164,79,35},Act::Startup,L"更改…",1,Button::Secondary);
        main.toggle(c,768,170,Act::Startup,0,loginState==login::State::On,unavailable);ruleAt(219);
#endif
        row(258,L"恢复默认设置",L"移除自定义提醒，保留开机自启动选择");
        main.button(c,{722,241,86,35},Act::Defaults,L"恢复默认",0,Button::Secondary);ruleAt(296);
        DrawIconEx(c.dc,c.px(371),c.px(314),bigIcon,c.px(42),c.px(42),0,nullptr,DI_NORMAL);
        row(335,L"关于小憩 Restly",appEdition,425,260);
        main.button(c,{722,318,86,35},Act::Info,L"查看说明",0,Button::Secondary);ruleAt(374);
#ifdef RESTLY_TRIAL
        row(413,L"退出体验版",L"正式版和它的提醒不受影响");
        main.button(c,{712,396,96,35},Act::Exit,L"退出体验版",0,Button::Secondary);
#else
        row(413,L"退出小憩",trayAdded?L"停止全部提醒并从托盘退出":L"托盘暂不可用，双击程序可以重新打开主窗");
        main.button(c,{722,396,86,35},Act::Exit,L"退出小憩",0,Button::Secondary);
#endif
    }
}
} // namespace restly
