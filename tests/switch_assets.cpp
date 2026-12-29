// SPDX-License-Identifier: GPL-3.0-or-later
// c++ -std=c++17 tests/switch_assets.cpp platform/switch/asset_pack.cpp -lz
#include "../platform/switch/asset_pack.hpp"
#include "../ra2/sdk/switch_detail.h"
#include <algorithm>
#include <cassert>
#include <utility>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#include <cstring>
#include <vector>
#include <zlib.h>

using namespace ra2switch;
struct Surface {
    uint16_t data[6*4]{};
    int width = 640;
    int Get_Width() { return width; }
    int Get_Height() { return 4; }
    int Stride() { return 12; }
    int Bytes_Per_Pixel() { return 2; }
    void *Lock() { return data; }
    void Unlock() {}
};

int main(int argc, char **argv)
{
    for (int i=1;i<argc;++i) {
        assert(assets::open(argv[i]));
        assets::enable(true);
    }
    if (argc>2) assert(assets::open(argv[1]));
    assets::close();
    char path[]="/tmp/ra2-switch-test-XXXXXX";
    int fd=mkstemp(path);
    if (fd<0) return 1;
    ::close(fd);
    // Two pixels. One is occluded by another object after the sprite blit.
    uint8_t input[]={4,0,1,2};
    uint16_t detail[]={1,31,32,2048,1,1,1,1};
    unsigned char compressed[64];
    uLongf len=sizeof compressed;
    assert(compress(compressed,&len,(Bytef*)detail,sizeof detail)==Z_OK);
    uint32_t entry[]={uint32_t(crc32(0,input,sizeof input)),(1u<<16)+2,1,0,
                      uint32_t(len),uint32_t(crc32(0,compressed,len))};
    uint32_t header[]={1,uint32_t(len),uint32_t(crc32(0,(Bytef*)entry,sizeof entry))};
    auto write=[&](){
        FILE *f=fopen(path,"wb"); assert(f);
        fwrite("RA2HD2X",8,1,f);
        fwrite(header,sizeof header,1,f);
        fwrite(entry,sizeof entry,1,f);
        fwrite(compressed,1,len,f);
        fclose(f);
    };
    write();
    assert(assets::open(path));
    Surface surface;
    MapView view{{0,0,4,4},{0,0,2,2}};
    int pitch=12;
    auto compose=[&](){return (const uint16_t*)assets::compose(surface.data,5,4,pitch,view);};
    assert(compose()==surface.data);
    assets::enable(true);
    {
        SwitchShapeDetail<Surface> draw(surface,input,true,2,1,0,0,0);
        surface.data[0]=surface.data[1]=0x4208;
        surface.data[4]=123;
    }
    {
        // The sidebar is drawn to its own narrow surface and has no HD detail.
        Surface sidebar;
        sidebar.width=168;
        SwitchShapeDetail<Surface> draw(sidebar,input,true,2,1,0,0,0);
        sidebar.data[0]=sidebar.data[1]=0xffff;
    }
    surface.data[1]=15;
    auto px=compose();
    assert(px!=surface.data && pitch==10 && view.shown.w==4);
    assert(px[0]==0x4209 && px[1]==0x4207 && px[5]==0x4228 && px[6]==0x4a08);
    assert(px[2]==15 && px[3]==15 && px[4]==123 && surface.data[0]==0x4208);
    // A half-pixel origin used to disable the whole overlay after a zoom.
    pitch=12;
    view.shown={.5f,.5f,2,2};
    px=compose();
    assert(px!=surface.data && px[0]==0x4a08 && px[4]==123);
    // Exercise overlapping cached terrain moves in both directions.
    ra2_detail_pan(0,0,1,1,3,3);
    surface.data[7]=surface.data[0];
    pitch=12;
    view.shown={0,0,2,2};
    px=compose();
    assert(px[12]==0x4209 && px[18]==0x4a08);
    ra2_detail_pan(1,1,0,0,3,3);
    view.shown={0,0,2,2};
    pitch=12;
    assert(compose()[0]==0x4209);
    // Reusing a cached source after a lighting change must bake fresh
    // colors. Saturate red, clamp blue, and keep the padded HUD intact.
    {
        SwitchShapeDetail<Surface> draw(surface,input,true,2,1,0,0,0);
        surface.data[0]=0xf800;
        surface.data[4]=321;
    }
    for (int repeat=0; repeat<2; ++repeat) {
        view.shown={0,0,2,2};
        pitch=12;
        px=compose();
        assert(px[0]==0xf801 && px[1]==0xf800 && px[5]==0xf820 && px[6]==0xf800);
        assert(px[4]==321);
    }
    view.shown={0,0,2,2};
    pitch=12;
    assert(!assets::enable(false));
    assert(compose()==surface.data);
    assert(assets::enable(true) && !assets::enable(true) && !assets::enable(false));
    assets::close();
    compressed[0]^=1;
    write();
    assert(assets::open(path));
    assets::enable(true);
    assert(!ra2_detail_begin(input,1,2,1,0,0,0,0,2,1));
    assets::close();
    header[2]^=1;
    write();
    assert(!assets::open(path));
    // Exercise unchanged margins on both sides, unaligned rows and every
    // possible remainder when trimming eight pixels at a time.
    uint8_t wide[33]{};
    uint16_t deltas[33*4];
    for (auto &delta : deltas) delta=1;
    len=sizeof compressed;
    assert(compress(compressed,&len,(Bytef*)deltas,sizeof deltas)==Z_OK);
    entry[0]=crc32(0,wide,sizeof wide);
    entry[1]=(1u<<16)+33;
    entry[2]=0;
    entry[4]=header[1]=len;
    entry[5]=crc32(0,compressed,len);
    header[2]=crc32(0,(Bytef*)entry,sizeof entry);
    write();
    assert(assets::open(path));
    assets::enable(true);
    uint16_t rows[36*4]{};
    for (int i=0; i<33; ++i) {
        assert(ra2_detail_begin(wide,0,33,1,1,0,1,0,34,1));
        ra2_detail_before(rows,72,0,0);
        rows[1+i]=0x4208;
        ra2_detail_after(rows,72,0,0);
        pitch=72;
        MapView crop{{0,0,4,4},{float(i+1),0,2,2}};
        auto output=(const uint16_t*)assets::compose(rows,36,4,pitch,crop);
        assert(output!=rows && output[0]==0x4209 && output[1]==0x4209);
    }
    // Cross both worker boundaries with padded input and clipped pairs.
    std::vector<uint16_t> large(642*480);
    for (int pass=0; pass<24; ++pass) {
        for (int i=0;i<642*480;++i) large[i]=uint16_t(i+pass);
        large[1]=0;
        assert(ra2_detail_begin(wide,0,33,1,1,0,1,0,34,1));
        ra2_detail_before(large.data(),1284,0,0);
        large[1]=0x4208;
        ra2_detail_after(large.data(),1284,0,0);
        pitch=1284;
        int half=pass%2;
        MapView crop{{0,0,640,480},{half*.5f,half*.5f,320,240}};
        auto output=(const uint16_t*)assets::compose(large.data(),640,480,pitch,crop);
        assert(output!=large.data() && pitch==1280);
        for (int y=0;y<480;++y) for (int x=0;x<640;++x) {
            int i=(y+half)/2*642+(x+half)/2;
            assert(output[y*640+x]==(i==1 ? 0x4209 : large[i]));
        }
    }
    // At 1.5x two game pixels cover three on the screen. Compare every phase of
    // the crop with the same picture enlarged to 2x and weighed by area.
    for (int pass=0; pass<36; ++pass) {
        int kx=pass%6+1, ky=pass/6;
        for (int i=0;i<642*480;++i) large[i]=uint16_t(i*2654435761u>>16);
        large[4*642+7]=0;
        assert(ra2_detail_begin(wide,0,33,1,7,4,0,0,642,480));
        ra2_detail_before(large.data(),1284,0,0);
        large[4*642+7]=0x4208;
        ra2_detail_after(large.data(),1284,0,0);
        pitch=1284;
        // The map ends before the frame, and its size is no multiple of three.
        MapView crop{{0,0,601,440},{}};
        crop.crop(kx*2/3.,ky*2/3.,601/1.5,440/1.5);
        assert(crop.one_and_a_half());
        auto output=(const uint16_t*)assets::compose(large.data(),640,480,pitch,crop);
        assert(output!=large.data() && pitch==1280);
        assert(crop.shown.x==0 && crop.shown.y==0 && crop.shown.w==601 && crop.shown.h==440);
        auto hd=[&](int x,int y,int shift,int mask) {
            int color=large[y/2*642+x/2];
            if (y/2==4 && x/2==7) color=0x4209; // one step of blue from the pack
            return color>>shift&mask;
        };
        const int first[3]={0,1,2}, weight[3][2]={{3,1},{2,2},{1,3}};
        bool stamped=false;
        for (int y=0;y<480;++y) for (int x=0;x<640;++x) {
            uint16_t got=output[y*640+x];
            if (x>=601 || y>=440) { assert(got==large[y*642+x]); continue; }
            int gx=x+kx, gy=y+ky, px=gx%3, py=gy%3;
            for (auto [shift,mask] : {std::pair{11,31},{5,63},{0,31}}) {
                int sum=0;
                for (int j=0;j<2;++j) for (int i=0;i<2;++i)
                    sum+=weight[px][i]*weight[py][j]*hd(gx/3*4+first[px]+i,gy/3*4+first[py]+j,shift,mask);
                assert(std::abs((got>>shift&mask)-sum/16.)<=1.5);
            }
            stamped=stamped || got==0x4209;
        }
        assert(stamped);
    }
    // A flat color keeps its value.
    std::fill(large.begin(),large.end(),0x7bcf);
    large[4*642+7]=0x4208;
    pitch=1284;
    MapView level{{0,0,600,440},{}};
    level.crop(0,0,400,440/1.5);
    auto even=(const uint16_t*)assets::compose(large.data(),640,480,pitch,level);
    assert(even!=large.data());
    for (int y=20;y<440;++y) for (int x=0;x<600;++x) assert(even[y*640+x]==0x7bcf);
    assets::close();
    std::remove(path);
    assert(!assets::open(path));
}
