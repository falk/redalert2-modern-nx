// SPDX-License-Identifier: GPL-3.0-or-later
#include "asset_pack.hpp"
#include "expand_row.hpp"
#if defined(__SWITCH__) || defined(RA2_TEST_WORKERS)
#include "workers.hpp"
#endif
#include <algorithm>
#include <list>
#include <memory>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <tuple>
#include <type_traits>
#include <vector>
#include <zlib.h>
#ifdef __ARM_FEATURE_CRC32
#include <arm_acle.h>
#endif
#ifdef __SWITCH__
#include <switch.h>
#include <atomic>
#include <cstdlib>
#endif
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

namespace {
constexpr int W = 1280, H = 720;
// The Switch target enables the A57 CRC extension. Match zlib's IEEE CRC
// (including its initial and final complements) for unaligned SHP streams.
uint32_t checksum(const unsigned char *p, size_t n)
{
#if defined(__ARM_FEATURE_CRC32) && defined(__AARCH64EL__)
    uint32_t crc=~0u;
    while (n>=8) {
        uint64_t word;
        std::memcpy(&word,p,sizeof word);
        crc=__crc32d(crc,word);
        p+=8;
        n-=8;
    }
    while (n--) crc=__crc32b(crc,*p++);
    return ~crc;
#else
    return crc32(0,p,n);
#endif
}

struct Entry {
    uint32_t crc;
    uint16_t w, h;
    uint32_t kind, offset, length, checksum;
    auto key() const { return std::tie(crc, w, h, kind); }
};
struct Header { char magic[8]; uint32_t count, bytes, checksum; };
static_assert(sizeof(Entry)==24 && sizeof(Header)==20);
struct Quad { uint16_t value[4]; };
// Bake the four lit output colors once per blit. A stationary terrain
// pixel can survive thousands of presents without another palette change.
struct Layer {
    std::vector<uint16_t> colors, pixels;
    void reset() {
        colors.assign(W*H,0);
        pixels.assign(W*H*4,0);
    }
    void move(int dst,int src,int count) {
        std::memmove(colors.data()+dst,colors.data()+src,count*2);
        std::memmove(pixels.data()+4*dst,pixels.data()+4*src,count*8);
    }
};

struct Cached {
    std::vector<Quad> pixels;
    std::list<Cached*>::iterator position;
    bool bad = false;
};
#ifdef __SWITCH__
// Stream compressed blocks on a separate core during startup. The foreground
// reader retains its own file position and can use any fully published block.
struct ReadAhead {
    Thread worker{};
    std::unique_ptr<FILE, int (*)(FILE*)> stream{nullptr,std::fclose};
    std::unique_ptr<unsigned char, void (*)(void*)> bytes{nullptr,std::free};
    std::atomic<size_t> ready{0};
    std::atomic<bool> stop{false};
    size_t size=0;
    bool started=false;
    static void run(void *arg)
    {
        auto &self=*static_cast<ReadAhead*>(arg);
        size_t pos=0;
        while (pos<self.size && !self.stop.load(std::memory_order_relaxed)) {
            size_t n=std::min<size_t>(1024*1024,self.size-pos);
            if (std::fread(self.bytes.get()+pos,1,n,self.stream.get())!=n) break;
            pos+=n;
            self.ready.store(pos,std::memory_order_release);
        }
    }
    void start(const char *path, long offset, size_t count)
    {
        if (count>448*1024*1024 || appletGetAppletType()!=AppletType_Application) return;
        stream.reset(std::fopen(path,"rb"));
        if (!stream || std::fseek(stream.get(),offset,SEEK_SET)) return;
        bytes.reset(static_cast<unsigned char*>(std::malloc(count)));
        if (!bytes) return;
        size=count;
        if (R_FAILED(threadCreate(&worker,run,this,nullptr,64*1024,0x32,2))) return;
        started=R_SUCCEEDED(threadStart(&worker));
        if (!started) threadClose(&worker);
    }
    ~ReadAhead()
    {
        if (started) {
            stop.store(true,std::memory_order_relaxed);
            threadWaitForExit(&worker);
            threadClose(&worker);
        }
    }
};
#endif
struct Pack {
#ifdef __SWITCH__
    std::unique_ptr<ReadAhead> ahead;
#endif
    std::unique_ptr<FILE, int (*)(FILE*)> file{nullptr, std::fclose};
    long start = 0;
    std::vector<Entry> table;
    std::vector<Cached> cache;
    size_t resident = 0;
    std::list<Cached*> lru;
    std::vector<unsigned char> packed;
    Layer detail, terrain;
    bool tile = false;
    std::vector<uint16_t> output, before;
    bool active = false;
    bool logged = false;
    int x0, y0, x1, y1, x, y, w;
    const Quad *frame = nullptr;
    const Quad *load(const Entry &e)
    {
        auto &slot = cache[&e-table.data()];
        if (slot.bad) return nullptr;
        if (!slot.pixels.empty()) {
            lru.splice(lru.begin(), lru, slot.position);
            return slot.pixels.data();
        }
        const size_t bytes = size_t(e.w)*e.h*sizeof(Quad);
        constexpr size_t budget = 32*1024*1024;
        while (!lru.empty() && resident + bytes > budget) {
            Cached *oldest = lru.back();
            lru.pop_back();
            resident -= oldest->pixels.size()*sizeof(Quad);
            std::vector<Quad>().swap(oldest->pixels);
        }
        const unsigned char *block=nullptr;
#ifdef __SWITCH__
        if (ahead && e.offset+e.length<=ahead->ready.load(std::memory_order_acquire))
            block=ahead->bytes.get()+e.offset;
#endif
        if (!block) {
            packed.resize(e.length);
            if (std::fseek(file.get(),start+e.offset,SEEK_SET) ||
                std::fread(packed.data(),1,e.length,file.get())!=e.length) return nullptr;
            block=packed.data();
        }
        std::vector<Quad> data(size_t(e.w)*e.h);
        uLongf n=bytes;
        if (checksum(block,e.length)!=e.checksum ||
            uncompress(reinterpret_cast<Bytef*>(data.data()),&n,block,e.length)!=Z_OK ||
            n != bytes) {
            slot.bad = true;
            return nullptr;
        }
        lru.push_front(&slot);
        slot.position = lru.begin();
        resident += bytes;
        slot.pixels.swap(data);
        return slot.pixels.data();
    }
};
Pack pack;

[[maybe_unused]] inline uint16_t apply(int color, int d)
{
    if (!d) return color;
    int r = (color>>11) + ((d>>11)^16) - 16;
    int g = ((color>>5)&63) + (((d>>5)&63)^32) - 32;
    int b = (color&31) + ((d&31)^16) - 16;
    return (std::clamp(r,0,31)<<11) | (std::clamp(g,0,63)<<5) | std::clamp(b,0,31);
}
}

