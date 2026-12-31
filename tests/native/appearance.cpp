// 只绘制到内存，检查送给系统的托盘数据。不启动实例、注册托盘或读取用户设置。
#include "draw.hpp"
#include "platform.hpp"
static QUERY_USER_NOTIFICATION_STATE state=QUNS_ACCEPTS_NOTIFICATIONS;
static int plays=0;
static bool full=false;
static bool allowFocus=true;
struct FakeFocus {bool allows(){return allowFocus;}};
static HRESULT WINAPI fakeStatus(QUERY_USER_NOTIFICATION_STATE* s){*s=state;return S_OK;}
static BOOL WINAPI silentAudio(LPCWSTR data,HMODULE,DWORD flags){
    if(!data)return TRUE;
    if(flags!=(SND_ASYNC|SND_NODEFAULT|SND_MEMORY))return FALSE;
    ++plays;return TRUE;
}
#define PlaySoundW silentAudio
#include "sound.hpp"
#define FocusCheck FakeFocus
#define SHQueryUserNotificationState fakeStatus
#define inFullscreen() full
#include "application.hpp"
#include "editor.hpp"
#include "window.hpp"
#include "settings.hpp"
#include "home.hpp"
#include "controller.hpp"
#include "animation.hpp"
// 可控的指针位置，不移动真实鼠标，也不依赖运行测试的桌面。
static POINT testPoint{};
static HWND testHit=nullptr;
static BOOL WINAPI testCursor(POINT* p){*p=testPoint;return TRUE;}
static HWND WINAPI testWindow(POINT){return testHit;}
// 用内存验证复制格式和失败路径，测试不会占用系统剪贴板。
static std::wstring copied;
static bool clipboardBusy=false;
static BOOL testOpen(HWND){return !clipboardBusy;}
static HANDLE testSet(UINT type,HANDLE data){
    if(type!=CF_UNICODETEXT)return nullptr;
    auto text=static_cast<const wchar_t*>(GlobalLock(data));
    if(!text)return nullptr;
    copied=text;GlobalUnlock(data);GlobalFree(data);
    return reinterpret_cast<HANDLE>(1);
}
#define OpenClipboard testOpen
#define EmptyClipboard() TRUE
#define SetClipboardData testSet
#define CloseClipboard() ((void)0)
#define GetCursorPos testCursor
#define WindowFromPoint testWindow
#include "card.hpp"
#undef WindowFromPoint
#undef GetCursorPos
#undef OpenClipboard
#undef EmptyClipboard
#undef SetClipboardData
#undef CloseClipboard
#include "menu.hpp"
#undef FocusCheck
#include <cstdio>

using namespace restly;
#define CHECK(expr) do{if(!(expr)){std::fprintf(stderr,"FAIL %s at %d\n",#expr,__LINE__);return 1;}}while(false)

