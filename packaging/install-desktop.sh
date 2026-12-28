#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# The Linux release tarball's desktop installer: writes a menu entry for this copy of RA2 and installs its icon.
#
#   RA2/install-desktop.sh              ~/.local/share/applications/ra2.desktop and
#                                      ~/.local/share/icons/hicolor/256x256/apps/ra2.png (or $XDG_DATA_HOME)
#   RA2/install-desktop.sh --uninstall  removes both
#
# The Exec line must name the program by an absolute path, because the tarball can be unpacked anywhere: a bare
# `ra2yr-native` is not on PATH and would not start (lane HOST-012). Run this script again if the folder moves.
# RA2_NATIVE_LAUNCHER=1: a start from the menu shows the launcher (both games, the game folder, updates), as the Mac and
# Windows apps do, unless "Start directly next time" is ticked there.
set -eu
here=$(cd "$(dirname "$0")" && pwd -P)
data=${XDG_DATA_HOME:-${HOME:-}/.local/share}
desktop="$data/applications/ra2.desktop"
icon="$data/icons/hicolor/256x256/apps/ra2.png"
uninstall=0
for arg in "$@"; do
    case "$arg" in
        --uninstall) uninstall=1 ;;
        --help|-h)
            sed -n '3,8p' "$0" | sed 's/^# \{0,1\}//'
            exit 0 ;;
        *)
            echo "usage: $0 [--uninstall]" >&2
            exit 64 ;;
    esac
done

if [ "$uninstall" = 1 ]; then
    rm -f "$desktop" "$icon"
    echo "Removed $desktop and $icon"
    exit 0
fi

bin="$here/ra2yr-native"
src_icon="$here/share/icons/hicolor/256x256/apps/ra2.png"
[ -x "$bin" ] || { echo "install-desktop: $bin is missing: run this from the unpacked RA2 folder" >&2; exit 1; }
[ -f "$src_icon" ] || { echo "install-desktop: $src_icon is missing" >&2; exit 1; }

# Desktop Entry Exec quoting: inside double quotes, \, " and backtick and $ need a backslash; a literal % is %%.
exec_path=$(printf '%s' "$bin" | sed 's/[\\"`$]/\\&/g; s/%/%%/g')
mkdir -p "$(dirname "$desktop")" "$(dirname "$icon")"
cat > "$desktop" <<EOF
[Desktop Entry]
Type=Application
Name=RA2
Comment=Red Alert 2 and Yuri's Revenge, natively
Exec=env RA2_NATIVE_LAUNCHER=1 "$exec_path"
Terminal=false
Categories=Game;StrategyGame;
Icon=ra2
EOF
cp -f "$src_icon" "$icon"
echo "Installed $desktop"
echo "Run this script again if you move the RA2 folder; --uninstall removes the entry and icon."
