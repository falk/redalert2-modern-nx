// SPDX-License-Identifier: GPL-3.0-or-later
// What the updater (updater.cpp) asks of each system: update_apple.mm, platform/win/update_win.cpp,
// platform/linux/update_linux.cpp, platform/android/update_android.cpp. The system's own HTTPS and signature check
// are used: nothing is bundled for them.
#pragma once
#include <stddef.h>
#include <functional>
#include <string>

namespace update_os {

// This system's package in UPDATE.txt ("mac-arm64", ...); "" where the app cannot replace itself (iPhone and iPad).
const char *package();
// An HTTPS GET, its body given to sink in pieces (false: stop). "" or why it failed. Redirects stay HTTPS.
std::string get(std::string const &url, std::function<bool(const char *, size_t)> const &sink);
// An ECDSA P-256 signature (DER) over the SHA-256 of data, by the public key's 65-byte point (04 x y).
// False too where the system has no way to check it.
bool verify(std::string const &point, std::string const &signature, std::string const &data);
// The archive's files into folder (it exists). "" or why it failed.
std::string unpack(std::string const &archive, std::string const &folder);
// Android: the package given to the system's installer, which asks the player. "" or why it could not be.
std::string install_package(std::string const &path);
// Android: the installer's answer: 0 none yet, 1 cancelled or refused (why).
int install_answer(std::string &why);

}  // namespace update_os
