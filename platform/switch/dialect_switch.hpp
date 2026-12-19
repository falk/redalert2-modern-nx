// SPDX-License-Identifier: GPL-3.0-or-later
// Nintendo Switch (aarch64-none-elf / libnx / newlib) forced include for VC6-dialect units.
// Plays the same role as platform/linux/dialect_linux.hpp for the Switch build.
#ifndef RA2_DIALECT_SWITCH_HPP
#define RA2_DIALECT_SWITCH_HPP
#if !defined(__SWITCH__)
#error "platform/switch/dialect_switch.hpp is for the Nintendo Switch build"
#endif

// Match LP64 GNU inline expectations if newlib headers check it under clang MS mode.
#ifndef __GNUC_GNU_INLINE__
#define __GNUC_GNU_INLINE__ 1
#endif

// Prevent mingw's direct.h / io.h from declaring 1-arg mkdir() that clashes with newlib's <sys/stat.h>.
#ifndef NO_OLDNAMES
#define NO_OLDNAMES 1
#endif

// Some VC6 units call abs(int) after including only <math.h>, or oldnames conio functions (cprintf/getch).
#ifdef __cplusplus
extern "C" {
int abs(int);
int cprintf(const char *, ...);
int getch(void);
}
#endif

// Ensure mingw winsock.h's rewritten INADDR_ANY cast (ra2ws_u_long) resolves cleanly.
typedef unsigned int ra2ws_u_long;

// LP64 aarch64-none-elf: clang's MS 64-bit builtins take long*, while mingw's intrin-impl.h
// declares them with __int64* (long long*). Mark them defined so clang's builtins win.
#define __INTRINSIC_DEFINED__interlockedbittestandset64
#define __INTRINSIC_DEFINED__interlockedbittestandreset64
#define __INTRINSIC_DEFINED__InterlockedAnd64
#define __INTRINSIC_DEFINED__InterlockedOr64
#define __INTRINSIC_DEFINED__InterlockedXor64
#define __INTRINSIC_DEFINED__InterlockedIncrement64
#define __INTRINSIC_DEFINED__InterlockedDecrement64
#define __INTRINSIC_DEFINED__InterlockedExchange64
#define __INTRINSIC_DEFINED__InterlockedExchangeAdd64
#define __INTRINSIC_DEFINED__bittest64
#define __INTRINSIC_DEFINED__bittestandcomplement64
#define __INTRINSIC_DEFINED__bittestandreset64
#define __INTRINSIC_DEFINED__bittestandset64

#endif
