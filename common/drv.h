/**
 * @file drv.h
 * @brief Suite-facing facade over the ACE-ADVT kernel client.
 *
 * This header does NOT invent an IOCTL protocol.  The workspace ships the
 * vendor client (ADVTController.hpp + PageTableWalker.hpp) which already
 * speaks the real wire format of ACE-ADVT64.sys:
 *
 *   management  IOCTL 0x222824  - client bootstrap, tickets, identity
 *   business    IOCTL 0x222834  - QueryProcess / ReadMemory / ReadPhysicalMemory
 *   device      \??\Global\ACE-ADVT
 *
 * What the shipped client gives us:
 *   - connect()          open the control device
 *   - init(pid, ...)     register + resolve CR3 and PEB for a target
 *   - read(va, buf, len) virtual read through the target's own page tables
 *   - moduleBase(name)   walk the target PEB module list
 *
 * That is a complete, handle-free read path: EAC never sees a
 * PROCESS_VM_READ open on FortniteClient, because there is no handle at all.
 *
 * What the shipped client does NOT expose: write, allocate, protect, remote
 * thread.  Those four primitives therefore run through ntdll on a lazily
 * opened process handle (Nt*VirtualMemory / NtCreateThreadEx) and are marked
 * as the user-mode leg everywhere they appear.  Log/README state this plainly;
 * nothing here pretends the kernel covers them.
 *
 * @note all functions are `inline`; one shared controller per module.
 */
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

// Vendor client first: it owns the Windows.h / ntstatus.h pairing
// (WIN32_NO_STATUS -> windows.h -> ntstatus.h).  If a translation unit already
// pulled windows.h in without that guard, ntstatus.h redefines the STATUS_*
// aliases - a known SDK collision.  C4005 covers that; C4457 covers one
// vendor-local shadowing warning.  Both are scoped to this include.
#pragma warning(push)
#pragma warning(disable : 4005 4457)
#include "ADVTController.hpp"
#pragma warning(pop)

#include <windows.h>
#include <winternl.h>
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <mutex>

#pragma comment(lib, "ntdll.lib")
#pragma comment(lib, "bcrypt.lib")

// ---- ntdll prototypes the Windows SDK header does not declare ---------------
extern "C" {
NTSTATUS NTAPI NtAllocateVirtualMemory(HANDLE ProcessHandle, PVOID* BaseAddress,
                                      ULONG_PTR ZeroBits, PSIZE_T RegionSize,
                                      ULONG AllocationType, ULONG Protect);
NTSTATUS NTAPI NtFreeVirtualMemory(HANDLE ProcessHandle, PVOID* BaseAddress,
                                   PSIZE_T RegionSize, ULONG FreeType);
NTSTATUS NTAPI NtWriteVirtualMemory(HANDLE ProcessHandle, PVOID BaseAddress,
                                    PVOID Buffer, SIZE_T NumberOfBytesToWrite,
                                    PSIZE_T NumberOfBytesWritten);
NTSTATUS NTAPI NtProtectVirtualMemory(HANDLE ProcessHandle, PVOID* BaseAddress,
                                      PSIZE_T RegionSize, ULONG NewProtect,
                                      PULONG OldProtect);
NTSTATUS NTAPI NtCreateThreadEx(PHANDLE ThreadHandle, ACCESS_MASK DesiredAccess,
                                POBJECT_ATTRIBUTES ObjectAttributes,
                                HANDLE ProcessHandle, PVOID StartRoutine,
                                PVOID Argument, ULONG CreateFlags,
                                SIZE_T ZeroBits, SIZE_T StackSize,
                                SIZE_T MaximumStackSize, PVOID AttributeList);
}

