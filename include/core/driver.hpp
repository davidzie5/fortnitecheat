#pragma once

// DriverComm — ACE-ADVT kernel read path, wired to the vendor client shipped
// in this workspace (common/drv.h -> ADVTController.hpp).
//
// The previous build waited on a Global\{A4F1B9C3-...} shared section that no
// process on this box ever creates (OpenFileMapping -> 2, ERROR_FILE_NOT_FOUND).
// The driver that is actually loaded is YourServiceNameHere ->
// driver\ACE-ADVT.sys, device \??\Global\ACE-ADVT, IOCTLs 0x222824/0x222834.
// Reads go through the target's page tables; writes are the facade's usermode
// NtWriteVirtualMemory leg.

#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cstdio>
#include <string>

#include <windows.h>

#include "../../common/drv.h"

class DriverComm {
public:
    DriverComm() = default;
    ~DriverComm() { Cleanup(); }

    bool Init()
    {
        m_lastError.clear();
        if (!DrvInit()) {
            fail("ACE-ADVT device open", DrvLastStatus());
            return false;
        }
        // Same self-read proof d8mper uses: catches the medium-integrity gate
        // before any target attach is attempted.
        if (!DrvPing()) {
            fail("ACE-ADVT self-read ping", DrvLastStatus());
            return false;
        }
        m_active = true;
        return true;
    }

    bool IsConnected() const { return m_active && DrvAvailable(); }

    // Not exposed by this driver protocol — kept for API compat (always 0).
    uintptr_t KernelBase() const { return 0; }

    const std::string& LastError() const { return m_lastError; }

    void Cleanup()
    {
        DrvClose();
        m_active = false;
        m_pid = 0;
        m_base = 0;
        m_peb = 0;
    }

    bool BindProcess(uint32_t pid)
    {
        if (!pid) return false;
        uint64_t base = 0;
        if (!DrvModuleBase(pid, nullptr, base) || !base) {
            fail("ACE-ADVT image base", DrvLastStatus());
            m_pid = 0;
            m_base = 0;
            return false;
        }
        m_pid = pid;
        m_base = (uintptr_t)base;
        return true;
    }

    void Detach()
    {
        m_pid = 0;
        m_base = 0;
        m_peb = 0;
    }

    uintptr_t GetModuleBase(uint32_t pid, const wchar_t* module_name)
    {
        if (!module_name || !*module_name) return m_base;
        uint64_t base = 0;
        if (!DrvModuleBase(pid ? pid : m_pid, module_name, base))
            return m_base;
        return (uintptr_t)base;
    }

    // The PEB address lives inside ADVTController (its ProcessRecord is
    // private); the facade resolves module bases without exposing it.
    uintptr_t GetPeb(uint32_t /*pid*/) { return m_peb; }

    uintptr_t GetBaseAddress() const { return m_base; }

    bool ReadMemory(uint32_t pid, uintptr_t address, void* buffer, size_t size)
    {
        if (!address || !buffer || !size) return false;
        if (!DrvRead(pid ? pid : m_pid, (uint64_t)address, buffer, size)) {
            fail("ACE-ADVT read", DrvLastStatus());
            return false;
        }
        return true;
    }

    bool WriteMemory(uint32_t pid, uintptr_t address, void* buffer, size_t size)
    {
        if (!address || !buffer || !size) return false;
        // USER-MODE LEG: NtWriteVirtualMemory on the facade's cached handle.
        if (!DrvWrite(pid ? pid : m_pid, (uint64_t)address, buffer, size)) {
            fail("ACE-ADVT write", DrvLastStatus());
            return false;
        }
        return true;
    }

    // No mouse primitive in this protocol — input stays on SendInput in the game.
    bool MouseMove(int32_t, int32_t) { return false; }

private:
    void fail(const char* what, long status)
    {
        char buf[192];
        if (status)
            std::snprintf(buf, sizeof(buf), "%s (status 0x%lX)", what, status);
        else
            std::snprintf(buf, sizeof(buf), "%s", what);
        m_lastError = buf;
    }

    bool      m_active = false;
    uint32_t  m_pid    = 0;
    uintptr_t m_base   = 0;
    uintptr_t m_peb    = 0;
    std::string m_lastError;
};