namespace ra2switch::assets {
void close()
{
    pack = Pack{};
}

bool open(const char *path)
{
    close();
    FILE *f = std::fopen(path, "rb");
    if (!f) return false;
    Header h{};
    auto invalid = [&]() { std::fclose(f); pack.table.clear(); return false; };
    if (std::fread(&h, sizeof h, 1, f)!=1 || std::memcmp(h.magic,"RA2HD2X",8) ||
        !h.count || h.count > 120000 || h.bytes > 1500000000) return invalid();
    pack.start = sizeof h + h.count*sizeof(Entry);
    if (std::fseek(f,0,SEEK_END) || std::ftell(f)!=pack.start+h.bytes ||
        std::fseek(f,sizeof h,SEEK_SET)) return invalid();
    pack.table.resize(h.count);
    if (std::fread(pack.table.data(),sizeof(Entry),h.count,f)!=h.count ||
        checksum(reinterpret_cast<Bytef*>(pack.table.data()),h.count*sizeof(Entry))!=h.checksum)
        return invalid();
    for (size_t i=0; i<h.count; ++i) {
        const auto &e=pack.table[i];
        if (!e.w || !e.h || e.w>W || e.h>H || e.kind>3 || !e.length ||
            e.length>8*1024*1024 || e.offset>h.bytes || e.length>h.bytes-e.offset ||
            (i && pack.table[i-1].key()>=e.key())) return invalid();
    }
    pack.cache.resize(h.count);
    pack.file.reset(f);
#ifdef __SWITCH__
    pack.ahead=std::make_unique<ReadAhead>();
    pack.ahead->start(path,pack.start,h.bytes);
    if (!pack.ahead->started) pack.ahead.reset();
#endif
    std::fprintf(stderr,"Enhanced 2x: loaded %u entries\n",h.count);
    return true;
}

bool enable(bool enabled)
{
    enabled = enabled && pack.file;
    if (enabled == pack.active) return false;
    pack.active = enabled;
    pack.frame = nullptr;
    if (enabled) {
        pack.detail.reset();
        pack.terrain.reset();
    }
    return enabled;
}

// Expand only the visible tactical crop into the existing map rectangle.
// Keep the original DirectDraw pixels, cursor transform and HUD untouched.
const void *compose(const void *src, int width, int height, int &pitch, MapView &map)
{
    if (!pack.active || !src || width<=0 || height<=0 || width>W || height>H ||
        pitch<width*2 || pitch%2 || !map.valid(width,height) || !map.shows_artwork()) return src;
    const auto &f=map.full;
    auto &v=map.shown;
    int dx=int(f.x), dy=int(f.y), sx=int(std::floor(v.x)), sy=int(std::floor(v.y));
    int cols=int(std::ceil(v.x+v.w))-sx, rows=int(std::ceil(v.y+v.h))-sy;
    // A zoom anchored at the cursor can start on the second half of a
    // texel. Drop that first subpixel without ever writing into the HUD.
    int left = int(2*(v.x-sx)), top = int(2*(v.y-sy));
    const bool half_step=map.one_and_a_half();
    if (half_step) {
        // Work in pairs of game pixels, each three pixels on the screen. The
        // crop starts on a screen pixel, so it may begin inside a pair.
        int x=int(std::lround(v.x*1.5f)), y=int(std::lround(v.y*1.5f));
        if (x<0 || y<0) return src;
        left=x%3; top=y%3;
        sx=x/3*2; sy=y/3*2;
        cols=(left+int(f.w)+2)/3*2; rows=(top+int(f.h)+2)/3*2;
    }
    if (sx<0 || sy<0 || sx+cols>width || sy+rows>height ||
        (!half_step && (cols*2-left>int(f.w)+1 || rows*2-top>int(f.h)+1))) return src;
    auto *pixels=static_cast<const uint16_t*>(src);
    int stride=pitch/2;
    pack.output.resize(width*height);
    const int outW=half_step ? int(f.w) : std::min(int(f.w),2*cols-left);
    const int outH=half_step ? int(f.h) : std::min(int(f.h),2*rows-top);
    if (outW<=0 || outH<=0) return src;
    // The map is fully overwritten below. Copy only the surrounding UI.
    for (int j=0; j<height; ++j) {
        auto *dst=pack.output.data()+j*width;
        const auto *row=pixels+j*stride;
        if (j<dy || j>=dy+outH) {
            std::memcpy(dst,row,width*2);
        } else {
            if (dx) std::memcpy(dst,row,dx*2);
            int end=dx+outW;
            if (end<width) std::memcpy(dst+end,row+end,(width-end)*2);
        }
    }
    auto band=[=](int first,int end) {
        int matches=0;
        alignas(16) uint16_t expanded[W*2*2];
        for (int j=first; j<end; ++j) {
            int y=2*j-top;
            // A fractional crop may clip the first or last pair.
            bool direct=!left && y>=0 && y+1<outH && outW==2*cols;
            auto *upper=direct ? pack.output.data()+(dy+y)*width+dx : expanded;
            auto *lower=upper+(direct ? width : W*2);
            const auto *row=pixels+(sy+j)*stride+sx;
            int offset=(sy+j)*W+sx;
            matches+=expand_row<true>(row,cols,pack.detail.colors.data()+offset,
                pack.detail.pixels.data()+4*offset,pack.terrain.colors.data()+offset,
                pack.terrain.pixels.data()+4*offset,upper,lower);
            if (!direct) {
                if (y>=0 && y<outH)
                    std::memcpy(pack.output.data()+(dy+y)*width+dx, upper+left, outW*2);
                if (y+1<outH)
                    std::memcpy(pack.output.data()+(dy+y+1)*width+dx, lower+left, outW*2);
            }
        }
        return matches;
    };
    auto half_band=[=](int first,int end) {
        int matches=0;
        alignas(16) uint16_t expanded[4][W*4/3+8];
        const uint16_t *const lines[4]={expanded[0]+left,expanded[1]+left,expanded[2]+left,expanded[3]+left};
        for (int j=first; j<end; ++j) {
            for (int k=0; k<2; ++k) {
                int offset=(sy+2*j+k)*W+sx;
                matches+=expand_row<true>(pixels+(sy+2*j+k)*stride+sx,cols,pack.detail.colors.data()+offset,
                    pack.detail.pixels.data()+4*offset,pack.terrain.colors.data()+offset,
                    pack.terrain.pixels.data()+4*offset,expanded[2*k],expanded[2*k+1]);
            }
            for (auto &line : expanded) shrink_row<true>(line,cols/2);
            for (int part=0; part<3; ++part) {
                int y=3*j+part-top;
                if (y>=0 && y<outH) shrink_column(lines,part,outW,pack.output.data()+(dy+y)*width+dx);
            }
        }
        return matches;
    };
    auto run_bands=[&](auto &band, int rows) {
    int matches=0;
#if defined(__SWITCH__) || defined(RA2_TEST_WORKERS)
    // Each job owns both output rows and the matching detail stamps.
    // Join before changing the view or letting the game draw again.
    if (outW*outH>=131072) {
        struct Job { std::remove_reference_t<decltype(band)> *fn; int first,end,result; };
        Job jobs[]={{&band,0,rows/3,0},{&band,rows/3,2*rows/3,0}};
        auto run=[](void *ctx) {
            auto &j=*static_cast<Job *>(ctx);
            j.result=(*j.fn)(j.first,j.end);
        };
        bool started[2];
        for (unsigned i=0;i<2;++i) started[i]=ra2_worker_start(i,run,&jobs[i]);
        matches=band(2*rows/3,rows);
        for (unsigned i=0;i<2;++i) {
            if (started[i]) ra2_worker_wait(i);
            else run(&jobs[i]);
            matches+=jobs[i].result;
        }
    } else
#endif
    {
        matches=band(0,rows);
    }
    return matches;
    };
    // The wider view needs more of the stamps, but no larger picture.
    int matches=half_step ? run_bands(half_band,rows/2) : run_bands(band,rows);
    if (!matches) return src;
    if (!pack.logged) {
#ifdef __SWITCH__
        if (pack.ahead) std::fprintf(stderr,"Enhanced 2x: %zu / %zu bytes prefetched\n",
                                    pack.ahead->ready.load(),pack.ahead->size);
#endif
        std::fprintf(stderr,"Enhanced 2x: %d map pixels matched\n",matches);
        pack.logged=true;
    }
    if (half_step) v={float(dx),float(dy),f.w,f.h};
    else v={dx+2*(v.x-sx)-left,dy+2*(v.y-sy)-top,2*v.w,2*v.h};
    pitch=width*2;
    return pack.output.data();
}
}

