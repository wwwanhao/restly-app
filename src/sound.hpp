#pragma once
#include "draw.hpp"
#include "platform.hpp"
#include <roapi.h>
#include <winstring.h>

namespace restly {
inline constexpr const wchar_t* tones[]={L"水滴",L"风铃",L"小猫",L"清铃",L"浅浪",L"气泡"};
// MinGW 目前没有 Windows.UI.Shell.FocusSessionManager 投影。只声明 SDK 的只读 ABI 前缀。
// 在首次需要出声时初始化，不订阅系统事件。旧系统仍由 Shell 的通知状态决定。
class FocusCheck {
    struct Manager:IInspectable {
        virtual HRESULT STDMETHODCALLTYPE get_IsFocusActive(boolean*)=0;
    };
    struct Statics:IInspectable {
        virtual HRESULT STDMETHODCALLTYPE GetDefault(Manager**)=0;
        virtual HRESULT STDMETHODCALLTYPE get_IsSupported(boolean*)=0;
    };
    ComPtr<Manager> manager;
    bool initialized=false,queried=false,unsupported=false;
    void init(){
        queried=true;
        if(FAILED(RoInitialize(RO_INIT_SINGLETHREADED)))return;
        initialized=true;
        constexpr wchar_t name[]=L"Windows.UI.Shell.FocusSessionManager";
        constexpr IID iid{0x834df764,0xcb9a,0x5d0a,{0xaa,0x9f,0x73,0xdf,0x4f,0x24,0x93,0x95}};
        HSTRING_HEADER header{};HSTRING cls{};
        if(FAILED(WindowsCreateStringReference(name,UINT32(std::size(name)-1),&header,&cls)))return;
        ComPtr<Statics> api;
        HRESULT hr=RoGetActivationFactory(cls,iid,reinterpret_cast<void**>(api.GetAddressOf()));
        if(hr==REGDB_E_CLASSNOTREG||hr==E_NOINTERFACE){unsupported=true;return;}
        boolean supported=0;
        if(FAILED(hr)||!api||FAILED(api->get_IsSupported(&supported)))return;
        if(!supported){unsupported=true;return;}
        if(FAILED(api->GetDefault(manager.GetAddressOf())))manager.Reset();
    }
public:
    FocusCheck()=default;
    FocusCheck(const FocusCheck&)=delete;
    FocusCheck& operator=(const FocusCheck&)=delete;
    ~FocusCheck(){manager.Reset();if(initialized)RoUninitialize();}
    bool allows(){
        if(!queried)init();
        boolean busy=0;
        return unsupported||(manager&&SUCCEEDED(manager->get_IsFocusActive(&busy))&&!busy);
    }
    bool available()const{return bool(manager);}
};
// 仅接受包内的单声道 PCM。音量只调整这段缓存，异步播放结束前保持地址有效。
struct Chime {
    std::vector<uint8_t> bytes;
    Ms ends=0;
    void stop(){
        if(ends)PlaySoundW(nullptr,nullptr,0);
        ends=0;bytes.clear();
    }
    ~Chime(){stop();}
    bool prepare(int tone,int volume){
        stop();
        if(tone<0||tone>=int(std::size(tones))||volume<1||volume>100)return false;
        Blob b(TONE_FIRST+tone);
        if(!b.data||b.bytes<=44||b.bytes%2||memcmp(b.data,"RIFF",4)||memcmp(b.data+8,"WAVEfmt ",8)||
           b.data[20]!=1||b.data[22]!=1||b.data[34]!=16||memcmp(b.data+36,"data",4))return false;
        bytes.assign(b.data,b.data+b.bytes);
        for(size_t i=44;i<bytes.size();i+=2){
            int16_t v;
            memcpy(&v,bytes.data()+i,sizeof(v));
            v=int16_t(int(v)*volume/100);
            memcpy(bytes.data()+i,&v,sizeof(v));
        }
        return true;
    }
    bool play(int tone,int volume){
        if(!prepare(tone,volume))return false;
        if(!PlaySoundW(reinterpret_cast<LPCWSTR>(bytes.data()),nullptr,SND_MEMORY|SND_ASYNC|SND_NODEFAULT))return false;
        ends=GetTickCount64()+bytes.size()/48+250;
        return true;
    }
};
} // namespace restly
