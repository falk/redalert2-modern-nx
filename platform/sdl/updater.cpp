// SPDX-License-Identifier: GPL-3.0-or-later
// The launcher's updates (updater.hpp).
#include "updater.hpp"

#include "update_os.hpp"
#include "ra2port/game_builds.hpp"      // ra2build::Sha256

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#if defined(__ANDROID__)
#include <SDL3/SDL_system.h>
#define UPDATE_BY_SYSTEM 1
#elif defined(__APPLE__) && TARGET_OS_IPHONE
#define UPDATE_NOTICE_ONLY 1
#elif defined(_WIN32)
#include <windows.h>
#else
#include <limits.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#include <sys/stdio.h>      // renamex_np
#endif
#endif

#ifndef RA2_APP_VERSION
#error "RA2_APP_VERSION is the project's version (yr/combined.cmake)"
#endif

namespace fs = std::filesystem;

namespace updater {
namespace {

const char *kReleases = "https://api.github.com/repos/meastes/redalert2-modern/releases?per_page=20";
const char *kDownload = "https://github.com/meastes/redalert2-modern/releases/download/";
const char *kPage = "https://github.com/meastes/redalert2-modern/releases/tag/";
// The update key's public point. Its private half is only on the maintainer's Mac (packaging/README.md, "Updates").
const char *kKey = "04ef603863c002f4118dbf7829aa38ebd9666d7568d3f3db8d056add297c0d901c"
                   "d7fd6ee0a72913049cc0a10cc359e12bf383aa565b34519450036d01af73afdb";
constexpr size_t kMaxDocument = 4 << 20;
constexpr long long kMaxPackage = 512ll << 20;
constexpr int kStartSeconds = 90;       // for the new launcher to show (a virus scan of new files can be slow)

struct State {
    std::mutex lock;
    std::mutex stage;           // the stage folder: a clean-up under way, or an update's download
    Status status;
    std::string tag, package_name, package_sha;
    long long package_size = 0;
    std::atomic<long long> received{0};
    bool checked = false;
    std::vector<std::string> arguments;
};
// Never destroyed: a check's thread may outlive main.
State &state()
{
    static State *s = new State;
    return *s;
}

const char *test_source()
{
    const char *s = getenv("RA2_NATIVE_UPDATE_SOURCE");
    return s && *s ? s : nullptr;
}

struct Version {
    int n[3] = {0, 0, 0};
    bool operator<(Version const &o) const
    {
        for (int i = 0; i < 3; ++i) if (n[i] != o.n[i]) return n[i] < o.n[i];
        return false;
    }
    bool operator==(Version const &o) const { return !(*this < o) && !(o < *this); }
};
// "1.2.3", the whole string.
bool parse_version(std::string const &s, Version &v)
{
    size_t at = 0;
    for (int i = 0; i < 3; ++i) {
        size_t start = at;
        int value = 0;
        while (at < s.size() && isdigit((unsigned char)s[at]) && at - start < 6) value = value * 10 + (s[at++] - '0');
        if (at == start) return false;
        v.n[i] = value;
        if (i < 2 && (at >= s.size() || s[at++] != '.')) return false;
    }
    return at == s.size();
}
// "v1.2.3" or "v1.2.3-preview": the releases' tags.
std::string tag_version(std::string const &tag)
{
    if (tag.empty() || tag[0] != 'v') return "";
    std::string s = tag.substr(1);
    size_t dash = s.find('-');
    if (dash != std::string::npos) {
        if (s.substr(dash) != "-preview") return "";
        s.resize(dash);
    }
    Version v;
    return parse_version(s, v) ? s : "";
}

bool plain_name(std::string const &s)
{
    if (s.empty() || s[0] == '.') return false;
    for (char c : s) if (!isalnum((unsigned char)c) && c != '.' && c != '-' && c != '_') return false;
    return true;
}
std::string from_hex(std::string const &hex)
{
    std::string out;
    if (hex.size() % 2) return out;
    for (size_t i = 0; i < hex.size(); i += 2) {
        if (!isxdigit((unsigned char)hex[i]) || !isxdigit((unsigned char)hex[i + 1])) return "";
        out += (char)strtol(hex.substr(i, 2).c_str(), nullptr, 16);
    }
    return out;
}

// GitHub, or a test's folder: name is "releases.json" or "<tag>/<file>".
std::string fetch(std::string const &name, std::string const &url, std::function<bool(const char *, size_t)> const &sink)
{
    const char *dir = test_source();
    if (!dir) return update_os::get(url, sink);
    std::ifstream in(std::string(dir) + "/" + name, std::ios::binary);
    if (!in) return "no such file in the test's folder";
    std::vector<char> buf(1 << 16);
    while (in.read(buf.data(), (std::streamsize)buf.size()), in.gcount() > 0)
        if (!sink(buf.data(), (size_t)in.gcount())) return "stopped";
    return "";
}
std::string fetch_document(std::string const &name, std::string const &url, std::string &out)
{
    out.clear();
    return fetch(name, url, [&out](const char *p, size_t n) {
        if (out.size() + n > kMaxDocument) return false;
        out.append(p, n);
        return true;
    });
}

// The newest release's tag in GitHub's list. A quote inside a release's own text is escaped there (\"), so
// "tag_name" with plain quotes is always the field.
std::string newest_tag(std::string const &json)
{
    std::string best;
    Version best_version;
    const std::string field = "\"tag_name\"";
    for (size_t at = json.find(field); at != std::string::npos; at = json.find(field, at)) {
        at += field.size();
        while (at < json.size() && (isspace((unsigned char)json[at]) || json[at] == ':')) ++at;
        if (at >= json.size() || json[at] != '"') continue;
        size_t end = json.find('"', ++at);
        if (end == std::string::npos) break;
        std::string tag = json.substr(at, end - at), version = tag_version(tag);
        Version v;
        if (!version.empty() && parse_version(version, v) && (best.empty() || best_version < v)) best = tag, best_version = v;
    }
    return best;
}

// UPDATE.txt: "" and the package's fields, or why it cannot be used.
//   RA2 update 1
//   version 0.1.13
//   file mac-arm64 <sha-256> <bytes> RA2-mac.zip
//   signature <hex of the DER signature over every line above>
std::string read_manifest(std::string const &text, std::string const &version, std::string &name, std::string &sha, long long &size)
{
    size_t at = text.rfind("\nsignature ");
    if (at == std::string::npos) return "it is not signed";
    std::string signed_part = text.substr(0, at + 1), hex = text.substr(at + 11);
    while (!hex.empty() && isspace((unsigned char)hex.back())) hex.pop_back();
    const char *test_key = test_source() ? getenv("RA2_NATIVE_UPDATE_KEY") : nullptr;
    std::string point = from_hex(test_key && *test_key ? test_key : kKey), signature = from_hex(hex);
    if (point.size() != 65 || signature.empty() || signature.size() > 80 || !update_os::verify(point, signature, signed_part))
        return "its signature does not verify";
    if (signed_part.compare(0, 13, "RA2 update 1\n") != 0) return "it is of another kind";
    bool version_ok = false;
    for (size_t line_at = 0; line_at < signed_part.size();) {
        size_t end = signed_part.find('\n', line_at);
        std::string line = signed_part.substr(line_at, end - line_at);
        line_at = end + 1;
        if (line == "version " + version) version_ok = true;
        char package[32], digest[65], file[128];
        long long bytes = 0;
        if (sscanf(line.c_str(), "file %31s %64s %lld %127s", package, digest, &bytes, file) == 4 && !strcmp(package, update_os::package())) {
            if (strlen(digest) != 64 || from_hex(digest).size() != 32 || bytes <= 0 || bytes > kMaxPackage || !plain_name(file))
                return "its line for this system is malformed";
            sha = digest, size = bytes, name = file;
        }
    }
    if (!version_ok) return "it is another version's";
    if (name.empty()) return "it has no package for this system";
    return "";
}

// ---- where this copy is ----------------------------------------------------------------
#if !UPDATE_NOTICE_ONLY && !UPDATE_BY_SYSTEM
std::string executable()
{
#ifdef _WIN32
    char buf[MAX_PATH * 2];
    DWORD n = GetModuleFileNameA(nullptr, buf, sizeof buf);
    return n > 0 && n < sizeof buf ? std::string(buf, n) : "";
#elif defined(__APPLE__)
    char buf[4096], real[PATH_MAX];
    uint32_t size = sizeof buf;
    if (_NSGetExecutablePath(buf, &size) != 0) return "";
    return realpath(buf, real) ? real : buf;
#else
    char buf[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
    return n > 0 ? std::string(buf, (size_t)n) : "";
#endif
}
#endif

struct Place {
    fs::path target;    // what is replaced: the Mac's .app, elsewhere the program's folder
    fs::path program;   // the program inside it, relative
    fs::path stage;     // the download, the new files and the old ones, on the same volume
    std::string problem;
};
// Whether files can be made in a folder (a try: Windows' rights are not in its attributes).
bool writable(fs::path const &folder)
{
    fs::path probe = folder / ".ra2-update-probe";
    FILE *f = fopen(probe.string().c_str(), "wb");
    if (!f) return false;
    fclose(f);
    std::error_code ec;
    fs::remove(probe, ec);
    return true;
}
Place find_place()
{
    Place p;
#if UPDATE_NOTICE_ONLY
    p.problem = "Install it the way you installed this one.";
#elif UPDATE_BY_SYSTEM
    const char *internal = SDL_GetAndroidInternalStoragePath();
    if (!internal || !*internal) p.problem = "The app's storage is not available.";
    else p.stage = fs::path(internal) / "RA2Native" / "Update";
#else
    fs::path exe = executable();
#if defined(__APPLE__)
    fs::path app = exe.parent_path().parent_path().parent_path();
    if (app.extension() != ".app" || exe.parent_path().filename() != "MacOS") {
        p.problem = "This copy is not the RA2 app.";
        return p;
    }
    if (app.string().find("/AppTranslocation/") != std::string::npos) {
        p.problem = "Move RA2 to the Applications folder first, then RA2 can update itself.";
        return p;
    }
    p.target = app;
    p.program = fs::path("Contents") / "MacOS" / exe.filename();
    p.stage = app.parent_path() / (".ra2-update-" + app.stem().string());
    bool ok = writable(app.parent_path()) && access(app.c_str(), W_OK) == 0;
#else
    p.target = exe.parent_path();
    p.program = exe.filename();
    p.stage = p.target / ".ra2-update";
    std::error_code ec;
    if (!fs::exists(p.target / "licenses" / "SOURCE.txt", ec)) {     // (a build folder)
        p.problem = "This copy is not a release's folder.";
        return p;
    }
    bool ok = writable(p.target);
#endif
    if (!ok) p.problem = "RA2 may not change the folder it is in, so it cannot update itself there.";
#endif
    return p;
}

std::string megabytes(long long n) { return std::to_string((n + (1 << 20) - 1) >> 20) + " MB"; }

// ---- the threads -----------------------------------------------------------------------
void check_thread()
{
    std::string json, why = fetch_document("releases.json", kReleases, json);
    if (!why.empty()) {
        fprintf(stderr, "update: not checked: %s\n", why.c_str());
        return;
    }
    std::string tag = newest_tag(json), version = tag_version(tag);
    Version newest, mine;
    if (version.empty() || !parse_version(version, newest) || !parse_version(current_version(), mine)) {
        fprintf(stderr, "update: no release found in the answer\n");
        return;
    }
    if (!(mine < newest)) {
        fprintf(stderr, "update: %s is the newest version (released: %s)\n", current_version(), version.c_str());
        return;
    }
    Status s;
    s.phase = Phase::available;
    s.version = version;
    std::string name, sha;
    long long size = 0;
    s.note = find_place().problem;
    if (s.note.empty()) {
        std::string text;
        why = fetch_document(tag + "/UPDATE.txt", kDownload + tag + "/UPDATE.txt", text);
        if (why.empty()) why = read_manifest(text, version, name, sha, size);
        if (why.empty()) s.can_install = true;
        else fprintf(stderr, "update: %s's UPDATE.txt cannot be used: %s\n", version.c_str(), why.c_str());
    }
    fprintf(stderr, "update: %s is available (this is %s)%s%s\n", version.c_str(), current_version(),
            s.can_install ? "" : ": the release's page only. ", s.note.c_str());
    State &st = state();
    std::lock_guard<std::mutex> hold(st.lock);
    st.status = s;
    st.tag = tag;
    st.package_name = name, st.package_sha = sha, st.package_size = size;
}

std::string download(Place const &place, std::string const &tag, std::string const &name, std::string const &sha, long long size)
{
    State &st = state();
    std::error_code ec;
    fs::remove_all(place.stage, ec);
    if (!fs::create_directories(place.stage, ec) && ec) return "its folder could not be made (" + ec.message() + ")";
    long long need = size * 6;      // the package, its files, and some room
    fs::space_info room = fs::space(place.stage, ec);
    if (!ec && room.available != (uintmax_t)-1 && (long long)room.available < need)
        return "the disk is too full: " + megabytes(need) + " are needed";
    std::string path = (place.stage / name).string();
    FILE *f = fopen(path.c_str(), "wb");
    if (!f) return "the download could not be saved (" + std::string(strerror(errno)) + ")";
    ra2build::Sha256 digest;
    bool saved = true, too_long = false;
    std::string why = fetch(tag + "/" + name, kDownload + tag + "/" + name, [&](const char *p, size_t n) {
        if (st.received + (long long)n > size) return too_long = true, false;
        digest.update((const unsigned char *)p, n);
        if (fwrite(p, 1, n, f) != n) return saved = false, false;
        st.received += (long long)n;
        return true;
    });
    if (fclose(f) != 0) saved = false;
    if (!saved) return "the download could not be saved (is the disk full?)";
    if (too_long) return "the download is not the file the release names";
    if (!why.empty()) return "the download stopped (" + why + ")";
    if (st.received != size) return "the download is incomplete";
    char hex[65];
    digest.hex(hex);
    if (sha != hex) return "the download is damaged";
    fprintf(stderr, "update: %s downloaded and checked (%lld bytes)\n", name.c_str(), size);
#if !UPDATE_BY_SYSTEM && !UPDATE_NOTICE_ONLY
    fs::path fresh = place.stage / "new";
    fs::create_directories(fresh, ec);
    why = update_os::unpack(path, fresh.string());
    if (!why.empty()) return "it could not be unpacked (" + why + ")";
#if defined(__APPLE__)
    if (!fs::is_regular_file(fresh / "RA2.app" / "Contents" / "MacOS" / "RA2", ec)) return "the package has no RA2.app";
#else
    if (!fs::is_regular_file(fresh / "RA2" / place.program, ec)) return "the package has no " + place.program.string();
#endif
    fs::remove(path, ec);
#endif
    return "";
}

void update_thread()
{
    State &st = state();
    std::string tag, name, sha;
    long long size;
    {
        std::lock_guard<std::mutex> hold(st.lock);
        tag = st.tag, name = st.package_name, sha = st.package_sha, size = st.package_size;
    }
    std::lock_guard<std::mutex> stage(st.stage);
    Place place = find_place();
    std::string why = place.problem.empty() ? download(place, tag, name, sha, size) : place.problem;
    std::error_code ec;
    if (!why.empty() && !place.stage.empty()) fs::remove_all(place.stage, ec);
    fprintf(stderr, "update: %s\n", why.empty() ? "ready" : why.c_str());
    std::lock_guard<std::mutex> hold(st.lock);
    st.status.phase = why.empty() ? Phase::ready : Phase::available;
    st.status.note = why.empty() ? "" : "The update did not work: " + why + ".";
}

// ---- the new files in the old ones' place ----------------------------------------------
#if !UPDATE_BY_SYSTEM && !UPDATE_NOTICE_ONLY
// A rename that a virus scanner's short hold on a new file does not stop (Windows).
bool move_file(fs::path const &from, fs::path const &to, std::string &why)
{
    std::error_code ec;
    for (int i = 0; i < 20; ++i) {
        fs::rename(from, to, ec);
        if (!ec) return true;
#ifndef _WIN32
        break;
#endif
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    why = to.filename().string() + ": " + ec.message();
    return false;
}

struct Swap {
    Place place;
#if defined(__APPLE__)
    // The whole app at once: the two folders change places (nothing in between a power cut could leave).
    bool done = false;
    fs::path fresh() const { return place.stage / "new" / "RA2.app"; }
    bool exchange(std::string &why)
    {
        if (renamex_np(fresh().c_str(), place.target.c_str(), RENAME_SWAP) == 0) return true;
        fs::path aside = place.stage / "aside.app";     // (a volume without the exchange)
        std::string ignored;
        if (!move_file(place.target, aside, why)) return false;
        if (move_file(fresh(), place.target, why)) return move_file(aside, fresh(), ignored);
        move_file(aside, place.target, ignored);
        return false;
    }
    bool go(std::string &why) { return done = exchange(why); }
    void back()
    {
        std::string why;
        if (done && !exchange(why)) fprintf(stderr, "update: the old version could not be put back: %s\n", why.c_str());
        done = false;
    }
#else
    // File by file, the program last: the player's other files in the folder stay. A running program's file can be
    // renamed on Windows, not replaced or deleted.
    struct Moved { fs::path file; bool had_old; };
    std::vector<Moved> moved;
    bool go(std::string &why)
    {
        fs::path fresh = place.stage / "new" / "RA2", old = place.stage / "old";
        std::vector<fs::path> files;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(fresh, ec), end; !ec && it != end; it.increment(ec))
            if (it->is_regular_file()) {
                fs::path file = it->path().lexically_relative(fresh);
                if (file != place.program) files.push_back(file);
            }
        if (ec) return why = ec.message(), false;
        files.push_back(place.program);
        for (fs::path const &file : files) {
            fs::create_directories((place.target / file).parent_path(), ec);
            fs::create_directories((old / file).parent_path(), ec);
            bool had = fs::exists(place.target / file, ec);
            if (had && !move_file(place.target / file, old / file, why)) return false;
            moved.push_back({file, had});
            if (!move_file(fresh / file, place.target / file, why)) return false;
        }
        return true;
    }
    void back()
    {
        fs::path old = place.stage / "old", refused = place.stage / "refused";
        std::string why;
        for (size_t i = moved.size(); i-- > 0;) {
            Moved const &m = moved[i];
            std::error_code ec;
            fs::create_directories((refused / m.file).parent_path(), ec);
            if (fs::exists(place.target / m.file, ec)) move_file(place.target / m.file, refused / m.file, why);
            if (m.had_old && !move_file(old / m.file, place.target / m.file, why))
                fprintf(stderr, "update: the old version could not be put back: %s\n", why.c_str());
        }
        moved.clear();
    }
#endif
};

// ---- the new version's process ---------------------------------------------------------
struct Child {
#ifdef _WIN32
    HANDLE process = nullptr;
    static std::string quoted(std::string const &a)     // as CommandLineToArgvW reads it
    {
        std::string out = "\"";
        size_t slashes = 0;
        for (char c : a) {
            if (c == '\\') { ++slashes; continue; }
            out.append(c == '"' ? slashes * 2 + 1 : slashes, '\\');
            slashes = 0;
            out += c;
        }
        return out.append(slashes * 2, '\\') + "\"";
    }
    bool start(std::string const &program, std::vector<std::string> const &args)
    {
        std::string line = quoted(program);
        for (std::string const &a : args) line += " " + quoted(a);
        STARTUPINFOA si = {};
        si.cb = sizeof si;
        PROCESS_INFORMATION pi = {};
        if (!CreateProcessA(program.c_str(), &line[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return false;
        CloseHandle(pi.hThread);
        process = pi.hProcess;
        return true;
    }
    bool running() { return process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT; }
    void end()
    {
        if (!process) return;
        if (running()) TerminateProcess(process, 1);
        WaitForSingleObject(process, 5000);
        CloseHandle(process);
        process = nullptr;
    }
#else
    pid_t pid = -1;
    bool start(std::string const &program, std::vector<std::string> const &args)
    {
        std::vector<char *> argv = {const_cast<char *>(program.c_str())};
        for (std::string const &a : args) argv.push_back(const_cast<char *>(a.c_str()));
        argv.push_back(nullptr);
        pid = fork();
        if (pid == 0) {
            setsid();       // not ended with this process's session
            execv(program.c_str(), argv.data());
            _exit(127);
        }
        return pid > 0;
    }
    bool running() { return pid > 0 && (waitpid(pid, nullptr, WNOHANG) == 0 || (pid = -1, false)); }
    void end()
    {
        if (!running()) return;
        kill(pid, SIGKILL);
        waitpid(pid, nullptr, 0);
        pid = -1;
    }
#endif
};
#endif

void set_environment(const char *name, const char *value)
{
#ifdef _WIN32
    _putenv_s(name, value);     // (the process's environment too, which a new process inherits)
#else
    if (*value) setenv(name, value, 1);
    else unsetenv(name);
#endif
}
const char *kReady = "RA2_NATIVE_UPDATE_READY";

// What an update left behind goes. After an update the old version is still there for a moment: it takes the ready
// file away once it has seen it, and Windows cannot delete its files until it has ended.
void clean_up(fs::path stage, fs::path ready)
{
    std::lock_guard<std::mutex> hold(state().stage);
    std::error_code ready_ec;
    for (int i = 0; i < 300 && !ready.empty() && fs::exists(ready, ready_ec); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    for (int i = 0; i < 40; ++i) {
        std::error_code ec;
        fs::remove_all(stage, ec);
        if (!fs::exists(stage, ec)) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
}

}  // namespace

const char *current_version()
{
    const char *v = test_source() ? getenv("RA2_NATIVE_UPDATE_CURRENT") : nullptr;
    return v && *v ? v : RA2_APP_VERSION;
}

void set_arguments(int argc, char **argv)
{
    for (int i = 1; i < argc; ++i)
        if (strcmp(argv[i], "--launcher") && strncmp(argv[i], "--game=", 7)) state().arguments.push_back(argv[i]);
}

void launcher_shown()
{
    static bool once = false;
    if (once) return;
    once = true;
    const char *ready = getenv(kReady);
    std::string path = ready ? ready : "";
    if (!path.empty()) {
        set_environment(kReady, "");
        if (FILE *f = fopen(path.c_str(), "wb")) fclose(f);
        fprintf(stderr, "update: %s started after the update\n", current_version());
    }
    Place place = find_place();
    std::error_code ec;
    if (!place.stage.empty() && fs::exists(place.stage, ec)) std::thread(clean_up, place.stage, fs::path(path)).detach();
}

void check()
{
    State &st = state();
    {
        std::lock_guard<std::mutex> hold(st.lock);
        if (st.checked) return;
        st.checked = true;
    }
    std::thread(check_thread).detach();
}

Status status()
{
    State &st = state();
    std::lock_guard<std::mutex> hold(st.lock);
    if (st.status.phase == Phase::downloading && st.package_size > 0) st.status.percent = (int)(st.received * 100 / st.package_size);
    if (st.status.phase == Phase::confirming) {
        std::string why;
        if (update_os::install_answer(why)) {
            st.status.phase = Phase::available;
            st.status.note = why;
        }
    }
    return st.status;
}

std::string page_url()
{
    State &st = state();
    std::lock_guard<std::mutex> hold(st.lock);
    return kPage + st.tag;
}

void start()
{
    State &st = state();
    std::lock_guard<std::mutex> hold(st.lock);
    if (st.status.phase != Phase::available || !st.status.can_install) return;
    st.status.phase = Phase::downloading;
    st.status.percent = 0;
    st.status.note.clear();
    st.received = 0;
    std::thread(update_thread).detach();
}

bool replace(void (*pump)(void *), void *user)
{
    State &st = state();
    std::string why;
    Place place = find_place();
#if UPDATE_BY_SYSTEM
    (void)pump, (void)user;
    why = update_os::install_package((place.stage / st.package_name).string());
    std::lock_guard<std::mutex> hold(st.lock);
    st.status.phase = why.empty() ? Phase::confirming : Phase::available;
    if (!why.empty()) st.status.note = "The update did not work: " + why + ".";
    return false;
#elif UPDATE_NOTICE_ONLY
    (void)pump, (void)user;
    return false;
#else
    Swap swap;
    swap.place = place;
    bool shown = false;
    std::error_code ec;
    if (!swap.go(why)) {
        why = "the new files could not be put in place (" + why + ")";
    } else {
        fs::path ready = place.stage / "ready";
        fs::remove(ready, ec);
        set_environment(kReady, ready.string().c_str());
        if (test_source()) {        // a test's new version has a script of its own, never this one's Update again
            const char *then = getenv("RA2_NATIVE_UPDATE_THEN");
            std::string script = then && *then ? then : "quit";
            set_environment("RA2_NATIVE_LAUNCHER_INPUT", script.c_str());
        }
        std::vector<std::string> args = {"--launcher"};
        args.insert(args.end(), st.arguments.begin(), st.arguments.end());
        fs::path program = place.target / place.program;
#if defined(__APPLE__)
        if (!fs::exists(program, ec)) program = place.target / "Contents" / "MacOS" / "RA2";
#endif
        Child child;
        if (child.start(program.string(), args)) {
            auto until = std::chrono::steady_clock::now() + std::chrono::seconds(kStartSeconds);
            bool running = true;
            while (!(shown = fs::exists(ready, ec)) && running && std::chrono::steady_clock::now() < until) {
                pump(user);
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                running = child.running();
            }
            if (!shown) shown = fs::exists(ready, ec);
            if (!shown) child.end();
        }
        set_environment(kReady, "");
        why = "the new version did not start, so RA2 went back to " + std::string(current_version());
    }
    if (shown) {
        fprintf(stderr, "update: the new version is on the screen: this one ends\n");
        fs::remove(place.stage / "ready", ec);      // seen: the new version may clean up
#ifndef _WIN32
        fs::remove_all(place.stage, ec);
#endif
        return true;
    }
    swap.back();
    fs::remove_all(place.stage, ec);
    fprintf(stderr, "update: %s\n", why.c_str());
    std::lock_guard<std::mutex> hold(st.lock);
    st.status.phase = Phase::available;
    st.status.note = "The update did not work: " + why + ".";
    return false;
#endif
}

}  // namespace updater
