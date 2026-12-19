// SPDX-License-Identifier: GPL-3.0-or-later
// Nintendo Switch entry point for Red Alert 2 and Yuri's Revenge.
#include "host_switch.hpp"
#include "ra2port/win32_port.hpp"

#include <switch.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

struct HINSTANCE__;
struct ra2_original_global;
struct ra2_original_place;

extern "C" char const launch_mutex_name_007d515c[];
extern "C" char const launcher_event_007d51f0[];
extern "C" char const launcher_expected_message_007d52b8[];
extern "C" void *CreateMutexA(void *security, int owned, const char *name);
extern "C" void *CreateEventA(void *security, int manual, int initial, const char *name);
extern "C" int WinMain(HINSTANCE__ *instance, HINSTANCE__ *previous, char *command_line, int show);
extern "C" void ra2port_set_play_mode(int width, int height);
extern "C" const ra2_original_global ra2_original_globals[];
extern "C" const ra2_original_place ra2_original_storage[];
extern "C" int ra2port_initterm_last(int *units);
extern "C" void ra2port_run_to(const char *target, int seconds);
extern "C" void ra2port_set_skirmish(const char *map, int frames);

namespace ra2port {
void load_original_data(const ra2_original_global *globals, const ra2_original_place *storage);
}
void ra2_native_original_records();

namespace {

constexpr char kGameDir[] = "sdmc:/switch/redalert2";
#ifdef RA2_NATIVE_YR
constexpr char kGameName[] = "Yuri's Revenge";
constexpr char kGameFiles[] = "game.exe, ra2.mix, gamemd.exe and ra2md.mix";
#else
constexpr char kGameName[] = "Red Alert 2";
constexpr char kGameFiles[] = "game.exe and ra2.mix";
#endif

bool file_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

bool dir_has_ra2(const char *dir)
{
#ifdef RA2_NATIVE_YR
    std::string mix1 = std::string(dir) + "/ra2md.mix";
    std::string mix2 = std::string(dir) + "/RA2MD.MIX";
    std::string exe1 = std::string(dir) + "/gamemd.exe";
    std::string exe2 = std::string(dir) + "/GAMEMD.EXE";
#else
    std::string mix1 = std::string(dir) + "/ra2.mix";
    std::string mix2 = std::string(dir) + "/RA2.MIX";
    std::string exe1 = std::string(dir) + "/game.exe";
    std::string exe2 = std::string(dir) + "/GAME.EXE";
#endif
    return (file_exists(mix1.c_str()) || file_exists(mix2.c_str())) &&
           (file_exists(exe1.c_str()) || file_exists(exe2.c_str()));
}

const char *find_game_dir()
{
    static const char *const kCandidates[] = {
        kGameDir,
        "sdmc:/switch/ra2",
        "sdmc:/ra2",
        "sdmc:/games/ra2",
        "sdmc:/Games/RA2-Steam",
    };
    for (const char *c : kCandidates) {
        if (dir_has_ra2(c)) return c;
    }
    return nullptr;
}

void show_missing_files_screen()
{
    consoleInit(nullptr);
    printf("\n\n");
    printf("  %s game files not found.\n\n", kGameName);
    printf("  Copy the contents of your PC game folder to\n\n");
    printf("      %s/\n\n", kGameDir);
    printf("  Check that this folder contains %s.\n\n", kGameFiles);
    printf("  Press + (Plus) to exit.\n");
    consoleUpdate(nullptr);

    PadState pad;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);
    while (appletMainLoop()) {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_Plus) break;
        consoleUpdate(nullptr);
    }
    consoleExit(nullptr);
}

}  // namespace

