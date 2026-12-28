// SPDX-License-Identifier: GPL-3.0-or-later
// The launcher's updates (0.1.13): asks GitHub which release is the newest, and on the player's word replaces this
// copy of RA2 with it. In the thin host only (yr/combined.cmake), never in the engines.
//
//   check      the releases' list (api.github.com), on a thread; nothing about the player is sent. A newer version's
//              UPDATE.txt (packaging/make_update_manifest.sh) is read too: every package's size and SHA-256, signed
//              (ECDSA P-256) with a key that is not on GitHub. No connection, no answer: nothing is shown.
//   update     the package for this system is downloaded, held to that size and SHA-256 and unpacked beside the app.
//   replace    the new files go in the old ones' place and the new version is started. The old one waits until the
//              new launcher is on the screen; if it never is, the old files go back and this launcher stays.
//
// Android: the system's package installer replaces the app (it asks the player, and refuses another signing key).
// iPhone and iPad: only the notice, as the player signs the app. Without an UPDATE.txt that verifies, or where the
// app's folder cannot be written, the notice opens the release's page instead.
//
// Tests (yr/tests/launcher_update.py): RA2_NATIVE_UPDATE_SOURCE=<folder> stands in for GitHub (releases.json, and
// <tag>/<file>); only with it, RA2_NATIVE_UPDATE_KEY=<hex point> is the key and RA2_NATIVE_UPDATE_CURRENT=<version>
// this copy's version. The new version is started with RA2_NATIVE_UPDATE_THEN's script (default "quit").
#pragma once
#include <string>

namespace updater {

enum class Phase {
    idle,           // not checked, no connection, or up to date: nothing to show
    available,      // a newer version is out
    downloading,    // status().percent
    ready,          // unpacked: call replace()
    confirming,     // Android: the system's installer has it
};
struct Status {
    Phase phase = Phase::idle;
    std::string version;        // the newer one
    bool can_install = false;   // Update Now, not only the release's page
    int percent = 0;
    std::string note;           // why the last try did not work, or why this copy cannot replace itself
};

const char *current_version();
// The program's arguments, for the new version's start.
void set_arguments(int argc, char **argv);
// The launcher is on the screen: an old version waiting for this one can end; what an update left behind goes.
void launcher_shown();
// Asks GitHub, once per process.
void check();
Status status();
// The release's page (what is new, and the downloads).
std::string page_url();
// Downloads and unpacks, on a thread.
void start();
// Phase ready, on the launcher's thread: puts the new version in place and starts it. True: it is on the screen, and
// this process ends now. False: status().note says why (or phase confirming, on Android). pump runs while it waits.
bool replace(void (*pump)(void *), void *user);

}  // namespace updater
