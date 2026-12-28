#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Writes dist/UPDATE.txt, the signed file the launcher's updates go by (platform/sdl/updater.hpp): this version, and
# each package's size and SHA-256.
#
#   packaging/make_update_manifest.sh
#
# Runs last, once dist/ has every package (make_release.sh, make_release_linux.sh, make_release_android.sh), and is
# uploaded with them. RA2_UPDATE_KEY names the private key (PEM, P-256), which is never in the repository nor on GitHub:
# whoever has it decides what players' copies install. It must be the half of the key built into updater.cpp.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"
die() { echo "make_update_manifest: $*" >&2; exit 1; }
key="${RA2_UPDATE_KEY:-}"
[[ -f "$key" ]] || die "no update key: set RA2_UPDATE_KEY to the PEM file"
version=$(sed -n 's/^project(redalert2_modern VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || die "no version in CMakeLists.txt"
point=$(openssl pkey -in "$key" -pubout -outform DER | tail -c 65 | xxd -p | tr -d '\n')
built_in=$(sed -n '/^const char \*kKey/,/;/p' platform/sdl/updater.cpp | grep -oE '"[0-9a-f]+"' | tr -d '"\n')
[[ "$point" == "$built_in" ]] || die "this key is not the one built into platform/sdl/updater.cpp: players' copies would refuse the update"

work=$(mktemp -d "${TMPDIR:-/tmp}/ra2-update.XXXXXX")
trap 'rm -rf "$work"' EXIT
{
  echo "RA2 update 1"
  echo "version $version"
  while read -r system file; do
    [[ -s "dist/$file" ]] || die "dist/$file is missing"
    echo "file $system $(shasum -a 256 "dist/$file" | cut -d' ' -f1) $(wc -c < "dist/$file" | tr -d ' ') $file"
  done <<'FILES'
mac-arm64 RA2-mac.zip
windows-x64 RA2-windows-x64.zip
linux-x64 RA2-linux-x64.tar.gz
android-arm64 RA2-android-arm64.apk
FILES
} > "$work/signed"
openssl dgst -sha256 -sign "$key" -out "$work/signature" "$work/signed"
openssl pkey -in "$key" -pubout -out "$work/public.pem"
openssl dgst -sha256 -verify "$work/public.pem" -signature "$work/signature" "$work/signed" >/dev/null || die "the signature does not verify"
{ cat "$work/signed"; echo "signature $(xxd -p "$work/signature" | tr -d '\n')"; } > dist/UPDATE.txt
echo "make_update_manifest: wrote dist/UPDATE.txt"
cat dist/UPDATE.txt
