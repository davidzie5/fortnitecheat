/**
 * license.cpp - license gate for fnware.exe (WinINet + offline HMAC fallback).
 */
#include "../include/core/license.hpp"

#include <windows.h>
#include <wininet.h>
#include <shlobj.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <vector>

#include "../include/core/sha256.h"

namespace fnlic {
namespace {

constexpr const char* kAlphabet = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
constexpr uint64_t   kFarFuture = 4102444800ULL;

std::mutex   g_mutex;
Status       g_status;
std::string  g_endpoint = kDefaultEndpoint;
std::string  g_cachedKey;

std::string dir() {
    wchar_t buffer[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buffer))) {
        std::wstring w(buffer);
        w += L"\\fnware";
        CreateDirectoryW(w.c_str(), nullptr);
        std::string out;
        out.resize(w.size());
        WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), out.data(), (int)out.size(),
                            nullptr, nullptr);
        return out;
    }
    return ".";
}

std::string cachePath() { return dir() + "\\license.dat"; }
std::string iniPath() { return dir() + "\\license.ini"; }
std::string ownerPath() { return dir() + "\\owner.key"; }

// Operator's machine, measured with the same FNV-1a fingerprint used by the
// license client. A token file lets the owner move to another PC if needed.
constexpr uint32_t kOwnerMachineHash = 0xEEA130C2u;
constexpr const char* kOwnerToken = "FNWARE-OWNER-2026";

uint32_t fnv1a(const std::string& text) {
    uint32_t hash = 2166136261u;
    for (unsigned char ch : text) {
        hash ^= ch;
        hash *= 16777619u;
    }
    return hash ? hash : 0xA5A5A5A5u;
}

uint32_t machineHash() {
    std::string seed;
    DWORD serial = 0;
    if (GetVolumeInformationW(L"C:\\", nullptr, 0, &serial, nullptr, nullptr, nullptr, 0)) {
        char buffer[16];
        std::snprintf(buffer, sizeof(buffer), "%08X", serial);
        seed += buffer;
    }
    wchar_t name[MAX_COMPUTERNAME_LENGTH + 1]{};
    DWORD length = static_cast<DWORD>(std::size(name));
    if (GetComputerNameW(name, &length)) {
        std::string narrow;
        narrow.resize(length);
        WideCharToMultiByte(CP_UTF8, 0, name, static_cast<int>(length), narrow.data(),
                            static_cast<int>(narrow.size()), nullptr, nullptr);
        seed += narrow;
    }
    if (const char* user = std::getenv("USERNAME")) seed += user;
    return fnv1a(seed);
}

uint64_t unixNow() { return static_cast<uint64_t>(std::time(nullptr)); }

std::string normalize(const std::string& raw) {
    std::string out;
    for (unsigned char ch : raw) {
        if (!std::isalnum(ch)) continue;
        out.push_back(static_cast<char>(std::toupper(ch)));
    }
    return out;
}

int symbolValue(char c) {
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (c >= '0' && c <= '9') return c - '0';
    if (c == 'I' || c == 'L') return 1;
    if (c == 'O') return 0;
    const char* p = std::strchr(kAlphabet, c);
    return p ? static_cast<int>(p - kAlphabet) : -1;
}

bool decodeBase32(const std::string& text, std::vector<uint8_t>& out) {
    uint64_t acc = 0;
    int bits = 0;
    out.clear();
    for (char c : text) {
        const int v = symbolValue(c);
        if (v < 0) return false;
        acc = (acc << 5) | static_cast<uint64_t>(v);
        bits += 5;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<uint8_t>((acc >> bits) & 0xFF));
            acc &= bits ? ((1ULL << bits) - 1) : 0ULL;
        }
    }
    return out.size() == 25 && bits == 0;
}

uint64_t readU64(const std::vector<uint8_t>& b, size_t at) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; --i) v = (v << 8) | b[at + static_cast<size_t>(i)];
    return v;
}

uint32_t readU32(const std::vector<uint8_t>& b, size_t at) {
    return static_cast<uint32_t>(b[at]) | (static_cast<uint32_t>(b[at + 1]) << 8) |
           (static_cast<uint32_t>(b[at + 2]) << 16) | (static_cast<uint32_t>(b[at + 3]) << 24);
}

bool jsonBool(const std::string& j, const char* name, bool& out) {
    const std::string key = std::string("\"") + name + "\"";
    size_t p = j.find(key);
    if (p == std::string::npos) return false;
    p = j.find(':', p + key.size());
    if (p == std::string::npos) return false;
    ++p;
    while (p < j.size() && std::isspace(static_cast<unsigned char>(j[p]))) ++p;
    if (j.compare(p, 4, "true") == 0) { out = true; return true; }
    if (j.compare(p, 5, "false") == 0) { out = false; return true; }
    return false;
}