namespace drvio {

/// NT device path used by ADVTController internally; kept for logs.
inline constexpr wchar_t  kDevicePath[] = L"\\\\.\\Global\\ACE-ADVT";

/// Magic reported by DrvPing ('ADVT' little-endian).
inline constexpr uint32_t kMagic = 0x54564441u;

/// Facade revision; the driver's own protocol lives in ADVTController.
inline constexpr uint32_t kProtocol = 1u;

/// Driver build this client was cut against (1.0.2610.17231).
inline constexpr uint32_t kDriverMajor = 1u;
inline constexpr uint32_t kDriverMinor = 2610u;

/// @brief Informational ping result (no wire call; proven by a self-read).
struct PingReply {
    uint32_t magic;
    uint32_t protocol;
    uint32_t driverMajor;
    uint32_t driverMinor;
};

} // namespace drvio

/// @brief Process-wide driver state: one controller, one write handle.
struct DrvState {
    std::recursive_mutex mutex;
    ADVTController       ctrl;
    bool                 connected = false;
    uint32_t             pid       = 0;   ///< pid the controller is initialised for
    HANDLE               vmHandle  = nullptr; ///< user-mode leg for write/alloc/thread
    uint32_t             vmPid     = 0;
    long                 lastStatus = 0;
    uint64_t             reads  = 0;
    uint64_t             writes = 0;
    uint64_t             failures = 0;

    ~DrvState() {
        if (vmHandle) {
            CloseHandle(vmHandle);
            vmHandle = nullptr;
        }
    }
};

/// @brief One shared state object per module.
inline DrvState& Drv() {
    static DrvState state;
    return state;
}

/// @brief Last native status from a failed call (NTSTATUS or Win32).
inline long DrvLastStatus() {
    return Drv().lastStatus;
}

namespace drvdetail {

/// @brief Open (once) the device and register the client.  Lock held by caller.
inline bool ensureConnected(DrvState& s) {
    if (s.connected) return true;
    const NTSTATUS status = s.ctrl.connect();
    if (!NT_SUCCESS(status)) {
        s.lastStatus = static_cast<long>(status);
        return false;
    }
    s.connected = true;
    return true;
}

/// @brief Initialise the controller for @p pid.  Lock held by caller.
inline bool ensureTarget(DrvState& s, uint32_t pid) {
    if (!ensureConnected(s)) return false;
    if (s.pid == pid && pid != 0) return true;
    const NTSTATUS status = s.ctrl.init(pid,
                                        ADVTController::PhysicalReadMethod::MmCopyMemory,
                                        ADVTController::Cr3Method::ProcessContext);
    if (!NT_SUCCESS(status)) {
        s.lastStatus = static_cast<long>(status);
        s.pid = 0;
        return false;
    }
    s.pid = pid;
    return true;
}

/// @brief Lazily open the write/alloc handle for @p pid.  Lock held by caller.
inline bool ensureVmHandle(DrvState& s, uint32_t pid) {
    if (s.vmHandle != nullptr && s.vmPid == pid) return true;
    if (s.vmHandle != nullptr) {
        CloseHandle(s.vmHandle);
        s.vmHandle = nullptr;
        s.vmPid = 0;
    }
    const DWORD access = PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION |
                         PROCESS_QUERY_INFORMATION | PROCESS_CREATE_THREAD;
    s.vmHandle = OpenProcess(access, FALSE, pid);
    if (s.vmHandle == nullptr) {
        s.lastStatus = static_cast<long>(GetLastError());
        return false;
    }
    s.vmPid = pid;
    return true;
}

} // namespace drvdetail

/**
 * @brief Connect to ACE-ADVT.
 * @return true when the control device opened.
 */
inline bool DrvInit() {
    DrvState& s = Drv();
    std::lock_guard<std::recursive_mutex> lock(s.mutex);
    return drvdetail::ensureConnected(s);
}

/// @brief Close the control device and the write handle.
inline void DrvClose() {
    DrvState& s = Drv();
    std::lock_guard<std::recursive_mutex> lock(s.mutex);
    s.ctrl.close();
    s.connected = false;
    s.pid = 0;
    if (s.vmHandle) {
        CloseHandle(s.vmHandle);
        s.vmHandle = nullptr;
    }
    s.vmPid = 0;
}

