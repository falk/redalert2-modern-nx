# Development guide

[Switch quick start](../README.md) · [Local Switch build](#switch-with-a-local-toolchain) · [All platforms](#building) · [Checks](#checks) · [History](#history)

Run all commands from the repository root. See [Playing RA2](PLAYING.md) for the desktop and mobile
apps or [Installing on iOS](INSTALL-iOS.md) for device setup.

## Switch builds

The [Docker build](../README.md#build-with-docker) packages both games in Release mode.
`./build.sh switch` exports the NROs to `build/switch-docker/`. Set `RA2_BUILD_DIR` to choose another
output folder. The script passes extra arguments to Docker. For example, run
`./build.sh switch --build-arg JOBS=4` to use four compiler jobs instead of eight.

### Switch with a local toolchain

On Linux, install CMake 3.24+, Ninja, Python 3, Clang with AArch64 and x86 targets, and devkitPro's Switch tools
(devkitA64, libnx, deko3d, uam, switch-tools and switch-zlib). Set `DEVKITPRO` if installed outside
`/opt/devkitpro`. Make sure `clang++`, `llvm-nm` and `llvm-cxxfilt` are on `PATH`.
Set `RA2_LLVM_MINGW` to the extracted llvm-mingw 20261020 release containing
`generic-w64-mingw32/include`, or extract it under `toolchains/`.

```sh
cmake -S . -B build/switch -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/switch-toolchain.cmake \
  -DCMAKE_BUILD_TYPE=Release -DRA2_NATIVE_YR=ON
cmake --build build/switch --target ra2-native-nro yr-native-nro
```

The local build writes `ra2-native.nro` and `yr-native.nro` to `build/switch/`.
Use that directory in place of `build/switch-docker/` in the
[installation steps](../README.md#install-on-switch).

Default builds and Release packages keep diagnostics on nxlink. To enable SD logging, configure a
local build with `-DCMAKE_BUILD_TYPE=Debug` or `-DCMAKE_BUILD_TYPE=Profile`.
See the [Switch guide](switch-controls.md) for [controller tests](switch-controls.md#replaying-the-controls-locally)
and [performance diagnostics](switch-controls.md#ra2-combat-performance-test).

## What is here

| Path | What |
| --- | --- |
| `vendor/ra2-rebuild/` | the rebuild's `src/` and `include/` at a pinned commit of redalert2-decomp, unchanged, with its `LICENSE.md`, `adopted.csv` (per-file origin), `symbols.tsv` (names and addresses) and `PIN` (commit and SHA-256 of every file) |
| `ra2/` | the Red Alert 2 build on that tree: the generator (`tools/ra2_units.py`), the clang fixups (`fixups.json`, each with its VC6 meaning), native glue for what the rebuild carries neither exact nor as a draft (`glue/`), data binding, the checks (`tests/`) and `ra2.cmake` |
| `port/` | the platform seams: Win32, DirectDraw, DirectSound, Winsock, OLE and the VC6 C runtime the game imports, on POSIX and SDL3 |
| `platform/switch/` | Native Switch host, libnx controller input and audio, deko3d renderer and HD artwork loader |
| `platform/` | the SDL host (window, input, touch, the first-run setup, the combined app's launcher `platform/sdl/launcher.cpp`, the Enhancements page); `platform/win` is the Windows host (built by `./build.sh windows`, `yr-windows` and `windows-one`; played on Windows 10/11) |
| `vendor/launcher-assets/` | the combined app's launcher fonts (Oxanium, IBM Plex; SIL OFL 1.1, their licences beside them) and `stb_truetype.h`, unchanged, with a `PIN` (upstream URLs at pinned commits, the SHA-256 of every file; `tools/fetch_launcher_assets.sh`) |
| `vendor/ra2-decomp/`, `vendor/tibsun/` | the Yuri's Revenge tree (gibbo101/ra2-decomp) and the TibSun headers it falls back on, at pinned commits, unchanged, each with its `PIN` (`tools/update_yr_vendor.sh`) |
| `yr/` | the Yuri's Revenge port on that tree (`yr.cmake`: generated units, `fixups.json`, `glue/`, data binding, `tests/`), which uses none of Red Alert 2's game code, and the combined app (`combined.cmake`, `combined/`: both games behind one thin host, a toggle in each main menu); also the SDK headers and tools the Red Alert 2 build shares. Notes: `docs/yr-port-notes.md` |
| `cmake/` | Toolchains and build rules for Switch, Linux and Windows |
| `tools/` | link closure, data binding and layout tools, `update_rebuild.sh` (re-vendor), `check_tree.py` (hygiene) |
| `tests/` | the feature tests the played checks run (scripted input through the real menus) |
| `packaging/` | the Mac app bundle, the iOS bundle audit and device signing, the placeholder icon |
| `docs/ra2-port-notes.md` | the lane-by-lane record of the move onto the rebuild (from the decompilation repository; its paths name that layout; see History) |

See [Third-party notices](../THIRD_PARTY.md) for sources and licences.

Internal names in the Red Alert 2 build keep an `rb`/`RB_` prefix (CMake variables and options such as `RB_DATA_DIR`
and `RB_IDENTITY_SRC`, environment variables such as `RB_IOS_UDID`, the glue files `ra2/glue/rb_*.cpp`, generated
files and the `__rb_init_func` section): it means "built from the rebuild tree". Targets, test names and labels use
`ra2-` (`ra2-native`, `ra2-quick`), as Yuri's Revenge uses `yr-`.

## Building

Run `./build.sh --help` for the target list. Switch uses Docker. For Apple platforms and Windows cross-builds, use a Mac with Apple silicon. For Linux, see the [Linux port notes](linux-port-notes.md).

| Command | Result |
| --- | --- |
| `./build.sh switch` | Docker builds `ra2-native.nro` and `yr-native.nro` in `build/switch-docker/` |
| `./build.sh mac` | `build/mac/RA2.app`: Red Alert 2 for the Mac |
| `./build.sh ios simulator` | `build/ios-simulator/RA2YR.app`: the iPhone/iPad app, both games in one executable, for the Simulator (home-screen name "RA2"; bundle id `io.github.ra2native.RA2`, the old app's, so its saves, settings and imported files carry over; `-DRA2_ONE_BUNDLE_ID=` names another). `./build.sh ios simulator --ra2`: Red Alert 2 alone, `RA2.app` (bundle id `io.github.ra2native.RA2Single`) |
| `RA2_IOS_TEAM=<team id> ./build.sh ios device` | `build/ios-device/RA2YR.app`, signed for your devices |
| `./build.sh mac-one` | `build/mac/RA2YR.app`: Red Alert 2 and Yuri's Revenge in one Mac app |
| `./build.sh windows` / `yr-windows` | `build/windows/RA2Native.exe` / `YRNative.exe` (each self-contained) |
| `./build.sh windows-one` | `build/windows-one/RA2/`: both games for Windows, `RA2.exe` (the folder is the app) |
| `./build.sh linux` / `linux-one` | on an x86_64 Linux host: `build/linux/ra2-native` / `build/linux-one/ra2yr-native` with `ra2-engine.so` and `yr-engine.so` (needs libc++ and lld; packages and notes: `docs/linux-port-notes.md`; playing: `docs/PLAYING.md` section 7) |
| `./build.sh all` | mac, mac-one, ios simulator, windows, yr-windows and windows-one in turn |
| `packaging/make_release.sh` | `dist/`: the binary release (Mac zip, Windows zip, unsigned iOS .ipa, notes, SHA-256 sums; players: `docs/PLAYING.md`) |
| `packaging/make_release_linux.sh` | `dist/RA2-linux-x64.tar.gz` and its sums: `ra2yr-native` with both engine shared objects, the desktop installer and icon, README and the notices. Runs on Linux, and only packages what it built there (GLIBC floor asserted) |

**Linux (x86_64) is built and tested by contributors. The maintainer has not tested it.** It is built with clang,
libc++ and lld, and `packaging/make_release_linux.sh` makes its release tarball (`dist/RA2-linux-x64.tar.gz`, which
needs glibc 2.35 or later and carries its own SDL3, so no packages are needed; `ra2yr-native --launcher` shows the
launcher, the game picker, first). Its
automated checks reach the menus, play skirmishes and a two-player LAN game, and save and load games. Red Alert 2
saves have gone both ways between Linux and the Mac and Windows builds, and Yuri's Revenge saves between Linux and
the Mac. Some Yuri's Revenge checks still fail on Linux; `docs/linux-port-notes.md` lists them.

### Desktop and mobile prerequisites

These targets use locally installed tools.

- Xcode (for iOS; the command line tools are enough for the Mac), CMake 3.24 or later, Ninja and Python 3
  (`brew install cmake ninja`).
- Builds on a Mac use the llvm-mingw 20261020 macOS release (`llvm-mingw-20261020-ucrt-macos-universal`,
  github.com/mstorsjo/llvm-mingw) extracted, at `RA2_LLVM_MINGW` or under `toolchains/`. The game's Win32 and
  DirectX headers come from it at build time; nothing of it is copied or linked.
- The SDL builds use the SDL 3.4.2 source, `RA2_SDL_SOURCE` or `toolchains/SDL3-3.4.2.tar.gz` (SHA-256 checked). iOS builds
  it statically into the app; windows-one as the one `SDL3.dll` beside the thin host and the two engine DLLs; the Mac
  as `libSDL3.0.dylib` in the app's Frameworks, with the deployment target `RA2_MAC_MIN` (default 13.0), so the Mac
  app runs on macOS 13 and later (lane P98). `RA2_MAC_SDL=system` uses Homebrew's SDL3 instead (`brew install sdl3`;
  the app then needs the build Mac's macOS).
- Nothing to fetch for the combined apps' launcher: its fonts (Oxanium, IBM Plex Sans and Mono; SIL OFL 1.1) and
  `stb_truetype.h` are vendored in `vendor/launcher-assets` (upstreams and digests in its `PIN`;
  `tools/fetch_launcher_assets.sh` re-pins them or, with `--verify`, checks them against upstream).
- Windows: llvm-mingw (above) is also the cross compiler (`cmake/llvm-mingw-x86_64.cmake`); the executables link libc++
  statically and need only Windows 10 or later. The Windows build's checks (`ctest --test-dir build/windows`, label
  `ra2-wine`, and the YR and one-game rows) run the .exe under Wine when `RA2_NATIVE_WINE` names one, else skip.
- iOS device: your Apple team id in `RA2_IOS_TEAM` (never stored in Git) and a development profile Xcode has made
  that covers the app's bundle id (`io.github.ra2native.RA2` for the combined app,
  `io.github.ra2native.RA2Single` for `--ra2`'s RA2.app; a wildcard profile covers both);
  `packaging/ios_sign.py` signs. Install with `xcrun devicectl device install app --device <udid> build/ios-device/RA2YR.app`.

The Mac and Simulator apps are signed ad hoc; nothing is notarised or signed with a developer identity. The release
(`packaging/make_release.sh`) ships the Mac app ad-hoc signed and the iOS app unsigned, for players to sign with
their own Apple ID (`docs/PLAYING.md`).

The Linux release is its own script (`packaging/make_release_linux.sh`), because the Linux binaries have to be built
on Linux and `make_release.sh` packages from a Mac. It builds both games with `./build.sh linux-one`, links libc++ and
libc++abi into them statically (`-DRA2_LINUX_STATIC_LIBCXX=ON`), bundles `libSDL3.so.0` beside them with
`RUNPATH $ORIGIN` (built in an Ubuntu 22.04 container, glibc 2.35), writes
`dist/RA2-linux-x64.tar.gz` with the same licence and source notices, and asserts what the tarball requires: the
newest `GLIBC_` symbol any of its files or the bundled SDL asks for must be no newer than the version it records
(2.35 at present), `$ORIGIN` must be the only run path, and the release README must state the same glibc version and
name the desktop installer it carries.

### Building on a Windows PC

The Windows targets (`windows`, `yr-windows`, `windows-one`) also build on a Windows 10/11 PC (x86_64). The Mac cross
build above is the one the checks run; a Windows host build makes the same programs. You need:

- llvm-mingw 20261020's Windows release, `llvm-mingw-20261020-ucrt-x86_64` (github.com/mstorsjo/llvm-mingw), extracted;
- the SDL 3.4.2 source, extracted;
- CMake 3.24 or later, Ninja and Python 3 on PATH;
- Git Bash (from Git for Windows) or MSYS2 for `build.sh`; or a plain shell and the CMake commands below.
- Developer Mode on (Settings, System, For developers), or an administrator shell: one build step (the save-layout
  dumps, `ra2/tools/ra2_original_layouts.py`) makes symbolic links in the build folder.

No macOS SDK is needed: where the Mac build asks it which C library headers to leave out of the rewritten Win32 headers,
a Windows host reads the same list from `yr/data/host_c_headers.txt` (`tests/host_paths.py` checks it against the Mac's
SDK). The build's tools find `llvm-nm`, `llvm-cxxfilt` and `clang++` in llvm-mingw's `bin` (`tools/host_tools.py`;
`RA2_NM` and `RA2_CXXFILT` name others).

In Git Bash or MSYS2, from the checkout:

```
export RA2_LLVM_MINGW=C:/ra2/llvm-mingw-20261020-ucrt-x86_64
export RA2_SDL_SOURCE=C:/ra2/SDL3-3.4.2
./build.sh windows-one        # build/windows-one/RA2/
```

Without bash (PowerShell; the same steps `build.sh windows-one` takes):

```
$env:RA2_LLVM_MINGW = "C:/ra2/llvm-mingw-20261020-ucrt-x86_64"
$env:PATH = "$env:RA2_LLVM_MINGW/bin;$env:PATH"
cmake -S . -B build/windows-one -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/llvm-mingw-x86_64.cmake `
      -DRA2_LLVM_MINGW="$env:RA2_LLVM_MINGW" -DRA2_SDL_SOURCE=C:/ra2/SDL3-3.4.2 -DRA2_NATIVE_YR=ON -DRA2_NATIVE_COMBINED=ON
cmake --build build/windows-one --target RA2YRNative ra2yr-native ra2-engine yr-engine
```

The game is `RA2.exe` (target `RA2YRNative`) with `ra2-engine.dll`, `yr-engine.dll` and `SDL3.dll` beside it in `build/windows-one`
(`build.sh` also copies the four, and the licence and source notices, into `build/windows-one/RA2/`). For Red Alert 2 alone:
the same configure without the two `RA2_NATIVE_` options and `--target RA2Native ra2-native` (`build/windows`).
Use forward slashes in the paths given to CMake. The Wine checks do not apply on Windows.

## Running from a build folder

```
RA2_DATA_DIR=<your game folder> ra2/tools/ra2_run.sh --bin build/mac/ra2-native menu 60    # to the main menu
RA2_DATA_DIR=<your game folder> ra2/tools/ra2_ios.sh run <simulator udid> 90                # the Simulator app
RA2_DATA_DIR=<your game folder> ra2/tools/ra2_ios.sh run-imported <simulator udid>          # the device's import path
```

The game never writes to your installation: a test run writes to `--write-dir`; the app keeps its own files in
`~/Library/Application Support/RA2Native` (Mac) or its container (iOS).

## Checks

```
ctest --test-dir build/mac -L static                       # hygiene (no game needed)
ctest --test-dir build/mac -R ra2-native-original-layouts  # save-format field maps (no game needed)
cmake -S . -B build/mac -DRB_DATA_DIR=<your game folder> && ctest --test-dir build/mac -L ra2-quick
```

The played checks (labels `ra2-quick`, `ra2-main`, `ra2-campaign`, `ra2-campaign-won`, `ra2-resaves`, `ra2-chain`; `ra2-ios` with
`-DRB_IOS_UDID=<simulator>`) run the game through its real menus with scripted input and skip (77) without your
game. Frame identity against the decompilation's src-based port (`ra2-identity`, and the differential gate `ra2-gate`:
campaign missions, skirmish set-ups, order scripts, saves both ways; `ra2/tests/ra2_gate.py`) is added only with
`-DRB_IDENTITY_SRC=<its ra2-native>`. What is not the same code as that port, by game area: `docs/differences.md`;
the user's own bug reports checked here: `docs/regressions.md`. `ra2-campaign-won` replays campaign missions won through the step server (the game paused and advanced by ticks for a
scripted or agent player, `ra2/tools/ra2_step.py`, `ra2/glue/stepserver_native.inc`): the recorded inputs and ticks in
`ra2/tests/campaign/`, the win and score screen as the pass. An AddressSanitizer build (`-DRA2_NATIVE_ASAN=ON`, in its own build folder) adds `ra2-asan`: two of those replays,
which must also run with no AddressSanitizer report. A float-cast-overflow build (`-DRA2_NATIVE_UBSAN_FLOAT=ON`, its own folder) adds `ra2-ubsan` (every won replay) and `yr-ubsan` (the YR mission soaks and won replays), which must run with no out-of-range floating-to-integer conversion reported. Yuri's Revenge and the combined app (configure with `-DRA2_NATIVE_YR=ON -DRA2_NATIVE_COMBINED=ON`, as `./build.sh mac-one`
does) add `yr-native-*` (YR alone, all automated runs rather than played: skirmishes, saves in gamemd.exe's format, the start of both campaigns, the enhancements, LAN) and
`one-game-*` (the toggle both ways, saves after a swap, the menus' backdrop); `-DRA2_ONE_IOS_SIM=ON` adds `one-game-ios-*`
(label `one-ios`: the iOS app in the "RA2 Duo Validation" Simulator; any Simulator name works). They read the same installation, which needs
Yuri's Revenge installed. `python3 tools/check_tree.py --game-exe <your game.exe>` checks the tree for
sampled portions of the executable’s code and resources.

## History

This Switch fork builds on [meastes/redalert2-modern](https://github.com/meastes/redalert2-modern).
The following history describes the upstream project.

The port began on 2026-11-23 as a trial on redalert2-decomp's `ports-on-rebuild` branch (lanes P1 to
P11): the native ports moved from the decompilation's `src/` tree onto its rebuild tree, checked frame for frame
against the src-based port that had been played until then. It moved to this repository at lane P11 and is now the
port; the src-based port (the old port) matters here only for history and for the optional identity checks
(`RB_IDENTITY_SRC`). `docs/ra2-port-notes.md` is that branch's record, kept as written under a short preface.

## Updating the rebuild

`tools/update_rebuild.sh <redalert2-decomp checkout> <commit>` re-vendors `vendor/ra2-rebuild` and rewrites its
`PIN`. Fixups that no longer match stop the configure; fix them, build, and run the played checks before
committing the new pin.

## Licence

GPL-3.0-or-later (`LICENSE`). The vendored rebuild keeps its own notices and `LICENSE.md` (the GPL plus Electronic
Arts' section 7 terms, which grant no right to EA's trademarks). Red Alert 2 is Electronic Arts' game; this
project is not affiliated with or endorsed by Electronic Arts.