bool jsonInt(const std::string& j, const char* name, long long& out) {
    const std::string key = std::string("\"") + name + "\"";
    size_t p = j.find(key);
    if (p == std::string::npos) return false;
    p = j.find(':', p + key.size());
    if (p == std::string::npos) return false;
    ++p;
    while (p < j.size() && std::isspace(static_cast<unsigned char>(j[p]))) ++p;
    char* end = nullptr;
    const long long value = std::strtoll(j.c_str() + p, &end, 10);
    if (end == j.c_str() + p) return false;
    out = value;
    return true;
}

bool jsonString(const std::string& j, const char* name, std::string& out) {
    const std::string key = std::string("\"") + name + "\"";
    size_t p = j.find(key);
    if (p == std::string::npos) return false;
    p = j.find(':', p + key.size());
    if (p == std::string::npos) return false;
    ++p;
    while (p < j.size() && std::isspace(static_cast<unsigned char>(j[p]))) ++p;
    if (p >= j.size() || j[p] != '"') return false;
    ++p;
    out.clear();
    for (; p < j.size() && j[p] != '"'; ++p) {
        if (j[p] == '\\' && p + 1 < j.size()) ++p;
        out.push_back(j[p]);
    }
    return true;
}

bool parseEndpoint(const std::string& url, std::string& host, int& port, std::string& path) {
    const size_t scheme = url.find("://");
    if (scheme == std::string::npos || url.compare(0, scheme, "http") != 0) return false;
    std::string rest = url.substr(scheme + 3);
    const size_t slash = rest.find('/');
    const std::string authority = (slash == std::string::npos) ? rest : rest.substr(0, slash);
    path = (slash == std::string::npos) ? "/api/validate" : rest.substr(slash);
    const size_t colon = authority.rfind(':');
    if (colon != std::string::npos) {
        host = authority.substr(0, colon);
        port = std::atoi(authority.c_str() + colon + 1);
    } else {
        host = authority;
        port = 80;
    }
    return !host.empty() && port > 0 && port <= 65535;
}

/// @return false when the server could not be reached at all.
bool postValidate(const std::string& key, Status& out) {
    std::string host;
    int port = 0;
    std::string path;
    if (!parseEndpoint(g_endpoint, host, port, path)) return false;

    HINTERNET session = InternetOpenA("fnware-lic/1.0", INTERNET_OPEN_TYPE_DIRECT,
                                      nullptr, nullptr, 0);
    if (!session) return false;
    DWORD timeout = 4000;
    InternetSetOptionA(session, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
    InternetSetOptionA(session, INTERNET_OPTION_SEND_TIMEOUT, &timeout, sizeof(timeout));
    InternetSetOptionA(session, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));

    bool reached = false;
    HINTERNET connection = InternetConnectA(session, host.c_str(), static_cast<INTERNET_PORT>(port),
                                            nullptr, nullptr, INTERNET_SERVICE_HTTP, 0, 0);
    if (connection) {
        const char* accept[] = { "application/json", nullptr };
        HINTERNET request = HttpOpenRequestA(connection, "POST", path.c_str(), nullptr,
                                             nullptr, accept,
                                             INTERNET_FLAG_NO_CACHE_WRITE |
                                             INTERNET_FLAG_RELOAD, 0);
        if (request) {
            const std::string body = "{\"key\":\"" + key + "\"}";
            if (HttpSendRequestA(request, "Content-Type: application/json\r\n",
                                 static_cast<DWORD>(-1), const_cast<char*>(body.data()),
                                 static_cast<DWORD>(body.size()))) {
                std::string response;
                char buffer[1024];
                DWORD read = 0;
                while (InternetReadFile(request, buffer, sizeof(buffer), &read) && read > 0) {
                    response.append(buffer, read);
                }
                reached = true;
                bool ok = false, authoritative = false;
                long long tier = 0, expires = 0;
                std::string message;
                if (jsonBool(response, "ok", ok) &&
                    jsonBool(response, "authoritative", authoritative) &&
                    jsonInt(response, "tier", tier) &&
                    jsonInt(response, "expires", expires)) {
                    jsonString(response, "message", message);
                    out.active = ok;
                    out.authoritative = authoritative && ok;
                    out.tier = static_cast<int>(tier);
                    out.expires = static_cast<uint64_t>(expires);
                    out.message = message.empty() ? (ok ? "server: active" : "server: rejected")
                                                  : message;
                }
            }
            InternetCloseHandle(request);
        }
        InternetCloseHandle(connection);
    }
    InternetCloseHandle(session);
    return reached;
}

} // namespace

