/**
 * driver_setup.cpp - self-contained driver deployment for distributed builds.
 *
 * The exe carries the WHQL-signed ACE-ADVT.sys as RCDATA. On a fresh machine
 * it extracts to ProgramData, registers a demand-start kernel service, and
 * starts it. Needs admin (manifest requires it) and a reboot only if Windows
 * was in test-signing mode before.
 */
#include "driver_setup.hpp"

#include <windows.h>

#include <cstdio>
#include <string>

namespace driver_setup {
namespace {

constexpr wchar_t kDevicePath[] = L"\\\\.\\Global\\ACE-ADVT";
constexpr wchar_t kServiceName[] = L"ADVTKernel";
constexpr wchar_t kServiceDisplay[] = L"ADVT Kernel Interface";
constexpr wchar_t kRelativePath[] = L"FNware\\ACE-ADVT.sys";
constexpr WORD kDriverResource = 1;

std::string g_error;
std::string g_installPath;

void fail(const char* what, DWORD code = 0) {
    char buffer[512];
    if (code)
        std::snprintf(buffer, sizeof(buffer), "%s (error %lu)", what, static_cast<unsigned long>(code));
    else
        std::snprintf(buffer, sizeof(buffer), "%s", what);
    g_error = buffer;
}

bool elevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION elevation{};
    DWORD size = sizeof(elevation);
    const BOOL ok = GetTokenInformation(token, TokenElevation, &elevation, size, &size);
    CloseHandle(token);
    return ok && elevation.TokenIsElevated;
}

bool extractDriver(std::wstring& outPath) {
    HMODULE module = GetModuleHandleW(nullptr);
    // RT_RCDATA is MAKEINTRESOURCE(10) (an LPSTR); recast wide for FindResourceW.
    HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(kDriverResource),
                                   MAKEINTRESOURCEW(10));
    if (!resource) { fail("embedded driver resource missing"); return false; }
    HGLOBAL loaded = LoadResource(module, resource);
    DWORD size = SizeofResource(module, resource);
    const void* data = LockResource(loaded);
    if (!data || !size) { fail("embedded driver resource empty"); return false; }

    wchar_t programData[MAX_PATH]{};
    const DWORD count = GetEnvironmentVariableW(L"ProgramData", programData, MAX_PATH);
    if (!count || count >= MAX_PATH) { fail("ProgramData not found"); return false; }

    const std::wstring dir = std::wstring(programData) + L"\\FNware";
    CreateDirectoryW(dir.c_str(), nullptr);
    outPath = dir + L"\\ACE-ADVT.sys";

    HANDLE file = CreateFileW(outPath.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) { fail("cannot write driver file", GetLastError()); return false; }
    DWORD written = 0;
    const BOOL ok = WriteFile(file, data, size, &written, nullptr);
    CloseHandle(file);
    if (!ok || written != size) { fail("driver write failed", GetLastError()); return false; }
    return true;
}

bool installService(const std::wstring& path) {
    SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ALL_ACCESS);
    if (!manager) { fail("OpenSCManager failed (run as admin)", GetLastError()); return false; }

    SC_HANDLE service = OpenServiceW(manager, kServiceName, SERVICE_ALL_ACCESS);
    if (!service) {
        service = CreateServiceW(manager, kServiceName, kServiceDisplay,
                                 SERVICE_ALL_ACCESS, SERVICE_KERNEL_DRIVER,
                                 SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
                                 path.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr);
        if (!service) {
            fail("CreateService failed (admin / driver blocked)", GetLastError());
            CloseServiceHandle(manager);
            return false;
        }
    }

    BOOL started = StartServiceW(service, 0, nullptr);
    DWORD error = GetLastError();
    CloseServiceHandle(service);
    CloseServiceHandle(manager);
    if (!started && error != ERROR_SERVICE_ALREADY_RUNNING) {
        // 0x31 = service cannot be started (HVCI/blocklist/signature).
        fail("StartService failed (HVCI/blocklist/signature)", error);
        return false;
    }
    return true;
}

} // namespace

bool deviceOpen() {
    HANDLE handle = CreateFileW(kDevicePath, GENERIC_READ | GENERIC_WRITE,
                                0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    CloseHandle(handle);
    return true;
}

const std::string& lastError() { return g_error; }
const std::string& installPath() { return g_installPath; }

bool ensure() {
    g_error.clear();
    if (deviceOpen()) {
        std::printf("[driver] device already present\n");
        return true;
    }
    if (!elevated()) {
        fail("elevation required - run fnware.exe as administrator");
        return false;
    }

    std::wstring path;
    if (!extractDriver(path)) return false;
    char narrow[MAX_PATH]{};
    WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, narrow, MAX_PATH, nullptr, nullptr);
    g_installPath = narrow;
    std::printf("[driver] extracted to %s\n", narrow);

    if (!installService(path)) return false;
    std::printf("[driver] service %ls started\n", kServiceName);

    for (int attempt = 0; attempt < 40; ++attempt) {
        if (deviceOpen()) {
            std::printf("[driver] device ready\n");
            return true;
        }
        Sleep(100);
    }
    fail("service started but device did not appear (reboot / blocklist)");
    return false;
}

} // namespace driver_setup