// Give the main thread a generous 8 MiB stack (matching Mac/Windows/Linux builds).
extern "C" {
u32 __nx_applet_type = AppletType_Default;
size_t __nx_inner_heap_size = 0;
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    svcOutputDebugString("ra2-switch: entered main()\n", 27);

    socketInitializeDefault();
    nxlinkStdio();
    svcOutputDebugString("ra2-switch: socketInitializeDefault ok\n", 39);

    uint64_t boot_tick = armGetSystemTick();

    mkdir("sdmc:/switch", 0755);
    mkdir("sdmc:/switch/redalert2_saves", 0755);
#ifdef RA2_NATIVE_YR
    mkdir("sdmc:/switch/redalert2_saves/YR", 0755);
    const char *save_dir = "sdmc:/switch/redalert2_saves/YR";
    const char *ini_path = "sdmc:/switch/redalert2_saves/YR/RA2MD.INI";
    const char *app_banner = "yr-switch: starting Yuri's Revenge NX (deko3d)";
#else
    const char *save_dir = "sdmc:/switch/redalert2_saves";
    const char *ini_path = "sdmc:/switch/redalert2_saves/RA2.INI";
    const char *app_banner = "ra2-switch: starting Red Alert 2 NX (deko3d)";
#endif
#if defined(RA2_SWITCH_COMBAT_TEST) || defined(RA2_SWITCH_SD_LOG)
    // Diagnostic builds collect stderr on SD. Ordinary launches keep both streams on nxlink.
#ifdef RA2_NATIVE_YR
    const char *log_path = "sdmc:/switch/yr_switch.log";
#else
    const char *log_path = "sdmc:/switch/ra2_switch.log";
#endif
    FILE *logf = freopen(log_path, "w", stderr);
    if (logf) {
        // A single burst of unit creation can issue dozens of writes.
        // Keep SD transactions outside the simulation loop.
        static char diagnostic_buffer[64 * 1024];
        setvbuf(stderr, diagnostic_buffer, _IOFBF, sizeof diagnostic_buffer);
        dup2(fileno(logf), STDERR_FILENO);
    }
#endif
    setvbuf(stdout, nullptr, _IOLBF, 0);

    fprintf(stderr, "%s\n", app_banner);
    printf("%s\n", app_banner);

    const char *data_dir = find_game_dir();
    if (!data_dir) {
        fprintf(stderr, "%s game files not found. Check %s in %s/\n", kGameName, kGameFiles, kGameDir);
        constexpr char message[] = "ra2-switch: game files NOT found\n";
        svcOutputDebugString(message, sizeof(message) - 1);
        show_missing_files_screen();
        socketExit();
        return 0;
    }

    fprintf(stderr, "ra2-switch: using game data dir: %s\n", data_dir);
    svcOutputDebugString("ra2-switch: game files found\n", 29);

    // Ensure a widescreen 1280x720 INI exists in the write overlay so Switch runs native 16:9.
    if (!file_exists(ini_path)) {
        if (FILE *ini = fopen(ini_path, "w")) {
            fprintf(ini, "[Video]\nScreenWidth=1280\nScreenHeight=720\nStretchMovies=no\n");
            fclose(ini);
        }
    }

    // Enable native widescreen (1280x720 16:9) by default on Switch.
    setenv("RA2_NATIVE_WIDESCREEN", "1", 0);
    // Skip startup Bink logos/intro movies for faster boot.
    ra2port::set_skip_startup_movies(true);
    ra2port_set_play_mode(1280, 720);

    ra2port::set_data_dir(data_dir);
    ra2port::set_write_dir(save_dir);

    {
        int units = 0;
        int last = ra2port_initterm_last(&units);
        fprintf(stderr, "ra2-switch: initterm main reached (%d units, last #%d)\n", units, last);
    }

    // Load original globals from game.exe and run deferred VC6 static initializers.
    uint64_t t_data0 = armGetSystemTick();
    ra2port::load_original_data(ra2_original_globals, ra2_original_storage);
    ra2_native_original_records();
    double data_ms = (double)armTicksToNs(armGetSystemTick() - t_data0) * 1e-6;
    double boot_ms = (double)armTicksToNs(armGetSystemTick() - boot_tick) * 1e-6;
    fprintf(stderr, "perf: original_data+init=%.1f ms (boot=%.1f ms)\n", data_ms, boot_ms);
    printf("perf: original_data+init=%.1f ms (boot=%.1f ms)\n", data_ms, boot_ms);

    // Install Switch host (deko3d + audout + Joy-Con).
    ra2switch::install_switch_host();

    static char cmdline[64] = "-CD.";
    CreateMutexA(nullptr, 0, launch_mutex_name_007d515c);
    CreateEventA(nullptr, 0, 0, launcher_event_007d51f0);
    ra2port::set_launcher(launcher_event_007d51f0, launcher_expected_message_007d52b8);

    fprintf(stderr, "ra2-switch: entering WinMain...\n");
    fflush(stderr);
    int code = WinMain((HINSTANCE__ *)(uintptr_t)0x400000, nullptr, cmdline, 1);
    fprintf(stderr, "ra2-switch: WinMain returned %d\n", code);

    ra2switch::shutdown_switch_host();
    socketExit();
    return code;
}
