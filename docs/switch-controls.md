# Switch controls and graphics

[Install on Switch](../README.md#install-on-switch) · [Battlefield](#battlefield) · [Production](#production) · [Graphics](#graphics) · [HD artwork](#hd-artwork)

Use a controller to play. On the battlefield, aim with the right stick, pan with the left stick, select with ZR and give orders with ZL. Press A to select all combat units. In menus, either stick moves the pointer and ZR or A clicks.

L3 and R3 mean pressing the left and right sticks respectively. Both sticks use a circular 16% dead zone. Tilt a little for small adjustments or push to the rim for full speed in any direction. In menus, the stick tilted farther controls the pointer.

## First skirmish

1. Aim at the construction vehicle, tap ZR and tap X to deploy.
2. Hold L and tap ZR to enter **Base**. Keep L held, point at the power plant and tap ZR to order it. Release L.
3. When **Y PLACE STRUCTURE** appears, tap Y. Move to a green site and tap ZR. A blocked site stays in placement mode.
4. Start a refinery. Open Base again and choose a barracks. Place the refinery with Y and ZR. The barracks starts automatically.
5. After placing the barracks, hold R and tap A to enter **Infantry**. Highlight a soldier and press X to train five. Release R.
6. Hold ZR while sweeping the right stick across the squad. Release ZR, aim at a target, then tap ZL.

## Battlefield

| Action | Control |
| --- | --- |
| Select one unit or drag a selection box | Tap ZR or hold ZR and move the right stick |
| Select visible units of one type | Double-tap ZR on a unit |
| Select combat units across the whole map | Press A once |
| Move, attack, enter or harvest | Aim and tap ZL |
| Attack-move | Hold ZL for 0.3 seconds, aim, release to issue the order. B cancels while aiming |
| Deselect or stop | Tap B to clear the selection or hold B for 0.3 seconds to stop |
| Deploy or undeploy | X |
| Pick up the most recently completed building | Y, even while units are selected |
| Place a building or confirm a target | ZR or A |
| Cancel placement or targeting | ZL or B. Canceling placement leaves the building ready |
| Save, recall or center a control group | Hold a D-pad direction for 0.45 seconds to assign, tap to recall, double-tap to center |
| Select combat units in view | Hold Minus, choose Screen and press ZR or A |
| Find base, repair, sell, guard, scatter or toggle tactical slow motion | Hold Minus, choose a command and press ZR or A |
| Fine aim or toggle center lock | Hold R3 for precision. Double-click R3 with the stick centered to switch aiming modes |
| Fast pan or jump to last alert | Hold L3 while panning or tap it while stationary |
| Zoom in or out | L3 + X zooms in. L3 + Y zooms out |
| Game menu | Plus |

A uses the same combat-unit rules as **Army** on the command wheel. It works even with the pointer over the sidebar. Use ZR to click a sidebar icon. If there are no eligible units, your current selection stays intact.

D-pad groups run clockwise from Up (1), Right (2), Down (3) and Left (4). Empty slots leave the current selection intact.

## Command wheel

Hold Minus to open the wheel. Aim with either stick or step through commands with the D-pad. Confirm with ZR or A while holding Minus. Releasing Minus without confirming closes the wheel and issues no order.

On both wheels, the right stick takes priority. If you were panning when you opened the wheel, releasing the right stick keeps your choice. Move the left stick to a different slice or center it and tilt again to take over.

Both wheels match your faction. The Allies use blue, the Soviets red, and Yuri purple. Amber side arrows mark the current choice. The center shows the available action and how to go back. Dim icons stay in their usual positions when unavailable.

Clockwise from the top, the positions are always **Screen, Army, Base, Repair, Sell, Guard, Scatter, Slow**. Grey commands show **UNAVAILABLE** when highlighted. Confirming one leaves the wheel open and preserves your selection.

Screen and Army need eligible units in view or on the map respectively. Repair and Sell need a building. Guard and Scatter light up when at least one selected unit can follow the order. Slow is available in campaign and skirmish. Use ZL on the map for contextual orders such as entering a transport or harvesting.

## Production

Hold L for structures and defenses or R for infantry and vehicles. Keep holding the button while choosing a category and an item. Releasing it closes the wheel without ordering the highlighted item.

Boats and aircraft appear under Vehicles when available. Choose with either stick or D-pad left/right. Tap ZR or A to enter a category. Tap the opposite shoulder to switch production tabs. D-pad up/down changes pages of eight.

- ZR or A orders one item and closes the wheel. X orders five units. The map pointer stays where you opened the wheel.
- B backs up one layer. Y closes the wheel.
- Base and Defense each hold up to 75 waiting orders. Use the wheel or the sidebar. The HUD shows totals and Q on an icon counts waiting copies. A completed building waits for placement. The next order starts when you place or cancel the current one.
- ZL on an icon removes its newest waiting copy first. With no copies waiting, ZL pauses the active build and a second press cancels it. Confirm the held icon to resume.
- On the battlefield, Y picks up the newest ready building. To choose another ready building, confirm its icon. The game clears the selection when entering building placement.
- Waiting orders belong to the current session. Loading a save or starting a scenario clears them. The game handles in-progress construction through its normal saves. If a queued type becomes unavailable, the queue skips it when its turn arrives.

## Graphics

Under **Options → Enhancements**, choose **Original** for nearest-neighbor pixels without effects or **Enhanced** for sharp scaling, low RCAS sharpening, subtle debanding and vibrance. Enhanced is the default for new settings. Glow is off in both presets. Map zoom leaves the sidebar, command bar, notifications and wheel at their usual size.

**Desktop CRT** simulates a flat PC monitor on the battlefield. Light and Medium blend a small amount of horizontal detail. At 720p the effect skips the grille and adds subtle scanlines only at 2× and 3×. Both presets leave it off. Menus, the wheel, sidebar and command bar stay clear.

**Map zoom** sets 1×, 2× or 3× when you resume, start or load a game. **Zoom steps** controls L3 + X/Y during play. Integer switches between 1× and 2× by default. Choose 3× in Map zoom to include it in the shortcut range. Fine uses smaller 15% steps. The shortcuts zoom around the pointer and leave the saved value unchanged.

Adjust individual effects if desired. OK saves to `switch-graphics.cfg` in the game's save directory. Cancel discards the edits. Hold L3 and press R3 to switch temporarily between the two presets. Presets leave zoom settings unchanged.

## HD artwork

Both games can use the same optional 2× packs. Choose one to display at a time.

| Pack | How to make it on your PC | File to copy from `build/` |
| --- | --- | --- |
| Waifu2x | [Generate from your game](#generate-a-waifu2x-pack-from-your-game) or [convert an existing v1 ZIP](#convert-an-existing-waifu2x-v1-zip) | `enhanced.r2hd` |
| Yuri HD-2D | [Import the HD-2D 2.0 ZIP](#importing-yuri-hd-2d-20) | `yuri-hd2d.r2hd` |

### Install and enable a pack

1. Before launching either game, copy one or both `.r2hd` files to `/switch/redalert2_saves/` on the SD card. Use this folder for both games, including Yuri’s Revenge. Keep the original game files installed.
2. Open **Options → Enhancements**. Choose **Enhanced**, set **Map zoom** to **2×** and select **Waifu2x** or **Yuri HD-2D** under **HD artwork**.
3. Press **OK**. Each game saves its own choice. To disable a pack, select **Off**.

At 3× the game scales the same 2× detail. Below 2× or with **Original** or **Custom**, the game uses the regular artwork. Changing an effect such as **Desktop CRT** switches the preset to **Custom**. At 2×, hold L3 and press R3 to compare Enhanced with Original.

### PC requirements

Build the packs locally on Linux with Python 3.11+, a C++17 compiler, libpng development headers and a full [OpenCNC3D checkout](https://github.com/freschism3000/OpenCNC3D) for its MIX reader. Run each command from this repository’s root and adjust the paths. The examples assume the two repositories are side by side. Keep generated packs private.

### Generate a Waifu2x pack from your game

Along with the [PC requirements](#pc-requirements), you need Pillow, a Vulkan GPU and [waifu2x-ncnn-vulkan 20250915](https://github.com/nihui/waifu2x-ncnn-vulkan/releases/tag/20250915). Keep `models-cunet/` beside the executable. Allow about 1 GB of free space for a 380 MiB pack with both games.

```sh
python3 tools/switch_waifu.py "$HOME/Games/RA2-Steam" \
  --ramix "../OpenCNC3D/tools/ra3d" \
  --waifu "$HOME/Tools/waifu2x-ncnn-vulkan-20250915-linux/waifu2x-ncnn-vulkan"
```

The generator runs CUnet at 2× with denoising and test-time augmentation off. [Install `build/enhanced.r2hd`](#install-and-enable-a-pack) when it finishes. If that file exists, choose another path with `--output`.

Use `--scan` to count frames without running the GPU, `--gpu 1` to select Vulkan device 1 or `--tile 128` to reduce GPU memory use.

### Convert an existing Waifu2x v1 ZIP

If you already have a v1 ZIP, you can skip generation. This CPU conversion needs only the [common tools](#pc-requirements). It checks the archive against your game files and uses the full-color frames, excluding cameos and indexed-only entries.

```sh
python3 tools/switch_assets.py "$HOME/Games/RA2-Steam" \
  "$HOME/Downloads/RA2-YR-Enhanced-2x.zip" build/enhanced.r2hd \
  --ramix "../OpenCNC3D/tools/ra3d"
```

The converter replaces the output file on success. [Install `build/enhanced.r2hd`](#install-and-enable-a-pack).

### Importing Yuri HD-2D 2.0

Use the [PC requirements](#pc-requirements), Pillow with PNG and WebP support, and a local [Yuri HD-2D 2.0 ZIP](https://www.moddb.com/mods/cc-yuris-revenge-hd-2d/downloads/yuri-hd-2d-version-20). This importer runs on the CPU and works independently of Waifu2x.

```sh
python3 tools/switch_assets.py "$HOME/Games/RA2-Steam" \
  "$HOME/Downloads/Yuri-HD2D-2.0.zip" build/yuri-hd2d.r2hd \
  --ramix "../OpenCNC3D/tools/ra3d" --hd2d
```

The importer replaces the output file on success. [Install `build/yuri-hd2d.r2hd`](#install-and-enable-a-pack).

The importer matches [VERA frame IDs](https://github.com/YuriPlanet/vera20k/blob/main/docs/en/hd-art.md) against SHP sprites and TMP tiles in your MIX files. The ZIP must contain a single `hd_art/pack/reference.pal` and hashed PNG or WebP images. It imports artwork only. Rules, scripts, AI, pathfinding and saves stay unchanged. Lighting and team colors come from the Switch renderer, so some images can look different from VERA.

### Artwork coverage and troubleshooting

Packs enhance matching terrain and sprites. Menus, the HUD, voxel vehicles, shadows and unmatched frames keep their normal graphics. Yuri HD-2D also skips SHP overlays in the terrain directory.

If you see **HD PACK UNAVAILABLE**, check the filename and shared folder. The game restores your previous selection if a new pack fails to load. With no valid pack at startup, it uses the standard artwork. It skips damaged frames individually.

The renderer applies RGB565 differences to matching pixels and caches up to 32 MiB of decoded frames. Full application mode can preload up to 448 MiB of compressed artwork. Applet mode and allocation failures use on-demand reads. Check nxlink or the [diagnostic log](#ra2-combat-performance-test) for `Enhanced 2x: loaded`, the prefetched byte count and the first frame’s pixel count.

## Testing and diagnostics

### Replaying the controls locally

Run the controller simulator from the repository root.

```sh
c++ -std=c++17 -O2 tests/switch_controls.cpp -o /tmp/switch-controls
/tmp/switch-controls --trace
for ms in 1 4 8 16 17 33; do /tmp/switch-controls "$ms" || exit 1; done
```

The simulator runs the Switch input handler, construction queues and wheel renderer with a simulated clock, controller, factories and match. It checks stick response at every degree, fine aim, wheel stability and handoff, thumb reach during combat, held inputs, pause transitions, queue ordering, placement, selection, orders, page navigation and pixel boundaries. It does not measure console latency or run the game AI.

Run `python3 -B tests/switch_graphics.py` with ModernGL and EGL to check the display effects. To test the HD-2D importer with synthetic artwork, run `PYTHONPATH="../OpenCNC3D/tools/ra3d" python3 -B tests/switch_hd2d.py` with the [import dependencies](#importing-yuri-hd-2d-20).

### Switch loading and frame pacing

Launch in full application mode for archive caching. The port keeps read-only copies of the original game and language MIX archives in RAM. The tested installation uses about 320 MiB for RA2 or 595 MiB for YR, capped at 640 MiB. This is separate from the optional compressed artwork and its 32 MiB decoded cache. The first menu can take longer to appear. The game reads other files including saves, movies and music through their usual paths. Applet mode skips these archive copies.

Normal-speed gameplay uses the display's refresh interval. Tactical slow motion retains the game timer. Performance measurements from nxlink or the diagnostic log are CPU submission intervals after presentation. Long intervals can interrupt pacing even when a one-second average rounds to 60 FPS. Test without taking screenshots during the measured interval.

On Switch, RA2 loads construction art, reusable warhead effects and destruction animations for placed buildings when the scenario starts. The first shroud refresh scans the map. Subsequent refreshes revisit changed cells and their neighbours in the original order. Run the standalone comparison with `c++ -std=c++17 -O2 tests/switch_shroud.cpp -o /tmp/switch-shroud && /tmp/switch-shroud`.

### RA2 combat performance test

Release and RelWithDebInfo launches of RA2 and Yuri’s Revenge keep stdout
and stderr on nxlink. Debug and Profile builds automatically capture stderr
on SD and continue streaming stdout to nxlink. For other local
diagnostics, build with `-DRA2_SWITCH_SD_LOG=ON` to capture stderr in
`/switch/ra2_switch.log` or `/switch/yr_switch.log`. RA2 combat tests enable their
own SD log automatically.

Use a separate Switch test build directory with `-DRA2_SWITCH_COMBAT_TEST=ON` and build `ra2-native-nro`. The option defaults to off. This RA2 test binary starts a skirmish automatically at 2× Enhanced and uses the normal game order harness. It leaves the saved graphics settings alone. Install the optional artwork first to measure its cost.

`tests/switch_combat.orders` sets up enemy power plants, a barracks, two waves of armor and infantry, and friendly tanks. The test moves the pointer during loop frames 301–540, rotates the production categories during 541–720 and the commands during 721–900, then closes the menu. Run through at least frame 1801 so the buffered test log reaches the SD card. Test builds flush results every 1,800 frames. Normal builds stream pacing to nxlink and keep routine frame metrics off the SD card. Read `/switch/ra2_switch.log` for spawn, fire, watched target health, kill, laser draw and frame pacing records. The AI and map can change the outcome. A fire order alone does not confirm a kill.

The test sets the game seed to 12345. Compare the `harness-hunt` counts and watched target health between runs. At loop 1500 the test logs the 120-tick refreshes, the first mass movement at loop 141 and intervals over 18 ms. Each `combat` line attributes the interval to the loop that issued the order. `work_us` ends at entry to the next presentation and `interval_us` includes the presentation and wait.

For the large hunt, configure from the repository root with `-DRA2_SWITCH_COMBAT_TEST=ON -DRA2_SWITCH_COMBAT_ORDERS="$PWD/tests/switch_hunt.orders"`. This fills the 64-order harness with two enemy structures, 58 additional player units and four hunt orders. Check actual unit counts and loops 141, 421, 701 and 961. Reset the cached orders path with `-URA2_SWITCH_COMBAT_ORDERS` to restore the normal combat run.

### Checking pathfinding

Use `-DRA2_SWITCH_VERIFY_PATHS=ON` in a separate diagnostic build. Each A* request runs first with the original routine and then with the Switch shortcut. The test stops on a difference in success, cost, length, directions, cell heights or scenario random state. The log shows `A* matched` periodically. The `no_path` count includes failures that agreed. The visited count includes cells that the original cost check could also have rejected.

The verifier recomputes every cached corridor and compares its ordered subzone IDs. This includes distance checks that do not request a full path. It checks every open-ground shortcut against the unit's normal cell entry method. The counters `cached`, `misses` and `open` count eligible regional hits, successful cache insertions and checked open-ground steps. `denied` counts remembered refusals, each confirmed by the normal cell entry method. The cache and its eviction rules can be tested independently with `c++ -std=c++17 tests/switch_routes.cpp -o /tmp/routes && /tmp/routes`.

On Linux the same option enables the Switch search in the normal campaign test executable. With installed game data configured, run `ctest --test-dir build/linux-paths -R 'ra2-native-campaign-won-(all01|all07|sov08)$' --output-on-failure`. A full replay checks the mission outcome and recorded win tick. Use separate single-search runs to compare simulation digests. The diagnostic build repeats queries against the same live world and advances scratch visit stamps twice.

Use a normal build for play and timing. When reusing a test directory, disable both `RA2_SWITCH_COMBAT_TEST` and `RA2_SWITCH_VERIFY_PATHS` before rebuilding.
