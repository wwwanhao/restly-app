#pragma once
#include "application.hpp"

namespace restly {
// 时间选择和确认框共用一个从属窗口，继续处理原消息循环。
void App::openPanel(Act purpose,int field,int original){
    if(panel.hwnd)return;
    View& parent=field==DailyTimes?editor:field==Until?menu:main;
    if(!parent.hwnd)return;
    dialog={};
    dialog.purpose=purpose;dialog.field=field;dialog.original=original;
    panel.w=444;panel.h=242;
    if(purpose==Act::QuoteAdd){
        panel.w=494;panel.h=436;
        dialog.title=original>0?L"编辑摘录":L"添加摘录";
    }else if(purpose==Act::QuoteDelete){
        dialog.title=L"删除这则摘录？";panel.h=214;
    }else if(purpose==Act::PickTime){
        panel.w=368;panel.h=388;
        dialog.title=field==QuoteTimes?(original<0?L"添加拾句时间":L"修改拾句时间"):
                     field==DailyTimes?(original<0?L"添加时间":L"修改时间"):
                     field==QuietFrom?L"安静开始":field==QuietTo?L"安静结束":L"暂停到";
        int next=((minuteOfDay(wall)/30+1)*30)%1440;
        dialog.selected=field==QuietFrom?prefs.from:field==QuietTo?prefs.to:original>=0?original:next;
        if((field==DailyTimes||field==QuoteTimes)&&original<0){
            for(int n=0;n<1440&&!timeConflict().empty();++n)
                dialog.selected=(dialog.selected+1)%1440;
        }
    }else if(purpose==Act::Info){
        dialog.title=L"关于小憩";panel.w=494;panel.h=390;
        dialog.path=configFile;
    }else if(purpose==Act::Startup){
        dialog.path=login::shortcut();
        dialog.previous=login::inspect(dialog.path);
        if(dialog.previous.state!=loginState){
            loginState=dialog.previous.state;flash(L"启动项已变化，请重新确认");main.redraw();return;
        }
        if(loginState!=login::State::On&&loginState!=login::State::Off)return;
        panel.w=510;panel.h=314;
        dialog.enable=loginState==login::State::Off||field==1;
        dialog.target=loginState==login::State::On?dialog.previous.target:modulePath();
        dialog.title=field==1?L"更改启动程序":dialog.enable?L"开启开机自启动？":L"关闭开机自启动？";
    }else{
        dialog.title=L"恢复默认设置？";panel.h=218;
    }
    auto mon=MonitorFromWindow(parent.hwnd,MONITOR_DEFAULTTONEAREST);
    double scale=fitScale(workArea(mon),panel.w,panel.h,monitorDpi(mon));
    RECT r{};GetWindowRect(parent.hwnd,&r);
    POINT pos{LONG((r.left+r.right-panel.w*scale)/2),LONG((r.top+r.bottom-panel.h*scale)/2)};
    // 免打扰设置中的选时面板居于右侧，保留左侧插画。
    if(field==QuietFrom||field==QuietTo)pos.x+=main.px(168);
    panel.open(dialog.title.c_str(),mon,pos,parent.hwnd,false);
    if(!panel.hwnd)return;
    if(purpose==Act::Info||purpose==Act::Startup){
        const bool info=purpose==Act::Info;
        panel.textField(Location,{24,info?242:124,panel.w-48,64},
                        info?dialog.path:dialog.target,32767,false,true);
        if(!panel.input(Location)){
            panel.close();flash(L"无法显示路径，请重试");return;
        }
    }
    if(purpose==Act::QuoteAdd){
        const auto p=library.find(original);
        Str source=p?p->text:L"";
        for(size_t i=0;(i=source.find(L'\n',i))!=Str::npos;i+=2)source.insert(i,1,L'\r');
        panel.textField(Excerpt,{25,88,444,156},source,reading::maxText*2,false,true);
        panel.textField(Author,{25,289,168,38},p?p->author:L"",reading::maxAuthor);
        panel.textField(Work,{208,289,261,38},p?p->book:L"",reading::maxBook);
        if(!panel.input(Excerpt)||!panel.input(Author)||!panel.input(Work)){
            panel.close();flash(L"无法打开摘录编辑器");return;
        }
    }
    EnableWindow(parent.hwnd,FALSE);
    panel.show();
    if(purpose==Act::QuoteAdd)SetFocus(panel.input(Excerpt));
}
Str App::timeConflict()const{
    int m=dialog.selected;
    if(dialog.field==DailyTimes&&m!=dialog.original&&std::binary_search(draft.daily.begin(),draft.daily.end(),m))
        return L"已添加这个时间";
    if(dialog.field==QuoteTimes&&m!=dialog.original&&std::binary_search(library.daily.begin(),library.daily.end(),m))
        return L"已添加这个时间";
    if((dialog.field==QuietFrom&&m==prefs.to)||(dialog.field==QuietTo&&m==prefs.from))
        return L"起止时间需不同";
    return {};
}
void App::closePanel(bool accept){
    if(!panel.hwnd)return;
    if(accept&&dialog.purpose==Act::PickTime&&!timeConflict().empty())return;
    if(accept&&dialog.purpose==Act::PickTime&&dialog.field==QuoteTimes&&!saveQuoteTime(dialog.original,dialog.selected))return;
    if(accept&&dialog.purpose==Act::Startup&&!startup())return;
    if(accept&&(dialog.purpose==Act::QuoteAdd||dialog.purpose==Act::QuoteDelete)&&!savePassage())return;
    auto parent=GetWindow(panel.hwnd,GW_OWNER);
    bool active=GetActiveWindow()==panel.hwnd;
    if(parent)EnableWindow(parent,TRUE);
    panel.close();
    if(parent&&active)SetActiveWindow(parent);
    if(!accept)return;
    if(dialog.purpose==Act::Defaults){restore();return;}
    if(dialog.purpose!=Act::PickTime)return;
    const int m=dialog.selected;
    if(dialog.field==QuoteTimes){
        tick();
    }else if(dialog.field==DailyTimes){
        auto& times=draft.daily;
        if(dialog.original>=0)times.erase(std::remove(times.begin(),times.end(),dialog.original),times.end());
        auto i=std::lower_bound(times.begin(),times.end(),m);
        timePage=int(i-times.begin())/3*3;
        times.insert(i,m);editorError.clear();confirmRemoval=0;
        editor.focus={};editor.hover={};editor.redraw();
    }else if(dialog.field==Until){
        sample();pauseUntil(localEnd(wall,m));
    }else{
        Config next=config;
        (dialog.field==QuietFrom?next.options.from:next.options.to)=m;
        if(commitSettings(std::move(next))){refresh();tick();}
    }
}
void App::chooseTime(Action a){
    dialog.error.clear();
    int& m=dialog.selected;
    switch(a.type){
        case Act::QuickTime:m=a.id;break;
        case Act::Hour:m=a.id*60+m%60;break;
        case Act::Minute:m=m/60*60+a.id;break;
        case Act::Adjust:m=(m+a.id+1440)%1440;break;
        default:return;
    }
    panel.redraw();
}
void App::paintPanel(Canvas& c){
    const int w=panel.w,h=panel.h;
    auto closeButton=[&](){
        if(panel.hot(Act::Close))c.rounded({w-46,14,32,32},controlRadius,0xfbeae5);
        c.closeIcon(w-30,30);panel.add({w-46,14,32,32},Act::Close);
    };
    if(dialog.purpose==Act::PickTime){
        int m=dialog.selected;
        c.text({22,14,134,37},dialog.title,21,ink,FW_NORMAL,left,Face::title,false,2);
        c.text({180,7,125,47},hm(m),29,green,FW_NORMAL,right,Face::number);
        closeButton();
        const int daily[]={480,630,930,1260},quiet[]={420,480,1320,1380},pause[]={540,810,1080,1320};
        const int quotes[]={480,630,900,1260};
        const auto values=dialog.field==QuoteTimes?quotes:dialog.field==DailyTimes?daily:dialog.field==Until?pause:quiet;
        for(int i=0;i<4;i++){
            Box b{22+i*83,57,75,27};
            int at=values[i];
            c.rounded(b,14,at==m?green:panel.hot(Act::QuickTime,at)?mistHover:foam);
            c.text(b,hm(at),13,at==m?white:ink,at==m?FW_BOLD:400,center,Face::number);
            panel.add(b,Act::QuickTime,at);
        }
        c.text({22,90,104,24},L"小时",12,muted);
        c.text({22,233,104,28},L"分钟",12,muted);
        for(int dir:{-1,1}){
            Box b{dir<0?212:283,233,63,27};
            panel.button(c,b,Act::Adjust,dir<0?L"− 1 分":L"＋ 1 分",dir,Button::Secondary);
        }
        for(int part:{0,1}){
            Act action=part?Act::Minute:Act::Hour;
            for(int i=0;i<(part?12:24);++i){
                int value=part?i*5:i;
                Box b{22+i%6*55,(part?265:114)+i/6*29,49,27};
                bool selected=value==(part?m%60:m/60);
                const bool over=panel.hot(action,value);
                if(selected||over)c.rounded(b,14,selected?green:foam);
                c.text(b,two(value),14,selected?white:over?ink:0x7b8c88,selected?FW_BOLD:400,center,Face::number);
                panel.add(b,action,value);
            }
        }
        c.fill({22,330,324,1},rule);
        auto error=timeConflict();
        if(!dialog.error.empty())c.text({22,340,152,35},L"未保存，请重试",13,warning);
        else if(!error.empty())c.text({22,340,140,35},error,13,warning);
        else if(dialog.field==QuoteTimes&&dialog.original>=0)
            panel.button(c,{22,340,92,34},Act::DropQuoteTime,L"删除时刻",0,Button::Destructive);
        else if(dialog.field==Until)
            c.text({22,340,140,35},m<=minuteOfDay(wall)?L"明天恢复":L"今天恢复",13,muted);
        panel.button(c,{178,340,78,34},Act::Discard,L"取消",0,Button::Secondary);
        Str confirm=dialog.field==Until?L"暂停":(dialog.field==DailyTimes||dialog.field==QuoteTimes)&&dialog.original<0?L"添加":L"确定";
        if(error.empty())panel.button(c,{264,340,82,34},Act::Accept,confirm,0,Button::Primary);
        else{
            c.rounded({264,340,82,34},controlRadius,surface);
            c.text({264,340,82,34},confirm,13,subtle,400,center);
        }
        return;
    }
    closeButton();
    if(dialog.purpose==Act::QuoteAdd||dialog.purpose==Act::QuoteDelete){
        const bool add=dialog.purpose==Act::QuoteAdd;
        c.text({25,15,w-90,36},dialog.title,22,ink,400,left,Face::title,false,2);
        if(add){
            c.text({25,56,210,26},L"摘录正文",14,ink,700);
            Str body=panel.value(Excerpt);
            auto n=body.size()-std::count(body.begin(),body.end(),L'\r');
            c.text({245,56,221,26},num(n)+L" / 800",13,n>800?warning:muted,400,right);
            c.text({25,256,176,26},L"作者（选填）",13,muted);
            c.text({208,256,263,26},L"作品或出处（选填）",13,muted);
            if(dialog.error.empty())c.text({25,337,w-50,27},L"只保存在本机，新增摘录会同时加入收藏。",13,muted);
        }else c.text({25,71,w-50,46},L"从个人摘录和收藏中移除，删除后无法恢复。",14,ink);
        if(!dialog.error.empty())c.text({25,h-95,w-50,28},dialog.error,13,warning);
        panel.button(c,{w-210,h-57,77,36},Act::Discard,L"取消",0,Button::Secondary);
        panel.button(c,{w-123,h-57,98,36},Act::Accept,add?L"保存":L"删除",0,add?Button::Primary:Button::Destructive);
        return;
    }
    bool info=dialog.purpose==Act::Info,reset=dialog.purpose==Act::Defaults;
    c.spot(info?1:reset?4:8,21,17,55);
    c.text({88,info?14:24,w-144,37},info?L"小憩":dialog.title,22,ink,FW_NORMAL,left,Face::title,false,2);
    if(info){
        c.text({89,48,296,23},Str(L"Restly  ·  ")+appEdition,13,muted);
        c.fill({24,83,w-48,1},rule);
        auto tip=[&](int y,const Str& head,const Str& note){
            c.text({25,y,82,24},head,13,ink,FW_BOLD);
            c.text({108,y+2,w-132,42},note,13,muted,400,left,Face::ui,true);
        };
        tip(96,L"日常提醒",L"点插画预览，点名称编辑。可选间隔或每天定时，错过的定时提醒不补发。");
        tip(145,L"专心工作",L"连续操作时最多等 20 秒再提醒。关闭窗口后仍在托盘运行，右键可暂停或退出。");
        tip(194,L"本地保存",L"提醒保存在下方文件，摘录与收藏另存于同目录的 Restly-Quotes.ini。");
        panel.button(c,{15,h-56,125,36},Act::Reveal,L"打开所在文件夹");
        panel.button(c,{w-126,h-56,102,36},Act::Accept,L"知道了",0,Button::Primary);
    }else{
        if(reset){
            c.text({25,83,w-50,58},L"将移除自定义提醒，重置提醒偏好并重新计时。\n保留拾句数据、拾句设置和开机自启动选择。",
                   14,ink,400,left,Face::ui,true);
        }else{
            c.text({25,81,210,33},L"开机启动程序",14,ink,FW_BOLD);
            if(dialog.enable)panel.button(c,{w-112,81,88,33},Act::Browse,L"更改…",0,Button::Secondary);
            const auto note=!dialog.enable?L"将移除当前账户的启动快捷方式，程序和其他设置会保留。":
                dialog.field==1?L"将更新当前账户的 Windows 启动快捷方式，指向该程序。":
                L"将在当前账户的 Windows 启动项创建指向该程序的快捷方式。";
            c.text({25,193,w-50,27},note,13,muted);
            panel.button(c,{15,h-56,125,36},Act::Reveal,L"打开启动文件夹");
        }
        panel.button(c,{w-211,h-56,77,36},Act::Discard,L"取消",0,Button::Secondary);
        Str action=reset?L"恢复默认":dialog.field==1?L"保存更改":dialog.enable?L"开启":L"关闭自启";
        Box confirm{w-125,h-56,101,36};
        if(dialog.invalidSelection){
            c.rounded(confirm,controlRadius,surface);
            c.text(confirm,action,13,subtle,400,center);
        }else panel.button(c,confirm,Act::Accept,action,0,reset?Button::Destructive:Button::Primary);
    }
    if(!dialog.error.empty())c.text({25,h-86,w-50,24},dialog.error,13,warning);
}
} // namespace restly