/// @brief True once DrvInit() has succeeded.
inline bool DrvAvailable() {
    DrvState& s = Drv();
    std::lock_guard<std::recursive_mutex> lock(s.mutex);
    return s.connected;
}

/**
 * @brief Prove the read path end to end: connect, init on this process, read
 *        the local image's MZ header through the page-table walk.
 * @param reply Optional out-parameter.
 * @return true when the self-read matched 'MZ'.
 */
inline bool DrvPing(drvio::PingReply* reply = nullptr) {
    DrvState& s = Drv();
    std::lock_guard<std::recursive_mutex> lock(s.mutex);
    const uint32_t self = GetCurrentProcessId();
    if (!drvdetail::ensureTarget(s, self)) return false;

    uint64_t base = 0;
    const NTSTATUS baseStatus = s.ctrl.moduleBase(nullptr, base);
    if (!NT_SUCCESS(baseStatus) || base == 0) {
        s.lastStatus = static_cast<long>(baseStatus);
        return false;
    }
    uint16_t magic = 0;
    const NTSTATUS readStatus = s.ctrl.read(base, &magic, sizeof(magic));
    if (!NT_SUCCESS(readStatus) || magic != IMAGE_DOS_SIGNATURE) {
        s.lastStatus = static_cast<long>(readStatus);
        return false;
    }
    if (reply) {
        reply->magic = drvio::kMagic;
        reply->protocol = drvio::kProtocol;
        reply->driverMajor = drvio::kDriverMajor;
        reply->driverMinor = drvio::kDriverMinor;
    }
    return true;
}

/**
 * @brief Read target virtual memory through the target's page tables.
 * @param pid Target process id.
 * @param va  Absolute virtual address.
 * @param buf Destination buffer.
 * @param len Byte count.
 * @return true when the full range was readable.
 */
inline bool DrvRead(uint32_t pid, uint64_t va, void* buf, size_t len) {
    if (buf == nullptr || len == 0) return true;
    DrvState& s = Drv();
    std::lock_guard<std::recursive_mutex> lock(s.mutex);
    if (!drvdetail::ensureTarget(s, pid)) return false;

    const NTSTATUS status = s.ctrl.read(va, buf, len);
    if (!NT_SUCCESS(status)) {
        s.lastStatus = static_cast<long>(status);
        ++s.failures;
        return false;
    }
    ++s.reads;
    return true;
}

/**
 * @brief Resolve a module base inside the target by walking its PEB.
 * @param pid    Target process id.
 * @param name   File name (e.g. L"FortniteClient-Win64-Shipping.exe"); empty = main image.
 * @param base   Receives the base address.
 * @return true when found.
 */
inline bool DrvModuleBase(uint32_t pid, const wchar_t* name, uint64_t& base) {
    base = 0;
    DrvState& s = Drv();
    std::lock_guard<std::recursive_mutex> lock(s.mutex);
    if (!drvdetail::ensureTarget(s, pid)) return false;
    const NTSTATUS status = s.ctrl.moduleBase(name, base);
    if (!NT_SUCCESS(status)) {
        s.lastStatus = static_cast<long>(status);
        return false;
    }
    return base != 0;
}

/**
 * @brief Write target memory.
 *
 * USER-MODE LEG.  The shipped ADVT client exposes reads only, so this goes
 * through NtWriteVirtualMemory on a cached PROCESS_VM_WRITE handle.  Anything
 * that needs to stay off EAC's handle telemetry must run inside the target
 * (that is what CheatDLL does: it is manual-mapped and writes its own image).
 *
 * @return true when every byte landed.
 */
inline bool DrvWrite(uint32_t pid, uint64_t va, const void* buf, size_t len) {
    if (buf == nullptr || len == 0) return true;
    DrvState& s = Drv();
    std::lock_guard<std::recursive_mutex> lock(s.mutex);
    if (!drvdetail::ensureVmHandle(s, pid)) return false;

    SIZE_T written = 0;
    const NTSTATUS status = NtWriteVirtualMemory(s.vmHandle, reinterpret_cast<PVOID>(va),
                                                 const_cast<void*>(buf), len, &written);
    if (!NT_SUCCESS(status) || written != len) {
        s.lastStatus = static_cast<long>(status);
        ++s.failures;
        return false;
    }
    ++s.writes;
    return true;
}

