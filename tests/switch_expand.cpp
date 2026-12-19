// SPDX-License-Identifier: GPL-3.0-or-later
// Native or freestanding ARM64. Compare output and stale stamp removal.
#include "../platform/switch/expand_row.hpp"
static unsigned state=12345;
static uint16_t random16() {
    state=1664525u*state+1013904223u;
    return state>>16;
}
int main() {
    constexpr int n=1284;
    static uint16_t src[n], detail[2][n], terrain[n], sprites[4*n], tiles[4*n];
    static uint16_t upper[2][2*n], lower[2][2*n];
    for (int count=0;count<=1280;++count) {
        for(int i=0;i<n;++i) {
            uint16_t c=random16();
            unsigned pattern=random16();
            src[i]=pattern%11 ? c : 0;
            detail[0][i]=detail[1][i]=pattern%3==0 ? c : random16();
            terrain[i]=pattern%2 ? c : random16();
            for(int j=0;j<4;++j) {
                sprites[i*4+j]=random16();
                tiles[i*4+j]=random16();
            }
            for(int k=0;k<2;++k) {
                upper[k][i*2]=upper[k][i*2+1]=0x1234;
                lower[k][i*2]=lower[k][i*2+1]=0x5678;
            }
        }
        int off=count%4;
        using ra2switch::assets::expand_row;
        int a=expand_row<false>(src+off,count,detail[0]+off,sprites,terrain+off,tiles,upper[0]+off,lower[0]+off);
        int b=expand_row<true>(src+off,count,detail[1]+off,sprites,terrain+off,tiles,upper[1]+off,lower[1]+off);
        if (a!=b) return 1;
        for(int i=0;i<n;++i) if(detail[0][i]!=detail[1][i]) return 2;
        for(int i=0;i<2*n;++i)
            if(upper[0][i]!=upper[1][i] || lower[0][i]!=lower[1][i]) return 3;
    }
    return 0;
}
#ifdef RA2_FREESTANDING_TEST
extern "C" void _start() {
    register long status asm("x0")=main();
    register long exit_syscall asm("x8")=93;
    asm volatile("svc 0" :: "r"(status), "r"(exit_syscall) : "memory");
    __builtin_unreachable();
}
#endif
