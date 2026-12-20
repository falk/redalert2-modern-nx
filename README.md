# Red Alert 2 & Yuri’s Revenge for Nintendo Switch

This Switch port is a fork of [meastes/redalert2-modern](https://github.com/meastes/redalert2-modern). Both games run natively with dual-stick controls, radial menus and integer map zoom.

**Source preview.** Play the campaigns or battle the AI in skirmishes. Campaign testing is still underway. Multiplayer is disabled and isn’t a current goal for the Switch port.

You’ll need a homebrew-enabled Switch and your own [PC game files](docs/PLAYING.md#1-get-a-supported-copy-of-the-game).

[Controls](docs/switch-controls.md) · [Graphics](docs/switch-controls.md#graphics) · [Build without Docker](docs/development.md#switch-with-a-local-toolchain)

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

Saves and settings go in `/switch/redalert2_saves/`, with a separate `YR/` subfolder for the expansion.

For optional 2× artwork, [generate a Waifu2x pack](docs/switch-controls.md#generate-a-waifu2x-pack-from-your-game) or [import Yuri HD-2D](docs/switch-controls.md#importing-yuri-hd-2d-20).

## First skirmish

- Pan with the **left stick** and aim with the **right stick**.
- Select your construction vehicle with **ZR**, then press **X** to deploy.
- Hold **L** for structures, **R** for units or **Minus** for commands. Confirm with **ZR** or **A** before releasing.
- Press **A** on the battlefield to select all combat units. Aim and tap **ZL** to move or attack.

---

[Development and other platforms](docs/development.md) · [GPL-3.0-or-later](LICENSE) · [EA additional terms](vendor/ra2-rebuild/LICENSE.md) · [Third-party notices](THIRD_PARTY.md)

This project is independent of Electronic Arts and has no official endorsement.