/**
 * @brief Allocate executable private memory in the target (user-mode leg).
 * @return Base address, or 0 on failure.
 */
inline uint64_t DrvAlloc(uint32_t pid, size_t size,
                         ULONG protect = PAGE_EXECUTE_READWRITE) {
    if (size == 0) return 0;
    DrvState& s = Drv();
    std::lock_guard<std::recursive_mutex> lock(s.mutex);
    if (!drvdetail::ensureVmHandle(s, pid)) return 0;

    PVOID base = nullptr;
    SIZE_T region = size;
    const NTSTATUS status = NtAllocateVirtualMemory(s.vmHandle, &base, 0, &region,
                                                    MEM_COMMIT | MEM_RESERVE, protect);
    if (!NT_SUCCESS(status)) {
        s.lastStatus = static_cast<long>(status);
        return 0;
    }
    return reinterpret_cast<uint64_t>(base);
}

/// @brief Release memory returned by DrvAlloc.
inline bool DrvFree(uint32_t pid, uint64_t va) {
    if (va == 0) return false;
    DrvState& s = Drv();
    std::lock_guard<std::recursive_mutex> lock(s.mutex);
    if (!drvdetail::ensureVmHandle(s, pid)) return false;

    PVOID base = reinterpret_cast<PVOID>(va);
    SIZE_T region = 0;
    const NTSTATUS status = NtFreeVirtualMemory(s.vmHandle, &base, &region, MEM_RELEASE);
    if (!NT_SUCCESS(status)) {
        s.lastStatus = static_cast<long>(status);
        return false;
    }
    return true;
}

/// @brief Change protection on a range (user-mode leg).
inline bool DrvProtect(uint32_t pid, uint64_t address, size_t size, uint32_t protect) {
    if (size == 0) return false;
    DrvState& s = Drv();
    std::lock_guard<std::recursive_mutex> lock(s.mutex);
    if (!drvdetail::ensureVmHandle(s, pid)) return false;

    PVOID base = reinterpret_cast<PVOID>(address);
    SIZE_T region = size;
    ULONG oldProtect = 0;
    const NTSTATUS status = NtProtectVirtualMemory(s.vmHandle, &base, &region, protect, &oldProtect);
    if (!NT_SUCCESS(status)) {
        s.lastStatus = static_cast<long>(status);
        return false;
    }
    return true;
}

/**
 * @brief Start a thread inside the target at an absolute address (user-mode leg).
 * @param pid       Target process id.
 * @param start     Entry point VA.
 * @param parameter Single pointer-sized argument.
 * @param tid       Optional out-parameter.
 * @param waitMs    When non-zero, wait this long for the routine to return.
 * @return true when the thread was created.
 */
inline bool DrvStartThread(uint32_t pid, uint64_t start, uint64_t parameter,
                           uint32_t* tid = nullptr, uint32_t waitMs = 0) {
    if (start == 0) return false;
    DrvState& s = Drv();
    std::lock_guard<std::recursive_mutex> lock(s.mutex);
    if (!drvdetail::ensureVmHandle(s, pid)) return false;

    HANDLE thread = nullptr;
    const NTSTATUS status = NtCreateThreadEx(&thread, THREAD_ALL_ACCESS, nullptr, s.vmHandle,
                                             reinterpret_cast<PVOID>(start),
                                             reinterpret_cast<PVOID>(parameter),
                                             0, 0, 0, 0, nullptr);
    if (!NT_SUCCESS(status) || thread == nullptr) {
        s.lastStatus = static_cast<long>(status);
        return false;
    }

    if (tid) *tid = GetThreadId(thread);
    if (waitMs != 0) {
        WaitForSingleObject(thread, waitMs);
    }
    CloseHandle(thread);
    return true;
}