// Hooks run on the game thread. Snapshot only the intersection of the native
// blit with its surface. Z-rejected pixels never acquire the incoming detail.
extern "C" bool ra2_detail_begin(const void *source, int kind, int w, int h,
                                 int x, int y, int left, int top, int right, int bottom)
{
    if (!pack.active || !source || w<1 || h<1 || w>W || h>H ||
        x<=-w || y<=-h || x>=W || y>=H) return false;
    pack.x0=std::max({left,x,0}); pack.y0=std::max({top,y,0});
    pack.x1=std::min({right,x+w,W}); pack.y1=std::min({bottom,y+h,H});
    if (pack.x0>=pack.x1 || pack.y0>=pack.y1) return false;
    auto *p=static_cast<const unsigned char*>(source);
    unsigned bytes=kind==2 ? 900 : w*h;
    if (kind==1) {
        bytes=0;
        for (int i=0;i<h;++i) {
            unsigned n=p[bytes]+256u*p[bytes+1];
            if (n<2 || n>unsigned(2*w+8)) return false;
            bytes+=n;
        }
    }
    auto key=std::make_tuple(checksum(p,bytes),w,h,kind);
    auto it=std::lower_bound(pack.table.begin(),pack.table.end(),key,
        [](const Entry &a,const auto &b){return a.key()<b;});
    if (it==pack.table.end() || it->key()!=key) return false;
    pack.tile=kind>=2;
    pack.frame=pack.load(*it);
    if (!pack.frame) return false;
    pack.x=x; pack.y=y; pack.w=w;
    // Every sampled pixel is overwritten below. Keep the high-water size
    // so alternating small and large blits don't repeatedly zero the tail.
    size_t area = (pack.x1-pack.x0)*(pack.y1-pack.y0);
    if (pack.before.size() < area) pack.before.resize(area);
    return true;
}

