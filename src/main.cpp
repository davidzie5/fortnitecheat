#include <atomic>
#include <cstdio>
#include <thread>
#include <windows.h>
#include <mmsystem.h>
#include <io.h>
#include <fcntl.h>

#include "../../include/render/overlay.hpp"
#include "../../include/core/cheat.hpp"
#include "../../include/core/license.hpp"
#include "../../include/sdk/live_offsets.hpp"
#include "gate.h"

std::atomic<bool> g_running{ true };

// SeDebugPrivilege is present but disabled in an elevated admin token. Without
// enabling it, OpenProcess(PROCESS_VM_WRITE) on Fortnite fails with 5 and every
// aim write silently no-ops — reads still work through the kernel driver.
static bool enable_debug_privilege() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        return false;
    TOKEN_PRIVILEGES tp{};
    tp.PrivilegeCount = 1;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    const bool found = LookupPrivilegeValueW(nullptr, L"SeDebugPrivilege",
                                             &tp.Privileges[0].Luid) != FALSE;
    const bool ok = found && AdjustTokenPrivileges(token, FALSE, &tp, sizeof(tp),
                                                   nullptr, nullptr) != FALSE &&
                    GetLastError() == ERROR_SUCCESS;
    CloseHandle(token);
    return ok;
}

static void open_debug_console() {
    AllocConsole();
    SetConsoleTitleA("fnware debug");
    FILE* fp = nullptr;
    freopen_s(&fp, "CONOUT$", "w", stdout);
    freopen_s(&fp, "CONOUT$", "w", stderr);
    freopen_s(&fp, "CONIN$", "r", stdin);
    HWND con = GetConsoleWindow();
    if (con) {
        // Do NOT make console TOPMOST — that steals focus from FN and fakes
        // "input works" via GetAsyncKeyState while the game isn't focused.
        SetWindowPos(con, HWND_NOTOPMOST, 20, 20, 720, 420, SWP_SHOWWINDOW);
        ShowWindow(con, SW_SHOW);
    }
    printf("fnware debug console\n");
    printf("driver: ACE-ADVT kernel read (device \\\\.\\Global\\ACE-ADVT, IOCTL 0x222834).\n");
    printf("requires elevation: run fnware.exe as administrator or reads return zeros.\n");
    printf("TIP: click into Fortnite, then test INSERT/RMB. Console focus != game focus.\n\n");
    fflush(stdout);
}

int APIENTRY WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    timeBeginPeriod(1);
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);

    open_debug_console();

    const bool debug_ok = enable_debug_privilege();
    printf("[priv] SeDebugPrivilege %s\n", debug_ok ? "ENABLED" : "UNAVAILABLE");
    fflush(stdout);

    // Pull live SDK values once at start-up; offline keeps the dump defaults.
    const int refreshed = Offsets::Fetch();
    printf("[offsets] live refresh: %d value(s) updated\n", refreshed);
    fflush(stdout);

    Cheat cheat;

    Overlay overlay;
    if (!overlay.create()) {
        timeEndPeriod(1);
        return 1;
    }

    // Hard gate: the install animation and key menu own the window until a
    // valid, active key is accepted. No driver, entity or feature code runs.
    fnlic::init();
    overlay.set_interactive(true);
    gate::reset();
    bool granted = false;
    while (g_running && !granted) {
        overlay.begin_frame();
        granted = (gate::frame() == gate::Result::Granted);
        overlay.end_frame();
    }
    if (!granted) {
        overlay.destroy();
        timeEndPeriod(1);
        return 0;
    }

    overlay.set_interactive(false);
    cheat.set_overlay(&overlay);
    cheat.init();
    cheat.start();

    // Focus the game window so INSERT works
    auto focus_game = [] {
        HWND game = FindWindowA("UnrealWindow", nullptr);
        if (!game) game = FindWindowA(nullptr, "FortniteClient-Win64-Shipping");
        if (game) { SetForegroundWindow(game); BringWindowToTop(game); }
    };
    Sleep(200);
    focus_game();

    std::thread retry([&] {
        while (g_running && !cheat.ready()) {
            Sleep(2000);
            cheat.init();
        }
    });

    while (g_running) {
        overlay.begin_frame();
        cheat.render();
        overlay.draw_menu();
        overlay.end_frame();
    }

    retry.join();
    cheat.stop();
    overlay.destroy();
    timeEndPeriod(1);
    return 0;
}
