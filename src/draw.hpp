#pragma once
#include <windows.h>
#include <gdiplus.h>
#include <shlwapi.h>
#include <algorithm>
#include <array>
#include <memory>
#include <map>
#include <tuple>
#include <string>
#include <vector>
#include <cmath>
#include "resource.h"
#include "media.hpp"

namespace restly {
using Str=std::wstring;
using Color=unsigned;
constexpr Color paper=0xfffefa,ink=0x1e3534,muted=0x5b6e6b,subtle=0x8c9b98,green=0x19715e,
    blue=0x123f51,rule=0xe5ece6,white=0xffffff,amber=0x99572c,warning=0xad4337,
    surface=0xf3f7f4,edge=rule,rim=rule,foam=0xedf4ef,mistHover=0xe2ede5,ghost=0x627470;
constexpr int controlRadius=10,panelRadius=16;
inline COLORREF rgb(Color color){ return RGB(color>>16,color>>8,color); }
inline Gdiplus::Color paintColor(Color color, int alpha=255) {
    return Gdiplus::Color(BYTE(alpha),BYTE(color>>16),BYTE(color>>8),BYTE(color));
}
struct Box {
    int x,y,w,h;
    bool contains(int a,int b)const{return a>=x && b>=y && a<x+w && b<y+h;}
};
struct Blob {
    const uint8_t* data=nullptr;
    DWORD bytes=0;
    explicit Blob(int id) {
        auto res=FindResourceW(nullptr,MAKEINTRESOURCEW(id),RT_RCDATA);
        if(res){
            data=static_cast<const uint8_t*>(LockResource(LoadResource(nullptr,res)));
            bytes=SizeofResource(nullptr,res);
        }
    }
};
struct Picture {
    ComPtr<IStream> source;
    std::unique_ptr<Gdiplus::Bitmap> bitmap;
    Gdiplus::Bitmap* get(int id){
        if(!bitmap){
            Blob b(id);
            if(b.data)source.Attach(SHCreateMemStream(b.data,b.bytes));
            if(source)bitmap.reset(Gdiplus::Bitmap::FromStream(source.Get(),FALSE));
            if(bitmap&&bitmap->GetLastStatus()!=Gdiplus::Ok)bitmap.reset();
        }
        return bitmap.get();
    }
};
enum class Face {ui, number, title, counter, book, display, credit, symbol};
struct BookFont {
    HANDLE handle=nullptr;
    bool attempted=false;
    bool load(int id){
        if(!attempted){
            attempted=true;
            Blob font(id);DWORD count=0;
            if(font.data)handle=AddFontMemResourceEx(const_cast<uint8_t*>(font.data),font.bytes,nullptr,&count);
        }
        return handle!=nullptr;
    }
    void clear(){
        if(handle)RemoveFontMemResourceEx(handle);
        attempted=false;handle=nullptr;
    }
};
struct Art {
    std::map<int,Picture> images;
    BookFont books[3];
    std::map<std::tuple<int,int,Face>,HFONT> fonts;
    ULONG_PTR token=0;
    void begin(){
        if(!token){
            Gdiplus::GdiplusStartupInput in;
            Gdiplus::GdiplusStartup(&token,&in,nullptr);
        }
    }
    HFONT font(int height,int weight,Face face=Face::ui){
        auto& h=fonts[{height,weight,face}];
        if(!h){
            const wchar_t* name=face==Face::counter?L"Segoe UI Light":
                face==Face::title?L"SimSun":L"Microsoft YaHei UI";
            if(face==Face::symbol)name=L"Segoe MDL2 Assets";
            if(face==Face::book||face==Face::display||face==Face::credit){
                int index=int(face)-int(Face::book);
                const wchar_t* names[]={L"RestlyBook",L"RestlyDisplay",L"RestlyInk"};
                name=books[index].load(BOOK_FONT+index)?names[index]:L"SimSun";
            }
            h=CreateFontW(-height,0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_TT_PRECIS,CLIP_DEFAULT_PRECIS,
                          CLEARTYPE_QUALITY,DEFAULT_PITCH,name);
        }
        return h;
    }
    void clear(){
        for(auto &f:fonts)if(f.second)DeleteObject(f.second);
        fonts.clear();images.clear();
        for(auto& book:books)book.clear();
        if(token){Gdiplus::GdiplusShutdown(token);token=0;}
    }
    ~Art(){clear();}
};
struct Buffer {
    HDC dc=nullptr;
    HBITMAP bmp=nullptr;
    HGDIOBJ old=nullptr;
    int w=0,h=0;
    void clear(){
        if(dc&&old)SelectObject(dc,old);
        if(bmp)DeleteObject(bmp);
        if(dc)DeleteDC(dc);
        w=h=0;dc=nullptr;bmp=nullptr;old=nullptr;
    }
    bool ensure(HDC target,int width,int height){
        if(w==width&&h==height&&dc&&bmp)return true;
        clear();
        if(width<=0||height<=0)return false;
        BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=width;info.bmiHeader.biHeight=-height;
        info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
        void* p=nullptr;
        dc=CreateCompatibleDC(target);
        bmp=CreateDIBSection(target,&info,DIB_RGB_COLORS,&p,nullptr,0);
        if(!dc||!bmp){clear();return false;}
        old=SelectObject(dc,bmp);
        SetBkMode(dc,TRANSPARENT);
        w=width;h=height;return true;
    }
    ~Buffer(){clear();}
};
constexpr UINT left=DT_LEFT,center=DT_CENTER,right=DT_RIGHT;
struct Canvas {
    HDC dc;
    Art& art;
    double scale;
    int px(double n)const{return int(std::lround(scale*n));}
    RECT rect(Box b)const{return {px(b.x),px(b.y),px(b.x+b.w),px(b.y+b.h)};}
    void fill(Box b,Color color){
        RECT r=rect(b); SetDCBrushColor(dc,rgb(color));FillRect(dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));
    }
    int clip(Box b){
        int state=SaveDC(dc);auto r=rect(b);
        IntersectClipRect(dc,r.left,r.top,r.right,r.bottom);return state;
    }
    void restore(int state){RestoreDC(dc,state);}
    void text(Box b,const Str& str,int size=14,Color color=ink,int weight=400,UINT align=left,
              Face face=Face::ui,bool wrap=false,int spacing=0){
        if(str.empty()||b.w<=0||b.h<=0)return;
        RECT r=rect(b);
        auto old=SelectObject(dc,art.font(px(size),weight,face));
        auto prev=SetTextCharacterExtra(dc,px(spacing));
        SetTextColor(dc,rgb(color));
        UINT flags=align|DT_NOPREFIX|DT_END_ELLIPSIS|DT_EDITCONTROL;
        flags|=wrap?DT_WORDBREAK:DT_SINGLELINE|DT_VCENTER;
        DrawTextW(dc,str.c_str(),int(str.size()),&r,flags);
        SetTextCharacterExtra(dc,prev);SelectObject(dc,old);
    }
    int textWidth(const Str& str,int size,int weight){
        auto old=SelectObject(dc,art.font(px(size),weight));
        SIZE extent{};
        GetTextExtentPoint32W(dc,str.c_str(),int(str.size()),&extent);
        SelectObject(dc,old);
        return int(std::ceil(extent.cx/scale));
    }
    int height(const Str& str,int width,int size=13,int weight=FW_NORMAL,Face face=Face::ui){
        RECT r{0,0,px(width),0};
        auto old=SelectObject(dc,art.font(px(size),weight,face));
        DrawTextW(dc,str.c_str(),int(str.size()),&r,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX|DT_EDITCONTROL);
        SelectObject(dc,old);return int(std::ceil(r.bottom/scale));
    }
    void rounded(Box b,int radius,Color color,Color border=0,int alpha=255,double stroke=.8){
        using namespace Gdiplus;
        Graphics g(dc);g.SetSmoothingMode(SmoothingModeAntiAlias);
        auto rc=rect(b);
        float x=rc.left+.5f, y=rc.top+.5f,w=float(rc.right-rc.left-1),h=float(rc.bottom-rc.top-1);
        float d=std::min({float(px(radius)*2),w,h});
        GraphicsPath path;
        path.AddArc(x,y,d,d,180.f,90.f); path.AddArc(x+w-d,y,d,d,270.f,90.f);
        path.AddArc(x+w-d,y+h-d,d,d,0.f,90.f);path.AddArc(x,y+h-d,d,d,90.f,90.f);path.CloseFigure();
        SolidBrush brush(paintColor(color,alpha));g.FillPath(&brush,&path);
        if(border){Pen pen(paintColor(border),float(std::max(1.,scale*stroke)));g.DrawPath(&pen,&path);}
    }
    // 用两层低透明度的偏移轮廓营造浅投影，无需独立窗口或每帧模糊。
    void lift(Box b,int radius){
        rounded({b.x-1,b.y+1,b.w+2,b.h+2},radius+1,ink,0,8);
        rounded({b.x,b.y+1,b.w,b.h},radius,ink,0,13);
    }
    void segment(Box b,bool active,bool over){
        if(active){lift(b,controlRadius);rounded(b,controlRadius,paper);}
        else if(over)rounded(b,controlRadius,mistHover);
    }
    void knob(float x,float y,float r,bool hot){
        if(hot)r+=.85f;
        circle(x,y+1.15f,r+.9f,ink,0,18);
        circle(x,y+.85f,r+.3f,ink,0,29);
        circle(x,y,r,white);
    }
    void circle(float x,float y,float radius,Color color,float stroke=0,int alpha=255){
        Gdiplus::Graphics g(dc);g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        float r=float(scale*radius),a=float(x*scale),b=float(y*scale);
        if(stroke==0){
            Gdiplus::SolidBrush brush(paintColor(color,alpha));g.FillEllipse(&brush,a-r,b-r,2*r,2*r);
        }else{
            Gdiplus::Pen pen(paintColor(color,alpha),float(stroke*scale));g.DrawEllipse(&pen,a-r,b-r,2*r,2*r);
        }
    }
    void line(float x1,float y1,float x2,float y2,Color color,float width=1){
        Gdiplus::Graphics g(dc);g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        Gdiplus::Pen pen(paintColor(color),float(scale*width));
        pen.SetStartCap(Gdiplus::LineCapRound);pen.SetEndCap(Gdiplus::LineCapRound);
        g.DrawLine(&pen,float(scale*x1),float(scale*y1),float(scale*x2),float(scale*y2));
    }
    void chevron(int x,int y,Color color,int dir=1){
        if(dir==0){line(x-3,y-1,x,y+2,color);line(x,y+2,x+3,y-1,color);}
        else {line(x-dir*2,y-4,x+dir*2,y,color,1.25f);line(x+dir*2,y,x-dir*2,y+4,color,1.25f);}
    }
    void closeIcon(int x,int y,Color color=muted){
        line(x-4,y-4,x+4,y+4,color,1.45f);line(x+4,y-4,x-4,y+4,color,1.45f);
    }
    void gear(int x,int y,Color color){
        using namespace Gdiplus;
        Graphics g(dc);g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.ScaleTransform(float(scale),float(scale));g.TranslateTransform(float(x),float(y));
        Pen pen(paintColor(color),1.05f);pen.SetLineJoin(LineJoinRound);
        static const auto outline=[](){
            std::array<PointF,24> p{};
            for(int i=0;i<6;i++)for(int j=0;j<4;j++){
                const float a=(i*60.f+(j==0?-15.f:j==1?-10.f:j==2?10.f:15.f))*0.017453293f;
                const float r=(j==1||j==2)?7.15f:5.25f;
                p[i*4+j]=PointF(std::sin(a)*r,std::cos(a)*r);
            }
            return p;
        }();
        g.DrawPolygon(&pen,outline.data(),int(outline.size()));
        g.DrawEllipse(&pen,-2.f,-2.f,4.f,4.f);
    }
    void pencil(int x,int y,Color color,int alpha){
        using namespace Gdiplus;
        Graphics g(dc);g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.ScaleTransform(float(scale),float(scale));g.TranslateTransform(float(x),float(y));
        Pen pen(paintColor(color,alpha),1.25f);pen.SetLineJoin(LineJoinRound);
        const PointF outline[]={{-5.5f,5.5f},{-4.8f,2.4f},{3.f,-5.4f},{5.4f,-3.f},{-2.4f,4.8f}};
        g.DrawPolygon(&pen,outline,5);
        g.DrawLine(&pen,1.1f,-3.5f,3.5f,-1.1f);
    }
    void check(int x,int y,Color color=green){
        line(x-5,y,x-1,y+4,color,1.4f);line(x-1,y+4,x+6,y-4,color,1.4f);
    }
    void clock(int x,int y,Color color=green){
        circle(x,y,6,color,1.15f);line(x,y-3,x,y,color,1.15f);line(x,y,x+3,y+1.5f,color,1.15f);
    }
    void triangle(int x,int y,Color color,bool skip=false){
        line(x-4,y-5,x-4,y+5,color,1.2f);
        line(x-4,y-5,x+4,y,color,1.2f);line(x+4,y,x-4,y+5,color,1.2f);
        if(skip)line(x+6,y-5,x+6,y+5,color,1.3f);
    }
    void pause(int x,int y,Color color=green){
        line(x-2.6f,y-4.5f,x-2.6f,y+4.5f,color,1.35f);
        line(x+2.6f,y-4.5f,x+2.6f,y+4.5f,color,1.35f);
    }
    void bitmap(Gdiplus::Bitmap* src,Box dst,Box from,bool moving=false,int alpha=255){
        if(!src||alpha<1)return;
        auto b=rect(dst);Gdiplus::Graphics g(dc);Gdiplus::ImageAttributes attr;
        g.SetInterpolationMode(moving?Gdiplus::InterpolationModeBilinear:Gdiplus::InterpolationModeHighQualityBicubic);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        attr.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
        if(alpha<255){
            Gdiplus::ColorMatrix m{};for(int i=0;i<5;++i)m.m[i][i]=1;
            m.m[3][3]=float(alpha)/255.f;attr.SetColorMatrix(&m);
        }
        g.DrawImage(src,Gdiplus::Rect(b.left,b.top,b.right-b.left,b.bottom-b.top),
                    from.x,from.y,from.w,from.h,Gdiplus::UnitPixel,&attr);
    }
    void picture(int id,Box dst,int alpha=255){
        if(auto image=art.images[id].get(id))
            bitmap(image,dst,{0,0,int(image->GetWidth()),int(image->GetHeight())},false,alpha);
    }
    void spot(int icon,int x,int y,int size,int opacity=255){
        const int id=icon<4?ART_FIRST:ART_MORE;
        const int pos=icon<4?icon:icon-4,cols=icon<4?2:3;
        bitmap(art.images[id].get(id),{x,y,size,size},{pos%cols*224,pos/cols*224,224,224},false,opacity);
    }
    void frame(Video& v,Box dst,bool opaque=false){
        if(v.pixels.empty())return;
        if(opaque){
            BITMAPINFO info{};auto& h=info.bmiHeader;h.biSize=sizeof(h);
            h.biWidth=v.width;h.biHeight=-v.height;h.biPlanes=1;h.biBitCount=32;h.biCompression=BI_RGB;
            const auto b=rect(dst);
            auto mode=SetStretchBltMode(dc,HALFTONE);
            SetBrushOrgEx(dc,0,0,nullptr);
            StretchDIBits(dc,b.left,b.top,b.right-b.left,b.bottom-b.top,0,0,v.width,v.height,
                v.pixels.data(),&info,DIB_RGB_COLORS,SRCCOPY);
            SetStretchBltMode(dc,mode);
            return;
        }
        Gdiplus::Bitmap bmp(v.width,v.height,v.width*4,PixelFormat32bppPARGB,reinterpret_cast<BYTE*>(v.pixels.data()));
        bitmap(&bmp,dst,{0,0,v.width,v.height},true);
    }
};
} // namespace restly
