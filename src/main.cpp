#include "application.hpp"
#include "editor.hpp"
#include "window.hpp"
#include "settings.hpp"
#include "home.hpp"
#include "controller.hpp"
#include "animation.hpp"
#include "card.hpp"
#include "menu.hpp"

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR args,int){
    using namespace restly;
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    const bool silent=_wcsicmp(args,L"--tray")==0;
    HANDLE one=CreateMutexW(nullptr,FALSE,L"Local\\Restly.Seaside.1.BF12DAB9");
    if(!one)return 1;
    if(GetLastError()==ERROR_ALREADY_EXISTS){
        if(!silent)for(int tries=0;tries<50;tries++){
            if(HWND other=FindWindowW(hostClass,L"Restly.Host")){
                DWORD pid=0;GetWindowThreadProcessId(other,&pid);
                AllowSetForegroundWindow(pid);PostMessageW(other,showMain,0,0);break;
            }
            Sleep(30);
        }
        CloseHandle(one);return 0;
    }
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    int result=0;
    {
        App app;
        app.start(silent);
        MSG msg{};
        if(!app.host)result=2;
        else while(GetMessageW(&msg,nullptr,0,0)>0){
            if(msg.message==WM_KEYDOWN){
                bool handled=false;
                for(auto v:{&app.panel,&app.editor,&app.menu,&app.main}){
                    if(v->hwnd&&(msg.hwnd==v->hwnd||IsChild(v->hwnd,msg.hwnd))){
                        // 一次按键只确认或退出一层。
                        handled=((msg.wParam==VK_RETURN||msg.wParam==VK_ESCAPE)&&(msg.lParam&(1L<<30)))||
                                v->dispatchKey(msg.hwnd,UINT(msg.wParam));break;
                    }
                }
                if(handled)continue;
            }
            TranslateMessage(&msg); DispatchMessageW(&msg);
        }
        app.shutdown();
    }
    CoUninitialize();
    CloseHandle(one);
    return result;
}
