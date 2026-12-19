// SPDX-License-Identifier: GPL-3.0-or-later
// Linux: c++ -std=c++17 -D__SWITCH__ -Iport/include -ffunction-sections -fdata-sections
// tests/switch_mix.cpp port/src/kernel32.cpp -Wl,--gc-sections
#include "ra2port/win32_port.hpp"
#include <cassert>
#include <initializer_list>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

namespace ra2port {
static char root[]="/tmp/switch-mix-XXXXXX";
const char *data_dir() { return root; }
char *host_path(const char *name,char *out,size_t n) {
    std::snprintf(out,n,"%s/%s",root,name);
    return out;
}
char *host_path_write(const char *name,char *out,size_t n) { return host_path(name,out,n); }
int host_path_missing() { return 0; }
void trace(const char *,...) {}
void progress_count(const char *,const char *) {}
void fs_op(FsOp) {}
void set_last_error(DWORD) {}
HANDLE handle_new(HandleObject *o) { return o; }
HandleObject *handle_get(HANDLE h,int kind) {
    auto *o=static_cast<HandleObject*>(h);
    return o && (!kind || o->kind==kind) ? o : nullptr;
}
bool handle_close(HANDLE h) { delete static_cast<HandleObject*>(h); return true; }
}
extern "C" {
HANDLE CreateFileA(const char *,DWORD,DWORD,void *,DWORD,DWORD,HANDLE);
DWORD SetFilePointer(HANDLE,LONG,LONG *,DWORD);
DWORD GetFileSize(HANDLE,DWORD *);
BOOL ReadFile(HANDLE,void *,DWORD,DWORD *,void *);
BOOL CloseHandle(HANDLE);
}
int main() {
    using namespace ra2port;
    if (!mkdtemp(root)) return 1;
    setenv("RA2_SWITCH_RESIDENT_MIX","1",1);
    for (auto name : {"RA2.MIX","language.mix","THEME.MIX"}) {
        char path[128];
        host_path(name,path,sizeof path);
        FILE *f=std::fopen(path,"wb");
        assert(f);
        std::fputs("abcdefgh",f);
        std::fclose(f);
        auto open_file=[&]() {return CreateFileA(name,0x80000000u,0,nullptr,3,0,nullptr);};
        HANDLE a=open_file(),b=open_file();
        assert(a!=RA2_INVALID_HANDLE && b!=RA2_INVALID_HANDLE);
        DWORD n=99;
        assert(GetFileSize(a,&n)==8 && n==0);
        char out[10]{};
        assert(SetFilePointer(a,-2,nullptr,2)==6);
        assert(ReadFile(a,out,8,&n,nullptr) && n==2 && !strcmp(out,"gh"));
        assert(ReadFile(a,out,2,&n,nullptr) && !n);
        assert(CloseHandle(a));
        assert(ReadFile(b,out,3,&n,nullptr) && n==3 && !strcmp(out,"abc"));
        assert(SetFilePointer(b,-2,nullptr,1)==1);
        assert(ReadFile(b,out,3,&n,nullptr) && n==3 && !strcmp(out,"bcd"));
        assert(SetFilePointer(b,-1,nullptr,0)==0xffffffffu);
        assert(SetFilePointer(b,4096,nullptr,0)==4096);
        assert(ReadFile(b,out,3,&n,nullptr) && !n);
        assert(CloseHandle(b));
        unlink(path);
    }
    rmdir(root);
}
