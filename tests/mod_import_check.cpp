// SPDX-License-Identifier: GPL-3.0-or-later
// mod-import-check <Mods folder>: runs the app's mod import (platform/sdl/mod_import.cpp, mods::import_zips) on a
// folder and prints how many archives it unpacked. mod-import-check --names <mod folder>: prints the mod.ini's
// [Renames] and [Sources] pairs as read (one "<section> <from>=<to>" a line). Driven by tests/mod_import.py; native
// test code, not game code.
#include <stdio.h>
#include <string.h>

#include "../platform/sdl/mod_import.hpp"

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "--names")) {
        for (const auto &kv : mods::renames(argv[2])) printf("Renames %s=%s\n", kv.first.c_str(), kv.second.c_str());
        for (const auto &kv : mods::sources(argv[2])) printf("Sources %s=%s\n", kv.first.c_str(), kv.second.c_str());
        return 0;
    }
    if (argc != 2) {
        fprintf(stderr, "usage: mod-import-check <Mods folder> | --names <mod folder>\n");
        return 64;
    }
    printf("%d\n", mods::import_zips(argv[1]));
    return 0;
}
