#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Dispatch Switch C++ compilation:
# - VC6-dialect RA2/YR units (-fms-extensions) -> host clang++ --target=aarch64-none-elf
# - Everything else (port/, platform/switch/, glue, data, linking) -> devkitA64 aarch64-none-elf-g++
set -euo pipefail

is_vc6=0
for arg in "$@"; do
  if [[ "$arg" == "-fms-extensions" ]]; then
    is_vc6=1
    break
  fi
done

if [[ "$is_vc6" -eq 1 ]]; then
  # Filter GCC-only flags that clang++ rejects (-mtp=soft; RA2 units have no thread_local).
  args=()
  for arg in "$@"; do
    case "$arg" in
      -mtp=soft|-ftls-model=local-exec|-fno-lifetime-dse) continue ;;
      *) args+=("$arg") ;;
    esac
  done
  exec clang++ --target=aarch64-none-elf "${args[@]}"
else
  exec "${DEVKITPRO:-/opt/devkitpro}/devkitA64/bin/aarch64-none-elf-g++" "$@"
fi
