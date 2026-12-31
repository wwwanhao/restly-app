#pragma once
#include "draw.hpp"
#include "platform.hpp"
#include "startup.hpp"
#include "quotes.hpp"
#include "sound.hpp"
#include <commctrl.h>
#include <utility>

namespace restly {
constexpr wchar_t windowClass[]=L"Restly.Seaside.Window.1";
#ifdef RESTLY_TRIAL
constexpr wchar_t appEdition[]=L"桌面体验版  ·  海边小憩";
constexpr wchar_t hostClass[]=L"Restly.Seaside.Tray.DesktopTrial";
constexpr wchar_t mutexName[]=L"Local\\Restly.Seaside.DesktopTrial.1";
#else
constexpr wchar_t appEdition[]=RESTLY_VERSION_TEXT L"  ·  海边小憩";
constexpr wchar_t hostClass[]=L"Restly.Seaside.Tray.1";
constexpr wchar_t mutexName[]=L"Local\\Restly.Seaside.1.BF12DAB9";
#endif
constexpr UINT showMain=WM_APP+1, trayEvent=WM_APP+2, dismissMenu=WM_APP+3, trayStatus=WM_APP+4;
constexpr UINT_PTR coreTimer=1,frameTimer=2;
enum class Kind { Main,Toast,Menu,Editor,Panel };
enum class Page { Home,Look,Quiet,General,Books,Plan,Reading,Shelf };
inline bool isSettings(Page page){
    return page==Page::Look||page==Page::Quiet||page==Page::General||page==Page::Books;
}
enum class Flyout { Tray,Pause,Interval,Tone };
enum class Act {
    None,Minimize,Close,Nav,Pet,Pause,Toggle,Test,Edit,Interval,New,Plan,Back,SkipAhead,Undo,
    TogglePref,Preview,Defaults,Info,Startup,Timed,Settings,Immediate,Exit,PauseMenu,
    SetInterval,CustomInterval,SelectIcon,Shortcut,Save,Cancel,Remove,Timing,Done,Later,Skip,
    Mute,ToneMenu,ChooseTone,Volume,Listen,LookAway,RestEyes,QuickPause,
    PickTime,EditTime,DeleteTime,TimePage,Hour,Minute,Adjust,QuickTime,Accept,Discard,
    Browse,Reveal,Input,ScrollUp,ScrollDown,ShelfBar,
    Read,NextQuote,Star,CopyQuote,QuoteAdd,QuoteDelete,Shelf,QuoteSelect,AutoQuote,LoginQuote,
    QuoteLimit,QuoteDuration,QuotePreview,DeepRead,ClearQuery,QuoteMode,QuoteTime,DropQuoteTime
};
struct Action {
    Act type=Act::None;
    int id=0;
    bool operator==(Action b)const{return type==b.type&&id==b.id;}
    bool operator!=(Action b)const{return !(*this==b);}
    explicit operator bool()const{return type!=Act::None;}
};
struct PageState {
    Page page=Page::Home;
    int scroll=0;
    Action focus{};
};
struct Hit {Box b;Action a;};
struct Field {int id; HWND h; Box b;};
enum Input {Title=100,Note,Minutes,Duration,Threshold,QuietFrom,QuietTo,Until,DailyTimes,Location,Excerpt,Author,Work,Search,QuoteTimes};
inline int fieldPadding(int id,Box outer){
    return id==Location?5:(id==Note||id==Excerpt)?6:(outer.h-23)/2;
}
inline int fieldWidth(int id,Box outer){return outer.w-18-(id==Search?49:0);}
struct ShelfTrack {
    static constexpr int y=164,length=305;
    int limit,thumb,top;
    ShelfTrack(int limit,int scroll):limit(limit),
        thumb(std::max(20,length*reading::Shelf::pageSize/(limit+reading::Shelf::pageSize))),
        top(y+(limit?MulDiv(scroll,length-thumb,limit):0)){}
    int offset(int pos)const{
        return limit?MulDiv(std::clamp(pos-y,0,length-thumb),limit,length-thumb):0;
    }
};
enum class Button { Ghost,Primary,Secondary,Destructive };
struct App;
struct Panel {
    Act purpose=Act::None;
    int field=0,original=-1,selected=0;
    bool enable=false,invalidSelection=false;
    Str title,path,target,error;
    login::Binding previous{login::State::Off};
};
constexpr int volumeLeft=433,volumeSpan=310;
inline int volumeAt(int x){
    return std::clamp(((x-volumeLeft)*100+volumeSpan/2)/volumeSpan,0,100);
}
struct View {
    App& app;
    Kind kind;
    int w,h;
    HWND hwnd=nullptr;
    HWND shadow=nullptr;
    Buffer halo;
    BYTE opacity=255;
    int tentativeVolume=-1,hoverRow=-1;
    double scale=1;
    Buffer buffer;
    std::vector<Hit> hits;
    std::vector<Field> fields;
    Action hover,focus,pressed,switching;
    Ms switchAt=0;
    bool tracking=false,painting=false,loading=false,valid=false,frameDirty=false;
    bool moving=false;
    int scroll=0,limit=0,shelfGrab=0;
    View(App& owner,Kind type,int width,int height):app(owner),kind(type),w(width),h(height){}
    int px(double n) const {return int(std::lround(scale*n));}
    int dip(int p) const{return int(std::floor(p/scale));}
    bool visible()const{return hwnd&&IsWindowVisible(hwnd)&&!IsIconic(hwnd);}
    void redraw(){if(hwnd){valid=false;InvalidateRect(hwnd,nullptr,FALSE);}}
    void close(){if(hwnd)DestroyWindow(hwnd);}
    double layoutScale(RECT area,int dpi)const;
    void shape();
    int radius()const;
    void castShadow(bool force=false);
    void fade(BYTE alpha);
    void open(const wchar_t* name,HMONITOR mon,POINT pos,HWND owner=nullptr,bool activate=true);
    void show();
    void paint(HDC target,RECT dirty);
    void content(Canvas& c);
    void action(Action a);
    void add(Box b,Act type,int id=0){hits.push_back({b,{type,id}});}
    Action at(int x,int y) const{
        for(auto i=hits.rbegin();i!=hits.rend();++i) if(i->b.contains(x,y))return i->a;
        return {};
    }
    bool hot(Act type,int id=0)const{return hover==Action{type,id};}
    Box bounds(Action a)const {for(auto& hit:hits)if(hit.a==a)return hit.b;return {};}
    void button(Canvas& c,Box b,Act type,const Str& text,int id=0,Button style=Button::Ghost);
    void toggle(Canvas& c,int x,int y,Act type,int id,bool on,bool disabled=false);
    void textField(int id,Box b,const Str& initial,int max,bool numeric=false,bool multiline=false);
    void fitLocation();
    void fitExcerpt();
    Str value(int id)const;
    HWND input(int id)const {for(auto& f:fields)if(f.id==id)return f.h;return nullptr;}
    void clearFields();
    void buildFields();
    void acceptField(int id);
    void focusStep(int direction);
    bool shelfKey(HWND target,UINT key);
    void searchCue();
    void scrollBy(int amount);
    bool dispatchKey(HWND target,UINT key);
    void fit(HMONITOR monitor,RECT pos,int dpi);
    LRESULT message(UINT msg,WPARAM wp,LPARAM lp);
    static LRESULT CALLBACK proc(HWND,UINT,WPARAM,LPARAM);
};
// RestlyDisplay 是内嵌的思源宋体 Medium，使用原字重，不再合成加粗。
constexpr Face reminderTitleFace=Face::display;
constexpr int reminderTitleSize=19;
struct Row {int id; Act result=Act::None;Ms later=0;};
struct Card {
    std::vector<Row> rows;
    bool preview=false,leaving=false,held=false;
    int quote=0;
    size_t quoteStart=0; // 拾句弹窗首个可见行在原文中的位置
    Ms healthWaiting=0;
    bool avoidCursor=false;
    POINT handover{};
    bool multiple()const{return rows.size()>1;}
    bool previewingQuote()const{return quote&&preview&&!leaving;}
    Ms eyeUntil=0;
    bool soloEyes()const{return eyeUntil&&rows.empty();}
    Ms born=0,last=0,left=0,total=0,closing=0,receiptUntil=0;
    // 只续自动收起的倒计时，不改变提醒锚点、入场动画或远眺结束时间。
    void renew(Ms stamp){left=total;last=stamp;}
    // 只处理屏幕上仍待办的远眺，不碰排程或已经延后的行。
    bool finishEyes(Ms stamp){
        eyeUntil=0;
        for(auto& r:rows)if(r.id==2&&r.result==Act::None)r.result=Act::Done;
        renew(stamp);
        return pending().empty();
    }
    void countDown(Ms elapsed,bool busy){
        if(!busy){
            if(held)left=std::max(left,std::min(total,3*second));
            else left-=std::max<Ms>(0,elapsed);
        }
        held=busy;
    }
    Str receipt;
    Act lastAction=Act::None;
    RECT area{};
    POINT pos{};
    int body=185,maxRows=0;
    Ids pending() const{
        Ids out;
        for(auto &r:rows)if(r.result==Act::None)out.push_back(r.id);
        return out;
    }
};
struct Animation {
    Buffer backdrop,previousScene;
    std::vector<uint8_t> petMask;
    int shown=-2;
    Ms blendStart=0,blendLength=0;
    int backdropId=0;
    Media media;
    Video idle,pet,cat;
    std::vector<int> clips;
    int index=0;
    Ms idleTime=0,petTime=-1,catTime=-1,last=0;
    bool finished=false,failed=false;
    bool decoding=false;
    void release();
    void stop();
    void play(std::vector<int> actions);
    void touch();
    bool update(Ms now,bool inWindow,bool inToast,bool ambient);
    void prepareScene(Canvas& c,bool smooth);
    void paintSky(Canvas& c,bool partial=false);
    void paintPostcard(Canvas& c,Box box);
};
struct App {
    HINSTANCE instance=GetModuleHandleW(nullptr);
    HWND host=nullptr;
    View main{*this,Kind::Main,842,540}, toast{*this,Kind::Toast,392,186},
         menu{*this,Kind::Menu,300,270}, editor{*this,Kind::Editor,494,480},
         panel{*this,Kind::Panel,360,408};
    Panel dialog;
    Config config;
    Schedule& tasks=config.schedule;
    Options& prefs=config.options;
    Timeline time;
    InputGate gate;
    Chime chime;
    FocusCheck focusCheck;
    Art art;
    Animation animation;
    Card card;
    Page page=Page::Home;
    PageState beforePlan,beforeSettings;
    reading::Library library;
    reading::ScheduleWindow readingClock;
    Str readingPath=login::folderOf(modulePath())+L"\\"+reading::filename;
    reading::Shelf shelf;
    Buffer readingPaper;
    bool readingWritable=true;
    bool deepReading=false;
    int passageScroll=0;
    bool comparingQuote()const{
        return card.quote&&!card.leaving&&main.hwnd&&page==Page::Reading&&deepReading
            &&card.quote==shelf.active(library);
    }
    void setDeepReading(bool active);
    void arrangeQuotePair();
    Ms lastHealth=0,bookNoticeUntil=0;
    Str bookNotice;
    Kind bookNoticeTarget=Kind::Main;
    bool storeLibrary(reading::Library next);
    bool saveQuoteTime(int original,int replacement);
    void bookAction(View&,Action);
    bool savePassage();
    void paintReading(Canvas&);
    void paintShelf(Canvas&);
    void paintReadingPrefs(Canvas&);
    void paintQuoteCard(Canvas&);
    void quoteTick();
    bool showQuote(bool automatic);
    int quoteHeight(int id,double scale);
    void resetQuoteTime();
    bool readingBusy(Ms stamp);
    Flyout flyout=Flyout::Tray;
    Task draft{};
    bool editDaily=false;
    int timePage=0;
    int intervalId=0;
    int editHint=0;
    Ms hintStart=0;
    static constexpr Ms hintFade=140;
    HICON icon=nullptr,pausedIcon=nullptr,bigIcon=nullptr;
    Ms confirmRemoval=0,wall=0,lastTip=0,tipUntil=0,noticeUntil=0;
    UINT explorer=0,frameDelay=0,reportedStops=0;
    login::State loginState=login::State::Off;
    bool trayAdded=false,locked=false,sleeping=false,allowMotion=true,covered=false,
         writing=true,expandedMenu=false,closing=false,saveWarning=false,soundNotice=false;
    Str notice,editorError,menuError,configFile=configPath();
    unsigned reasons()const;
    bool motion() const{return prefs.motion && allowMotion;}
    bool sceneOn()const{return motion()&&prefs.scene&&!card.eyeUntil&&!locked&&!sleeping&&!(time.stopped&(Idle|Full));}
    bool windowScene()const{return !covered&&main.visible();}
    Ms now()const{return time.active;}
    Ms when(Ms at)const{
        auto start=std::max(wall,prefs.until),left=std::max<Ms>(0,at-now());
        return prefs.quiet?projectTime(start,left,prefs.from,prefs.to):start+left;
    }
    Str dueLabel(Ms at)const{return wallLabel(when(at),wall);}
    Str laterLabel(const Task& t,Ms at)const{return t.fixed()?wallLabel(at,wall):dueLabel(at);}
    bool hasEnabled()const{return std::any_of(tasks.items.begin(),tasks.items.end(),[](auto& t){return t.on;});}
    Str pauseLabel()const;
    Str names(const Ids& ids,size_t limit=SIZE_MAX)const;
    void sample();
    void tick();
    void animate();
    void updateAnimation();
    void refresh();
    bool commitSettings(Config next);
    void flash(Str text,bool inlineSound=false);
    void changePage(PageState target);
    void navigate(Page target);
    void goBack();
    void refit();
    void openMain(Act target=Act::None);
    void closeMain();
    void paintMain(Canvas&);
    void paintList(Canvas&);
    void hoverReminder(int x=-1,int y=-1);
    void paintPlan(Canvas&);
    void paintSettings(Canvas&);
    void paintEditor(Canvas&);
    void paintMenu(Canvas&);
    void paintPanel(Canvas&);
    void paintTimes(Canvas&);
    void openPanel(Act purpose,int field=0,int original=-1);
    void closePanel(bool accept=false);
    void chooseTime(Action);
    Str timeConflict()const;
    void changeVolume(int volume);
    void paintToast(Canvas&,Face headingFace=reminderTitleFace);
    void drawHero(Canvas&);
    void openMenu(Flyout,int id=0);
    void sizeMenu(bool reflow=false);
    void edit(int id,bool interval=false);
    void saveEdit();
    void cancelEdit();
    void decide(Act act,int id);
    void changeInterval(int id,int minutes);
    void pauseUntil(Ms end);
    void notify(const Ids&,bool preview=false,bool automatic=false);
    void removeCardItem(int id);
    void remindNow();
    bool liveReminder()const{return toast.hwnd&&!card.rows.empty()&&!card.preview&&!card.leaving&&card.receipt.empty();}
    void restEyes();
    void hideCard(bool instant=false);
    void sizeCard(bool newMonitor=false);
    void syncCat();
    void cardFrame(Ms);
    void setPref(int key);
    bool audioAllowed();
    void playTone(bool preview=false,bool finish=false,bool automaticPreview=false);
    bool startup();
    void chooseStartup();
    void restore();
    void addTray();
    void updateTray(bool force=false);
    void start(bool silent);
    void shutdown();
    LRESULT event(UINT,WPARAM,LPARAM);
    static LRESULT CALLBACK owner(HWND,UINT,WPARAM,LPARAM);
};
} // namespace restly
