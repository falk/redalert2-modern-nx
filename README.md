# Red Alert 2 & Yuri’s Revenge for Nintendo Switch

**Source preview.** Play both games natively on Switch with dual-stick controls, radial menus and integer map zoom. Campaign testing is still underway.

[Controller guide](docs/switch-controls.md) · [Graphics and HD artwork](docs/switch-controls.md#graphics) · [Build without Docker](docs/development.md#switch-with-a-local-toolchain)

## Build with Docker

You need Git and Docker with BuildKit and Linux containers enabled. Docker downloads the toolchain on the first build.

```sh
git clone https://github.com/falk/redalert2-modern-nx.git
cd redalert2-modern-nx
docker build --platform linux/amd64 -f Dockerfile.switch -o build/switch-docker .
```

## Install on Switch

You’ll need a Switch that runs homebrew and your own [PC copy of the game](docs/PLAYING.md#1-get-a-supported-copy-of-the-game).

1. Copy one or both NROs from `build/switch-docker/` to `/switch/` on your SD card.
2. Copy the **entire contents** of the PC game folder into `/switch/redalert2/`.
3. Launch your game from the Homebrew Menu in **full application mode**.

| Game | NRO | Files to check in `/switch/redalert2/` |
| --- | --- | --- |
| Red Alert 2 | `ra2-native.nro` | `game.exe` and `ra2.mix` |
| Yuri’s Revenge | `yr-native.nro` | Base game files plus `gamemd.exe` and `ra2md.mix` |

Saves and settings go in `/switch/redalert2_saves/`, with a separate `YR/` subfolder for the expansion.

## First skirmish

- Pan with the **left stick** and aim with the **right stick**.
- Select your construction vehicle with **ZR**, then press **X** to deploy.
- Hold **L** for structures, **R** for units or **Minus** for commands. Confirm with **ZR** or **A** before releasing.
- Press **A** to select all combat units. Aim and tap **ZL** to move or attack.

---

Fork of [redalert2-modern](https://github.com/meastes/redalert2-modern) · [Development and other platforms](docs/development.md)

[GPL-3.0-or-later](LICENSE) · [EA additional terms](vendor/ra2-rebuild/LICENSE.md) · [Third-party notices](THIRD_PARTY.md)

This project is independent of Electronic Arts and has no official endorsement.
