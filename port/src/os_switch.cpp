// SPDX-License-Identifier: GPL-3.0-or-later
// Nintendo Switch (libnx) implementations of the port's operating-system services (os.hpp).
#if defined(__SWITCH__)
#include "os.hpp"
#include <switch.h>
#include <sys/statvfs.h>
#include <string.h>

namespace ra2port {
namespace os {

uint64_t monotonic_ns()
{
    return armTicksToNs(armGetSystemTick());
}

uint64_t thread_id()
{
    return (uint64_t)pthread_self();
}

uint64_t thread_id(pthread_t thread)
{
    return (uint64_t)thread;
}

FileTimes file_times(const struct stat &st)
{
    return FileTimes{st.st_atim, st.st_mtim, st.st_ctim};
}

bool volume(const char *path, Volume *out)
{
    out->mount_point = "sdmc:/";
    out->serial = 0x5241324Eu; // "RA2N"
    out->type = "FAT32";
    out->free_bytes = 4ull * 1024ull * 1024ull * 1024ull;
    out->total_bytes = 16ull * 1024ull * 1024ull * 1024ull;

    struct statvfs st;
    if (path && statvfs(path, &st) == 0) {
        out->free_bytes = (uint64_t)st.f_bavail * (uint64_t)st.f_frsize;
        out->total_bytes = (uint64_t)st.f_blocks * (uint64_t)st.f_frsize;
    }
    return true;
}

uint64_t physical_memory()
{
    // Switch applet/title available memory (~3.2 GiB in full RAM mode).
    u64 mem_avail = 0;
    if (R_SUCCEEDED(svcGetInfo(&mem_avail, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0)) && mem_avail > 0) {
        return (uint64_t)mem_avail;
    }
    return 3ull * 1024ull * 1024ull * 1024ull;
}

bool fault_registers(void *context, uintptr_t *pc, uintptr_t *lr, uintptr_t *fp)
{
    (void)context; (void)pc; (void)lr; (void)fp;
    return false;
}

}  // namespace os
}  // namespace ra2port

// POSIX helpers not provided by newlib/libsysbase on Switch.
#include <ctype.h>
#include <fnmatch.h>
#include <sys/time.h>

extern "C" int fnmatch(const char *pattern, const char *string, int flags)
{
    const bool fold = (flags & FNM_CASEFOLD) != 0;
    auto eq = [fold](char a, char b) {
        return fold ? (tolower((unsigned char)a) == tolower((unsigned char)b)) : (a == b);
    };
    const char *p = pattern, *s = string;
    const char *star_p = nullptr, *star_s = nullptr;
    while (*s) {
        if (*p == '*') {
            star_p = p++;
            star_s = s;
        } else if (*p == '?' || eq(*p, *s)) {
            ++p;
            ++s;
        } else if (star_p) {
            p = star_p + 1;
            s = ++star_s;
        } else {
            return FNM_NOMATCH;
        }
    }
    while (*p == '*') ++p;
    return *p == '\0' ? 0 : FNM_NOMATCH;
}

extern "C" int futimes(int fd, const struct timeval tv[2])
{
    (void)fd; (void)tv;
    return 0;
}
#endif
