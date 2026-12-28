// SPDX-License-Identifier: GPL-3.0-or-later
// The updater's system services on Windows (platform/sdl/update_os.hpp): WinHTTP, CNG (bcrypt), and a reader of the
// release's own .zip (vendor/zlib inflates it).
#include "../sdl/update_os.hpp"

#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <filesystem>
#include <vector>
#include <zlib.h>

namespace {

std::wstring wide(std::string const &s) { return std::wstring(s.begin(), s.end()); }     // (URLs: plain ASCII)

struct Handle {
    HINTERNET h = nullptr;
    ~Handle() { if (h) WinHttpCloseHandle(h); }
};
std::string http_error(const char *what)
{
    DWORD e = GetLastError();
    if (e == ERROR_WINHTTP_NAME_NOT_RESOLVED || e == ERROR_WINHTTP_CANNOT_CONNECT) return "no connection";
    if (e == ERROR_WINHTTP_TIMEOUT) return "the server did not answer in time";
    if (e == ERROR_WINHTTP_SECURE_FAILURE) return "the server's certificate was refused";
    return std::string(what) + ": error " + std::to_string((unsigned long)e);
}

// One INTEGER of a DER signature as 32 big-endian bytes.
bool der_integer(std::string const &der, size_t &at, unsigned char out[32])
{
    if (at + 2 > der.size() || der[at] != 2) return false;
    size_t n = (unsigned char)der[at + 1];
    at += 2;
    if (n == 0 || n > 33 || at + n > der.size()) return false;
    const unsigned char *p = (const unsigned char *)der.data() + at;
    at += n;
    while (n > 0 && *p == 0) ++p, --n;
    if (n > 32) return false;
    memset(out, 0, 32);
    memcpy(out + 32 - n, p, n);
    return true;
}

uint32_t le(std::vector<unsigned char> const &d, size_t at, int bytes)
{
    uint32_t v = 0;
    for (int i = 0; i < bytes; ++i) v |= (uint32_t)d[at + i] << (8 * i);
    return v;
}

}  // namespace

namespace update_os {

const char *package() { return "windows-x64"; }

std::string get(std::string const &url, std::function<bool(const char *, size_t)> const &sink)
{
    const std::string scheme = "https://";
    if (url.compare(0, scheme.size(), scheme) != 0) return "not an HTTPS address";
    size_t slash = url.find('/', scheme.size());
    if (slash == std::string::npos) return "not an address";
    std::string host = url.substr(scheme.size(), slash - scheme.size()), path = url.substr(slash);
    Handle session, connection, request;
    session.h = WinHttpOpen(L"RA2-updater", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session.h) session.h = WinHttpOpen(L"RA2-updater", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session.h) return http_error("WinHTTP");
    WinHttpSetTimeouts(session.h, 20000, 20000, 20000, 20000);
    connection.h = WinHttpConnect(session.h, wide(host).c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!connection.h) return http_error("connecting");
    // Redirects are followed, never from HTTPS to HTTP (WinHTTP's default policy).
    request.h = WinHttpOpenRequest(connection.h, L"GET", wide(path).c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!request.h) return http_error("the request");
    if (!WinHttpSendRequest(request.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.h, nullptr))
        return http_error("the request");
    DWORD code = 0, size = sizeof code;
    if (!WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &size, WINHTTP_NO_HEADER_INDEX))
        return http_error("the answer");
    if (code != 200) return "the server answered " + std::to_string((unsigned long)code);
    std::vector<char> buf(1 << 16);
    for (;;) {
        DWORD n = 0;
        if (!WinHttpReadData(request.h, buf.data(), (DWORD)buf.size(), &n)) return http_error("reading");
        if (n == 0) return "";
        if (!sink(buf.data(), n)) return "stopped";
    }
}

