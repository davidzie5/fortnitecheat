#pragma once

// Memory wrapper over DriverComm (shared-section driver protocol).

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>
#include <windows.h>
#include <TlHelp32.h>
#include <psapi.h>

#include "driver.hpp"

namespace mem
{
    using uptr = std::uintptr_t;

    inline DriverComm g_drv{};
    inline uint32_t   g_pid   = 0;
    inline uptr       g_peb   = 0;
    inline uptr       g_base  = 0;
    inline uptr       g_kbase = 0; // unused with section driver (compat)
    inline uint32_t   g_image = 0;
    inline bool       g_ready = false;
    inline bool       g_drv_ok = false;
    inline bool       g_usermode = false;
    inline HANDLE     g_process = nullptr;

    inline bool read_raw(uptr addr, void* buf, size_t n) {
        if (!g_ready || !addr || !buf || !n) return false;
        if (g_usermode && g_process)
            return ReadProcessMemory(g_process, reinterpret_cast<LPCVOID>(addr), buf, n, nullptr) != FALSE;
        return g_drv.ReadMemory(g_pid, addr, buf, n);
    }

    inline bool write_raw(uptr addr, const void* buf, size_t n) {
        if (!g_ready || !addr || !buf || !n) return false;
        if (addr < 0x10000ull || addr > 0x00007FFFFFFFFFFFull) return false;
        if (g_usermode && g_process)
            return WriteProcessMemory(g_process, reinterpret_cast<LPVOID>(addr), buf, n, nullptr) != FALSE;
        return g_drv.WriteMemory(g_pid, addr, const_cast<void*>(buf), n);
    }

    template <typename T>
    inline T read(uptr addr) {
        T v{};
        read_raw(addr, &v, sizeof(T));
        return v;
    }

    template <typename T>
    inline bool write(uptr addr, const T& v) {
        return write_raw(addr, &v, sizeof(T));
    }

    inline uptr     read_ptr(uptr a) { return read<uptr>(a); }
    inline uint32_t read_u32(uptr a) { return read<uint32_t>(a); }
    inline int32_t  read_i32(uptr a) { return read<int32_t>(a); }
    inline float    read_f32(uptr a) { return read<float>(a); }
    inline uint8_t  read_u8 (uptr a) { return read<uint8_t>(a); }

    struct Vec3 { float x, y, z; };
    struct Vec2 { float x, y; };
    inline bool read_vec3(uptr a, Vec3& out) { return read_raw(a, &out, sizeof(out)); }

    inline bool good(uptr a) {
        return a >= 0x10000ull && a < 0x00007FFFFFFFFFFFull;
    }

    inline bool in_image(uptr a) {
        return g_base && g_image && a >= g_base && a < g_base + g_image;
    }

    // Heap-ish usermode pointer that is NOT inside the game image.
    inline bool heap_ptr(uptr a) {
        return a >= 0x100000000ull && a < 0x00007FFFFFFFFFFFull && !in_image(a);
    }

    inline uint32_t find_pid(const wchar_t* exe) {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) return 0;
        PROCESSENTRY32W e{ sizeof(e) };
        uint32_t pid = 0;
        if (Process32FirstW(snap, &e)) {
            do {
                if (_wcsicmp(e.szExeFile, exe) == 0) { pid = e.th32ProcessID; break; }
            } while (Process32NextW(snap, &e));
        }
        CloseHandle(snap);
        return pid;
    }

    inline bool attach(const wchar_t* exe) {
        for (int i = 0; g_pid == 0 && i < 600; ++i) {
            g_pid = find_pid(exe);
            if (g_pid == 0) Sleep(100);
        }
        if (g_pid == 0) return false;

        // 1. Driver first when it is actually installed and usable.
        g_drv_ok = g_drv.Init();
        if (g_drv_ok && g_drv.BindProcess(g_pid)) {
            g_base = g_drv.GetBaseAddress();
            if (!g_base) g_base = g_drv.GetModuleBase(g_pid, exe);
            g_peb = g_drv.GetPeb(g_pid);
            g_kbase = g_drv.KernelBase();
            g_image = 0;
            if (g_base) {
                uint32_t e_lfanew = 0;
                if (g_drv.ReadMemory(g_pid, g_base + 0x3C, &e_lfanew, 4) && e_lfanew < 0x1000) {
                    uint32_t size = 0;
                    if (g_drv.ReadMemory(g_pid, g_base + e_lfanew + 0x50, &size, 4))
                        g_image = size;
                }
            }
            g_ready = g_base != 0;
            if (g_ready) {
                g_usermode = false;
                std::printf("[mem] mode=DRIVER pid=%u base=0x%llX\n", g_pid,
                            (unsigned long long)g_base);
                return true;
            }
        }

        // Driver absent (0xC0000034) or unusable: usermode VM access.
        g_drv_ok = false;
        g_process = OpenProcess(PROCESS_VM_READ | PROCESS_VM_WRITE |
                                PROCESS_QUERY_INFORMATION, FALSE, g_pid);
        if (!g_process) return false;
        HMODULE modules[512]{};
        DWORD needed = 0;
        MODULEINFO info{};
        if (!EnumProcessModules(g_process, modules, sizeof(modules), &needed) ||
            !GetModuleInformation(g_process, modules[0], &info, sizeof(info))) {
            CloseHandle(g_process);
            g_process = nullptr;
            return false;
        }
        g_base = reinterpret_cast<uptr>(info.lpBaseOfDll);
        g_image = info.SizeOfImage;
        g_peb = 0;
        g_usermode = true;
        g_ready = g_base != 0;
        if (g_ready)
            std::printf("[mem] mode=USERMODE pid=%u base=0x%llX\n", g_pid,
                        (unsigned long long)g_base);
        return g_ready;
    }

    inline std::string read_w_string(uptr addr, size_t max_chars = 128) {
        if (!good(addr)) return {};
        uptr data = read_ptr(addr);
        int len = read_i32(addr + 8);
        if (!good(data) || len <= 0 || len > (int)max_chars) {
            data = addr;
            len = (int)std::min(max_chars, (size_t)64);
        }
        std::vector<wchar_t> buf(len + 1, L'\0');
        if (!read_raw(data, buf.data(), (size_t)len * 2)) return {};
        int n = WideCharToMultiByte(CP_UTF8, 0, buf.data(), len, nullptr, 0, nullptr, nullptr);
        std::string out(n, '\0');
        WideCharToMultiByte(CP_UTF8, 0, buf.data(), len, out.data(), n, nullptr, nullptr);
        return out;
    }

    // Read FName FString text at an offset (Fortnite uses FString with
    // [data, count, max] layout — data at +0, count at +8).
    inline std::string read_fstring(uptr addr) {
        if (!good(addr)) return {};
        uptr data = read_ptr(addr);
        int count = read_i32(addr + 8);
        if (!good(data) || count <= 0 || count > 256) return {};
        std::vector<wchar_t> buf(count, L'\0');
        if (!read_raw(data, buf.data(), (size_t)count * 2)) return {};
        int n = WideCharToMultiByte(CP_UTF8, 0, buf.data(), count - 1, nullptr, 0, nullptr, nullptr);
        if (n <= 0) return {};
        std::string out(n, '\0');
        WideCharToMultiByte(CP_UTF8, 0, buf.data(), count - 1, out.data(), n, nullptr, nullptr);
        return out;
    }
}
