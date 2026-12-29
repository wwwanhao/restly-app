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
#define GetCursorPos testCursor
#define WindowFromPoint testWindow
#include "card.hpp"
#undef WindowFromPoint
#undef GetCursorPos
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
    auto paintPage=[&]{
        v.hits.clear();c.fill({0,0,v.w,v.h},paper);a.paintMain(c);
    };
    for(Page p:{Page::Home,Page::Plan,Page::Look,Page::Quiet,Page::General}){
        a.page=p;paintPage();
        CHECK(v.at(781,27).type==Act::Minimize&&v.at(813,27).type==Act::Close);
        CHECK(!v.at(755,27));
        CHECK((v.at(440,30).type==Act::Back)==(p==Page::Plan));
        CHECK((v.at(395,30).type==Act::Back)==(p!=Page::Home));
        if(isSettings(p)){
            CHECK(!v.at(505,30)&&!v.at(609,30)&&!v.at(695,30));
            CHECK(!v.at(395,95));
            CHECK((v.at(574,95)==Action{Act::Nav,int(Page::Look)}));
            CHECK((v.at(675,95)==Action{Act::Nav,int(Page::Quiet)}));
            CHECK((v.at(761,95)==Action{Act::Nav,int(Page::General)}));
            CHECK(!v.bounds({Act::Settings}).w);
        }else{
            CHECK(v.at(694,27).type==Act::Settings&&v.at(728,27).type==Act::Settings);
            CHECK(!v.at(505,30)&&!v.at(609,30));
        }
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
    // 首行右侧淡出时仍可点击。悬停只加深这一行，不改变下一行或操作区。
    auto darkest=[&](int y){
        int value=255;
        for(int j=c.px(y+7);j<c.px(y+37);++j)
            for(int i=c.px(264);i<c.px(372);++i)
                value=std::min(value,int(GetGValue(GetPixel(c.dc,i,j))));
        return value;
    };
    auto idle=darkest(136),other=darkest(181);
    CHECK(idle>160&&idle<235);
    a.toast.hoverRow=1;a.toast.hits.clear();a.paintToast(c);
    CHECK(darkest(136)<idle-25&&darkest(181)==other);
    CHECK((a.toast.at(290,157)==Action{Act::Later,1}));
    CHECK((a.toast.at(354,157)==Action{Act::Skip,1}));
    a.toast.hoverRow=-1;
    a.toast.hits.clear();a.card.rows[0].result=Act::Done;
    a.paintToast(c);
    CHECK(!a.toast.at(32,157)&&(a.toast.at(32,202)==Action{Act::Done,2}));
    CHECK(GetPixel(c.dc,c.px(32),c.px(152))==rgb(green));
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
