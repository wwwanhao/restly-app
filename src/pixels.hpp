#pragma once
#include <cstdint>
#include <emmintrin.h>

namespace restly {
// Windows x64 自带 SSE2。NV12 每相邻两列共用 UV，按 8 像素一组转成 BGRA。
// 输入行宽由 Video::open 限制为 16 的倍数。不做有损近似，和逐像素转换的舍入一致。
inline void opaqueRow(uint32_t* dst,const uint8_t* y,const uint8_t* uv,int width){
    const auto zero=_mm_setzero_si128();
    const auto one=_mm_set1_epi16(1);
    const auto scale=_mm_set1_epi32(128*65536+298);
    const auto rc=_mm_set1_epi32(459*65536);
    const auto gc=_mm_set1_epi32(-136*65536+uint16_t(-55));
    const auto bc=_mm_set1_epi32(541);
    for(int x=0;x<width;x+=8){
        auto expand=[&](const uint8_t* p){
            return _mm_unpacklo_epi8(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(p+x)),zero);
        };
        auto chroma=_mm_sub_epi16(expand(uv),_mm_set1_epi16(128));
        auto luma=_mm_sub_epi16(expand(y),_mm_set1_epi16(16));
        auto lo=_mm_madd_epi16(_mm_unpacklo_epi16(luma,one),scale);
        auto hi=_mm_madd_epi16(_mm_unpackhi_epi16(luma,one),scale);
        auto channel=[&](__m128i c){
            auto t=_mm_madd_epi16(chroma,c);
            auto a=_mm_srai_epi32(_mm_add_epi32(lo,_mm_unpacklo_epi32(t,t)),8);
            auto b=_mm_srai_epi32(_mm_add_epi32(hi,_mm_unpackhi_epi32(t,t)),8);
            return _mm_packus_epi16(_mm_packs_epi32(a,b),zero);
        };
        auto bg=_mm_unpacklo_epi8(channel(bc),channel(gc));
        auto ra=_mm_unpacklo_epi8(channel(rc),_mm_set1_epi8(-1));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst+x),_mm_unpacklo_epi16(bg,ra));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst+x+4),_mm_unpackhi_epi16(bg,ra));
    }
}
} // namespace restly
