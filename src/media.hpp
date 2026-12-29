#pragma once
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <mftransform.h>
#include <codecapi.h>
#include <wmcodecdsp.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include "pixels.hpp"
#include <vector>

namespace restly {
using Microsoft::WRL::ComPtr;
// 基础托盘和静态界面不需要 Media Foundation。没有媒体功能包的系统仍能使用提醒。
class Media {
    HMODULE dll=nullptr;
    bool started=false;
    template<class T> bool load(const char* name,T& addr){
        FARPROC proc=GetProcAddress(dll,name);
        std::memcpy(&addr,&proc,sizeof(proc));
        return proc!=nullptr;
    }
public:
    decltype(&MFCreateMediaType) type=nullptr;
    decltype(&MFCreateMemoryBuffer) buffer=nullptr;
    decltype(&MFCreateSample) sample=nullptr;
    decltype(&MFStartup) begin=nullptr;
    decltype(&MFShutdown) finish=nullptr;
    Media()=default;
    Media(const Media&)=delete;
    Media& operator=(const Media&)=delete;
    bool ready(){
        if(!dll){
            dll=LoadLibraryExW(L"mfplat.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
            started=dll && load("MFCreateMediaType",type) && load("MFCreateMemoryBuffer",buffer)
                && load("MFCreateSample",sample) && load("MFStartup",begin) && load("MFShutdown",finish)
                && SUCCEEDED(begin(MF_VERSION,MFSTARTUP_LITE));
        }
        return started;
    }
    void close(){
        if(started)finish();
        if(dll)FreeLibrary(dll);
        dll=nullptr;started=false;
        type=nullptr;buffer=nullptr;sample=nullptr;begin=nullptr;finish=nullptr;
    }
    ~Media(){close();}
};

class Video {
    Media* api=nullptr;
    const uint8_t* data=nullptr;
    std::vector<uint32_t> index;
    ComPtr<IMFTransform> decoder;
    ComPtr<IMFSample> output;
    ComPtr<IMFMediaBuffer> surface;
    int cursor=0,current=-1,stride=0;
    bool mask=false,drained=false;
    HRESULT format(){
        ComPtr<IMFMediaType> t;
        for(DWORD i=0;;i++){
            auto hr=decoder->GetOutputAvailableType(0,i,t.ReleaseAndGetAddressOf());
            if(FAILED(hr))return hr;
            GUID sub{};
            if(SUCCEEDED(t->GetGUID(MF_MT_SUBTYPE,&sub)) && IsEqualGUID(sub,MFVideoFormat_NV12))break;
        }
        auto hr=decoder->SetOutputType(0,t.Get(),0);
        if(FAILED(hr))return hr;
        UINT32 pitch=0;
        if(FAILED(t->GetUINT32(MF_MT_DEFAULT_STRIDE,&pitch)))pitch=width*(mask?2:1);
        stride=int(pitch);
        MFT_OUTPUT_STREAM_INFO info{};
        if(FAILED(hr=decoder->GetOutputStreamInfo(0,&info)))return hr;
        output.Reset();surface.Reset();
        if(!(info.dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES)){
            if(FAILED(hr=api->sample(&output)))return hr;
            const DWORD bytes=std::max<DWORD>(info.cbSize,stride*height*3/2);
            if(FAILED(hr=api->buffer(bytes,&surface)))return hr;
            if(FAILED(hr=output->AddBuffer(surface.Get())))return hr;
        }
        return S_OK;
    }
    HRESULT start(){
        HRESULT hr=CoCreateInstance(__uuidof(CMSH264DecoderMFT),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&decoder));
        if(FAILED(hr))return hr;
        ComPtr<ICodecAPI> opts;
        if(SUCCEEDED(decoder->QueryInterface(IID_ICodecAPI,reinterpret_cast<void**>(opts.GetAddressOf())))){
            static const GUID threads={STATIC_CODECAPI_AVDecNumWorkerThreads};
            static const GUID latency={STATIC_CODECAPI_AVLowLatencyMode};
            VARIANT v{};v.vt=VT_I4;v.lVal=2;
            opts->SetValue(&threads,&v);
            // 系统 H.264 解码器的低延迟选项要求 VT_UI4。
            v.vt=VT_UI4;v.ulVal=1;
            opts->SetValue(&latency,&v);
        }
        ComPtr<IMFMediaType> t;
        if(FAILED(hr=api->type(&t)))return hr;
        t->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video);
        t->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_H264);
        t->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive);
        MFSetAttributeRatio(t.Get(),MF_MT_FRAME_RATE,fps,1);
        MFSetAttributeRatio(t.Get(),MF_MT_PIXEL_ASPECT_RATIO,1,1);
        MFSetAttributeSize(t.Get(),MF_MT_FRAME_SIZE,width*(mask?2:1),height);
        if(FAILED(hr=decoder->SetInputType(0,t.Get(),0)))return hr;
        if(FAILED(hr=format()))return hr;
        decoder->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING,0);
        return decoder->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM,0);
    }
    HRESULT feed(){
        if(cursor>=frames){
            if(drained)return MF_E_END_OF_STREAM;
            drained=true;
            decoder->ProcessMessage(MFT_MESSAGE_NOTIFY_END_OF_STREAM,0);
            return decoder->ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN,0);
        }
        auto length=index[cursor+1]-index[cursor];
        ComPtr<IMFMediaBuffer> block;
        ComPtr<IMFSample> sample;
        auto hr=api->buffer(length,&block);
        if(FAILED(hr))return hr;
        BYTE* dst=nullptr;
        if(FAILED(hr=block->Lock(&dst,nullptr,nullptr)))return hr;
        std::memcpy(dst,data+index[cursor],length);
        block->Unlock();
        block->SetCurrentLength(length);
        if(FAILED(hr=api->sample(&sample)))return hr;
        if(FAILED(hr=sample->AddBuffer(block.Get())))return hr;
        sample->SetSampleTime(10000000LL*cursor/fps);
        sample->SetSampleDuration(10000000LL/fps);
        if(!cursor)sample->SetUINT32(MFSampleExtension_Discontinuity,TRUE);
        if(SUCCEEDED(hr=decoder->ProcessInput(0,sample.Get(),0)))++cursor;
        return hr;
    }
    static int clip(int n){return std::clamp(n,0,255);}
    // BT.709 有限范围 NV12，输出与 AlphaBlend 一致的预乘 BGRA。
    void convert(const BYTE* yplane){
        const BYTE* uv=yplane+stride*height;
        for(int row=0;row<height;++row){
            const BYTE* y=yplane+row*stride;
            const BYTE* chroma=uv+(row/2)*stride;
            auto dst=pixels.data()+row*width;
            if(!mask){opaqueRow(dst,y,chroma,width);continue;}
            for(int x=0;x<width;x+=2){
                int u=chroma[x]-128,v=chroma[x+1]-128;
                int red=459*v,green=-55*u-136*v,blue=541*u;
                for(int j=x;j<x+2;j++){
                    int a=clip(((int(y[width+j])-16)*298+128)>>8);
                    if(a<=4){dst[j]=0;continue;}
                    if(a>=251)a=255;
                    int luma=(y[j]-16)*298+128;
                    int r=clip((luma+red)>>8),g=clip((luma+green)>>8),b=clip((luma+blue)>>8);
                    if(a<255){ r=r*a/255; g=g*a/255; b=b*a/255; }
                    dst[j]=(uint32_t(a)<<24)|(r<<16)|(g<<8)|b;
                }
            }
        }
    }
    HRESULT read(bool display){
        for(int tries=0;tries<160;tries++){
            if(surface)surface->SetCurrentLength(0);
            MFT_OUTPUT_DATA_BUFFER out{};
            out.pSample=output.Get();
            DWORD flags=0;
            HRESULT hr=decoder->ProcessOutput(0,1,&out,&flags);
            if(out.pEvents)out.pEvents->Release();
            ComPtr<IMFSample> supplied;
            if(out.pSample!=output.Get())supplied.Attach(out.pSample);
            if(hr==MF_E_TRANSFORM_NEED_MORE_INPUT){
                if(FAILED(hr=feed()))return hr;
                continue;
            }
            if(hr==MF_E_TRANSFORM_STREAM_CHANGE){
                if(FAILED(hr=format()))return hr;
                continue;
            }
            if(FAILED(hr))return hr;
            if(!display)return S_OK;
            if(!out.pSample)return E_UNEXPECTED;
            ComPtr<IMFMediaBuffer> block;
            if(FAILED(hr=out.pSample->ConvertToContiguousBuffer(&block)))return hr;
            BYTE* ptr=nullptr;DWORD n=0;
            if(FAILED(hr=block->Lock(&ptr,nullptr,&n)))return hr;
            if(stride<width*(mask?2:1) || n<size_t(stride)*height*3/2)hr=E_INVALIDARG;
            else convert(ptr);
            block->Unlock();
            return hr;
        }
        return E_FAIL;
    }
