/**
 * updater.cpp - pulls published binaries from the license authority.
 */
#include "../include/core/updater.hpp"

#include <windows.h>
#include <wininet.h>
#include <shellapi.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

#include "../include/core/sha256.h"

namespace updater {
namespace {

bool jsonString(const std::string& json, const char* name, std::string& out) {
    const std::string key = std::string("\"") + name + "\"";
    size_t p = json.find(key);
    if (p == std::string::npos) return false;
    p = json.find(':', p + key.size());
    if (p == std::string::npos) return false;
    ++p;
    while (p < json.size() && std::isspace(static_cast<unsigned char>(json[p]))) ++p;
    if (p >= json.size() || json[p] != '"') return false;
    ++p;
    out.clear();
    for (; p < json.size() && json[p] != '"'; ++p) {
        if (json[p] == '\\' && p + 1 < json.size()) ++p;
        out.push_back(json[p]);
    }
    return true;
}

bool jsonBool(const std::string& json, const char* name, bool& out) {
    const std::string key = std::string("\"") + name + "\"";
    size_t p = json.find(key);
    if (p == std::string::npos) return false;
    p = json.find(':', p + key.size());
    if (p == std::string::npos) return false;
    ++p;
    while (p < json.size() && std::isspace(static_cast<unsigned char>(json[p]))) ++p;
    if (json.compare(p, 4, "true") == 0) { out = true; return true; }
    if (json.compare(p, 5, "false") == 0) { out = false; return true; }
    return false;
}

bool jsonSize(const std::string& json, const char* name, size_t& out) {
    const std::string key = std::string("\"") + name + "\"";
    size_t p = json.find(key);
    if (p == std::string::npos) return false;
    p = json.find(':', p + key.size());
    if (p == std::string::npos) return false;
    ++p;
    out = static_cast<size_t>(std::strtoull(json.c_str() + p, nullptr, 10));
    return true;
}

std::string cleanUrl(const std::string& endpoint) {
    std::string url = endpoint;
    while (!url.empty() && url.back() == '/') url.pop_back();
    return url;
}

bool httpGet(const std::string& url, std::string& body) {
    HINTERNET session = InternetOpenA("fnware-updater/1.0", INTERNET_OPEN_TYPE_DIRECT,
                                      nullptr, nullptr, 0);
    if (!session) return false;
    DWORD timeout = 5000;
    InternetSetOptionA(session, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
    InternetSetOptionA(session, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));
    HINTERNET request = InternetOpenUrlA(session, url.c_str(), nullptr, 0,
                                         INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_RELOAD, 0);
    bool ok = false;
    if (request) {
        body.clear();
        char buffer[4096];
        DWORD read = 0;
        while (InternetReadFile(request, buffer, sizeof(buffer), &read) && read > 0)
            body.append(buffer, read);
        ok = true;
        InternetCloseHandle(request);
    }
    InternetCloseHandle(session);
    return ok;
}

} // namespace

bool check(const std::string& endpoint, Info& out) {
    out = Info{};
    const std::string url = cleanUrl(endpoint) + "/api/update/check?version=" + kVersion;
    std::string body;
    if (!httpGet(url, body)) return false;
    bool available = false;
    if (!jsonBool(body, "available", available) || !available) return true;
    out.available = true;
    jsonString(body, "version", out.version);
    jsonString(body, "notes", out.notes);
    jsonString(body, "sha256", out.sha256);
    jsonString(body, "filename", out.filename);
    jsonSize(body, "size", out.size);
    return true;
}

bool download(const std::string& endpoint, const Info& info,
              const std::string& dest, const std::function<void(float)>& progress) {
    const std::string url = cleanUrl(endpoint) + "/api/update/download";
    HINTERNET session = InternetOpenA("fnware-updater/1.0", INTERNET_OPEN_TYPE_DIRECT,
                                      nullptr, nullptr, 0);
    if (!session) return false;
    DWORD timeout = 10000;
    InternetSetOptionA(session, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
    InternetSetOptionA(session, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));
    HINTERNET request = InternetOpenUrlA(session, url.c_str(), nullptr, 0,
                                         INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_RELOAD, 0);
    if (!request) { InternetCloseHandle(session); return false; }

    std::ofstream file(dest, std::ios::binary | std::ios::trunc);
    if (!file) { InternetCloseHandle(request); InternetCloseHandle(session); return false; }

    std::vector<unsigned char> bytes;
    bytes.reserve(info.size ? info.size + 1024 : 4u * 1024u * 1024u);
    char buffer[8192];
    DWORD read = 0;
    while (InternetReadFile(request, buffer, sizeof(buffer), &read) && read > 0) {
        bytes.insert(bytes.end(), buffer, buffer + read);
        if (info.size) progress(std::min(1.f, static_cast<float>(bytes.size()) /
                                              static_cast<float>(info.size)));
    }
    file.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    file.close();
    InternetCloseHandle(request);
    InternetCloseHandle(session);
    progress(1.f);

    if (bytes.empty()) return false;
    if (!info.sha256.empty()) {
        ace::crypto::Sha256 hash;
        hash.update(bytes.data(), bytes.size());
        unsigned char digest[32];
        hash.finish(digest);
        static const char* hex = "0123456789abcdef";
        std::string actual;
        for (unsigned char byte : digest) {
            actual.push_back(hex[(byte >> 4) & 0xF]);
            actual.push_back(hex[byte & 0xF]);
        }
        if (actual != info.sha256) return false;
    }
    return true;
}

void install(const std::string& downloadedExe) {
    char current[MAX_PATH]{};
    GetModuleFileNameA(nullptr, current, MAX_PATH);

    wchar_t temp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, temp);
    wchar_t batPath[MAX_PATH]{};
    GetTempFileNameW(temp, L"fnup", 0, batPath);
    wchar_t logPath[MAX_PATH]{};
    GetTempFileNameW(temp, L"fuplog", 0, logPath);
    char logPathA[MAX_PATH]{};
    WideCharToMultiByte(CP_UTF8, 0, logPath, -1, logPathA, MAX_PATH, nullptr, nullptr);

    std::ofstream bat(batPath, std::ios::binary | std::ios::trunc);
    if (!bat) return;
    bat << "@echo off\r\n"
        << ">" << logPathA << " echo installer started\r\n"
        << "ping -n 2 127.0.0.1 >nul\r\n"
        << "move /Y \"" << downloadedExe << "\" \"" << current << "\" >>" << logPathA << " 2>&1\r\n"
        << "if errorlevel 1 goto :fail\r\n"
        << "start \"\" \"" << current << "\"\r\n"
        << "del \"%~f0\"\r\n"
        << "exit /b 0\r\n"
        << ":fail\r\n"
        << ">>" << logPathA << " echo move failed\r\n"
        << "exit /b 1\r\n";
    bat.close();

    // Launch through cmd.exe explicitly. ShellExecute on a .bat can hand it to
    // the text editor association instead of running it, which is why the old
    // installer just opened the script contents.
    wchar_t systemDir[MAX_PATH]{};
    GetSystemDirectoryW(systemDir, MAX_PATH);
    const std::wstring cmd = std::wstring(systemDir) + L"\\cmd.exe";
    std::wstring arguments = L"/c \"" + std::wstring(batPath) + L"\"";
    std::vector<wchar_t> args(arguments.begin(), arguments.end());
    args.push_back(L'\0');

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION process{};
    if (CreateProcessW(cmd.c_str(), args.data(), nullptr, nullptr, FALSE,
                       CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
}

} // namespace updater
