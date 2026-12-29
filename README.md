# Red Alert 2 & Yuri’s Revenge for Nintendo Switch

This Switch port is a fork of [meastes/redalert2-modern](https://github.com/meastes/redalert2-modern). Both games run natively with dual-stick controls, radial menus and map zoom.

**Source preview.** Play the campaigns or battle the AI in skirmishes. Campaign testing is still underway. Multiplayer is disabled and isn’t a current goal for the Switch port.

You’ll need a homebrew-enabled Switch and your own [PC game files](docs/PLAYING.md#1-get-a-supported-copy-of-the-game).

[Controls](docs/switch-controls.md) · [Graphics](docs/switch-controls.md#graphics) · [Switch Lite performance](#switch-lite-performance) · [Build without Docker](docs/development.md#switch-with-a-local-toolchain)

## Build with Docker

Install Git and Docker with BuildKit and Linux containers enabled. Docker downloads the toolchain on the first build.

```sh
git clone https://github.com/falk/redalert2-modern-nx.git
cd redalert2-modern-nx
./build.sh switch
```

Without Bash, replace the last command with `docker build --platform linux/amd64 -f Dockerfile.switch -o build/switch-docker .`.

## Install on Switch

1. Copy one or both NROs from `build/switch-docker/` to `/switch/` on the SD card.
2. Copy the **entire contents** of your PC game folder into `/switch/redalert2/`.
3. Launch the game from the Homebrew Menu in **full application mode**.

| Game | NRO | Files to check in `/switch/redalert2/` |
| --- | --- | --- |
| Red Alert 2 | `ra2-native.nro` | `game.exe` and `ra2.mix` |
| Yuri’s Revenge | `yr-native.nro` | Base game files plus `gamemd.exe` and `ra2md.mix` |

Saves and settings go in `/switch/redalert2_saves/`, with a separate `YR/` subfolder for the expansion. Games saved with a Switch build from before December 30, 2026 can’t be loaded.

For optional 2× artwork, [generate a Waifu2x pack](docs/switch-controls.md#generate-a-waifu2x-pack-from-your-game) or [import Yuri HD-2D](docs/switch-controls.md#importing-yuri-hd-2d-20).

## First skirmish

Move the cursor with the **left stick** and the map with the **right stick**. **A** selects your units and gives them orders, **B** clears the selection, **X** deploys and **Y** places a finished building. The game's own cursor shows what a click will do and jumps onto units close to it. A line at the bottom of the map names the buttons that work at that moment. In menus, use the **D-pad** or either stick and click with **A**. Touch works as an extra in handheld mode.

1. **Deploy.** Aim at your construction vehicle, select it with **ZR** or **A**, then press **X**.
2. **Build.** Hold **R**, point at the power plant with either stick and tap **ZR** or **A**. Release **R**. When the plant is ready, press **Y**, aim at a green site and confirm with **ZR** or **A**. The **D-pad** moves it by one square.
3. **Train units.** Build a refinery and a barracks. Hold **R** and tap **L** until you reach Infantry. Highlight a soldier, tap **ZR** for one or **X** for five, then release **R**.
4. **Select and command.** Hold **L** and tap **A** once for combat units in view or twice within 0.35 seconds for the whole army. Release **L**, aim and tap **ZL** to move or attack. For attack-move, hold **L** while tapping **ZL**.

Press **Minus** for a large radar to move around the map quickly, or to send your units: **ZL** moves them and **X** makes them attack-move. Hold **L** and press **R** for Force Fire, Repair, Sell and other commands. **Plus** opens the pause menu, where **Game Controls → Enhancements** changes the graphics during a mission. See the [controller guide](docs/switch-controls.md#battlefield) for targeting, groups, queues and zoom.

## Switch Lite performance

In a [heavy combat test](docs/switch-controls.md#switch-lite-heavy-combat) at 720p with Enhanced graphics, Red Alert 2 averaged **34.4–34.7 FPS** and Yuri’s Revenge averaged **35.3–35.5 FPS** across 1× and 2× zoom. Both briefly dipped below 30 FPS. The largest hitches followed orders to groups of 82–128 units.

---

[Development and other platforms](docs/development.md) · [GPL-3.0-or-later](LICENSE) · [EA additional terms](vendor/ra2-rebuild/LICENSE.md) · [Third-party notices](THIRD_PARTY.md)

This project is independent of Electronic Arts and has no official endorsement.
