// 在未切换的独立桌面上走真实 EXE 的消息路径，不把输入发送给用户的窗口。
#include <windows.h>
#include <gdiplus.h>
#include <cstdio>
#include <string>
#include <vector>
#include <stdexcept>
#include <functional>
#include <chrono>
#include "config.hpp"
#include "quotes.hpp"
#include "platform.hpp"

using namespace std;
static DWORD pid=0;
static wstring base;
static const wchar_t* sourceExe=L"work\\native\\Restly.exe";
static void require(bool condition,const char* msg){ if(!condition)throw runtime_error(msg); }
static HWND window(const wchar_t* name){
    HWND h=nullptr;
    while((h=FindWindowExW(nullptr,h,nullptr,name))){
        DWORD owner=0;GetWindowThreadProcessId(h,&owner);
        if(owner==pid)return h;
    }
    return nullptr;
}
static HWND waitWindow(const wchar_t* name) {
    for(int k=0;k<150;k++){
        HWND h=window(name);
        if(h && IsWindowVisible(h))return h;
        Sleep(30);
    }
    throw runtime_error("visible window timed out");
}
static void capture(HWND h,const wchar_t* name) {
    RECT r{};GetClientRect(h,&r);
    HDC desk=GetDC(nullptr),mem=CreateCompatibleDC(desk);
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=r.right;info.bmiHeader.biHeight=-r.bottom;
    info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
    void* raw=nullptr;
    HBITMAP bitmap=CreateDIBSection(desk,&info,DIB_RGB_COLORS,&raw,nullptr,0);
    require(bitmap&&raw,"capture buffer");
    auto old=SelectObject(mem,bitmap);
    // 独立桌面上新窗口刚可见时，PrintWindow 可能成功返回一张全黑图。
    // 等待首帧并检查内部像素，防止空白截图被当作有效的界面记录。
    bool painted=false;
    for(int attempt=0;attempt<8&&!painted;attempt++){
        if(attempt)Sleep(24);
        require(PrintWindow(h,mem,PW_CLIENTONLY|2)!=0,"PrintWindow failed");
        GdiFlush();
        auto pixels=static_cast<const DWORD*>(raw);
        DWORD ref=pixels[(r.bottom/2)*r.right+r.right/2]&0xffffff;
        for(int y=10;y<r.bottom-10&&!painted;y+=5)
            for(int x=10;x<r.right-10;x+=5)
                if((pixels[y*r.right+x]&0xffffff)!=ref){painted=true;break;}
    }
    SelectObject(mem,old);
    require(painted,"empty window capture");
    // PrintWindow 只画客户区。按真实窗口区域保留圆角外的透明度。
    auto region=CreateRectRgn(0,0,0,0);
    if(GetWindowRgn(h,region)==ERROR)SetRectRgn(region,0,0,r.right,r.bottom);
    DWORD bytes=GetRegionData(region,0,nullptr);
    vector<unsigned char> data(bytes);
    auto spans=reinterpret_cast<RGNDATA*>(data.data());
    require(bytes&&GetRegionData(region,bytes,spans)==bytes,"window outline");
    DeleteObject(region);
    for(int n=0;n<r.right*r.bottom;n++)static_cast<DWORD*>(raw)[n]&=0x00ffffff;
    auto blocks=reinterpret_cast<RECT*>(spans->Buffer);
    for(DWORD i=0;i<spans->rdh.nCount;i++){
        RECT box{};if(!IntersectRect(&box,&blocks[i],&r))continue;
        for(int y=box.top;y<box.bottom;y++){
            auto row=static_cast<DWORD*>(raw)+y*r.right;
            for(int x=box.left;x<box.right;x++)row[x]|=0xff000000;
        }
    }
    CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
    {
        Gdiplus::Bitmap image(r.right,r.bottom,r.right*4,PixelFormat32bppARGB,static_cast<BYTE*>(raw));
        require(image.Save((base+name+L".png").c_str(),&png,nullptr)==Gdiplus::Ok,"screenshot failed");
    }
    DeleteObject(bitmap);DeleteDC(mem);ReleaseDC(nullptr,desk);
}
static void captureTrayHeading(HWND tray,const wchar_t* name){
    capture(tray,name);
    Gdiplus::Bitmap shot((base+name+L".png").c_str());
    require(shot.GetLastStatus()==Gdiplus::Ok,"read tray capture");
    // 125% 下「醒」位于标题的第 4 个字。旧字形在酉部出现 5×6 的连片实心墨块。
    // 只检查可复现的物理尺寸，避免把更大字号的正常笔画判作粘连。
    if(shot.GetWidth()!=375)return;
    int run[31]{},ink=0;
    for(int y=18;y<=42;++y){
        int solid=0;
        for(int x=150;x<=180;++x){
            Gdiplus::Color c;
            require(shot.GetPixel(x,y,&c)==Gdiplus::Ok,"read tray heading pixel");
            bool dark=c.GetR()<65&&c.GetG()<85&&c.GetB()<85;
            ink+=dark;
            auto& height=run[x-150];
            height=dark?height+1:0;
            solid=height>=5?solid+1:0;
            require(solid<5,"tray heading has a solid 5x5 ink block at 125% DPI");
        }
    }
    require(ink>40,"missing tray heading");
}
static void click(HWND h,int x,int y,double scale=0){
    require(IsWindow(h),"need window to click");
    RECT r{};GetClientRect(h,&r);
    if(!scale)scale=double(r.right)/842;
    LPARAM point=MAKELPARAM(int(x*scale+.5),int(y*scale+.5));
    SendMessageW(h,WM_MOUSEMOVE,0,point);
    SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,point);
    SendMessageW(h,WM_LBUTTONUP,0,point);
    Sleep(120);
}

