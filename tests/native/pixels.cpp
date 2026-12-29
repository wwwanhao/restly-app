#include <algorithm>
#include <cstdint>
#include <cstdio>
#include "pixels.hpp"

int main(){
    uint8_t y[256],chroma[256];
    uint32_t pixels[256]{};
    for(int i=0;i<256;++i)y[i]=uint8_t(i);
    // 逐一检查 BT.709 公式在 256^3 个 YUV 输入的舍入和上下限。
    for(int u=-128;u<128;++u)for(int v=-128;v<128;++v){
        for(int i=0;i<256;i+=2){chroma[i]=uint8_t(u+128);chroma[i+1]=uint8_t(v+128);}
        restly::opaqueRow(pixels,y,chroma,256);
        for(int i=0;i<256;++i){
            const int l=(i-16)*298+128;
            auto clip=[](int n){return std::clamp(n>>8,0,255);};
            const uint32_t color=0xff000000u | (clip(l+459*v)<<16) | (clip(l-55*u-136*v)<<8) | clip(l+541*u);
            if(color!=pixels[i]){
                std::printf("FAIL Y=%d U=%d V=%d %08x != %08x\n",i,u,v,pixels[i],color);return 1;
            }
        }
    }
    std::puts("PASS exact BT.709 conversion (16,777,216 samples)");
}