const Status& status() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_status;
}

bool active() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_status.active;
}

bool is_owner() {
    if (machineHash() == kOwnerMachineHash) return true;
    std::ifstream token(ownerPath());
    if (!token) return false;
    std::string value;
    std::getline(token, value);
    return value == kOwnerToken;
}

const std::string& endpoint() { return g_endpoint; }
const std::string& cached_key() { return g_cachedKey; }

void set_endpoint(const std::string& url) {
    if (url.empty()) return;
    g_endpoint = url;
    std::ofstream file(iniPath(), std::ios::trunc);
    if (file) file << "endpoint=" << g_endpoint << "\n";
}

bool verify_offline(const std::string& raw, Status& out) {
    out = Status{};
    std::string trimmed = raw;
    while (!trimmed.empty() && std::isspace(static_cast<unsigned char>(trimmed.back())))
        trimmed.pop_back();
    if (trimmed == kDevKey) {
        out.active = true;
        out.tier = 3;
        out.expires = kFarFuture;
        out.message = "dev / test entitlement";
        return true;
    }
    const std::string text = normalize(raw);
    if (text.size() != 44 || text.compare(0, 4, "ADVT") != 0) {
        out.message = "bad key format (expected ADVT-XXXX x10)";
        return false;
    }
    std::vector<uint8_t> bytes;
    if (!decodeBase32(text.substr(4), bytes)) {
        out.message = "bad key encoding";
        return false;
    }
    uint8_t tag[32] = {};
    const char* secret = ADVT_DEPLOY_SECRET;
    ace::crypto::hmacSha256(reinterpret_cast<const uint8_t*>(secret), std::strlen(secret),
                            bytes.data(), 19, tag);
    if (std::memcmp(tag, bytes.data() + 19, 6) != 0) {
        out.message = "signature mismatch - key not valid for this build";
        return false;
    }
    const int tier = bytes[1];
    if (bytes[0] != 1 || tier < 1 || tier > 3) {
        out.message = "unsupported key version or tier";
        return false;
    }
    out.tier = tier;
    out.expires = readU64(bytes, 3);
    if (out.expires <= unixNow()) {
        out.message = "key expired";
        return false;
    }
    out.active = true;
    out.message = "offline verified";
    return true;
}

bool activate(const std::string& key, const std::string& server) {
    if (!server.empty()) set_endpoint(server);

    Status local;
    if (!verify_offline(key, local)) {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_status = local;
        return false;
    }

    Status verdict = local;
    if (postValidate(key, verdict)) {
        if (!verdict.active) {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_status = verdict;
            return false;
        }
    } else {
        verdict.message = "offline verified (server unreachable)";
    }

    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_status = verdict;
        g_cachedKey = key;
    }
    save_cache();
    return true;
}

void save_cache() {
    Status snapshot;
    std::string key;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (!g_status.active) return;
        snapshot = g_status;
        key = g_cachedKey;
    }
    std::ofstream file(cachePath(), std::ios::trunc);
    if (!file) return;
    file << "key=" << key << "\n"
         << "tier=" << snapshot.tier << "\n"
         << "expires=" << snapshot.expires << "\n"
         << "stamp=" << unixNow() << "\n";
}

void clear_cache() {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_status = Status{};
        g_cachedKey.clear();
    }
    std::remove(cachePath().c_str());
}

void init() {
    std::ifstream ini(iniPath());
    if (ini) {
        std::string line;
        while (std::getline(ini, line)) {
            if (line.compare(0, 9, "endpoint=") == 0 && line.size() > 9)
                g_endpoint = line.substr(9);
        }
    }

    std::ifstream cache(cachePath());
    if (!cache) return;
    std::string key;
    uint64_t stamp = 0;
    std::string line;
    while (std::getline(cache, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        if (line.compare(0, eq, "key") == 0) key = line.substr(eq + 1);
        else if (line.compare(0, eq, "stamp") == 0) stamp = std::strtoull(line.c_str() + eq + 1, nullptr, 10);
    }
    if (key.empty()) return;
    // Prefill the key field only. Every launch still goes through the gate;
    // nothing is marked active here, so the cheat cannot start by itself.
    std::lock_guard<std::mutex> lock(g_mutex);
    g_cachedKey = key;
    (void)stamp;
}

} // namespace fnlic