bool verify(std::string const &point, std::string const &signature, std::string const &data)
{
    // The DER signature's two numbers, as CNG takes them: 32 bytes each.
    unsigned char rs[64], digest[32];
    size_t at = 2;
    if (point.size() != 65 || point[0] != 4 || signature.size() < 8 || signature[0] != 0x30 ||
        (size_t)(unsigned char)signature[1] != signature.size() - 2 || !der_integer(signature, at, rs) ||
        !der_integer(signature, at, rs + 32) || at != signature.size())
        return false;
    BCRYPT_ALG_HANDLE sha = nullptr, ec = nullptr;
    BCRYPT_KEY_HANDLE key = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::vector<unsigned char> blob(sizeof(BCRYPT_ECCKEY_BLOB) + 64);
    BCRYPT_ECCKEY_BLOB head = {BCRYPT_ECDSA_PUBLIC_P256_MAGIC, 32};
    memcpy(blob.data(), &head, sizeof head);
    memcpy(blob.data() + sizeof head, point.data() + 1, 64);
    bool ok = BCryptOpenAlgorithmProvider(&sha, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 &&
              BCryptCreateHash(sha, &hash, nullptr, 0, nullptr, 0, 0) == 0 &&
              BCryptHashData(hash, (PUCHAR)data.data(), (ULONG)data.size(), 0) == 0 &&
              BCryptFinishHash(hash, digest, sizeof digest, 0) == 0 &&
              BCryptOpenAlgorithmProvider(&ec, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0) == 0 &&
              BCryptImportKeyPair(ec, nullptr, BCRYPT_ECCPUBLIC_BLOB, &key, blob.data(), (ULONG)blob.size(), 0) == 0 &&
              BCryptVerifySignature(key, nullptr, digest, sizeof digest, rs, sizeof rs, 0) == 0;
    if (key) BCryptDestroyKey(key);
    if (ec) BCryptCloseAlgorithmProvider(ec, 0);
    if (hash) BCryptDestroyHash(hash);
    if (sha) BCryptCloseAlgorithmProvider(sha, 0);
    return ok;
}

// The release's .zip (packaging/make_release.sh; its SHA-256 has been checked): by its central directory, stored or
// deflated files, plain names, no encryption, no zip64.
std::string unpack(std::string const &archive, std::string const &folder)
{
    FILE *f = fopen(archive.c_str(), "rb");
    if (!f) return "it cannot be opened";
    std::vector<unsigned char> d;
    std::vector<unsigned char> buf(1 << 16);
    for (size_t n; (n = fread(buf.data(), 1, buf.size(), f)) > 0;) d.insert(d.end(), buf.begin(), buf.begin() + n);
    fclose(f);
    if (d.size() < 22) return "it is not a .zip";
    size_t end = d.size() - 22;
    while (end > 0 && le(d, end, 4) != 0x06054b50) --end;
    if (le(d, end, 4) != 0x06054b50) return "it is not a .zip";
    size_t count = le(d, end + 10, 2), at = le(d, end + 16, 4);
    for (size_t i = 0; i < count; ++i) {
        if (at + 46 > d.size() || le(d, at, 4) != 0x02014b50) return "its list is damaged";
        uint32_t flags = le(d, at + 8, 2), method = le(d, at + 10, 2), crc = le(d, at + 16, 4), packed = le(d, at + 20, 4),
                 size = le(d, at + 24, 4), name_size = le(d, at + 28, 2), start = le(d, at + 42, 4);
        size_t next = at + 46 + name_size + le(d, at + 30, 2) + le(d, at + 32, 2);
        if (next > d.size() || (flags & 1) || size > 512u << 20) return "an entry is damaged";
        std::string name((const char *)d.data() + at + 46, name_size);
        at = next;
        if (name.empty() || name[0] == '/' || name.find("..") != std::string::npos || name.find_first_of("\\:") != std::string::npos)
            return "a file's name is not allowed";
        std::error_code ec;
        std::filesystem::path out = std::filesystem::path(folder) / name;
        if (name.back() == '/') {
            std::filesystem::create_directories(out, ec);
            continue;
        }
        std::filesystem::create_directories(out.parent_path(), ec);
        if ((size_t)start + 30 > d.size() || le(d, start, 4) != 0x04034b50) return "an entry is damaged";
        size_t from = (size_t)start + 30 + le(d, start + 26, 2) + le(d, start + 28, 2);
        if (from + packed > d.size()) return "an entry is damaged";
        std::vector<unsigned char> data(size);
        if (method == 0) {
            if (packed != size) return "an entry is damaged";
            if (size) memcpy(data.data(), d.data() + from, size);
        } else if (method == 8) {
            z_stream z = {};
            z.next_in = d.data() + from, z.avail_in = packed;
            unsigned char none;
            z.next_out = size ? data.data() : &none, z.avail_out = size;
            if (inflateInit2(&z, -MAX_WBITS) != Z_OK) return "zlib did not start";
            int r = inflate(&z, Z_FINISH);
            uLong got = z.total_out;
            inflateEnd(&z);
            if (r != Z_STREAM_END || got != size) return "an entry is damaged";
        } else {
            return "an entry is packed in an unknown way";
        }
        if (crc32(crc32(0, nullptr, 0), data.data(), size) != crc) return "an entry is damaged";
        FILE *o = fopen(out.string().c_str(), "wb");
        bool saved = o && fwrite(data.data(), 1, size, o) == size;
        if (o && fclose(o) != 0) saved = false;
        if (!saved) return "a file could not be saved: is the disk full?";
    }
    return "";
}

std::string install_package(std::string const &) { return "not on this system"; }
int install_answer(std::string &) { return 0; }

}  // namespace update_os
