// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdint.h>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

namespace ra2switch::assets {
// Expand one RGB565 row. The most recent sprite wins when it still
// matches the game surface. Invalidate stale sprites, preserving terrain.
template<bool vectorize>
inline int expand_row(const uint16_t *src, int count,
                      uint16_t *detail, const uint16_t *sprites,
                      const uint16_t *terrain, const uint16_t *tiles,
                      uint16_t *upper, uint16_t *lower)
{
    int matches=0, i=0;
#ifdef __ARM_NEON
    if constexpr (vectorize) {
        uint16x8_t totals=vdupq_n_u16(0);
        for (; i+8<=count; i+=8) {
            auto c=vld1q_u16(src+i);
            auto sprite=vceqq_u16(c,vld1q_u16(detail+i));
            vst1q_u16(detail+i,vandq_u16(c,sprite));
            auto visible=vbicq_u16(vorrq_u16(sprite,vceqq_u16(c,vld1q_u16(terrain+i))),
                                   vceqzq_u16(c));
            totals=vsubq_u16(totals,visible);
            // Deinterleave four colors per texel, then interleave each
            // horizontal pair into a separate destination row.
            auto block=vld4q_u16(tiles+4*i);
            if (vmaxvq_u16(vandq_u16(sprite,visible))) {
                auto overlay=vld4q_u16(sprites+4*i);
                for (int k=0;k<4;++k)
                    block.val[k]=vbslq_u16(sprite,overlay.val[k],block.val[k]);
            }
            uint16x8x2_t top, bottom;
            for (int k=0;k<2;++k) {
                top.val[k]=vbslq_u16(visible,block.val[k],c);
                bottom.val[k]=vbslq_u16(visible,block.val[k+2],c);
            }
            vst2q_u16(upper+2*i,top);
            vst2q_u16(lower+2*i,bottom);
        }
        matches=vaddvq_u16(totals);
    }
#endif
    for (; i<count; ++i) {
        uint16_t c=src[i];
        bool sprite=detail[i]==c;
        if (!sprite) detail[i]=0;
        if (c && (sprite || terrain[i]==c)) {
            const auto *q=(sprite ? sprites : tiles)+4*i;
            __builtin_memcpy(upper+2*i,q,4);
            __builtin_memcpy(lower+2*i,q+2,4);
            ++matches;
        } else {
            upper[2*i]=upper[2*i+1]=lower[2*i]=lower[2*i+1]=c;
        }
    }
    return matches;
}
}