static restly::Config readPrefs(){
    restly::Config p;
    require(restly::loadConfig(base+restly::configName,p)==restly::Load::ok,"read test preferences");
    return p;
}
// 这两种按键会改变保存文件的长度。先等原子替换，再等窗口处理完写穿操作。
static void keyAndWaitForSave(HWND target,WPARAM vk,const wstring& path){
    WIN32_FILE_ATTRIBUTE_DATA before{},after{};
    require(GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&before),"read size before save");
    require(target&&PostMessageW(target,WM_KEYDOWN,vk,0),"dispatch save key");
    for(int i=0;i<100;++i){
        Sleep(20);
        if(GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&after)&&after.nFileSizeLow!=before.nFileSizeLow){
            require(SendMessageTimeoutW(target,WM_NULL,0,0,SMTO_BLOCK,2000,nullptr)!=0,"save handler still busy");
            return;
        }
    }
    require(false,"keyboard save did not change file size");
}
static double scaleOf(HWND h,int width) {
    RECT r{};GetClientRect(h,&r);return double(r.right)/width;
}
static HWND checkShadow(HWND surface){
    auto layer=GetWindow(surface,GW_HWNDNEXT);
    DWORD process=0;
    GetWindowThreadProcessId(layer,&process);
    require(layer&&process==pid&&IsWindowVisible(layer),"missing shadow behind surface");
    LONG_PTR mask=WS_EX_LAYERED|WS_EX_NOACTIVATE|WS_EX_TRANSPARENT|WS_EX_TOOLWINDOW;
    require((GetWindowLongPtrW(layer,GWL_EXSTYLE)&mask)==mask,"interactive shadow");
    RECT front{},back{};
    GetWindowRect(surface,&front);GetWindowRect(layer,&back);
    int pad=front.left-back.left;
    require(pad>0&&front.top-back.top==pad&&back.right-front.right==pad&&back.bottom-front.bottom==pad,
            "shadow not aligned");
    return layer;
}
static void input(HWND h,int field,const wchar_t* text){
    auto edit=GetDlgItem(h,field);require(edit!=nullptr,"expected text field");
    SendMessageW(edit,WM_SETTEXT,0,LPARAM(text));
    Sleep(40);
}
static HWND activeOf(HWND h){
    GUITHREADINFO gi{};gi.cbSize=sizeof(gi);
    require(GetGUIThreadInfo(GetWindowThreadProcessId(h,nullptr),&gi)!=0,"query activation");
    return gi.hwndActive;
}
static int irisPixels(HWND h){
    auto scale=scaleOf(h,842);
    RECT r{};GetClientRect(h,&r);
    HDC desk=GetDC(nullptr),mem=CreateCompatibleDC(desk);
    HBITMAP bm=CreateCompatibleBitmap(desk,r.right,r.bottom);
    HGDIOBJ old=SelectObject(mem,bm);
    PrintWindow(h,mem,PW_CLIENTONLY|2);
    int dark=0;
    for(int y=int(400*scale);y<412*scale;y++)for(int x=int(111*scale);x<127*scale;x++){
        auto rgb=GetPixel(mem,x,y);
        if(GetGValue(rgb)<88&&GetRValue(rgb)<124)++dark;
    }
    SelectObject(mem,old);DeleteObject(bm);DeleteDC(mem);ReleaseDC(nullptr,desk);
    return dark;
}
static void checkEditorSize(HWND mainWindow,HWND editor){
    RECT parent{},child{};
    GetWindowRect(mainWindow,&parent);GetWindowRect(editor,&child);
    require(child.top>parent.top&&child.bottom<parent.bottom&&child.left>parent.left&&child.right<parent.right,
            "editor must fit inside main window");
    require(abs(child.top+child.bottom-parent.top-parent.bottom)<=3,"editor vertical centering");
    const auto height=child.bottom-child.top;
    require(abs(height-480*scaleOf(mainWindow,842))<=1,"editor height follows main scale");
    if(parent.bottom-parent.top==675)require(height==600,"editor at 125 percent");
    printf("PASS centered editor, main %ld px, editor %ld px, margins %ld / %ld px\n",parent.bottom-parent.top,
           height,child.top-parent.top,parent.bottom-child.bottom);
}
static void openSettings(HWND h){
    click(h,710,27);
    require(GetDlgItem(h,103)&&IsWindowVisible(GetDlgItem(h,103)),"settings should open sound and display");
}
static void runWindowChecks(){
    HWND mainWindow=waitWindow(L"小憩 Restly");
    Sleep(450);
    RECT r{};GetClientRect(mainWindow,&r);
    require(r.right>=500&&r.bottom>=300,"main area too small");
    capture(mainWindow,L"home");
    printf("PASS settings %ld x %ld on isolated desktop\n",r.right,r.bottom);
    click(mainWindow,565,504);
    capture(mainWindow,L"plan");
    click(mainWindow,744,168);
    capture(mainWindow,L"skipped");
    click(mainWindow,770,505);
    click(mainWindow,395,30);
    click(mainWindow,787,431);
    capture(mainWindow,L"pose-on");
    require(readPrefs().schedule.find(4)->on,"toggle should persist next to the executable");
    click(mainWindow,787,431);
    click(mainWindow,708,168);
    auto interval=waitWindow(L"提醒间隔");
    capture(interval,L"interval");
    SendMessageW(interval,WM_CLOSE,0,0);
    click(mainWindow,203,206);
    auto pause=waitWindow(L"暂停提醒");
    capture(pause,L"pause");
    click(pause,75,53,double(r.right)/842);
    capture(mainWindow,L"paused");
    click(mainWindow,160,205);
    click(mainWindow,500,166);
    auto editor=waitWindow(L"编辑提醒");
    checkEditorSize(mainWindow,editor);
    capture(editor,L"editor");
    require(GetDlgItem(editor,100)!=nullptr,"editable name");
    const auto edScale=scaleOf(editor,494);
    input(editor,102,L"0");
    click(editor,431,442,edScale);
    require(window(L"编辑提醒")==editor,"reject invalid interval");
    capture(editor,L"editor-invalid");
    click(editor,322,225,edScale);
    click(editor,431,442,edScale);
    require(!window(L"编辑提醒")&&readPrefs().schedule.find(1)->interval==60,"preset interval");
    click(mainWindow,709,171);
    interval=waitWindow(L"提醒间隔");
    click(interval,130,225,scaleOf(interval,264));
    editor=waitWindow(L"编辑提醒");
    input(editor,102,L"30");
    click(editor,431,442,edScale);
    require(readPrefs().schedule.find(1)->interval==30,"custom interval");
    click(mainWindow,765,102);
    editor=waitWindow(L"添加提醒");
    checkEditorSize(mainWindow,editor);
    input(editor,100,L"放松肩颈");
    input(editor,101,L"轻轻转动肩膀，歇一会儿吧。");
    input(editor,102,L"42");
    click(editor,270,373,edScale);
    capture(editor,L"new-task");
    click(editor,431,442,edScale);
    auto p=readPrefs();
    auto t=p.schedule.find(5);
    require(t&&t->name==L"放松肩颈"&&t->icon==5&&t->interval==42,"custom reminder");
    capture(mainWindow,L"extra");
    click(mainWindow,506,435);
    editor=waitWindow(L"编辑提醒");
    click(editor,63,442,edScale);
    require(readPrefs().schedule.items.size()==5,"deleting needs confirmation");
    click(editor,63,442,edScale);
    require(readPrefs().schedule.items.size()==4,"delete custom reminder");
    printf("PASS invalid input, interval, create, edit and delete\n");
    click(mainWindow,181,209);
    pause=waitWindow(L"暂停提醒");
    click(pause,229,181,scaleOf(pause,264));
    auto picker=waitWindow(L"暂停到");
    double ps=scaleOf(picker,368);
    checkShadow(picker);
    capture(picker,L"pause-time");
    require(!readPrefs().options.until&&!IsWindowEnabled(pause),"pause waits for confirmation");
    click(picker,215,356,ps);
    require(!readPrefs().options.until&&IsWindowEnabled(pause),"cancel pause");
    click(pause,100,181,scaleOf(pause,264));
    picker=waitWindow(L"暂停到");
    click(picker,319,214,ps);click(picker,43,278,ps);click(picker,310,245,ps);
    click(picker,303,356,ps);
    require(readPrefs().options.until>0,"custom pause time");
    require(restly::minuteOfDay(readPrefs().options.until)==23*60+1,"pause exact minute");
    click(mainWindow,167,206);
    require(!readPrefs().options.until,"resume");
    printf("PASS pause preset, custom pause, resume\n");
    openSettings(mainWindow);
    capture(mainWindow,L"look");
    input(mainWindow,103,L"8");
    keyAndWaitForSave(GetDlgItem(mainWindow,103),VK_RETURN,base+restly::configName);
    require(readPrefs().options.seconds==8,"toast duration was not saved");
    click(mainWindow,787,322);
    require(!readPrefs().options.ambient,"ambient preference");
    click(mainWindow,787,322);
    click(mainWindow,615,95);
    click(mainWindow,787,380);
    capture(mainWindow,L"quiet");
    require(readPrefs().options.quiet&&!GetDlgItem(mainWindow,105),"quiet hours");
    click(mainWindow,411,431);
    picker=waitWindow(L"安静开始");
    click(picker,139,77,ps);click(picker,301,356,ps);
    require(window(L"安静开始")==picker&&readPrefs().options.from==1320,"block equal endpoints");
    capture(picker,L"quiet-conflict");
    click(picker,302,74,ps);click(picker,302,356,ps);
    require(readPrefs().options.from==1380,"quiet start");
    click(mainWindow,535,432);
    picker=waitWindow(L"安静结束");
    click(picker,52,73,ps);click(picker,301,356,ps);
    require(readPrefs().options.to==420,"quiet end");
    capture(mainWindow,L"quiet-overnight");
    click(mainWindow,787,380);
    click(mainWindow,692,95);
    capture(mainWindow,L"general");
    click(mainWindow,395,30);
    printf("PASS popup, DND, general preferences\n");
    openSettings(mainWindow);click(mainWindow,787,322); // 暂停海面，用静止的闭眼原画检查摸猫反应。
    click(mainWindow,395,30);
    int closed=irisPixels(mainWindow);
    click(mainWindow,151,389);
    Sleep(350);
    int open=irisPixels(mainWindow);
    printf("eye dark pixels %d -> %d\n",closed,open);
    capture(mainWindow,L"pet-open");
    require(open>closed+8,"click cat should reveal the eye");
    Sleep(470);
    capture(mainWindow,L"pet");
    openSettings(mainWindow);click(mainWindow,787,322);click(mainWindow,395,30);
    for(int i=0;i<4;++i){
        HWND before=activeOf(mainWindow);
        auto foreground=GetForegroundWindow();
        if(i==0)printf("settings active: %d, isolated desktop foreground: %d\n",before==mainWindow,foreground==mainWindow);
        click(mainWindow,402,166+87*i);
        auto card=waitWindow(L"小憩 · 提醒");
        Sleep(1070);
        require((GetWindowLongPtrW(card,GWL_EXSTYLE)&WS_EX_NOACTIVATE)!=0,"non-activating notification");
        require(SendMessageW(card,WM_MOUSEACTIVATE,WPARAM(mainWindow),MAKELPARAM(HTCLIENT,WM_LBUTTONDOWN))==MA_NOACTIVATE,"mouse activates toast");
        auto scale=scaleOf(card,392);
        RECT where{};GetWindowRect(card,&where);
        MONITORINFO mi{};mi.cbSize=sizeof(mi);
        GetMonitorInfoW(MonitorFromWindow(card,MONITOR_DEFAULTTONEAREST),&mi);
        require(where.right<=mi.rcWork.right&&where.bottom<=mi.rcWork.bottom&&where.left>=mi.rcWork.left&&where.top>=mi.rcWork.top,"work area");
        capture(mainWindow,(L"action-"+to_wstring(i)).c_str());
        capture(card,(L"card-"+to_wstring(i)).c_str());
        click(card,197,150,scale);
        require(activeOf(mainWindow)==before&&GetForegroundWindow()==foreground,"preview stole activation");
        SendMessageW(card,WM_CLOSE,0,0);Sleep(310);
    }
    printf("PASS four motion previews, work area and focus\n");
    openSettings(mainWindow);
    click(mainWindow,441,496);
    auto card=waitWindow(L"小憩 · 提醒");
    auto scale=scaleOf(card,392);Sleep(270);
    checkShadow(card);
    capture(card,L"joint");
    capture(card,L"expanded");
    RECT cr{};GetClientRect(card,&cr);
    require(cr.bottom>int(310*scale),"expand merged preview");
    click(card,32,154,scale);click(card,295,202,scale);
    capture(card,L"pending");
    click(card,327,301,scale);
    capture(card,L"receipt");
    Sleep(1020);require(window(L"小憩 · 提醒")==nullptr,"preview receipt auto close");
    click(mainWindow,395,30);
    capture(mainWindow,L"preview-ended");
    printf("PASS merged preview, individual done/later/skip\n");
    auto owner=window(L"Restly.Host");
    require(owner,"controller");
    SendMessageW(owner,WM_APP+2,0,WM_CONTEXTMENU);
    auto tray=waitWindow(L"小憩 · 托盘");
    checkShadow(tray);
    captureTrayHeading(tray,L"tray");
    click(tray,267,103,scaleOf(tray,300));
    captureTrayHeading(tray,L"tray-pause");
    click(tray,132,302,scaleOf(tray,300));
    picker=waitWindow(L"暂停到");
    PostMessageW(picker,WM_KEYDOWN,VK_RETURN,0);
    Sleep(180);
    require(readPrefs().options.until>0,"Enter pauses from tray");
    click(mainWindow,153,205);
    SendMessageW(owner,WM_APP+2,0,WM_CONTEXTMENU);
    tray=waitWindow(L"小憩 · 托盘");
    click(tray,100,183,scaleOf(tray,300));
    card=waitWindow(L"小憩 · 提醒");
    Sleep(230);
    capture(card,L"immediate");
    GetClientRect(card,&cr);click(card,199,int(cr.bottom/scaleOf(card,392))-33,scaleOf(card,392));
    capture(card,L"delayed-receipt");
    capture(mainWindow,L"delayed");
    Sleep(1100);
    printf("PASS tray, custom time and real immediate snooze\n");
    SendMessageW(owner,WM_WTSSESSION_CHANGE,WTS_SESSION_LOCK,0);
    capture(mainWindow,L"lock");
    SendMessageW(owner,WM_POWERBROADCAST,PBT_APMSUSPEND,0);
    SendMessageW(owner,WM_WTSSESSION_CHANGE,WTS_SESSION_UNLOCK,0);
    SendMessageW(owner,WM_POWERBROADCAST,PBT_APMRESUMEAUTOMATIC,0);
    Sleep(200);
    require(!window(L"小憩 · 提醒"),"no backlog after wake");
    capture(mainWindow,L"unlocked");
    SendMessageW(mainWindow,WM_SYSCOMMAND,SC_MINIMIZE,0);
    require(!window(L"小憩 Restly"),"close main settings");
    require(window(L"Restly.Host"),"controller should survive minimize");
    SendMessageW(owner,WM_APP+1,0,0);
    mainWindow=waitWindow(L"小憩 Restly");
    printf("PASS lock/sleep messages and reopen\n");
    SendMessageW(window(L"Restly.Host"),WM_DISPLAYCHANGE,32,MAKELPARAM(r.right,r.bottom));
    auto w=waitWindow(L"小憩 Restly");
    RECT fit{};GetClientRect(w,&fit);
    require(fit.right==r.right&&fit.bottom==r.bottom,"re-anchor settings on display change");
    openSettings(w);input(w,103,L"1");
    PostMessageW(GetDlgItem(w,103),WM_KEYDOWN,VK_RETURN,0);
    Sleep(120);
    require(readPrefs().options.seconds==8,"invalid setting should roll back");
    click(w,395,30);
    click(w,503,167);
    editor=waitWindow(L"编辑提醒");
    auto longNote=wstring(100,L'测');
    input(editor,101,longNote.c_str());
    HWND note=GetDlgItem(editor,101);
    require(SendMessageW(note,EM_GETLINECOUNT,0,0)>2,"long editor note should wrap");
    SendMessageW(note,EM_LINESCROLL,0,20);
    require(SendMessageW(note,EM_GETFIRSTVISIBLELINE,0,0)>0,"long editor note must scroll");
    capture(editor,L"editor-long");
    click(editor,433,442,edScale);
    require(readPrefs().schedule.find(1)->note==longNote,"full 100 character note retained");
    click(w,402,168);
    auto large=waitWindow(L"小憩 · 提醒");
    RECT lr{};GetClientRect(large,&lr);
    require(lr.bottom>210*scaleOf(large,392),"fit long note");
    capture(large,L"long-note");
    SendMessageW(large,WM_CLOSE,0,0);Sleep(320);
    click(w,504,168);
    editor=waitWindow(L"编辑提醒");
    input(editor,101,L"拿起手边的杯子，喝几口水吧。");
    click(editor,433,442,edScale);
    puts("PASS display-change message, long custom note and rejected duration");
}
static void expectText(HWND h,int id,const wchar_t* expected){
    wchar_t buf[256]{};
    auto field=GetDlgItem(h,id);require(field,"field for readback");
    SendMessageW(field,WM_GETTEXT,256,LPARAM(buf));
    require(!wcscmp(buf,expected),"preference readback after restart");
}
static void finish(PROCESS_INFORMATION& process){
    if(auto host=window(L"Restly.Host"))PostMessageW(host,WM_CLOSE,0,0);
    require(WaitForSingleObject(process.hProcess,4000)==WAIT_OBJECT_0,"clean exit timeout");
    DWORD code=1;GetExitCodeProcess(process.hProcess,&code);
    CloseHandle(process.hProcess);CloseHandle(process.hThread);process={};
    require(code==0,"clean exit code");
}
static void firstLaunch(PROCESS_INFORMATION& process,STARTUPINFOW& si){
    // 不带 INI、素材目录或开发依赖，单独在新的中文路径启动交付文件。
    const auto dir=base+L"首次 使用-"+to_wstring(GetCurrentProcessId())+L"-"+to_wstring(GetTickCount64());
    auto exe=dir+L"\\Restly.exe";
    require(CreateDirectoryW(dir.c_str(),nullptr),"new portable directory");
    require(CopyFileW(sourceExe,exe.c_str(),TRUE),"standalone executable");
    auto start=chrono::steady_clock::now();
    require(CreateProcessW(exe.c_str(),nullptr,nullptr,nullptr,FALSE,0,nullptr,dir.c_str(),&si,&process),"standalone launch");
    pid=process.dwProcessId;
    auto w=waitWindow(L"小憩 Restly");
    SendMessageW(w,WM_NULL,0,0);
    auto elapsed=chrono::duration<double,milli>(chrono::steady_clock::now()-start).count();
    Sleep(800);
    require(!window(L"小憩 · 提醒"),"unexpected first-run notification");
    capture(w,L"read-first");
    // 全新目录也应选中「提醒」。检查标签下的选中线，避免体验版误入拾句。
    {
        Gdiplus::Bitmap first((base+L"read-first.png").c_str());
        const double scale=scaleOf(w,842);
        auto selected=[&](int x){
            for(int y=int(45*scale);y<=int(49*scale);++y){
                Gdiplus::Color pixel;
                require(first.GetPixel(int(x*scale),y,&pixel)==Gdiplus::Ok,"first launch tab pixel");
                if(pixel.GetGreen()>pixel.GetRed()+40)return true;
            }
            return false;
        };
        require(selected(401)&&!selected(470),"first launch must open reminders");
    }
    SendMessageW(w,WM_CLOSE,0,0);
    finish(process);
    WIN32_FIND_DATAW data{};
    HANDLE files=FindFirstFileW((dir+L"\\*").c_str(),&data);
    require(files!=INVALID_HANDLE_VALUE,"portable folder");
    int added=0;
    do{
        wstring n=data.cFileName;
        if(n!=L"."&&n!=L".."&&n!=L"Restly.exe")++added;
    }while(FindNextFileW(files,&data));
    FindClose(files);
    require(added==0,"unmodified first run wrote to portable directory");
    printf("PASS standalone launch in a path with spaces and Chinese characters, %.1f ms to responsive window, 0 new files\n",elapsed);
    // 只有本次创建的副本会被清理，避免重复验收累积副本。
    DeleteFileW(exe.c_str());
    RemoveDirectoryW(dir.c_str());
}
static void restartChecks(PROCESS_INFORMATION& process,STARTUPINFOW& si,const wstring& exe){
    auto h=waitWindow(L"小憩 Restly");
    click(h,171,206);
    auto pause=waitWindow(L"暂停提醒");
    click(pause,78,94,scaleOf(pause,264));
    require(readPrefs().options.until>0,"pause before exit");
    finish(process);
    wstring args=L"\""+exe+L"\" --tray";
    require(CreateProcessW(exe.c_str(),args.data(),nullptr,nullptr,FALSE,0,nullptr,base.c_str(),&si,&process),"relaunch");
    pid=process.dwProcessId;
    for(int i=0;i<200&&!window(L"Restly.Host");++i)Sleep(20);
    HWND host=window(L"Restly.Host");
    require(host,"tray launch");
    SendMessageW(host,WM_NULL,0,0);
    require(!window(L"小憩 Restly"),"tray launch should remain in background");
    PROCESS_INFORMATION duplicate{};
    require(CreateProcessW(exe.c_str(),nullptr,nullptr,nullptr,FALSE,0,nullptr,base.c_str(),&si,&duplicate),"additional launch");
    bool exited=WaitForSingleObject(duplicate.hProcess,4000)==WAIT_OBJECT_0;
    DWORD code=1;GetExitCodeProcess(duplicate.hProcess,&code);
    if(!exited){TerminateProcess(duplicate.hProcess,1);WaitForSingleObject(duplicate.hProcess,2000);}
    CloseHandle(duplicate.hProcess);CloseHandle(duplicate.hThread);
    require(exited&&!code,"second instance should signal and exit");
    h=waitWindow(L"小憩 Restly");
    capture(h,L"restarted");
    click(h,178,202);
    require(readPrefs().options.until==0,"manual pause recovered after restart");
    openSettings(h);
    expectText(h,103,L"8");
    click(h,395,30);
    click(h,504,163);
    auto editor=waitWindow(L"编辑提醒");
    PostMessageW(GetDlgItem(editor,100),WM_KEYDOWN,VK_ESCAPE,0);
    Sleep(180);require(!window(L"编辑提醒")&&IsWindowEnabled(h),"Escape from editor");
    click(h,558,503);
    PostMessageW(h,WM_KEYDOWN,VK_ESCAPE,0);
    Sleep(150);
    click(h,504,163);
    editor=waitWindow(L"编辑提醒");
    SendMessageW(editor,WM_CLOSE,0,0);
    openSettings(h);
    click(h,780,221);
    require(!readPrefs().options.motion,"disable motion");
    click(h,395,30);
    click(h,403,169);
    auto staticCard=waitWindow(L"小憩 · 提醒");
    capture(staticCard,L"static-card");
    click(staticCard,364,32,scaleOf(staticCard,392));
    require(!window(L"小憩 · 提醒"),"disabled motion closes immediately");
    openSettings(h);
    click(h,783,221);
    click(h,692,95);
    click(h,763,337);
    auto info=waitWindow(L"关于小憩");
    auto halo=checkShadow(info);
    capture(info,L"about");
    expectText(info,109,(base+restly::configName).c_str());
    require(GetWindowLongW(GetDlgItem(info,109),GWL_STYLE)&ES_READONLY,"read-only settings location");
    require(!IsWindowEnabled(h),"modal explanation");
    PostMessageW(info,WM_KEYDOWN,VK_ESCAPE,0);Sleep(180);
    require(IsWindowEnabled(h)&&!IsWindow(halo),"escape explanation and free shadow");
#ifdef RESTLY_ISOLATED_STARTUP
    // 仅在隔离编译中使用。文件选择器、文件夹打开和启动项均指向测试夹具。
    auto key=[](HWND w,WPARAM vk){PostMessageW(w,WM_KEYDOWN,vk,0);Sleep(180);};
    const auto root=base.substr(0,base.find_last_of(L"\\",base.size()-2)+1);
    const auto link=root+L"小憩 Restly.lnk";
    const auto sample=root+L"已选程序\\Restly.exe";
    auto unbound=[&](){return GetFileAttributesW(link.c_str())==INVALID_FILE_ATTRIBUTES;};
    require(unbound()&&GetFileAttributesW(sample.c_str())!=INVALID_FILE_ATTRIBUTES,"private fixture");
    click(h,763,337);
    info=waitWindow(L"关于小憩");
    click(info,76,351,scaleOf(info,494));
    key(GetDlgItem(info,109),VK_RETURN);
    require(!window(L"关于小憩")&&IsWindowEnabled(h),"Enter explanation");
    click(h,789,180);
    auto confirm=waitWindow(L"开启开机自启动？");
    capture(confirm,L"startup");
    expectText(confirm,109,exe.c_str());
    require(GetWindowLongW(GetDlgItem(confirm,109),GWL_STYLE)&ES_READONLY,"read-only exe path");
    auto sp=scaleOf(confirm,510);
    click(confirm,75,277,sp);
    click(confirm,442,97,sp);
    expectText(confirm,109,sample.c_str());
    capture(confirm,L"startup-picked");
    key(GetDlgItem(confirm,109),VK_ESCAPE);
    require(!window(L"开启开机自启动？")&&IsWindowEnabled(h)&&unbound(),"pick and cancel");
    click(h,789,180);
    confirm=waitWindow(L"开启开机自启动？");
    expectText(confirm,109,exe.c_str());
    PostMessageW(confirm,WM_KEYDOWN,VK_RETURN,1L<<30);Sleep(120);
    require(IsWindow(confirm)&&unbound(),"held Enter must not activate");
    key(confirm,VK_RETURN);
    require(!IsWindow(confirm)&&!unbound(),"create startup link in fixture");
    capture(h,L"general-on");
    click(h,706,181);
    confirm=waitWindow(L"更改启动程序");
    expectText(confirm,109,exe.c_str());
    click(confirm,442,97,sp);
    capture(confirm,L"startup-rebind");
    key(confirm,VK_RETURN);
    click(h,789,180);
    confirm=waitWindow(L"关闭开机自启动？");
    expectText(confirm,109,sample.c_str());
    capture(confirm,L"startup-off");
    key(confirm,VK_ESCAPE);
    require(!unbound(),"cancel must keep previous binding");
    click(h,789,180);
    key(waitWindow(L"关闭开机自启动？"),VK_RETURN);
    require(unbound(),"disable only isolated link");
    puts("PASS program draft, escape, held key, private link, retarget and disable");
#endif
    click(h,766,256);
    auto confirmation=waitWindow(L"恢复默认设置？");
    capture(confirmation,L"restore");
    PostMessageW(confirmation,WM_KEYDOWN,VK_ESCAPE,0);Sleep(150);
    require(readPrefs().options.seconds==8&&IsWindowEnabled(h),"Escape must not reset");
    click(h,766,256);
    confirmation=waitWindow(L"恢复默认设置？");
    PostMessageW(confirmation,WM_KEYDOWN,VK_RETURN,0);Sleep(180);
    require(readPrefs().options.seconds==12&&readPrefs().options.motion,"restore defaults");
    printf("PASS restart, persistent pause, singleton forwarding, keyboard, reduced motion and defaults\n");
}
static void manyItems(PROCESS_INFORMATION& process,STARTUPINFOW& si,const wstring& exe){
    waitWindow(L"小憩 Restly");
    finish(process);
    restly::Config cfg;cfg.options.idle=cfg.options.full=false;cfg.options.seconds=30;
    auto& all=cfg.schedule.items;
    for(auto& task:all){task.on=true;task.interval=30;}
    for(int i=5;i<=12;i++)all.push_back({i,L"其他提醒 "+to_wstring(i),L"内容",30,5,true});
    all.back().name=L"离开椅子去窗边站一会看看远处";
    all.back().note=wstring(100,L'长');
    require(restly::saveConfig(base+restly::configName,cfg),"many reminders");
    wstring args=L"\""+exe+L"\" --tray";
    require(CreateProcessW(exe.c_str(),args.data(),nullptr,nullptr,FALSE,0,nullptr,base.c_str(),&si,&process),"start many");
    pid=process.dwProcessId;
    for(int i=0;i<200&&!window(L"Restly.Host");++i)Sleep(20);
    auto host=window(L"Restly.Host");
    require(host,"many reminders host");
    SendMessageW(host,WM_APP+2,0,WM_CONTEXTMENU);
    auto menu=waitWindow(L"小憩 · 托盘");
    click(menu,102,183,scaleOf(menu,300));
    auto card=waitWindow(L"小憩 · 提醒");double scale=scaleOf(card,392);
    Sleep(350);
    require(window(L"小憩 · 提醒")==card,"merged card opens directly");
    capture(card,L"many-items");
    RECT r{};GetClientRect(card,&r);
    const int shown=int(std::round((r.bottom/scale-197)/45));
    require(shown>0&&shown<=4,"visible rows");
    for(int i=0;i<shown;++i)click(card,32,158+45*i,scale);
    for(int i=shown;i<12;++i){
        click(card,383,125+45*shown,scale);
        if(i==11)break;
        click(card,32,158+45*(shown-1),scale);
    }
    Sleep(140);capture(card,L"last-long");
    RECT after{};GetClientRect(card,&after);
    require(after.bottom>r.bottom+30*scale,"grow for the last long note");
    click(card,65,int(after.bottom/scale)-33,scale);
    Sleep(1120);
    require(!window(L"小憩 · 提醒"),"complete after scrolling");
    puts("PASS visible rows, 12 items, click scrolling and last long note");
}
using Timer=chrono::steady_clock;
static double milliseconds(Timer::time_point start){
    return chrono::duration<double,milli>(Timer::now()-start).count();
}
static HWND awaitReal(Timer::time_point start,double targetMs){
    while(milliseconds(start)<targetMs+4000){
        if(auto card=window(L"小憩 · 提醒");card && IsWindowVisible(card)){
            auto took=milliseconds(start);
            printf("Observed timer %.2f ms (expected %.2f ms)\n",took,targetMs);
            require(took>=targetMs-45 && took<=targetMs+1500,"real delivery outside tolerance");
            return card;
        }
        Sleep(milliseconds(start)<targetMs-500?85:5);
    }
    throw runtime_error("no real notification");
}
static void runClock(Timer::time_point start){
    auto settings=waitWindow(L"小憩 Restly");
    auto owner=window(L"Restly.Host");
    SendMessageW(settings,WM_CLOSE,0,0);
    require(!window(L"小憩 Restly")&&owner,"background clock");
    printf("Waiting for two regular 1-minute reminders\n");
    auto card=awaitReal(start,60000);
    Sleep(1200);
    capture(card,L"auto-merged");
    auto scale=scaleOf(card,392);
    RECT r{};GetClientRect(card,&r);
    require(r.bottom>275*scale&&r.bottom<303*scale,"unexpected merged layout");
    click(card,32,158,scale);
    capture(card,L"auto-one-left");
    auto due=Timer::now();
    click(card,294,200,scale);
    capture(card,L"auto-deferred");
    Sleep(1250);
    require(!window(L"小憩 · 提醒"),"real receipt dismissal");
    SendMessageW(owner,WM_APP+1,0,0);
    settings=waitWindow(L"小憩 Restly");
    // 只移走已完成的喝水提醒。远眺保留 1 分钟周期，验证它不会打断自己的延后。
    click(settings,709,170);
    auto m=waitWindow(L"提醒间隔");
    click(m,118,95,scaleOf(m,264));
    auto prefs=readPrefs();
    require(prefs.schedule.find(1)->interval==15&&prefs.schedule.find(2)->interval==1,"keep deferred period short");
    capture(settings,L"auto-waiting");
    SendMessageW(settings,WM_CLOSE,0,0);
    puts("Waiting 5 minutes for only the deferred reminder");
    card=awaitReal(due,300000);
    auto appeared=Timer::now();
    Sleep(1000);capture(card,L"auto-return");
    GetClientRect(card,&r);
    require(r.bottom<195*scale,"expected a single deferred alert");
    while(window(L"小憩 · 提醒")&&milliseconds(appeared)<5500)Sleep(15);
    printf("Unanswered auto-dismiss %.2f ms\n",milliseconds(appeared));
    require(milliseconds(appeared)>=2950 && !window(L"小憩 · 提醒"),"unanswered card did not dismiss");
    // 第六分钟的节点已被延后合并，第七分钟仍从启动时刻算。
    card=awaitReal(start,420000);
    capture(card,L"auto-back-on-schedule");
    GetClientRect(card,&r);
    require(r.bottom<195*scale,"only one regular reminder after snooze");
    puts("PASS real clock, merge, 1-minute interval, full 5-minute defer, silent expiry and original cadence");
}
static HWND openTray(){
    auto host=window(L"Restly.Host");
    require(host,"test host");
    SendMessageW(host,WM_APP+2,0,WM_CONTEXTMENU);
    return waitWindow(L"小憩 · 托盘");
}
static HWND remindNow(){
    auto m=openTray();
    click(m,100,183,scaleOf(m,300));
    return waitWindow(L"小憩 · 提醒");
}
// 在倒计时末尾处理第一项，再让鼠标离开卡片。隔离桌面不移动真实指针。
static void checkCardTiming(){
    auto h=waitWindow(L"小憩 Restly");
    auto tray=openTray();
    click(tray,100,143,scaleOf(tray,300));
    auto eye=waitWindow(L"小憩 · 提醒");
    require(GetWindowLongPtrW(eye,GWL_EXSTYLE)&WS_EX_NOACTIVATE,"eye timer took focus");
    Sleep(400);capture(eye,L"eye-solo");
    Sleep(18100);require(window(L"小憩 · 提醒")==eye,"eye timer ended early");
    Sleep(2200);require(!window(L"小憩 · 提醒"),"eye timer should close itself");
    auto card=remindNow();
    auto scale=scaleOf(card,392);
    RECT round{};GetClientRect(card,&round);
    require(abs(round.bottom/scale-287)<2,"standalone eye timer consumed the next round");
    puts("PASS standalone 20 second eye break, silent expiry and no change to next round");
    auto stillOpen=[&](){return window(L"小憩 · 提醒")==card&&IsWindowVisible(card);};
    auto leave=[&](){SendMessageW(card,WM_MOUSELEAVE,0,0);};
    auto expired=[&](){
        for(int i=0;i<45&&stillOpen();++i)Sleep(100);
        require(!window(L"小憩 · 提醒"),"card left unattended must close");
    };
    require(GetWindowLongPtrW(card,GWL_EXSTYLE)&WS_EX_NOACTIVATE,"reminder must not activate");
    Sleep(2350);
    capture(card,L"timing-late");
    click(card,32,158,scale);leave();
    capture(card,L"timing-partial");
    Sleep(1450);
    require(stillOpen(),"partial completion lost remaining items at original timeout");
    capture(card,L"timing-resumed");
    click(card,295,202,scale);
    Sleep(1200);
    require(!window(L"小憩 · 提醒"),"final action must still dismiss");
    puts("PASS late completion kept second row actionable through original deadline");

    openSettings(h);
    auto preview=[&](){
        click(h,430,496);
        card=waitWindow(L"小憩 · 提醒");scale=scaleOf(card,392);
    };
    preview();Sleep(2200);
    click(card,295,158,scale);leave();Sleep(1600);
    require(stillOpen(),"partial defer did not renew timeout");
    click(card,355,202,scale);leave();Sleep(2200);
    require(stillOpen(),"partial skip did not renew timeout");
    expired();
    preview();expired();
    puts("PASS partial defer and skip renew timeout, abandoned and untouched cards close");

    preview();Sleep(2200);
    LPARAM point=MAKELPARAM(int(32*scale+.5),int(158*scale+.5));
    SendMessageW(card,WM_LBUTTONDOWN,MK_LBUTTON,point); // 原位按住，没有先移动鼠标。
    Sleep(3250);
    require(stillOpen(),"toast expired between mouse down and mouse up");
    SendMessageW(card,WM_LBUTTONUP,0,point);leave();Sleep(180);
    capture(card,L"timing-release");
    click(card,362,35,scale);
    require(!window(L"小憩 · 提醒"),"explicit close should override held timer");
    puts("PASS stationary long press across timeout, release and explicit close");

    // 默认 12 秒不能仅靠移出时的 3 秒缓冲通过。等到只剩约 2 秒再点第一项。
    input(h,103,L"12");
    PostMessageW(GetDlgItem(h,103),WM_KEYDOWN,VK_RETURN,0);Sleep(180);
    require(readPrefs().options.seconds==12,"restore configured 12 second duration");
    preview();Sleep(10000);capture(card,L"timing-default-late");
    click(card,32,158,scale);leave();capture(card,L"timing-default-renewed");
    Sleep(4200);
    require(stillOpen(),"default duration did not renew beyond departure grace");
    capture(card,L"timing-default-pending");
    click(card,295,203,scale);leave();
    click(card,355,248,scale);
    RECT receipt{};GetClientRect(card,&receipt);
    require(receipt.bottom>0&&receipt.bottom<60*scale,"three separate actions must reach receipt");
    expired();
    puts("PASS 12 second card still usable after 10 seconds plus 4.2 seconds, all three actions applied");
}
static void checkPendingCard(){
    auto h=waitWindow(L"小憩 Restly");
    auto card=remindNow();
    double s=scaleOf(card,392);
    click(card,32,158,s);
    capture(card,L"pending-before");
    click(h,788,423); // 开启与这张卡无关的坐姿提醒。
    require(readPrefs().schedule.find(4)->on,"posture enabled");
    require(window(L"小憩 · 提醒")==card,"unrelated toggle discarded pending reminder");
    click(h,496,423);
    auto edit=waitWindow(L"编辑提醒");
    input(edit,101,L"换个坐姿。");
    click(edit,427,442,scaleOf(edit,494));
    require(readPrefs().schedule.find(4)->note==L"换个坐姿。","unrelated edit saved");
    require(window(L"小憩 · 提醒")==card,"unrelated edit discarded pending reminder");
    require(remindNow()==card,"immediate replaced pending card");
    click(h,824,453);
    click(h,503,425);
    edit=waitWindow(L"编辑提醒");
    click(edit,62,442,scaleOf(edit,494));
    click(edit,62,442,scaleOf(edit,494));
    require(readPrefs().schedule.items.size()==4,"unrelated item deleted");
    require(window(L"小憩 · 提醒")==card,"unrelated deletion discarded pending reminder");
    capture(card,L"pending-after");
    click(card,292,201,s);
    Sleep(1050);
    require(!window(L"小憩 · 提醒"),"only the original second item should remain actionable");
    puts("PASS unrelated toggle, edit, delete and immediate preserve pending card and prior action");
}
// 默认允许读但拒绝替换，启动失败用例还会拒绝读。不改文件属性或系统权限。
struct IniLock {
    HANDLE f;
    explicit IniLock(DWORD share=FILE_SHARE_READ){
        f=CreateFileW((base+restly::configName).c_str(),GENERIC_READ,share,nullptr,
                      OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        require(f!=INVALID_HANDLE_VALUE,"lock test ini");
    }
    ~IniLock(){CloseHandle(f);}
};
static void checkSaveFailure(){
    auto h=waitWindow(L"小憩 Restly");
    click(h,507,163);
    auto edit=waitWindow(L"编辑提醒");
    const double es=scaleOf(edit,494);
    const auto original=readPrefs().schedule.items.front().note;
    const auto note=L"请保留这条未保存的文案。";
    input(edit,101,note);
    {
        IniLock lock;
        click(edit,428,442,es);
        require(window(L"编辑提醒")==edit,"save failure closed editor");
        expectText(edit,101,note);
        capture(edit,L"save-error");
        require(readPrefs().schedule.items.front().note==original,"failed save replaced ini");
    }
    click(edit,428,442,es);
    require(!window(L"编辑提醒")&&readPrefs().schedule.items.front().note==note,"retry editor save");
    const bool enabled=readPrefs().schedule.find(4)->on;
    {
        IniLock lock;
        click(h,787,423);
        capture(h,L"toggle-error");
        require(readPrefs().schedule.find(4)->on==enabled,"toggle changed locked ini");
    }
    click(h,787,423);
    require(readPrefs().schedule.find(4)->on!=enabled,"failed toggle did not roll back");
    openSettings(h);
    auto setDuration=[&](){
        input(h,103,L"42");
        PostMessageW(GetDlgItem(h,103),WM_KEYDOWN,VK_RETURN,0);
        Sleep(140);
    };
    {
        IniLock lock;
        setDuration();
        expectText(h,103,L"90");
        require(readPrefs().options.seconds==90,"duration changed locked ini");
    }
    setDuration();
    expectText(h,103,L"42");
    require(readPrefs().options.seconds==42,"duration retry");
    SendMessageW(h,WM_CLOSE,0,0);
    auto m=openTray();
    const double ms=scaleOf(m,300);
    {
        IniLock lock;
        click(m,90,103,ms);
        require(window(L"小憩 · 托盘")==m,"tray-only write failure needs visible feedback");
        require(!window(L"小憩 Restly")&&!readPrefs().options.until,"no hidden pause or forced settings");
        capture(m,L"tray-error");
    }
    click(m,90,103,ms);
    require(!window(L"小憩 · 托盘")&&readPrefs().options.until>0,"retry tray pause");
    m=openTray();
    const auto until=readPrefs().options.until;
    require(abs(until-restly::utcTime()-30*restly::minute)<3000,"quick pause should last 30 minutes");
    capture(m,L"tray-quick-resume");
    click(m,221,103,scaleOf(m,300));
    require(IsWindow(m)&&readPrefs().options.until==until,"adjust must not resume early");
    PostMessageW(m,WM_KEYDOWN,VK_ESCAPE,0);Sleep(150);
    click(m,92,103,scaleOf(m,300));
    require(!readPrefs().options.until,"retry pause did not resume");
    SendMessageW(window(L"Restly.Host"),WM_APP+1,0,0);
    puts("PASS locked ini preserves input, rolls back toggle and duration, visible tray failure, retry");
}
static HWND launchExample(PROCESS_INFORMATION& process,STARTUPINFOW& si,const wstring& exe){
    require(CreateProcessW(exe.c_str(),nullptr,nullptr,nullptr,FALSE,0,nullptr,base.c_str(),&si,&process),"restart example");
    pid=process.dwProcessId;
    return waitWindow(L"小憩 Restly");
}
static HWND restartWith(PROCESS_INFORMATION& process,STARTUPINFOW& si,const wstring& exe,const restly::Config& cfg){
    finish(process);
    require(restly::saveConfig(base+restly::configName,cfg),"save isolated example");
    return launchExample(process,si,exe);
}
static void checkUnavailable(PROCESS_INFORMATION& process,STARTUPINFOW& si,const wstring& exe){
    finish(process);
    HWND h;
    {
        IniLock lock(0);
        h=launchExample(process,si,exe);
    }
    // 占用已解除，但启动时未读到文件。不能用临时默认值覆盖前面的 42 秒配置。
    click(h,787,423);
    capture(h,L"unreadable-start");
    require(readPrefs().options.seconds==42,"unreadable config replaced by defaults");
    finish(process);
    h=launchExample(process,si,exe);
    openSettings(h);
    expectText(h,103,L"42");
    puts("PASS unreadable config protected until restart and restored without data loss");
}
static HWND showRound(int expected){
    auto card=remindNow();
    const double s=scaleOf(card,392);
    RECT r{};GetClientRect(card,&r);
    require(abs(r.bottom/s-(197+45*expected))<2,"immediate should take exactly one scheduled round");
    return card;
}
static void checkImmediate(HWND h){
    auto card=showRound(2);
    click(card,66,253,scaleOf(card,392)); // 提前完成 30 分钟这一轮。
    checkShadow(card);
    capture(card,L"done");
    RECT receipt{};GetClientRect(card,&receipt);
    require(receipt.right<200*scaleOf(h,842)&&receipt.bottom<60*scaleOf(h,842),"compact receipt");
    Sleep(1050);
    require(!window(L"小憩 · 提醒"),"early completion");
    card=showRound(3); // 60 分钟这一轮包含起身。
    capture(card,L"immediate-next");
    click(card,324,300,scaleOf(card,392)); // 提前跳过整轮。
    Sleep(1050);
    require(!window(L"小憩 · 提醒"),"early skip");
    card=showRound(2);
    click(h,788,164);
    require(window(L"小憩 · 提醒")==card,"disabling one row lost the other");
    RECT r{};GetClientRect(card,&r);
    require(r.bottom<200*scaleOf(card,392),"one remaining row should collapse");
    click(h,788,250);
    require(!window(L"小憩 · 提醒"),"last disabled row should close card");
    puts("PASS immediate 30/60/90 rounds and selective removal of current items");
}
static void checkPausedImmediate(PROCESS_INFORMATION& process,STARTUPINFOW& si,const wstring& exe,restly::Config cfg){
    cfg.options.until=restly::utcTime()+10*restly::minute;
    cfg.options.seconds=3;
    restartWith(process,si,exe,cfg);
    auto card=showRound(2);
    click(card,176,253,scaleOf(card,392)); // 延后本轮，不改变暂停。
    Sleep(1100);
    require(!window(L"小憩 · 提醒"),"paused defer receipt");
    card=remindNow(); // 提前取出延后项，无操作自然消失。
    require(GetWindowLongPtrW(card,GWL_EXSTYLE)&WS_EX_NOACTIVATE,"real reminder can steal focus");
    for(int i=0;i<52&&window(L"小憩 · 提醒");i++)Sleep(100);
    require(!window(L"小憩 · 提醒"),"unanswered immediate did not expire");
    showRound(3); // 原 60 分钟轮仍在。
    require(readPrefs().options.until==cfg.options.until,"immediate cleared manual pause");
    puts("PASS immediate snooze, silent expiration, paused state and original next round");
}
static void runEarlyClock(Timer::time_point start){
    auto h=waitWindow(L"小憩 Restly");
    while(milliseconds(start)<50000){
        require(!window(L"小憩 · 提醒"),"early automatic reminder");
        Sleep(50);
    }
    printf("Requesting the first round at %.2f ms\n",milliseconds(start));
    auto card=showRound(2);
    click(card,66,253,scaleOf(card,392));
    Sleep(1100);
    require(!window(L"小憩 · 提醒") && milliseconds(start)<60000,"early complete before regular deadline");
    click(h,498,164);
    auto edit=waitWindow(L"编辑提醒");
    const auto note=L"测试正在编辑的文字";
    input(edit,101,note);
    auto focus=[&](){
        GUITHREADINFO gi{};gi.cbSize=sizeof(gi);
        require(GetGUIThreadInfo(GetWindowThreadProcessId(edit,nullptr),&gi),"query edit focus");
        return gi.hwndFocus;
    };
    auto before=focus();
    require(before&&IsChild(edit,before),"editor should contain input focus");
    card=awaitReal(start,120000); // 提前点掉第一轮后，60 秒时不得出现重复卡。
    Sleep(500);
    require(focus()==before&&activeOf(edit)==edit,"automatic reminder stole edit focus");
    expectText(edit,101,note);
    const double s=scaleOf(card,392);
    RECT r{};GetClientRect(card,&r);
    require(abs(r.bottom/s-(197+45*3))<2,"second regular round must still merge all three");
    capture(card,L"early-next");
    require(focus()==before,"expanding a real card stole edit focus");
    puts("PASS 10 seconds early, no repeat at original deadline, second round and editor focus");
}
static void checkPauseMenu(PROCESS_INFORMATION& process,STARTUPINFOW& si,const wstring& exe,restly::Config cfg){
    cfg.options.until=restly::utcTime()+3600;
    auto h=restartWith(process,si,exe,cfg);
    auto m=openTray();
    RECT r{};GetClientRect(m,&r);
    const double s=scaleOf(m,300);
    require(abs(r.bottom/s-374)<2,"paused menu height");
    for(int i=0;i<65&&readPrefs().options.until;i++)Sleep(100);
    require(!readPrefs().options.until,"automatic resume after timed pause");
    Sleep(200);
    captureTrayHeading(m,L"tray-auto-resume");
    GetClientRect(m,&r);
    require(abs(r.bottom/s-414)<2,"resumed menu must fit the exit row");
    SendMessageW(m,WM_CLOSE,0,0);
    const int now=restly::minuteOfDay(restly::utcTime());
    cfg.options.quiet=true;
    cfg.options.from=(now+10)%1440;
    cfg.options.to=(now+70)%1440;
    cfg.options.until=0;
    h=restartWith(process,si,exe,cfg);
    click(h,153,207);
    auto p=waitWindow(L"暂停提醒");
    capture(p,L"quiet-presets");
    click(p,73,55,scaleOf(p,264));
    require(readPrefs().options.until>0,"timed pause with an upcoming quiet period");
    capture(h,L"quiet-overlap");
    puts("PASS automatic resume reflows live menu; captured quiet overlap and forecast");
}
static void checkNavigation(){
    auto h=waitWindow(L"小憩 Restly");
    auto host=window(L"Restly.Host");
    require(host&&!GetDlgItem(h,103),"home on first open");
    auto key=[](HWND w,WPARAM vk,LPARAM flags=0){
        require(PostMessageW(w,WM_KEYDOWN,vk,flags),"post navigation key");Sleep(130);
    };
    auto traySettings=[&](){
        auto m=openTray();
        click(m,90,313,scaleOf(m,300));
        require(!window(L"小憩 · 托盘"),"settings closes tray menu");
        return waitWindow(L"小憩 Restly");
    };
    auto resume=[&](){SendMessageW(host,WM_APP+2,0,WM_LBUTTONUP);Sleep(120);};
    auto inspectRow=[&](const wchar_t* expected){
        click(h,501,166);
        auto e=waitWindow(L"编辑提醒");
        expectText(e,100,expected);
        key(e,VK_ESCAPE);
    };
    capture(h,L"nav-home");
    // 通过原生非客户区命中测试，确认顶部留白可拖动，按钮不会拖动窗口。
    auto hit=[&](int x,int y){
        double k=scaleOf(h,842);
        POINT pos{LONG(x*k+.5),LONG(y*k+.5)};ClientToScreen(h,&pos);
        return SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(pos.x,pos.y));
    };
    require(hit(512,30)==HTCAPTION&&hit(710,30)==HTCLIENT&&hit(781,27)==HTCLIENT,"home drag and buttons");
    key(h,VK_TAB);key(h,VK_RETURN);
    expectText(h,103,L"12");
    require(hit(392,30)==HTCLIENT&&hit(610,30)==HTCAPTION&&hit(615,95)==HTCLIENT,
            "back, draggable title bar and settings groups");
    key(h,VK_RETURN);require(!GetDlgItem(h,103),"keyboard back from settings");
    key(h,VK_RETURN);expectText(h,103,L"12"); // focus returned to gear
    key(h,VK_TAB);key(h,VK_TAB);
    capture(h,L"nav-focus-quiet");
    // 隔离桌面关闭了空闲检测，免打扰页的分钟数为静态文本。
    key(h,VK_RETURN);require(!GetDlgItem(h,103),"enter leaves sound page");
    key(h,VK_LEFT);expectText(h,103,L"12");
    key(h,VK_LEFT);require(!GetDlgItem(h,103)&&!GetDlgItem(h,104),"wrap left to reading settings");
    key(h,VK_RIGHT);expectText(h,103,L"12");
    key(h,VK_RIGHT);require(!GetDlgItem(h,103),"right leaves sound page");
    capture(h,L"nav-selected-quiet");
    key(h,VK_TAB);key(h,VK_SPACE);
    require(!GetDlgItem(h,103)&&!GetDlgItem(h,104),"space selects general");
    key(h,VK_RIGHT);require(!GetDlgItem(h,103),"right to reading settings");
    key(h,VK_RIGHT);expectText(h,103,L"12");
    key(h,VK_TAB);key(h,VK_TAB);key(h,VK_TAB);key(h,VK_TAB);
    key(GetDlgItem(h,103),VK_LEFT);expectText(h,103,L"12");
    // 关闭系统动效会减少可聚焦控件，按实际 Tab 顺序走到滑块。
    for(int i=0;i<9&&readPrefs().options.volume==45;i++){
        key(h,VK_TAB);key(h,VK_RIGHT);
        require(GetDlgItem(h,103),"arrows outside group must not switch pages");
    }
    require(readPrefs().options.volume==46,"right adjusts focused volume");
    key(h,VK_LEFT);require(readPrefs().options.volume==45,"left adjusts focused volume");
    key(h,VK_ESCAPE);require(!GetDlgItem(h,103)&&IsWindow(h),"escape to home");
    puts("PASS settings arrows, wrap, Tab, Enter, Space, field isolation and single Escape");
    SendMessageW(h,WM_MOUSEWHEEL,MAKEWPARAM(0,-WHEEL_DELTA),0);
    Sleep(150);capture(h,L"nav-scrolled");
    inspectRow(L"远眺护眼");
    openSettings(h);capture(h,L"nav-sound");
    click(h,615,95);capture(h,L"nav-quiet");
    require(!GetDlgItem(h,103),"duration field removed on switch");
    click(h,692,95);capture(h,L"nav-general");
    click(h,761,337);auto info=waitWindow(L"关于小憩");
    resume();SendMessageW(host,WM_APP+2,0,WM_CONTEXTMENU);
    require(window(L"关于小憩")==info&&!IsWindowEnabled(h)&&!window(L"小憩 · 托盘"),"panel keeps priority");
    key(info,VK_ESCAPE);require(IsWindowEnabled(h),"escape closes child first");
    click(h,395,30);inspectRow(L"远眺护眼");
    click(h,503,504);capture(h,L"nav-plan");
    require(traySettings()==h,"existing window reused");
    expectText(h,103,L"12");
    click(h,692,95);resume();
    require(traySettings()==h&&!GetDlgItem(h,103),"preserve current group while open");
    click(h,514,95);expectText(h,103,L"12");
    key(h,VK_ESCAPE,1L<<30);require(GetDlgItem(h,103),"held Escape should not unwind multiple levels");
    key(h,VK_ESCAPE);capture(h,L"nav-back-plan");
    require(!GetDlgItem(h,103)&&IsWindow(h),"return to plan");
    openSettings(h);click(h,615,95);click(h,395,30);
    key(h,VK_ESCAPE);
    require(IsWindow(h),"plan returns to home after visiting settings twice");
    capture(h,L"nav-back-home");inspectRow(L"远眺护眼");
    click(h,500,166);auto editor=waitWindow(L"编辑提醒");
    input(editor,100,L"未保存的草稿");resume();
    SendMessageW(host,WM_APP+2,0,WM_CONTEXTMENU);SendMessageW(host,WM_APP+1,0,0);
    require(!window(L"小憩 · 托盘")&&!IsWindowEnabled(h)&&!GetDlgItem(h,103),"editor keeps priority");
    expectText(editor,100,L"未保存的草稿");capture(editor,L"nav-draft");
    key(editor,VK_ESCAPE);
    openSettings(h);click(h,692,95);click(h,813,27);
    require(!window(L"小憩 Restly"),"close to tray");
    h=traySettings();expectText(h,103,L"12");capture(h,L"nav-tray");
    key(h,VK_ESCAPE);inspectRow(L"喝水");
    openSettings(h);click(h,781,27);resume();
    h=waitWindow(L"小憩 Restly");inspectRow(L"喝水");
    require(readPrefs().options.seconds==12,"navigation leaves preferences intact");
    puts("PASS settings gear, keyboard, drag, settings groups, list position, nested back, modal draft, tray and cold reopen");
}
static void checkR5(PROCESS_INFORMATION& process,STARTUPINFOW& si,const wstring& exe){
    auto h=waitWindow(L"小憩 Restly");
    click(h,500,165);
    auto edit=waitWindow(L"编辑提醒");
    auto s=scaleOf(edit,494);
    click(edit,363,36,s);
    require(!GetDlgItem(edit,108)&&!IsWindowVisible(GetDlgItem(edit,102)),"no text-based clock field");
    click(edit,420,442,s);
    require(window(L"编辑提醒")==edit&&!readPrefs().schedule.find(1)->fixed(),"reject empty daily schedule");
    capture(edit,L"daily-empty");
    auto add=[&](int slot,int quick){
        click(edit,131+91*slot,225,s);
        auto p=waitWindow(L"添加时间");
        require(!IsWindowEnabled(edit),"modal picker");
        double scale=scaleOf(p,368);
        click(p,55+83*quick,75,scale);
        if(!slot)capture(p,L"time-picker");
        click(p,307,356,scale);
        return p;
    };
    add(0,2);
    auto panel=add(1,2);
    require(window(L"添加时间")==panel,"duplicate time");
    capture(panel,L"daily-duplicate");
    double ps=scaleOf(panel,368);
    click(panel,137,75,ps);click(panel,302,356,ps);
    add(2,3);add(3,0);
    capture(edit,L"daily-page-1");
    click(edit,455,257,s);capture(edit,L"daily-page-2");
    click(edit,292,257,s);click(edit,150,225,s);
    click(edit,103,225,s);
    panel=waitWindow(L"修改时间");
    click(panel,315,214,ps);click(panel,44,278,ps);click(panel,235,245,ps);
    capture(panel,L"exact-minute");
    click(panel,308,356,ps);
    click(edit,285,225,s);
    panel=waitWindow(L"修改时间");
    click(panel,267,157,ps);click(panel,41,306,ps);click(panel,310,356,ps);
    click(edit,260,36,s);click(edit,365,36,s);
    capture(edit,L"daily-editor");
    PostMessageW(GetDlgItem(edit,101),WM_KEYDOWN,VK_RETURN,0);Sleep(180);
    auto cfg=readPrefs();
    const restly::Ids times={630,930,1260};
    require(cfg.schedule.find(1)->daily==times&& !cfg.schedule.find(2)->fixed(),"mixed schedule");
    capture(h,L"daily-list");
    click(h,710,167);edit=waitWindow(L"编辑提醒");
    require(!IsWindowVisible(GetDlgItem(edit,102)),"reopen daily chips");
    click(edit,260,36,s);input(edit,102,L"45");click(edit,426,442,s);
    require(!readPrefs().schedule.find(1)->fixed()&&readPrefs().schedule.find(1)->interval==45,"return to interval");
    h=restartWith(process,si,exe,cfg);
    openSettings(h);
    require(!readPrefs().options.sound&&readPrefs().options.tone==1,"wind chimes selected, silent on launch");
    capture(h,L"tone-default");
    click(h,787,387);
    require(readPrefs().options.sound&&readPrefs().options.tone==1,"first unmute uses wind chimes");
    click(h,787,387);
    click(h,604,387);
    auto m=waitWindow(L"选择提示音");
    capture(m,L"tones");
    click(m,87,135,scaleOf(m,264));
    click(h,433,431);
    require(readPrefs().options.volume==0,"zero volume");
    capture(h,L"volume-zero");
    h=restartWith(process,si,exe,readPrefs());
    openSettings(h);
    require(readPrefs().options.volume==0,"zero after restart");
    auto point=[&](int x){double k=scaleOf(h,842);return MAKELPARAM(int(x*k+.5),int(431*k+.5));};
    SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,point(501));
    SendMessageW(h,WM_MOUSEMOVE,MK_LBUTTON,point(810));
    capture(h,L"volume-drag");
    require(!readPrefs().options.volume,"no writes during drag");
    SendMessageW(h,WM_LBUTTONUP,0,point(810));
    require(readPrefs().options.volume==100,"maximum volume");
    SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,point(433));
    PostMessageW(h,WM_KEYDOWN,VK_ESCAPE,0);Sleep(150);
    require(readPrefs().options.volume==100&&window(L"小憩 Restly")==h,"cancel drag");
    {
        IniLock lock;
        click(h,588,431);
        require(readPrefs().options.volume==100,"failed save must not persist");
        capture(h,L"volume-failed");
    }
    click(h,588,431);
    auto p=readPrefs().options;
    require(!p.sound&&p.tone==2&&p.volume==50,"tone and independent volume in silent mode");
    capture(h,L"tone-selected");
    m=openTray();click(m,88,263,scaleOf(m,300));
    require(readPrefs().options.sound,"unmute in tray");
    m=openTray();capture(m,L"tray-audio-on");
    click(m,88,263,scaleOf(m,300));
    require(!readPrefs().options.sound,"mute in tray");
    click(h,615,95);click(h,782,490);
    require(!readPrefs().options.resetAfterAway,"away reset off");
    cfg=readPrefs();cfg.options.seconds=3;
    h=restartWith(process,si,exe,cfg);
    require(readPrefs().options.tone==2&&!readPrefs().options.sound,"preserve chosen cat sample after restart");
    click(h,710,167);edit=waitWindow(L"编辑提醒");
    require(readPrefs().schedule.find(1)->daily==times&&!IsWindowVisible(GetDlgItem(edit,102)),"persist daily chips");
    SendMessageW(edit,WM_CLOSE,0,0);
    puts("PASS daily edit, validation, switching, persistence, sound selection, volume, tray mute, away reset");
    openSettings(h);click(h,430,496);
    auto card=waitWindow(L"小憩 · 提醒");
    double scale=scaleOf(card,392);
    Sleep(380);capture(card,L"mixed-card");
    RECT r{};GetClientRect(card,&r);
    require(abs(r.bottom/scale-332)<2,"3 rows should start open");
    click(card,195,202,scale);SendMessageW(card,WM_MOUSELEAVE,0,0);
    Sleep(4200);require(window(L"小憩 · 提醒")==card,"companion must hold auto-dismiss");
    capture(card,L"look-away");
    click(card,32,158,scale);SendMessageW(card,WM_MOUSELEAVE,0,0);
    Sleep(4500);require(window(L"小憩 · 提醒")==card,"unrelated completion interrupted companion");
    capture(card,L"look-away-done-water");
    Sleep(11800);require(window(L"小憩 · 提醒")==card,"too early after look-away");
    capture(card,L"after-look-away");
    Sleep(3900);require(!window(L"小憩 · 提醒"),"unrelated completion restarted companion");
    click(h,430,496);card=waitWindow(L"小憩 · 提醒");
    Sleep(500);click(card,195,202,scale);click(card,195,202,scale);
    SendMessageW(card,WM_MOUSELEAVE,0,0);
    Sleep(3700);require(!window(L"小憩 · 提醒"),"cancel companion and expire merged card");
    puts("PASS 20 second opt-in hold and release, explicit cancellation, merged card silent expiry");
}
static void runDailyClock(PROCESS_INFORMATION& process,STARTUPINFOW& si,const wstring& exe,restly::Config cfg){
    waitWindow(L"小憩 Restly");
    const auto elapsed=restly::utcTime()%restly::minute;
    if(elapsed>54000)Sleep(DWORD(restly::minute-elapsed+250));
    const auto wall=restly::utcTime();
    int m=(restly::minuteOfDay(wall)+1)%1440;
    cfg.schedule.find(1)->interval=1;
    cfg.schedule.find(3)->daily={m};
    cfg.schedule.find(2)->daily={m};
    cfg.options.seconds=3;
    auto h=restartWith(process,si,exe,cfg);
    const auto start=Timer::now();
    const auto remaining=restly::localEnd(wall,m)-restly::utcTime();
    capture(h,L"daily-clock-home");
    click(h,525,504);capture(h,L"daily-plan");
    auto card=awaitReal(start,double(remaining));
    Sleep(440);capture(card,L"daily-arrival");
    RECT r{};GetClientRect(card,&r);
    auto scale=scaleOf(card,392);
    require(abs(r.bottom/scale-332)<2,"two clock reminders and same-minute interval must merge");
    auto deferred=Timer::now();
    click(card,180,299,scale);Sleep(1200);
    require(!window(L"小憩 · 提醒"),"fixed deferred receipt dismissal");
    capture(h,L"daily-deferred");
    puts("PASS real wall-clock delivery, two daily reminders plus same-minute interval, defer confirmation");
    SendMessageW(h,WM_CLOSE,0,0);
    card=awaitReal(deferred,300000);
    Sleep(550);capture(card,L"daily-return");
    GetClientRect(card,&r);
    require(abs(r.bottom/scale-332)<2,"mixed snooze returned in separate cards");
    Sleep(3500);
    require(!window(L"小憩 · 提醒"),"mixed snooze did not expire silently");
    const auto endMinute=restly::localEnd(wall,m)+6*restly::minute;
    while(restly::utcTime()<endMinute-50){
        require(!window(L"小憩 · 提醒"),"interval repeated in the same minute as mixed snooze");
        Sleep(40);
    }
    puts("PASS full mixed 5-minute defer returned once and no extra alert through the end of that minute");
}
static void runQuietClock(Timer::time_point start,restly::Ms wall,const restly::Options& options){
    auto h=waitWindow(L"小憩 Restly");
    auto tray=openTray();
    const auto ends=restly::localEnd(options.until,options.to);
    const double target=double(ends-wall+restly::minute);
    printf("Waiting for manual pause, quiet hours and one active minute (%.2f ms)\n",target);
    capture(h,L"quiet-clock-before");
    auto checkBefore=[&](restly::Ms at){
        while(milliseconds(start)<at-wall){
            require(!window(L"小憩 · 提醒"),"early alert during manual pause or quiet hours");
            Sleep(75);
        }
    };
    checkBefore(options.until+2000);
    require(!readPrefs().options.until,"manual pause must expire during quiet hours");
    RECT r{};GetClientRect(tray,&r);
    require(abs(r.bottom/scaleOf(tray,300)-374)<2,"quiet hours should still suppress skip");
    capture(tray,L"quiet-clock-during");
    checkBefore(ends+2000);
    GetClientRect(tray,&r);
    require(abs(r.bottom/scaleOf(tray,300)-414)<2,"tray should have resumed automatically");
    capture(tray,L"quiet-clock-resumed");
    SendMessageW(tray,WM_CLOSE,0,0);
    SendMessageW(h,WM_CLOSE,0,0);
    auto card=awaitReal(start,target);
    capture(card,L"quiet-clock-arrival");
    puts("PASS end of quiet hours, live tray and first real reminder after one active minute");
}
// 真实时间与正式消息循环，独立桌面中按住「换一句」跨过两个截止点。
// 不修改系统时钟、键鼠位置、用户文件或 Windows 登录项。
static void checkReadingClock(Timer::time_point start){
    auto h=waitWindow(L"小憩 Restly");
    click(h,470,29);click(h,708,27);
    click(h,410,496);
    auto quote=waitWindow(L"小憩 · 拾句");
    const auto scale=scaleOf(quote,392);
    RECT r{};GetClientRect(quote,&r);
    LPARAM pt=MAKELPARAM(int(311*scale),r.bottom-int(47*scale));
    click(quote,219,int(r.bottom/scale)-47,scale);
    SendMessageW(quote,WM_MOUSELEAVE,0,0);
    Sleep(31500);
    require(IsWindowVisible(quote),"original expired while reading the guide");
    click(h,606,420);
    puts("PASS guide kept the original beyond the 30s deadline with pointer away");
    while(milliseconds(start)<48000)Sleep(40);
    require(IsWindow(quote),"quote left before 30s");
    SendMessageW(quote,WM_LBUTTONDOWN,MK_LBUTTON,pt);
    puts("Holding Next across 30s lifetime, 60s health deadline and 15s grace");
    while(milliseconds(start)<77500){
        require(IsWindow(quote)&&!window(L"小憩 · 提醒"),"card replaced under pressed pointer");
        Sleep(70);
    }
    capture(quote,L"read-held");
    SendMessageW(quote,WM_LBUTTONUP,0,pt);
    if(IsWindow(quote))SendMessageW(quote,WM_MOUSELEAVE,0,0);
    auto health=waitWindow(L"小憩 · 提醒");Sleep(250);
    require(!window(L"小憩 · 拾句")&&IsWindowVisible(health),"health handover");
    restly::reading::Library l;
    require(restly::reading::load(base+restly::reading::filename,l)==restly::Load::ok
        &&l.current==2&&l.count==0,"switch not applied before handover");
    capture(health,L"read-handover");
    require(!window(L"小憩 · 拾句")&&IsWindow(health),"release triggered a second action");
    printf("PASS reading clock: protected hold, latest passage and health card after release at %.2f ms\n",milliseconds(start));
}
static void checkReading(PROCESS_INFORMATION& process,STARTUPINFOW& si,const wstring& exe){
    using namespace restly::reading;
    auto saved=[](){
        Library l;
        require(load(base+filename,l)==restly::Load::ok,"read isolated library");
        return l;
    };
    auto esc=[](HWND w){PostMessageW(w,WM_KEYDOWN,VK_ESCAPE,0);Sleep(150);};
    auto h=waitWindow(L"小憩 Restly");
    click(h,470,29);capture(h,L"read-home");
    auto unchanged=pack(saved());
    auto active=activeOf(h);
    click(h,610,27);
    auto preview=waitWindow(L"小憩 · 拾句");
    Sleep(360);capture(preview,L"read-home-popup");capture(h,L"read-previewing");
    require(activeOf(h)==active&&pack(saved())==unchanged,"home preview changed focus or library");
    click(h,610,27);Sleep(350);
    require(!window(L"小憩 · 拾句"),"preview toggle failed to dismiss");
    click(h,605,420);capture(h,L"read-guide");
    PostMessageW(h,WM_KEYDOWN,VK_NEXT,0);Sleep(150);capture(h,L"read-guide-scroll");
    esc(h);capture(h,L"read-guide-back");
    require(saved().current==openingId&&!saved().count,"guide changed current or charged a slot");
    click(h,610,27);preview=waitWindow(L"小憩 · 拾句");
    SendMessageW(h,WM_CLOSE,0,0);
    require(!window(L"小憩 Restly")&&IsWindow(preview),"expected a popup without the reader");
    Sleep(350);
    RECT box{},anchor{};GetClientRect(preview,&box);GetWindowRect(preview,&anchor);
    const double popupScale=scaleOf(preview,392);
    click(preview,219,int(box.bottom/popupScale)-47,popupScale);
    h=waitWindow(L"小憩 Restly");Sleep(350);capture(h,L"read-popup-guide");
    require(IsWindowVisible(preview)&&pack(saved())==unchanged,"deep reading lost original or charged a slot");
    RECT reader{},originalBox{},overlap{};
    GetWindowRect(h,&reader);GetWindowRect(preview,&originalBox);
    RECT pane=reader;
    pane.left+=LONG(337*scaleOf(h,842));
    require(!IntersectRect(&overlap,&pane,&originalBox),"original obscures the guide");
    require(originalBox.top>=reader.top-1&&originalBox.bottom<=reader.bottom+1,"original not aligned with guide");
    capture(preview,L"read-original-alongside");
    const double pairedScale=scaleOf(preview,392);
    RECT pairedBox{};GetClientRect(preview,&pairedBox);
    for(int y:{90,int(pairedBox.bottom/pairedScale)-110}){
        click(preview,165,y,pairedScale);
        require(IsWindowVisible(preview)&&IsWindowVisible(h)&&pack(saved())==unchanged,
                "clicking paired text or illustration interrupted comparison");
    }
    puts("PASS paired text and artwork ignore clicks without changing library");
    // 只取两个测试窗口的客户区，按它们在隔离桌面上的实际位置记录对照效果。
    {
        RECT bounds{};UnionRect(&bounds,&reader,&originalBox);
        Gdiplus::Bitmap pair(bounds.right-bounds.left,bounds.bottom-bounds.top,PixelFormat32bppARGB);
        Gdiplus::Bitmap guide((base+L"read-popup-guide.png").c_str());
        Gdiplus::Bitmap originalShot((base+L"read-original-alongside.png").c_str());
        {
            Gdiplus::Graphics g(&pair);
            g.Clear(Gdiplus::Color(0,0,0,0));
            g.DrawImage(&guide,int(reader.left-bounds.left),int(reader.top-bounds.top),int(guide.GetWidth()),int(guide.GetHeight()));
            g.DrawImage(&originalShot,int(originalBox.left-bounds.left),int(originalBox.top-bounds.top),
                        int(originalShot.GetWidth()),int(originalShot.GetHeight()));
        }
        CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
        require(pair.Save((base+L"read-pair.png").c_str(),&png,nullptr)==Gdiplus::Ok,"comparison capture");
    }
    esc(h);
    require(IsWindowVisible(preview),"escape discarded the original");
    RECT restored{};GetWindowRect(preview,&restored);
    require(EqualRect(&anchor,&restored),"original did not return to desktop corner");
    click(h,605,420);
    click(preview,363,25,scaleOf(preview,392));Sleep(350);
    require(!window(L"小憩 · 拾句")&&IsWindowVisible(h),"closing original lost guide");
    click(h,610,27);preview=waitWindow(L"小憩 · 拾句");
    GetWindowRect(preview,&originalBox);
    require(!IntersectRect(&overlap,&pane,&originalBox),"preview from guide covers text");
    click(h,610,27);Sleep(350);
    require(!window(L"小憩 · 拾句")&&pack(saved())==unchanged,"closing preview from guide changed library");
    esc(h);
    click(h,408,420);require(saved().starred(openingId),"favorite opening passage");
    puts("PASS preview, side-by-side reading from tray, independent close, back to same quote and unchanged quota");
    HANDLE lock=CreateFileW((base+filename).c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    require(lock!=INVALID_HANDLE_VALUE,"hold library open");
    click(h,750,415);CloseHandle(lock);
    require(saved().current==openingId&&saved().starred(openingId),"locked library changed");
    click(h,750,415);require(saved().current==2,"next prose");
    capture(h,L"read-prose");
    click(h,408,420);click(h,410,498);
    capture(h,L"read-shelf");
    auto original=pack(saved());
    auto key=[](HWND target,WPARAM vk){
        if(vk==VK_SPACE)return keyAndWaitForSave(target,vk,base+filename);
        require(target&&PostMessageW(target,WM_KEYDOWN,vk,0),"dispatch shelf key");
        Sleep(130);
    };
    click(h,643,502);capture(h,L"read-page-two");
    click(h,766,190);require(saved().starred(anthology()[5].id),"page did not move by five rows");
    click(h,766,190);click(h,564,501);
    const auto factor=scaleOf(h,842);
    auto at=[&](int y){return MAKELPARAM(int(815*factor+.5),int(y*factor+.5));};
    SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,at(172));
    SendMessageW(h,WM_MOUSEMOVE,MK_LBUTTON,at(483));
    SendMessageW(h,WM_LBUTTONUP,0,at(483));Sleep(150);
    capture(h,L"read-page-last");
    click(h,767,443);require(saved().starred(anthology().back().id),"drag to last result");
    click(h,767,443);click(h,815,164);
    auto search=GetDlgItem(h,113);
    auto shelfFocus=[&](){
        GUITHREADINFO info{};info.cbSize=sizeof(info);
        require(GetGUIThreadInfo(GetWindowThreadProcessId(h,nullptr),&info),"query shelf focus");
        return info.hwndFocus;
    };
    key(search,VK_DOWN);require(shelfFocus()==h,"Down should enter results");
    key(h,VK_UP);require(shelfFocus()==search,"Up from first result should return to search");
    key(search,VK_UP);require(shelfFocus()==search,"Up in search moved to the last visible row");
    key(search,VK_NEXT);key(h,VK_TAB);key(h,VK_SPACE);
    require(saved().starred(anthology()[5].id),"page key from search");
    key(h,VK_SPACE);require(pack(saved())==original,"favorite focus lost after page key");
    key(h,VK_HOME);key(h,VK_DOWN);key(h,VK_DOWN);key(h,VK_SPACE);
    require(saved().starred(anthology()[2].id),"keyboard move between favorite buttons");
    key(h,VK_SPACE);require(pack(saved())==original,"keyboard favorite did not toggle");
    key(GetDlgItem(h,113),VK_DOWN);key(h,VK_DOWN);key(h,VK_RETURN);
    require(!GetDlgItem(h,113)&&pack(saved())==original,"keyboard open second result");
    esc(h);expectText(h,113,L"");
    click(h,601,93);capture(h,L"read-recent");
    input(h,113,L"密尔 论自由");capture(h,L"read-search");
    PostMessageW(GetDlgItem(h,113),WM_KEYDOWN,VK_RETURN,0);Sleep(180);
    require(!GetDlgItem(h,113)&&pack(saved())==original,"revisit mutated queue or history");
    esc(h);expectText(h,113,L"密尔 论自由");
    input(h,113,L"密尔 偏取其一");capture(h,L"read-body-search");
    click(h,451,188);require(!GetDlgItem(h,113),"late match not selectable");
    click(h,410,498);expectText(h,113,L"密尔 偏取其一");
    input(h,113,L"摘录中肯定没有这串字00009876");
    click(h,451,188);require(GetDlgItem(h,113)!=nullptr,"stale search target");
    esc(h);expectText(h,113,L"");
    click(h,681,94);capture(h,L"read-stars");click(h,451,188);
    require(!GetDlgItem(h,113)&&pack(saved())==original,"favorites navigation mutated queue");
    click(h,708,27);capture(h,L"read-settings");
    click(h,777,340);click(h,763,440);
    require(saved().cap==5&&saved().seconds==0,"daily cap and manual dismissal");
    click(h,783,200);require(!saved().login,"toggle login quote");
    click(h,783,200);click(h,390,440);
    require(saved().login&&saved().seconds==-1,"restore adaptive");
    {
        auto prior=pack(saved());
        click(h,756,257);esc(waitWindow(L"添加拾句时间"));
        require(pack(saved())==prior,"cancel changed quote mode");
        auto addTime=[&](int x,int quick){
            click(h,x,x==756?257:298);
            auto picker=waitWindow(L"添加拾句时间");
            auto scale=scaleOf(picker,368);
            click(picker,quick,70,scale);click(picker,299,357,scale);
            require(!IsWindow(picker),"add fixed quote time");
        };
        addTime(756,302);addTime(500,136);addTime(589,218);
        require(saved().fixed&&saved().daily==vector<int>{630,900,1260},"sort fixed quote times");
        capture(h,L"read-fixed");
        auto enabled=pack(saved());
        click(h,783,145);
        require(!saved().enabled,"disable automatic quotes");
        auto disabled=pack(saved());
        capture(h,L"read-fixed-off");
        click(h,783,200);click(h,651,257);click(h,407,298);click(h,678,298);click(h,567,340);
        require(!window(L"添加拾句时间")&&!window(L"修改拾句时间")&&pack(saved())==disabled,
                "disabled schedule controls still respond");
        click(h,783,145);
        require(pack(saved())==enabled,"re-enable lost scheduled times or cap");
        puts("PASS disabled quote schedule, inactive time controls and restored preferences");
        click(h,500,298);
        auto picker=waitWindow(L"修改拾句时间");
        auto scale=scaleOf(picker,368);
        click(picker,136,70,scale);click(picker,300,357,scale);
        require(IsWindow(picker)&&saved().daily.size()==3,"duplicate quote time accepted");
        click(picker,218,70,scale);click(picker,310,247,scale);
        capture(picker,L"read-fixed-edit");
        click(picker,299,357,scale);
        require(saved().daily==vector<int>{630,901,1260},"edit quote by one minute");
        click(h,500,298);picker=waitWindow(L"修改拾句时间");
        click(picker,60,357,scale);
        require(saved().daily==vector<int>{630,1260},"delete one fixed quote time");
        click(h,651,257);
        require(!saved().fixed&&saved().daily==vector<int>{630,1260},"remember inactive times");
        click(h,756,257);require(saved().fixed,"restore fixed times");
        click(h,651,257);
        require(!saved().fixed&&!saved().count,"changing time charged a slot");
        puts("PASS fixed quote picker: cancel, sort, duplicate, edit, delete, switch modes");
    }
    auto before=activeOf(h);
    click(h,405,495);
    auto card=waitWindow(L"小憩 · 拾句");
    Sleep(380);capture(card,L"read-popup");
    require(activeOf(h)==before&&(GetWindowLongPtrW(card,GWL_EXSTYLE)&WS_EX_NOACTIVATE),"quote took activation");
    const auto s=scaleOf(card,392);
    RECT r{};GetClientRect(card,&r);
    click(card,301,int(r.bottom/s)-48,s);
    require(saved().current!=2&&saved().count==0,"manual switch charged a slot");
    click(card,168,98,s);Sleep(160);
    require(!window(L"小憩 · 拾句"),"popup did not open reader");
    click(h,777,497);
    auto e=waitWindow(L"添加摘录");
    auto se=scaleOf(e,494);
    click(e,414,397,se);require(IsWindow(e),"blank quote accepted");
    auto excerpt=anthology()[1].text;
    input(e,110,(excerpt+L"\r\n"+excerpt+L"\r\n"+excerpt).c_str());
    input(e,111,L"苏轼");input(e,112,L"《前赤壁赋》");
    capture(e,L"read-editor");click(e,410,397,se);
    auto l=saved();int added=l.current;
    require(!window(L"添加摘录")&&added>=firstPersonal&&l.starred(added)&&l.active().book==L"前赤壁赋","new quote");
    capture(h,L"read-long");
    click(h,704,29);click(h,422,496);
    card=waitWindow(L"小憩 · 拾句");Sleep(380);
    capture(card,L"read-long-popup");
    SendMessageW(card,WM_MOUSEWHEEL,MAKEWPARAM(0,-WHEEL_DELTA),0);
    Sleep(160);capture(card,L"read-long-scroll");
    click(card,165,104,scaleOf(card,392));
    require(!window(L"小憩 · 拾句")&&saved().current==added&&!saved().count,"resume long text");
    PostMessageW(h,WM_KEYDOWN,VK_NEXT,0);Sleep(130);capture(h,L"read-scrolled");
    click(h,650,498);e=waitWindow(L"编辑摘录");
    input(e,110,L"无需保存");esc(e);require(saved().active().text==l.active().text,"cancel lost passage");
    click(h,650,498);e=waitWindow(L"编辑摘录");
    input(e,110,L"一行文字\r\n另一行文字");click(e,410,397,se);
    require(saved().active().text==L"一行文字\n另一行文字","save edited quote");
    h=restartWith(process,si,exe,readPrefs());
    auto m=openTray();click(m,93,353,scaleOf(m,300));
    capture(h,L"read-reopened");
    click(h,410,498);click(h,741,95);capture(h,L"read-personal");
    click(h,721,192);e=waitWindow(L"编辑摘录");esc(e);
    click(h,780,192);
    auto d=waitWindow(L"删除这则摘录？");click(d,375,175,scaleOf(d,444));
    auto after=saved();
    require(after.own.empty()&&!after.starred(added)&&after.starred(openingId)&&after.count==0,"delete custom quote");
    finish(process);
    HANDLE deny=CreateFileW((base+filename).c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,0,nullptr);
    require(deny!=INVALID_HANDLE_VALUE,"block library read");
    h=launchExample(process,si,exe);
    CloseHandle(deny);
    click(h,471,28);click(h,410,420);click(h,753,421);
    require(pack(saved())==pack(after),"unreadable library overwritten");
    puts("PASS quotes: main, favorites, cap, login, lifetime, popup, no activation, editor, scroll, restart, tray, deletion, locked save and read-only recovery");
    finish(process);
    Library pair;
    require(pair.put({0,L"没有配套解析的个人摘录。",L"测试",L""}),"create personal passage");
    pair.select(openingId);
    pair.bag={firstPersonal,49,2};
    require(save(base+filename,pair),"save paired reading fixture");
    h=launchExample(process,si,exe);
    click(h,470,29);click(h,610,27);
    auto side=waitWindow(L"小憩 · 拾句");Sleep(360);
    auto footer=[&](int x){
        RECT bounds{};GetClientRect(side,&bounds);
        const double scale=scaleOf(side,392);
        click(side,x,int(bounds.bottom/scale)-47,scale);
    };
    footer(219);
    auto verifyPair=[&](int id,int remaining){
        RECT frame{},popup{};
        require(IsWindowVisible(side)&&GetWindowRect(side,&popup)&&GetWindowRect(h,&frame),"original closed on switch");
        require(popup.top>=frame.top-1&&popup.bottom<=frame.bottom+1,"switch left comparison mode");
        require(MonitorFromWindow(h,MONITOR_DEFAULTTONULL)==MonitorFromWindow(side,MONITOR_DEFAULTTONULL),"pair on separate displays");
        auto state=saved();
        require(state.current==id&&int(state.bag.size())==remaining&&!state.count,"switch advanced wrong slot");
    };
    footer(313);verifyPair(2,2);
    capture(h,L"read-next-from-popup");capture(side,L"read-original-from-popup");
    click(h,750,420);verifyPair(49,1);
    capture(h,L"read-next-from-main");capture(side,L"read-original-from-main");
    footer(313);Sleep(350);
    require(!window(L"小憩 · 拾句")&&IsWindowVisible(h)&&saved().current==firstPersonal&&!saved().count,
            "personal passage did not return to a single reader");
    capture(h,L"read-next-personal");
    puts("PASS paired navigation from each window, single advance, no quota, personal passage fallback");
}
int wmain(int argc,wchar_t** argv){
    setvbuf(stdout,nullptr,_IONBF,0);
    const bool preview=argc>1&&wstring(argv[argc-1])==L"--preview";
    if(preview){sourceExe=L"work\\native\\preview\\Restly.exe";--argc;}
    if(argc>=3&&wstring(argv[argc-2])==L"--source"){sourceExe=argv[argc-1];argc-=2;}
    const bool timing=argc>1&&wstring(argv[1])==L"--clock";
    const bool earlyClock=argc>1&&wstring(argv[1])==L"--early-clock";
    const bool quietClock=argc>1&&wstring(argv[1])==L"--quiet-clock";
    const bool reading=argc>1&&wstring(argv[1])==L"--reading";
    const bool readingClock=argc>1&&wstring(argv[1])==L"--reading-clock";
    const bool navigation=argc>1&&wstring(argv[1])==L"--navigation";
    const bool cardTiming=argc>1&&wstring(argv[1])==L"--card-timing";
    const bool reliability=argc>1&&wstring(argv[1])==L"--reliability";
    if(auto mutex=OpenMutexW(SYNCHRONIZE,FALSE,preview?L"Local\\Restly.Seaside.DesktopTrial.1":L"Local\\Restly.Seaside.1.BF12DAB9")){
        CloseHandle(mutex);puts("An existing instance was left untouched.");return 2;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    wchar_t path[4096]{};
    GetFullPathNameW(preview?L"work\\native\\desktop-preview\\":L"work\\native\\desktop\\",4096,path,nullptr);base=path;
    CreateDirectoryW(base.c_str(),nullptr);
    const auto exe=base+L"Restly.exe";
    const auto title=L"RestlyChecks"+to_wstring(GetCurrentProcessId());
    HDESK original=GetThreadDesktop(GetCurrentThreadId());
    HDESK desk=CreateDesktopW(title.c_str(),nullptr,nullptr,0,GENERIC_ALL,nullptr);
    if(!desk || !SetThreadDesktop(desk)){printf("Cannot open isolated desktop %lu\n",GetLastError());return 2;}
    ULONG_PTR token{};Gdiplus::GdiplusStartupInput in;Gdiplus::GdiplusStartup(&token,&in,nullptr);
    PROCESS_INFORMATION process{};int result=0;
    try{
        restly::Config cfg;
        // 隔离桌面的合成点击不会更新系统空闲时间，测试不应依赖用户是否在操作电脑。
        cfg.options.idle=false;cfg.options.full=false;
        if(cardTiming){cfg.options.seconds=3;cfg.options.motion=false;}
        if(reading||readingClock){
            restly::reading::Library l;l.bag={2};
            if(readingClock){
                cfg.schedule.find(1)->interval=1;cfg.options.motion=false;
                l.seconds=30;
            }
            require(restly::reading::save(base+restly::reading::filename,l),"create reading fixture");
        }
        if(navigation)cfg.schedule.items.push_back({5,L"舒展肩颈",L"导航测试",90,6,true});
        if(reliability){
            cfg.options.seconds=90;
            cfg.schedule.items.push_back({5,L"其他事项",L"测试无关删除",90,6,true});
        }
        if(timing||earlyClock){
            cfg.options.seconds=3;
            cfg.schedule.find(1)->interval=cfg.schedule.find(2)->interval=1;
            if(earlyClock)cfg.schedule.find(3)->interval=2;
        }
        if(quietClock){
            const auto wall=restly::utcTime();
            cfg.schedule.find(1)->interval=1;
            cfg.options.quiet=true;
            cfg.options.from=(restly::minuteOfDay(wall)+1)%1440;
            cfg.options.to=(cfg.options.from+1)%1440;
            cfg.options.until=restly::localEnd(wall,cfg.options.from)+8000;
        }
        require(restly::saveConfig(base+restly::configName,cfg),"test preferences");
        require(CopyFileW(sourceExe,exe.c_str(),FALSE)!=0,"need built executable");
        STARTUPINFOW si{ };si.cb=sizeof(si);si.lpDesktop=const_cast<LPWSTR>(title.c_str());
        const auto wall=restly::utcTime();
        auto started=Timer::now();
        require(CreateProcessW(exe.c_str(),nullptr,nullptr,nullptr,FALSE,0,nullptr,base.c_str(),&si,&process)!=0,"CreateProcess");
        pid=process.dwProcessId;
        if(reliability){
            checkPendingCard();checkSaveFailure();
            checkUnavailable(process,si,exe);
            cfg.schedule.items.pop_back();
            checkImmediate(restartWith(process,si,exe,cfg));
            checkPausedImmediate(process,si,exe,cfg);
            checkPauseMenu(process,si,exe,cfg);
        }
        else if(reading)checkReading(process,si,exe);
        else if(readingClock)checkReadingClock(started);
        else if(navigation)checkNavigation();
        else if(cardTiming)checkCardTiming();
        else if(argc>1&&wstring(argv[1])==L"--r5")checkR5(process,si,exe);
        else if(argc>1&&wstring(argv[1])==L"--daily-clock")runDailyClock(process,si,exe,cfg);
        else if(argc>1&&wstring(argv[1])==L"--many")manyItems(process,si,exe);
        else if(timing)runClock(started);
        else if(earlyClock)runEarlyClock(started);
        else if(quietClock)runQuietClock(started,wall,cfg.options);
        else {runWindowChecks();restartChecks(process,si,exe);manyItems(process,si,exe);}
        finish(process);
        if(argc==1||reading)firstLaunch(process,si);
    }catch(const exception& ex){
        fprintf(stderr,"FAIL %s Win32 %lu\n",ex.what(),GetLastError());result=1;
    }
    if(process.hProcess){
        if(auto h=window(L"Restly.Host"))PostMessageW(h,WM_CLOSE,0,0);
        if(WaitForSingleObject(process.hProcess,3000)==WAIT_TIMEOUT){TerminateProcess(process.hProcess,1);result=1;}
        CloseHandle(process.hProcess);CloseHandle(process.hThread);
    }
    Gdiplus::GdiplusShutdown(token);
    SetThreadDesktop(original);CloseDesktop(desk);return result;
}
