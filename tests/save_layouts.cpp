// SPDX-License-Identifier: GPL-3.0-or-later
// Checks that saving finds the build's field maps, also with GCC, which once took the empty
// fallback for final: every type was written as it is, and no saved game could be loaded.
// c++ -std=c++17 -O3 -Iport/include tests/save_layouts.cpp port/src/original_save.cpp port/src/original_layouts_none.cpp -o /tmp/save-layouts && /tmp/save-layouts
#include "ra2port/original_layouts.hpp"

#include <cstdio>
#include <cstring>

// The maps of a type with a number, a pointer and a number, as tools/original_layouts.py writes them.
extern "C" const OriginalLayoutOp ra2port_original_ops[] = {
    {ORIGINAL_OP_COPY, 0, 0, 4, 0, 0, 0, 0, 0},
    {ORIGINAL_OP_WIDEN, 4, 8, 1, 0, 0, 0, 0, 0},
    {ORIGINAL_OP_COPY, 8, 16, 4, 0, 0, 0, 0, 0},
};
extern "C" const OriginalLayout ra2port_original_layouts[] = {{"Sample", 12, 24, 0, 3}};
extern "C" const unsigned ra2port_original_layout_count = 1;

namespace ra2port {
uint32_t original_address_of(const void *) { return 0; }
uint32_t original_vtable(uint32_t, uint32_t) { return 0; }
uint32_t original_vtable_named(const char *, uint32_t) { return 0; }
}

typedef int32_t (*Write)(void *, void const *, uint32_t, uint32_t *);
typedef int32_t (*Read)(void *, void *, uint32_t, uint32_t *);
extern "C" int32_t ra2port_original_write(Write, void *, void const *, uint32_t, uint32_t *, int, void const *, char const *);
extern "C" int32_t ra2port_original_read(Read, void *, void *, uint32_t, uint32_t *, int, void const *, char const *);

struct File {
    unsigned char bytes[64];
    uint32_t written, read;
};
int32_t write(void *stream, void const *data, uint32_t size, uint32_t *done)
{
    File &f = *(File *)stream;
    memcpy(f.bytes + f.written, data, size);
    f.written += size;
    if (done) *done = size;
    return 0;
}
int32_t read(void *stream, void *data, uint32_t size, uint32_t *done)
{
    File &f = *(File *)stream;
    memcpy(data, f.bytes + f.read, size);
    f.read += size;
    if (done) *done = size;
    return 0;
}

int main()
{
    struct Sample { uint32_t a; uint64_t p; uint32_t b; };
    static_assert(sizeof(Sample) == 24, "a 64-bit build");
    const Sample saved = {7, 0x10038d78, 9};
    Sample loaded = {};
    File file = {};
    const int object = 3; // a whole object, by the name of its type
    ra2port_original_write(write, &file, &saved, sizeof saved, nullptr, object, nullptr, "[T = Sample]");
    ra2port_original_read(read, &file, &loaded, sizeof loaded, nullptr, object, nullptr, "[T = Sample]");
    if (file.written != 12 || file.read != 12 || loaded.a != 7 || loaded.p != 0x10038d78 || loaded.b != 9) {
        printf("FAIL: %u bytes written and %u read, not 12\n", file.written, file.read);
        return 1;
    }
    printf("PASS\n");
}
