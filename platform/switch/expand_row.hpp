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

// Halfway between two RGB565 colors, rounded down or up in each channel.
inline uint16_t mix_down(uint16_t a, uint16_t b) { return uint16_t((a & b) + (((a ^ b) & 0xf7de) >> 1)); }
inline uint16_t mix_up(uint16_t a, uint16_t b) { return uint16_t((a | b) - (((a ^ b) & 0xf7de) >> 1)); }

// Four pixels of 2x artwork cover three on the screen at 1.5x. Weigh each by
// its share: 3/4 + 1/4, 1/2 + 1/2, 1/4 + 3/4. Rounding once each way keeps the
// brightness. A row shrinks in place, three pixels from every four.
template<bool vectorize>
inline void shrink_row(uint16_t *row, int groups)
{
    int i=0;
#ifdef __ARM_NEON
    if constexpr (vectorize) {
        const auto mask=vdupq_n_u16(0xf7de);
        auto half=[=](uint16x8_t a, uint16x8_t b){return vshrq_n_u16(vandq_u16(veorq_u16(a,b),mask),1);};
        auto down=[=](uint16x8_t a, uint16x8_t b){return vaddq_u16(vandq_u16(a,b),half(a,b));};
        auto up=[=](uint16x8_t a, uint16x8_t b){return vsubq_u16(vorrq_u16(a,b),half(a,b));};
        for (; i+8<=groups; i+=8) {
            auto q=vld4q_u16(row+4*i);
            uint16x8x3_t out;
            out.val[0]=up(q.val[0],down(q.val[0],q.val[1]));
            out.val[1]=down(q.val[1],q.val[2]);
            out.val[2]=up(q.val[3],down(q.val[2],q.val[3]));
            vst3q_u16(row+3*i,out);
        }
    }
#endif
    for (; i<groups; ++i) {
        uint16_t a=row[4*i], b=row[4*i+1], c=row[4*i+2], d=row[4*i+3];
        row[3*i]=mix_up(a,mix_down(a,b));
        row[3*i+1]=mix_down(b,c);
        row[3*i+2]=mix_up(d,mix_down(c,d));
    }
}

// One of the three screen rows from four rows that were shrunk like that.
inline void shrink_column(const uint16_t *const rows[4], int part, int count, uint16_t *__restrict out)
{
    const uint16_t *__restrict a=rows[part==0 ? 0 : part==1 ? 1 : 3];
    const uint16_t *__restrict b=rows[part==0 ? 1 : 2];
    if (part==1)
        for (int i=0; i<count; ++i) out[i]=mix_up(a[i],b[i]);
    else
        for (int i=0; i<count; ++i) out[i]=mix_up(a[i],mix_down(a[i],b[i]));
}
}
