// SPDX-License-Identifier: GPL-3.0-or-later
/* Run on Linux from the repository root with Bash.
   c++ -std=c++17 -D__SWITCH__ -include net/if.h -Iport/include -ffunction-sections -fdata-sections \
       tests/switch_multiplayer.cpp port/src/{user32,wsock32,port_core,run_progress,original_image,native_dialogs,os_linux,bink}.cpp \
       -Wl,--gc-sections -pthread -o /tmp/switch-menus
   /tmp/switch-menus ra2 /path/to/game
   /tmp/switch-menus yr /path/to/game
*/
#include "ra2port/win32_port.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>

namespace ra2port { const void *original_resource(uintptr_t, uintptr_t, size_t *); }
extern "C" {
HWND CreateDialogIndirectParamA(HINSTANCE, const void *, HWND, DLGPROC, LPARAM);
HWND GetDlgItem(HWND, int);
LONG GetWindowLongA(HWND, int);
BOOL IsWindowEnabled(HWND);
BOOL SetDlgItemTextA(HWND, int, const char *);
BOOL DestroyWindow(HWND);
LRESULT SendMessageA(HWND, UINT, WPARAM, LPARAM);
int WSAStartup(uint16_t, void *);
unsigned ra2_socket(int, int, int);
int WSAGetLastError();
}

static bool yr;
extern "C" int ra2port_game_yr() { return yr; }
static int command;
static intptr_t dialog_proc(HWND, UINT msg, WPARAM wp, LPARAM)
{
    if (msg == 0x0111) command = wp & 0xFFFF;
    return 0;
}

static HWND menu(int id)
{
    const void *resource = ra2port::original_resource(5, id, nullptr);
    assert(resource);
    HWND window = CreateDialogIndirectParamA(nullptr, resource, nullptr, dialog_proc, 0);
    assert(window);
    return window;
}

static void check(HWND dialog, int id, bool enabled)
{
    HWND button = GetDlgItem(dialog, id);
    assert(button);
    assert(bool(IsWindowEnabled(button)) == enabled);
    assert(bool(GetWindowLongA(button, -16) & 0x08000000) == !enabled); // WS_DISABLED
    SetDlgItemTextA(dialog, id, "Localized title");
    command = 0;
    SendMessageA(button, 0x00F5, 0, 0); // BM_CLICK
    assert(command == (enabled ? id : 0));
    command = 0;
    SendMessageA(dialog, 0x0111, 0x10000 | id, 0); // WM_COMMAND, accelerator
    assert(command == (enabled ? id : 0));
}

int main(int argc, char **argv)
{
    if (argc != 3 || (strcmp(argv[1], "ra2") && strcmp(argv[1], "yr"))) return 2;
    yr = !strcmp(argv[1], "yr");
    ra2port::set_data_dir(argv[2]);
    assert(WSAStartup(0x101, nullptr) == 10091);
    assert(ra2_socket(6, 2, 1000) == ~0u && WSAGetLastError() == 10093); // IPX
    assert(ra2_socket(2, 2, 0) == ~0u && WSAGetLastError() == 10093);    // UDP
    HWND front = menu(0xE2);
    check(front, 0x578, false);  // Network
    check(front, 0x684, false);  // Internet
    check(front, 0x683, true);   // Single Player
    check(front, 0x55C, true);   // Options
    DestroyWindow(front);
    HWND options = menu(0xD5);
    check(options, 0x5CD, false);  // Network
    check(options, 0x5CE, true);   // Keyboard
    check(options, 0x7F80, true);  // Enhancements
    DestroyWindow(options);
    HWND single = menu(0x100);
    check(single, 1672, true);  // New Campaign
    check(single, 1673, true);  // Load Game
    check(single, 1401, true);  // Skirmish
    DestroyWindow(single);
    HWND skirmish = menu(0x102);
    check(skirmish, 1559, true);  // Start Game
    DestroyWindow(skirmish);
    printf("PASS %s Switch single-player menus and game sockets\n", argv[1]);
}