static int checkDismissal(){
    App app;
    auto& toast=app.toast;
    Card c;
    c.total=12*second;c.renew(0);
    c.countDown(11500,false);
    CHECK(c.left==500);
    c.countDown(17000,true);
    CHECK(c.left==500);
    c.countDown(80,false);
    CHECK(c.left==3000);
    c.countDown(3000,false);
    CHECK(c.left==0);
    c.eyeUntil=20000;c.born=123;c.renew(4200);
    CHECK(c.left==12000&&c.last==4200&&c.eyeUntil==20000&&c.born==123);
    c.countDown(20,true);c.countDown(10,false);
    CHECK(c.left==12000);
    c.countDown(12000,false);CHECK(c.left==0);
    CHECK(c.soloEyes()&&c.finishEyes(20000));
    c.rows={{2}};c.eyeUntil=40000;
    CHECK(c.finishEyes(40000)&&!c.eyeUntil&&c.rows.front().result==Act::Done);
    c.rows={{1},{2},{3,Act::Later,60000}};c.eyeUntil=60000;c.left=30;
    CHECK(!c.finishEyes(60000)&&c.left==12000&&c.last==60000);
    CHECK(c.pending()==Ids{1}&&c.rows[1].result==Act::Done&&c.rows[2].result==Act::Later);
    c.rows={{1},{2,Act::Later,70000}};
    CHECK(!c.finishEyes(70000)&&c.rows[1].result==Act::Later);
    // 没有鼠标移动事件时，原位指针仍可停表。遮挡、移出和松开后恢复。
    const POINT origin{-400,10};
    toast.hwnd=reinterpret_cast<HWND>(1);toast.w=392;toast.h=287;
    testHit=toast.hwnd;testPoint={-20,120};
    CHECK(pointerOnToast(toast,origin));
    testPoint={0,120};CHECK(!pointerOnToast(toast,origin));
    testPoint={-20,120};testHit=nullptr;CHECK(!pointerOnToast(toast,origin));
    toast.pressed={Act::Done,1};CHECK(pointerOnToast(toast,origin));
    toast.pressed={};toast.tracking=true;CHECK(pointerOnToast(toast,origin));
    toast.tracking=false;CHECK(!pointerOnToast(toast,origin));
    app.card.pos=origin;app.card.quote=1;
    CHECK(!app.readingBusy(100));
    // 无鼠标悬停时也能一直对读，离开后续计剩余时长，不能把整段深读算成超时。
    app.main.hwnd=reinterpret_cast<HWND>(2);app.page=Page::Reading;
    app.shelf.viewed=1;app.deepReading=true;
    app.card.total=30000;app.card.left=18500;app.card.last=1000;
    for(bool preview:{false,true}){
        app.card.preview=preview;
        CHECK(app.comparingQuote()&&!app.readingBusy(200));
        app.cardFrame(app.card.last+120000);
        CHECK(app.card.left==18500&&!app.card.leaving);
    }
    app.shelf.viewed=2;CHECK(!app.comparingQuote());
    app.shelf.viewed=1;app.main.hwnd=nullptr;CHECK(!app.comparingQuote());
    app.cardFrame(app.card.last+100);
    app.cardFrame(app.card.last+1000);
    CHECK(app.card.left==17500);
    app.deepReading=false;
    for(LONG width:{820,1024,1280,1536,1920}){
        RECT area{-width,0,0,800};
        RECT frame{-(width+800)/2,100,-(width-800)/2,620};
        RECT popup{-410,350,-18,782};
        fitQuotePair(area,frame,popup,320,12);
        CHECK(frame.left>=area.left&&frame.right<=area.right&&frame.right-frame.left==800);
        CHECK(popup.left>=area.left&&popup.right<=area.right&&popup.right>popup.left);
        CHECK(popup.right<=frame.left+320||popup.left>=frame.right);
    }
    // 从另一屏换入主窗所在屏，覆盖负坐标、异缩放、主窗横跨屏幕边界。
    for(int dpi:{96,120,144,168,192})for(LONG originX:{-1920,1920}){
        RECT area{originX,80,originX+1920,1120};
        const double scale=fitScale(area,842,540,dpi);
        const LONG width=LONG(std::lround(842*scale)),scene=LONG(std::lround(337*scale));
        for(LONG x:{area.left-160,area.left+40,area.right-width+160}){
            RECT frame{x,100,x+width,100+LONG(std::lround(540*scale))};
            RECT popup{0,300,MulDiv(392,dpi,96),800};
            fitQuotePair(area,frame,popup,scene,MulDiv(12,dpi,96));
            CHECK(frame.left>=area.left&&frame.right<=area.right&&frame.right-frame.left==width);
            CHECK(popup.left>=area.left&&popup.right<=area.right&&popup.left<popup.right);
            CHECK(popup.right<=frame.left+scene||popup.left>=frame.right);
        }
    }
    testHit=toast.hwnd;
    CHECK(app.readingBusy(200)&&app.readingBusy(15199));
    toast.pressed={Act::NextQuote};
    CHECK(app.readingBusy(16300));
    toast.pressed={};CHECK(!app.readingBusy(16400));
    const auto pos=healthPosition({-1280,0,0,720},392,287,18,{-48,638});
    CHECK(pos.x>=-1280&&pos.x+392<-48);
    CHECK(copyPassage(nullptr,reading::anthology().front()));
    CHECK(copied==L"行到水穷处，\r\n坐看云起时。\r\n——王维《终南别业》");
    clipboardBusy=true;CHECK(!copyPassage(nullptr,reading::anthology().front()));
    clipboardBusy=false;testHit=nullptr;
    toast.hwnd=nullptr;
    return 0;
}
static int checkTray(){
    App a;
    a.icon=LoadIconW(a.instance,MAKEINTRESOURCEW(APP_ICON));
    a.pausedIcon=LoadIconW(a.instance,MAKEINTRESOURCEW(PAUSED_ICON));
    CHECK(a.icon&&a.pausedIcon&&a.icon!=a.pausedIcon);
    a.wall=localEnd(utcTime(),14*60+30);
    auto n=trayData(a);
    CHECK(n.hIcon==a.icon&&(n.uFlags&NIF_SHOWTIP)&&(n.uFlags&NIF_TIP));
    CHECK(Str(n.szTip).find(L"30:00 后提醒")!=Str::npos);
    CHECK(Str(n.szTip).find(L"15:00  喝水、远眺护眼")!=Str::npos);
    a.tasks.defer({1,2},0);
    CHECK(Str(trayData(a).szTip).find(L"05:00 后再提醒")!=Str::npos);
    a.tasks.restart(0);
    a.wall=localEnd(a.wall,21*60+45);
    a.prefs.quiet=true;
    Str overnight=trayData(a).szTip;
    CHECK(overnight.find(L"明天 08:15")!=Str::npos&&overnight.find(L"安静时段")!=Str::npos);
    CHECK(overnight.find(L"30:00 后提醒")==Str::npos);
    a.prefs.until=a.wall+30*minute;
    a.time.stopped=Manual;
    n=trayData(a);
    CHECK(n.hIcon==a.pausedIcon&&Str(n.szTip).find(L"明天 08:00")!=Str::npos);
    a.wall=a.prefs.until;a.prefs.until=0;
    a.time.stopped=Quiet;
    n=trayData(a);
    CHECK(n.hIcon==a.pausedIcon&&Str(n.szTip).find(L"安静时段")!=Str::npos);
    a.time.stopped=0;a.prefs.quiet=false;
    for(int i=5;i<=14;i++)a.tasks.items.push_back({i,Str(12,L'名')+num(i),L"内容",30,0,true});
    a.tasks.restart(0);
    CHECK(Str(trayData(a).szTip).find(L"12 项")!=Str::npos);
    for(auto& t:a.tasks.items)t.on=false;
    CHECK(Str(trayData(a).szTip).find(L"暂未开启提醒")!=Str::npos);
    return 0;
}
static int checkTones(){
    App a;
    Blob sources(TONE_CREDITS);
    CHECK(sources.bytes>400&&sources.data);
    for(int i=0;i<6;++i){
        Blob original(TONE_FIRST+i);
        CHECK(a.chime.prepare(i,100)&&original.bytes>12000&&original.bytes<140000);
        CHECK(!memcmp(a.chime.bytes.data(),original.data,original.bytes));
        CHECK(a.chime.prepare(i,45));
        int peak=0;
        for(size_t off=44;off<original.bytes;off+=2){
            int16_t actual,raw;
            memcpy(&raw,original.data+off,2);memcpy(&actual,a.chime.bytes.data()+off,2);
            CHECK(actual==int(raw)*45/100);
            peak=std::max(peak,std::abs(int(actual)));
        }
        CHECK(peak>1000);
    }
    CHECK(!a.chime.prepare(6,100)&&!a.chime.prepare(-1,100));
    a.prefs.idle=false;a.prefs.full=false;
    a.playTone();CHECK(!plays);
    a.playTone(true);CHECK(plays==1);
    a.prefs.sound=true;
    a.playTone();CHECK(plays==2&&a.chime.ends);
    a.playTone(false,true);CHECK(plays==3);
    a.prefs.volume=0;
    a.playTone();a.playTone(true);a.playTone(false,true);
    CHECK(plays==3);
    a.prefs.volume=45;
    full=true;a.playTone(true);full=false;
    allowFocus=false;a.playTone(true);allowFocus=true;
    a.locked=true;a.playTone();a.locked=false;
    a.sleeping=true;a.playTone();a.sleeping=false;
    for(auto reason:{Quiet,Idle,Locked,Full,Manual,Asleep}){
        a.time.stopped=reason;a.playTone(true);a.playTone(false,true);
    }
    a.time.stopped=0;
    for(auto reason:{QUNS_NOT_PRESENT,QUNS_BUSY,QUNS_RUNNING_D3D_FULL_SCREEN,QUNS_PRESENTATION_MODE,QUNS_QUIET_TIME}){
        state=reason;a.playTone();a.playTone(true);a.playTone(false,true);
    }
    state=QUNS_ACCEPTS_NOTIFICATIONS;
    CHECK(plays==3);
    a.prefs.sound=false;
    state=QUNS_BUSY;
    a.playTone(true);CHECK(a.soundNotice&&a.notice==L"免打扰期间保持静音");
    a.changeVolume(45);
    CHECK(!a.soundNotice&&a.notice.empty()&&plays==3);
    state=QUNS_ACCEPTS_NOTIFICATIONS;
    a.changeVolume(45);
    CHECK(plays==4&&!a.prefs.sound);
    a.prefs.volume=0;a.changeVolume(0);
    CHECK(!a.chime.ends&&plays==4);
    for(int i=0;i<=100;i++)
        CHECK(volumeAt(volumeLeft+(volumeSpan*i+50)/100)==i);
    CHECK(volumeAt(-100)==0&&volumeAt(900)==100);
    std::puts("PASS 6 PCM samples, credits, local volume, opt-in listening, quiet hour, lock, fullscreen and DND gates");
    return 0;
}
static int checkDrawing(double scale){
    App a;
    a.art.begin();
    a.prefs.motion=false;
    auto& v=a.main;
    v.scale=scale;
    Buffer b;
    CHECK(b.ensure(nullptr,v.px(v.w),v.px(v.h)));
    Canvas c{b.dc,a.art,scale};
    Buffer shadow;
    int pad=c.px(22),width=c.px(392),height=c.px(332);
    CHECK(!shadowBitmap(shadow,0,height,16,pad,5));
    CHECK(shadowBitmap(shadow,7,height,16,pad,5));
    CHECK(shadowBitmap(shadow,width,height,c.px(16),pad,c.px(5)));
    DIBSECTION data{};
    CHECK(GetObjectW(shadow.bmp,sizeof(data),&data)&&data.dsBm.bmBits);
    auto alpha=[&](int x,int y){
        return static_cast<DWORD*>(data.dsBm.bmBits)[y*shadow.w+x]>>24;
    };
    int mid=shadow.w/2,low=pad+height;
    CHECK(alpha(mid,shadow.h/2)==0&&alpha(0,0)==0);
    CHECK(alpha(mid,low+1)>alpha(mid,low+pad/2)&&alpha(mid,low+pad/2)>alpha(mid,low+pad-1));
    CHECK(alpha(mid,low+1)>alpha(mid,pad-1)&&alpha(mid,low+1)<60);
    a.wall=localEnd(utcTime(),12*60);a.tasks.restart(0);
    a.menu.w=300;a.flyout=Flyout::Tray;
    a.paintMenu(c);
    CHECK(a.menu.at(90,103).type==Act::QuickPause&&a.menu.at(268,103).type==Act::PauseMenu);
    CHECK(a.menu.at(211,103).type==Act::QuickPause&&a.menu.at(217,103).type==Act::PauseMenu);
    CHECK(c.textWidth(L"明天 08:00",12,FW_NORMAL)<=71);
    CHECK(c.textWidth(L"更多时长",12,FW_NORMAL)<=53);
    CHECK(a.menu.at(90,143).type==Act::RestEyes&&a.menu.at(90,183).type==Act::Immediate);
    CHECK(c.textWidth(L"至 明天 08:00",12,FW_NORMAL)<=88);
    CHECK(c.textWidth(L"提前本轮",14,FW_NORMAL)+c.textWidth(L"18:58 喝水、远眺护眼",12,FW_NORMAL)<=211);
    a.time.stopped=Manual;a.prefs.until=a.wall+30*minute;
    a.menu.hits.clear();a.paintMenu(c);
    CHECK(a.menu.at(90,103).type==Act::Pause&&a.menu.at(221,103).type==Act::PauseMenu);
    a.time.stopped=0;a.prefs.until=0;
    auto paintPage=[&]{
        v.hits.clear();c.fill({0,0,v.w,v.h},paper);a.paintMain(c);
    };
    for(Page p:{Page::Home,Page::Plan,Page::Look,Page::Quiet,Page::General,Page::Books}){
        a.page=p;paintPage();
        CHECK(v.at(781,27).type==Act::Minimize&&v.at(813,27).type==Act::Close);
        CHECK(!v.at(755,27));
        CHECK((v.at(440,30).type==Act::Back)==(p==Page::Plan));
        CHECK((v.at(395,30).type==Act::Back)==(p!=Page::Home));
        if(isSettings(p)){
            CHECK(!v.at(505,30)&&!v.at(609,30)&&!v.at(695,30));
            CHECK(!v.at(395,95));
            CHECK((v.at(514,95)==Action{Act::Nav,int(Page::Look)}));
            CHECK((v.at(615,95)==Action{Act::Nav,int(Page::Quiet)}));
            CHECK((v.at(692,95)==Action{Act::Nav,int(Page::General)}));
            CHECK((v.at(765,95)==Action{Act::Nav,int(Page::Books)}));
            CHECK(!v.bounds({Act::Settings}).w);
        }else{
            CHECK(v.at(694,27).type==Act::Settings&&v.at(728,27).type==Act::Settings);
            CHECK(!v.at(609,30));
            if(p==Page::Home)CHECK((v.at(465,30)==Action{Act::Nav,int(Page::Reading)}));
        }
    }
    a.page=Page::Books;a.library.fixed=true;a.library.daily={630,900,1260};
    for(bool enabled:{false,true}){
        a.library.enabled=enabled;paintPage();
        CHECK(v.at(783,145).type==Act::AutoQuote);
        for(auto action:{Action{Act::LoginQuote},Action{Act::QuoteMode,0},Action{Act::QuoteMode,1},
                         Action{Act::QuoteTime,630},Action{Act::QuoteTime,-1},Action{Act::QuoteLimit,3}})
            CHECK(bool(v.bounds(action).w)==enabled);
        CHECK(v.at(390,440).type==Act::QuoteDuration&&v.at(405,495).type==Act::QuotePreview);
    }
    a.library.fixed=false;a.library.daily.clear();
    a.page=Page::Reading;paintPage();
    CHECK(v.at(610,27).type==Act::QuotePreview&&v.at(703,27).type==Act::Settings);
    CHECK(!v.at(670,27)&&!v.at(540,27));
    CHECK(v.at(400,420).type==Act::Star&&v.at(766,497).type==Act::QuoteAdd);
    CHECK(v.at(410,497).type==Act::Shelf);
    CHECK(a.readingPaper.dc&&v.at(605,420).type==Act::DeepRead);
    auto sheet=a.readingPaper.bmp;
    a.deepReading=true;paintPage();
    CHECK(a.readingPaper.bmp==sheet&&v.at(605,420).type==Act::DeepRead);
    CHECK(v.at(506,420).type==Act::CopyQuote);
    a.page=Page::Shelf;a.shelf.filter(a.library);paintPage();
    CHECK(v.limit==int(a.shelf.results.size())-reading::Shelf::pageSize);
    CHECK(v.at(814,188).type==Act::ShelfBar&&v.at(770,190).type==Act::Star);
    CHECK(v.at(640,503).type==Act::ScrollDown&&!v.at(560,503));
    CHECK((v.at(395,193)==Action{Act::QuoteSelect,a.shelf.results.front()}));
    v.scroll=5;paintPage();
    CHECK((v.at(395,193)==Action{Act::QuoteSelect,a.shelf.results[5]}));
    CHECK(v.at(560,503).type==Act::ScrollUp);
    v.scroll=v.limit;paintPage();
    CHECK((v.at(395,445)==Action{Act::QuoteSelect,a.shelf.results.back()}));
    CHECK(!v.at(640,503));
    ShelfTrack bar(v.limit,v.scroll);
    CHECK(bar.top+bar.thumb==bar.y+bar.length&&bar.offset(bar.top)==v.limit&&bar.offset(0)==0);
    v.scroll=0;
    a.changePage({Page::Home});CHECK(!a.readingPaper.dc&&!a.deepReading);
    a.card.quote=1;a.toast.scale=scale;a.toast.w=392;a.toast.h=322;
    a.resetQuoteTime();a.paintToast(c);
    CHECK(a.toast.at(56,275).type==Act::Star&&a.toast.at(140,275).type==Act::CopyQuote);
    CHECK(a.toast.at(219,275).type==Act::DeepRead&&a.toast.at(313,275).type==Act::NextQuote);
    CHECK(a.toast.at(165,90).type==Act::Read&&a.toast.at(219,206).type==Act::Read);
    CHECK(a.card.total==30000&&a.card.left==a.card.total);
    CHECK(GetPixel(c.dc,c.px(328),c.px(313))==rgb(0x438776));
    a.page=Page::Reading;a.deepReading=true;a.shelf.viewed=1;
    v.hwnd=reinterpret_cast<HWND>(2);
    a.toast.hits.clear();a.paintToast(c);
    CHECK(!a.toast.bounds({Act::DeepRead}).w&&a.toast.at(185,275).type==Act::CopyQuote);
    CHECK(a.toast.at(56,275).type==Act::Star&&a.toast.at(313,275).type==Act::NextQuote);
    CHECK(!a.toast.at(165,90)&&!a.toast.at(219,206)&&a.toast.at(363,25).type==Act::Close);
    CHECK(GetPixel(c.dc,c.px(328),c.px(313))!=rgb(0x438776));
    // 比对实际绘制的两处提示区域，复制结果只应改变发起操作的窗口。
    auto headers=[&]{
        auto sample=[&](Box area){
            std::vector<COLORREF> pixels;
            for(int y=area.y;y<area.y+area.h;y+=3)
                for(int x=area.x;x<area.x+area.w;x+=3)
                    pixels.push_back(GetPixel(c.dc,c.px(x),c.px(y)));
            return pixels;
        };
        paintPage();
        auto left=sample({448,48,285,25});
        a.toast.hits.clear();a.paintToast(c);
        return std::make_pair(left,sample({26,9,309,28}));
    };
    const auto originalHeaders=headers();
    for(bool busy:{false,true}){
        clipboardBusy=busy;
        a.bookAction(v,{Act::CopyQuote});
        auto fromMain=headers();
        CHECK(fromMain.first!=originalHeaders.first&&fromMain.second==originalHeaders.second);
        CHECK(a.bookNotice==(busy?L"剪贴板正忙，请重试":L"已复制原文和出处"));
        a.bookAction(a.toast,{Act::CopyQuote});
        auto fromToast=headers();
        CHECK(fromToast.first==originalHeaders.first&&fromToast.second!=originalHeaders.second);
        CHECK(a.bookNotice==(busy?L"剪贴板正忙，请重试":L"已复制"));
    }
    clipboardBusy=false;a.bookNotice.clear();a.bookNoticeUntil=0;
    a.card.quote=a.shelf.viewed=reading::openingId;
    a.toast.hits.clear();a.paintToast(c);
    CHECK(a.toast.limit>0&&a.toast.bounds({Act::ScrollDown}).w);
    a.toast.scrollBy(1);a.toast.hits.clear();a.paintToast(c);
    CHECK(a.card.quoteStart>0&&a.toast.bounds({Act::ScrollUp}).w&&!a.toast.at(165,90));
    auto closeBox=a.toast.bounds({Act::Close}),upBox=a.toast.bounds({Act::ScrollUp});
    CHECK(closeBox.y+closeBox.h<=upBox.y);
    CHECK(a.toast.at(374,38).type==Act::ScrollUp&&a.toast.at(363,25).type==Act::Close);
    a.toast.scroll=0;a.card.quote=1;
    v.hwnd=nullptr;a.deepReading=false;a.shelf.viewed=0;a.page=Page::Home;
    a.toast.hits.clear();
    a.library.seconds=0;a.resetQuoteTime();a.paintToast(c);
    CHECK(a.card.total==0&&GetPixel(c.dc,c.px(328),c.px(313))!=rgb(0x438776));
    a.toast.hits.clear();
    reading::controls(c,a.toast,258,reading::firstPersonal);
    CHECK(!a.toast.bounds({Act::DeepRead}).w&&a.toast.at(185,275).type==Act::CopyQuote);
    a.toast.hits.clear();a.card={};a.library.seconds=-1;
    for(auto pair:{std::make_pair(Face::book,L"RestlyBook"),{Face::display,L"RestlyDisplay"},{Face::credit,L"RestlyInk"}}){
        auto old=SelectObject(c.dc,c.art.font(c.px(18),400,pair.first));
        wchar_t face[64]{};
        CHECK(GetTextFaceW(c.dc,64,face)&&Str(face)==pair.second);
        SelectObject(c.dc,old);
    }
    for(const auto& task:a.tasks.items)CHECK(cardTitleFont(c,task.name)==Face::display);
    for(auto title:{L"起身接杯水，看看远处",L"休息一下",L"看看远处"})
        CHECK(cardTitleFont(c,title)==Face::display);
    const Str longTitle=L"离开椅子去窗边站一会看看远处";
    CHECK(longTitle.size()==14&&cardTitleFont(c,longTitle)==Face::display);
    CHECK(c.height(longTitle,cardTextWidth,reminderTitleSize,FW_NORMAL,cardTitleFont(c,longTitle))>
          c.height(L"起身活动",cardTextWidth,reminderTitleSize,FW_NORMAL,Face::display));
    CHECK(cardTitleFont(c,L"记录龘字")==Face::title);
    for(auto& p:reading::anthology()){
        for(bool popup:{false,true}){
            reading::Layout l(c,p,popup);
            CHECK(!l.body.empty()&&!l.credit.empty());
            Str written;
            for(auto& line:l.body){
                CHECK(line.width<=(popup?334:393)+1&&line.face!=Face::title);
                CHECK(p.text.compare(line.start,line.text.size(),line.text)==0);
                written+=line.text;
            }
            auto clean=p.text;
            clean.erase(std::remove(clean.begin(),clean.end(),L'\n'),clean.end());
            CHECK(written==clean);
            for(auto& line:l.credit)CHECK(line.face==Face::credit);
        }
    }
    // 两种宽度会在不同位置折行，重复段落不能靠查找相同的文字恢复。
    {
        Str text;
        for(int i=0;i<8;++i)text+=reading::anthology()[1].text;
        text+=L"\n\n第二段\nEnglish words and punctuation. 😀";
        CHECK(a.library.put({0,text,L"",L""}));
        a.card.quote=a.library.current;
        a.toast.h=494;a.toast.scroll=12;
        a.paintQuoteCard(c);
        reading::Layout popup(c,a.library.active(),true);
        CHECK(a.toast.scroll==12&&a.card.quoteStart==popup.body[12].start);
        for(double targetScale:{scale,1.25}){
            Canvas target{b.dc,a.art,targetScale};
            reading::Layout reader(target,a.library.active(),false);
            CHECK(reader.rowAt(a.card.quoteStart)<12);
            for(auto& line:popup.body){
                int row=reader.rowAt(line.start);
                auto& first=reader.body.at(row);
                CHECK(first.start<=line.start);
                if(line.text.empty())CHECK(first.start==line.start&&first.text.empty());
                else CHECK(line.start<first.start+first.text.size());
            }
        }
        a.library={};a.card={};a.toast.hits.clear();a.toast.scroll=a.toast.limit=0;
    }
    // 日程和设置各保留一层。用键盘打开后，返回应回到原控件和原列表位置。
    a.page=Page::Home;v.scroll=4;v.focus={Act::Plan};
    a.navigate(Page::Plan);
    CHECK(v.focus.type==Act::Back&&v.scroll==0);
    v.focus={Act::Settings};a.navigate(Page::Look);
    CHECK(v.focus.type==Act::Back);
    a.navigate(Page::Quiet);
    CHECK((v.focus==Action{Act::Nav,int(Page::Quiet)}));
    a.navigate(Page::Look);a.goBack();
    CHECK(a.page==Page::Plan&&v.focus.type==Act::Settings);
    a.goBack();CHECK(a.page==Page::Home&&v.scroll==4&&v.focus.type==Act::Plan);
    v.focus={};v.scroll=2;a.navigate(Page::Look);a.navigate(Page::Quiet);a.goBack();
    CHECK(a.page==Page::Home&&v.scroll==2&&!v.focus);
    v.scroll=0;a.page=Page::Look;paintPage();
    CHECK(v.at(volumeLeft,431).type==Act::Volume&&v.at(volumeLeft+volumeSpan,431).type==Act::Volume);
    CHECK(v.at(445,499).type==Act::Preview);
    a.page=Page::Home;
    a.draft.daily={0,630,930,1260,1439};a.editDaily=true;
    CHECK(a.editor.w==494&&a.editor.h==480);
    a.editor.scale=scale;
    CHECK(a.editor.px(a.editor.h)<v.px(v.h));
    for(RECT area: {RECT{0,0,1920,1032},RECT{0,0,1366,720},RECT{0,0,1024,688}}){
        const int dpi=v.px(96);
        const auto s=v.layoutScale(area,dpi);
        CHECK(a.editor.layoutScale(area,dpi)==s);
        CHECK(std::lround(s*a.editor.h)<std::lround(s*v.h));
    }
    a.paintEditor(c);
    CHECK(a.editor.at(427,442).type==Act::Save&&a.editor.at(349,442).type==Act::Cancel);
    CHECK(a.editor.at(270,372).type==Act::SelectIcon);
    for(const auto& hit:a.editor.hits){
        auto b=hit.b;
        CHECK(b.x>=0&&b.y>=0&&b.x+b.w<=a.editor.w&&b.y+b.h<=a.editor.h);
    }
    CHECK((a.editor.at(150,225)==Action{Act::DeleteTime,0}));
    CHECK((a.editor.at(186,225)==Action{Act::EditTime,630}));
    CHECK((a.editor.at(456,257)==Action{Act::TimePage,1}));
    a.dialog.field=DailyTimes;a.dialog.selected=1439;
    CHECK(!a.timeConflict().empty());
    a.chooseTime({Act::Adjust,1});CHECK(a.dialog.selected==0);
    a.chooseTime({Act::Adjust,-1});CHECK(a.dialog.selected==1439);
    a.dialog.original=1439;CHECK(a.timeConflict().empty());
    for(int m=0;m<1440;m++){
        a.chooseTime({Act::Hour,m/60});
        a.chooseTime({Act::Minute,m%60/5*5});
        for(int i=0;i<m%5;i++)a.chooseTime({Act::Adjust,1});
        CHECK(a.dialog.selected==m);
    }
    a.card.rows={{1},{2}};a.card.maxRows=2;a.toast.h=287;
    a.tasks.find(1)->daily={600};
    c.fill({0,0,392,287},paper);a.paintToast(c);
    auto titleInk=[&](int y){
        for(int i=c.px(83);i<c.px(123);i++)for(int j=c.px(y+8);j<c.px(y+34);j++)
            if(GetRValue(GetPixel(c.dc,i,j))<80)return i;
        return -1;
    };
    CHECK(titleInk(136)>0&&std::abs(titleInk(136)-titleInk(181))<=c.px(2));
    CHECK((a.toast.at(32,157)==Action{Act::Done,1}));
    CHECK((a.toast.at(290,200)==Action{Act::Later,2}));
    CHECK((a.toast.at(354,200)==Action{Act::Skip,2}));
    CHECK(!a.toast.at(232,157));
    CHECK(a.toast.at(195,202).type==Act::LookAway&&!a.toast.at(290,35));
    auto eye=a.tasks.find(2);
    auto eyeName=eye->name;eye->name=L"一个特别长的自定义远眺名称";
    a.toast.hits.clear();a.paintToast(c);
    CHECK(!a.toast.at(195,202)&&a.toast.at(290,35).type==Act::LookAway);
    eye->name=eyeName;a.toast.hits.clear();a.paintToast(c);
    // 延后、跳过在静止时也清晰可读，悬停只加深这一行。
    auto darkest=[&](int y){
        int value=255;
        for(int j=c.px(y+7);j<c.px(y+37);++j)
            for(int i=c.px(264);i<c.px(372);++i)
                value=std::min(value,int(GetGValue(GetPixel(c.dc,i,j))));
        return value;
    };
    auto idle=darkest(136),other=darkest(181);
    CHECK(idle>=110&&idle<145);
    a.toast.hoverRow=1;a.toast.hits.clear();a.paintToast(c);
    CHECK(darkest(136)<idle-25&&darkest(181)==other);
    CHECK((a.toast.at(290,157)==Action{Act::Later,1}));
    CHECK((a.toast.at(354,157)==Action{Act::Skip,1}));
    a.toast.hoverRow=-1;
    a.toast.hits.clear();a.card.rows[0].result=Act::Done;
    a.paintToast(c);
    CHECK(!a.toast.at(32,157)&&(a.toast.at(32,202)==Action{Act::Done,2}));
    CHECK(GetPixel(c.dc,c.px(32),c.px(152))==rgb(green));
    // 单项远眺的播放图标、最长按钮文案和关闭按钮在五档缩放下各自留出空隙。
    a.card.rows={{2}};a.toast.h=185;
    a.prefs.volume=50;
    for(bool sound:{false,true}){
        a.prefs.sound=sound;a.toast.hits.clear();
        c.fill({0,0,392,185},paper);a.paintToast(c);
        const int textWidth=c.textWidth(sound?L"听声远眺 20 秒":L"远眺 20 秒",12,FW_NORMAL);
        CHECK(textWidth+14+10<=108);
        const int start=233+(108-textWidth-14)/2;
        CHECK(a.toast.at(start,35).type==Act::LookAway&&a.toast.at(338,35).type==Act::LookAway);
        CHECK(!a.toast.at(343,35)&&a.toast.at(362,35).type==Act::Close);
        int marks=0;
        for(int y=c.px(29);y<c.px(41);++y)for(int x=c.px(start-1);x<c.px(start+10);++x)
            if(GetRValue(GetPixel(c.dc,x,y))<140)++marks;
        CHECK(marks>5);
    }
    a.panel.w=368;a.panel.h=388;a.dialog.purpose=Act::PickTime;
    a.dialog.selected=630;a.dialog.original=630;
    a.paintPanel(c);
    CHECK((a.panel.at(140,70)==Action{Act::QuickTime,630}));
    CHECK((a.panel.at(266,157)==Action{Act::Hour,10}));
    CHECK((a.panel.at(49,305)==Action{Act::Minute,30}));
    CHECK(a.panel.at(301,357).type==Act::Accept);
    // 首行「喝水」右边原本留白，指针经过插画、行内空隙或开关时也应有提示。
    auto hasHint=[&](){
        v.hits.clear();
        c.fill({0,0,v.w,v.h},paper);
        a.paintList(c);
        int marked=0;
        for(int y=c.px(148);y<c.px(168);++y)for(int x=c.px(486);x<c.px(514);++x)
            if(GetRValue(GetPixel(c.dc,x,y))<210)++marked;
        return marked>5;
    };
    CHECK(!hasHint());
    for(int x:{400,439,497,656,722,782}){
        a.hoverReminder(x,160);
        CHECK(hasHint());
    }
    CHECK(v.at(400,158).type==Act::Test&&v.at(498,158).type==Act::Edit);
    CHECK(v.at(700,169).type==Act::Interval&&v.at(788,169).type==Act::Toggle);
    a.hoverReminder();
    CHECK(!hasHint());
    v.focus={Act::Edit,1};
    CHECK(hasHint());
    // 12 秒的卡片还剩 1 秒时，两端圆角内仍有可辨认的短线。
    a.card.rows={{1}};
    a.card.total=12*second;
    for(int left:{8,1}){
        a.card.left=left*second;
        a.toast.h=185;
        c.fill({0,0,392,185},paper);
        a.paintToast(c);
        int thickness=0;
        for(int y=c.px(173);y<c.px(185);++y){
            if(GetGValue(GetPixel(c.dc,c.px(30),y))>=180)continue;
            ++thickness;
            CHECK((GetGValue(GetPixel(c.dc,c.px(196),y))<180)==(left==8));
        }
        CHECK(thickness>=int(3*scale));
    }
    return 0;
}
int main(){
    CHECK(checkDismissal()==0);
    std::puts("PASS hover, press, stationary pointer, occlusion, departure grace and independent companion clock");
    CHECK(checkTones()==0);
    CHECK(checkTray()==0);
    for(double scale:{1.,1.25,1.5,1.75,2.})CHECK(checkDrawing(scale)==0);
    std::puts("PASS navigation targets, two-level return, scroll and keyboard focus, tray states, edit cues, 1440 time values, compact editor, chips, volume, shadow alpha, row hover, mixed alignment and progress at 100/125/150/175/200 percent");
}
