#pragma once
#include "application.hpp"

namespace restly {
inline int View::radius()const{
    return kind==Kind::Toast&&!app.card.receipt.empty()?h/2:panelRadius;
}
// 只计算外沿，像素使用分层窗口所需的预乘 BGRA。
inline bool shadowBitmap(Buffer& image,int width,int height,int r,int pad,int drop){
    // 移屏或缩放期间可能先收到很窄的中间尺寸，跳过中心时不得倒退。
    if(width<1||height<1||pad<1)return false;
    r=std::clamp(r,0,std::min(width,height)/2);
    if(!image.ensure(nullptr,width+2*pad,height+2*pad))return false;
    DIBSECTION dib{};
    if(!GetObjectW(image.bmp,sizeof(dib),&dib)||!dib.dsBm.bmBits)return false;
    auto pixels=static_cast<DWORD*>(dib.dsBm.bmBits);
    std::fill_n(pixels,size_t(image.w)*image.h,0u);
    for(int y=0;y<image.h;++y){
        double dy=std::abs(y+.5-pad-height*.5)-(height*.5-r);
        for(int x=0;x<image.w;++x){
            if(dy<=r-2&&x==pad+r)x=image.w-pad-r;
            double dx=std::abs(x+.5-pad-width*.5)-(width*.5-r);
            double d=dx>0&&dy>0?std::sqrt(dx*dx+dy*dy):std::max(dx,dy);
            d-=r;
            if(d< -1)continue;
            double distance=std::max(0.,d-drop*std::clamp((y-pad-height*.5)/(height*.5),-1.,1.));
            double t=distance/pad;
            int a=int(33*std::exp(-6*t*t)+13*std::exp(-28*t*t)+.5);
            pixels[y*image.w+x]=DWORD(a)<<24|DWORD(53*a/255)<<16|DWORD(57*a/255)<<8|DWORD(43*a/255);
        }
    }
    return true;
}
inline void View::castShadow(bool force){
    if(kind==Kind::Main||!hwnd)return;
    if(!visible()){
        if(shadow)ShowWindow(shadow,SW_HIDE);
        return;
    }
    RECT r{};GetWindowRect(hwnd,&r);
    int width=r.right-r.left,height=r.bottom-r.top,pad=std::max(1,px(22));
    if(width<1||height<1)return;
    bool rebuild=halo.w!=width+2*pad||halo.h!=height+2*pad;
    if(rebuild&&!shadowBitmap(halo,width,height,px(radius()),pad,px(5)))return;
    if(!shadow){
        DWORD ex=WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW;
        if(GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_TOPMOST)ex|=WS_EX_TOPMOST;
        shadow=CreateWindowExW(ex,L"STATIC",L"",WS_POPUP,0,0,0,0,nullptr,nullptr,app.instance,nullptr);
        if(!shadow)return;
        force=true;
    }
    POINT pos{r.left-pad,r.top-pad};
    if(rebuild||force){
        BLENDFUNCTION bf{AC_SRC_OVER,0,opacity,AC_SRC_ALPHA};
        POINT src{};SIZE size{halo.w,halo.h};
        if(!UpdateLayeredWindow(shadow,nullptr,&pos,&size,halo.dc,&src,0,&bf,ULW_ALPHA)){
            DestroyWindow(shadow);shadow=nullptr;halo.clear();return;
        }
    }
    SetWindowPos(shadow,hwnd,pos.x,pos.y,0,0,SWP_NOACTIVATE|SWP_NOSIZE|SWP_SHOWWINDOW);
}
inline void View::fade(BYTE alpha){
    if(opacity==alpha)return;
    opacity=alpha;
    SetLayeredWindowAttributes(hwnd,0,alpha,LWA_ALPHA);
    castShadow(true);
}
} // namespace restly
