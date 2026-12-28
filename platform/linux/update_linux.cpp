// SPDX-License-Identifier: GPL-3.0-or-later
// The updater's system services on Linux (platform/sdl/update_os.hpp): the system's libcurl and libcrypto (OpenSSL),
// loaded when they are there, so RA2 starts without them; then the launcher shows no notice, or only the release's
// page. tar unpacks.
#include "../sdl/update_os.hpp"

#include <dlfcn.h>
#include <spawn.h>
#include <string.h>
#include <sys/wait.h>

extern char **environ;

namespace {

void *open_first(std::initializer_list<const char *> names)
{
    for (const char *n : names) if (void *h = dlopen(n, RTLD_NOW | RTLD_LOCAL)) return h;
    return nullptr;
}

size_t write_piece(char *p, size_t size, size_t count, void *user)
{
    auto const &sink = *(std::function<bool(const char *, size_t)> const *)user;
    return sink(p, size * count) ? size * count : 0;
}

// libcurl's option numbers (curl/curl.h; its ABI keeps them).
enum : int {
    kWriteData = 10001, kUrl = 10002, kUserAgent = 10018, kLowSpeedLimit = 19, kLowSpeedTime = 20, kFailOnError = 45,
    kFollow = 52, kMaxRedirects = 68, kConnectTimeout = 78, kNoSignal = 99, kProtocols = 181, kRedirectProtocols = 182,
    kWriteFunction = 20011
};
constexpr long kHttps = 2;      // CURLPROTO_HTTPS

}  // namespace

namespace update_os {

const char *package()
{
#if defined(__x86_64__)
    return "linux-x64";
#else
    return "";
#endif
}

std::string get(std::string const &url, std::function<bool(const char *, size_t)> const &sink)
{
    static void *lib = open_first({"libcurl.so.4", "libcurl-gnutls.so.4"});
    if (!lib) return "libcurl is not installed";
    auto init = (void *(*)())dlsym(lib, "curl_easy_init");
    auto setopt = (int (*)(void *, int, ...))dlsym(lib, "curl_easy_setopt");
    auto perform = (int (*)(void *))dlsym(lib, "curl_easy_perform");
    auto cleanup = (void (*)(void *))dlsym(lib, "curl_easy_cleanup");
    auto text = (const char *(*)(int))dlsym(lib, "curl_easy_strerror");
    void *c = init && setopt && perform && cleanup && text ? init() : nullptr;
    if (!c) return "libcurl could not be used";
    // HTTPS only, the redirects too; the certificate is checked (libcurl's default).
    bool set = setopt(c, kProtocols, kHttps) == 0 && setopt(c, kRedirectProtocols, kHttps) == 0 &&
               setopt(c, kUrl, url.c_str()) == 0 && setopt(c, kFollow, 1L) == 0 && setopt(c, kMaxRedirects, 5L) == 0 &&
               setopt(c, kFailOnError, 1L) == 0 && setopt(c, kNoSignal, 1L) == 0 && setopt(c, kUserAgent, "RA2-updater") == 0 &&
               setopt(c, kConnectTimeout, 20L) == 0 && setopt(c, kLowSpeedLimit, 1L) == 0 && setopt(c, kLowSpeedTime, 20L) == 0 &&
               setopt(c, kWriteFunction, &write_piece) == 0 && setopt(c, kWriteData, (void *)&sink) == 0;
    int code = set ? perform(c) : -1;
    cleanup(c);
    return code == 0 ? "" : !set ? "libcurl refused an option" : text(code);
}

bool verify(std::string const &point, std::string const &signature, std::string const &data)
{
    static void *lib = open_first({"libcrypto.so.3", "libcrypto.so.4", "libcrypto.so.1.1"});
    if (!lib || point.size() != 65) return false;
    // The point as a SubjectPublicKeyInfo: id-ecPublicKey, prime256v1.
    static const unsigned char head[] = {0x30, 0x59, 0x30, 0x13, 0x06, 0x07, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x02, 0x01, 0x06,
                                         0x08, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x03, 0x01, 0x07, 0x03, 0x42, 0x00};
    std::string spki((const char *)head, sizeof head);
    spki += point;
    auto read_key = (void *(*)(void **, const unsigned char **, long))dlsym(lib, "d2i_PUBKEY");
    auto free_key = (void (*)(void *))dlsym(lib, "EVP_PKEY_free");
    auto context = (void *(*)())dlsym(lib, "EVP_MD_CTX_new");
    auto free_context = (void (*)(void *))dlsym(lib, "EVP_MD_CTX_free");
    auto sha256 = (const void *(*)())dlsym(lib, "EVP_sha256");
    auto init = (int (*)(void *, void **, const void *, void *, void *))dlsym(lib, "EVP_DigestVerifyInit");
    auto check = (int (*)(void *, const unsigned char *, size_t, const unsigned char *, size_t))dlsym(lib, "EVP_DigestVerify");
    if (!read_key || !free_key || !context || !free_context || !sha256 || !init || !check) return false;
    const unsigned char *p = (const unsigned char *)spki.data();
    void *key = read_key(nullptr, &p, (long)spki.size());
    void *ctx = key ? context() : nullptr;
    bool ok = ctx && init(ctx, nullptr, sha256(), nullptr, key) == 1 &&
              check(ctx, (const unsigned char *)signature.data(), signature.size(), (const unsigned char *)data.data(), data.size()) == 1;
    if (ctx) free_context(ctx);
    if (key) free_key(key);
    return ok;
}

std::string unpack(std::string const &archive, std::string const &folder)
{
    const char *argv[] = {"tar", "-xzf", archive.c_str(), "-C", folder.c_str(), "--no-same-owner", nullptr};
    pid_t pid = 0;
    int status = 0;
    if (posix_spawnp(&pid, argv[0], nullptr, nullptr, const_cast<char **>(argv), environ) != 0) return "tar did not start";
    if (waitpid(pid, &status, 0) != pid || !WIFEXITED(status) || WEXITSTATUS(status) != 0) return "tar failed: is the disk full?";
    return "";
}

std::string install_package(std::string const &) { return "not on this system"; }
int install_answer(std::string &) { return 0; }

}  // namespace update_os