public:
    int width=0,height=0,frames=0,fps=0;
    std::vector<uint32_t> pixels;
    HRESULT error=S_OK;
    Video()=default;
    Video(const Video&)=delete;
    void close(){
        if(decoder)decoder->ProcessMessage(MFT_MESSAGE_NOTIFY_END_STREAMING,0);
        surface.Reset();output.Reset();decoder.Reset();
        cursor=0;current=-1;drained=false;frames=0;
        std::vector<uint32_t>().swap(pixels);
        index.clear();
    }
    ~Video(){close();}
    bool open(Media& media,const uint8_t* bytes,size_t size){
        close();
        error=E_INVALIDARG;
        if(!bytes || size<32)return false;
        uint32_t h[6];std::memcpy(h,bytes,24);
        if(h[0]!=0x31564c52 || !h[1] || !h[2] || h[1]>2048 || h[2]>2048 ||
           h[1]%16 || h[2]%16 || !h[3] || h[3]>120 || !h[4] || h[4]>10000 || h[5]>1)return false;
        const size_t startOff=24+4*(h[4]+1);
        if(startOff>=size)return false;
        index.resize(h[4]+1);
        std::memcpy(index.data(),bytes+24,index.size()*4);
        if(index.front()!=0||index.back()!=size-startOff||!std::is_sorted(index.begin(),index.end()))return false;
        api=&media;data=bytes+startOff;
        width=h[1];height=h[2];fps=h[3];frames=h[4];mask=h[5]!=0;
        if(!media.ready()){error=E_NOINTERFACE;return false;}
        pixels.resize(width*height);
        return SUCCEEDED(error=start());
    }
    bool seek(int frame){
        if(!decoder||FAILED(error)||frame<0||frame>=frames)return false;
        if(frame<current){
            if(FAILED(error=decoder->ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH,0)))return false;
            decoder->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM,0);
            current=-1;cursor=0;drained=false;
        }
        while(current<frame){
            if(FAILED(error=read(current+1==frame)))return false;
            ++current;
        }
        return true;
    }
};
} // namespace restly