extern "C" void ra2_detail_before(const void *pixels, int pitch, int x, int y)
{
    auto *base=static_cast<const unsigned char*>(pixels);
    int width=pack.x1-pack.x0;
    for (int j=pack.y0; j<pack.y1; ++j)
        std::memcpy(&pack.before[(j-pack.y0)*width],base+(j-y)*pitch+2*(pack.x0-x),width*2);
}

extern "C" void ra2_detail_after(const void *pixels, int pitch, int x, int y)
{
    if (!pack.frame) return;
    auto &layer=pack.tile ? pack.terrain : pack.detail;
    auto *base=static_cast<const unsigned char*>(pixels);
    for (int j=pack.y0; j<pack.y1; ++j) {
        auto *row=reinterpret_cast<const uint16_t*>(base+(j-y)*pitch);
        auto *old=&pack.before[(j-pack.y0)*(pack.x1-pack.x0)];
        // The corners of an isometric tile and transparent sprite margins
        // are usually untouched. Skip equal runs without assuming a shape.
        int first = pack.x0, last = pack.x1;
        auto unchanged = [&](int i) {
            return std::memcmp(row + (i-x), old + (i-pack.x0), 8*sizeof(uint16_t)) == 0;
        };
        while (last-first >= 8 && unchanged(first)) first += 8;
        while (last-first >= 8 && unchanged(last-8)) last -= 8;
        for (int i=first; i<last; ++i) {
            uint16_t color=row[i-x];
            if (old[i-pack.x0]==color) continue;
            const auto &d=pack.frame[(j-pack.y)*pack.w+i-pack.x].value;
            auto *out=layer.pixels.data()+4*(j*W+i);
            layer.colors[j*W+i]=color;
#ifdef __ARM_NEON
            // Four signed RGB565 deltas applied to one lit pixel. Shift
            // each channel sign bit to bit 15 before arithmetic extension.
            int16x4_t v=vreinterpret_s16_u16(vld1_u16(d));
            auto channel=[](int c, int16x4_t delta, int limit) {
                auto sum=vadd_s16(vdup_n_s16(c),delta);
                return vreinterpret_u16_s16(vmin_s16(vmax_s16(sum,vdup_n_s16(0)),vdup_n_s16(limit)));
            };
            auto r=channel(color>>11,vshr_n_s16(v,11),31);
            auto g=channel((color>>5)&63,vshr_n_s16(vshl_n_s16(v,5),10),63);
            auto b=channel(color&31,vshr_n_s16(vshl_n_s16(v,11),11),31);
            vst1_u16(out,vorr_u16(vshl_n_u16(r,11),vorr_u16(vshl_n_u16(g,5),b)));
#else
            for (int k=0;k<4;++k) out[k]=apply(color,d[k]);
#endif
        }
    }
    pack.frame=nullptr;
}

// Terrain is cached separately by the game and only newly exposed strips are
// redrawn. Copy in the correct direction for overlapping scroll rectangles.
extern "C" void ra2_detail_pan(int sx, int sy, int dx, int dy, int width, int height)
{
    if (!pack.active || (sx==dx && sy==dy) || width<=0 || height<=0 || width>W || height>H ||
        sx<0 || sy<0 || dx<0 || dy<0 || sx>W-width || dx>W-width ||
        sy>H-height || dy>H-height) return;
    for (int i=0; i<height; ++i) {
        int row=dy>sy ? height-1-i : i;
        for (auto *layer : {&pack.terrain, &pack.detail})
            layer->move((dy+row)*W+dx,(sy+row)*W+sx,width);
    }
}
