#pragma once
#define IMGUI_DEFINE_MATH_OPERATORS
#define NOMINMAX

#include <windows.h>
#include <dwmapi.h>
#include <d3d11.h>
#include <dxgi.h>
#include <dxgi1_2.h>
#include <dcomp.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "../../ext/imgui/imgui.h"
#include "../../ext/imgui/imgui_internal.h"
#include "../../ext/imgui/imgui_impl_win32.h"
#include "../../ext/imgui/imgui_impl_dx11.h"

// The backend keeps this declaration inside a #if 0 block; declare it here.
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg,
                                                            WPARAM wParam, LPARAM lParam);

extern std::atomic<bool> g_running;

struct Color { float r, g, b, a = 1.f; };

// Aim FOV is authored in degrees; the ring and target selection share one
// pixel radius derived from the live camera FOV so they can never disagree.
static inline float fov_to_pixels(float aim_deg, float cam_deg, int screen_w) {
    constexpr float kPi = 3.14159265358979323846f;
    if (cam_deg < 20.f || cam_deg > 160.f) cam_deg = 80.f;
    if (aim_deg < 1.f) aim_deg = 1.f;
    const float a = tanf(aim_deg * kPi / 360.f);
    const float b = tanf(cam_deg * kPi / 360.f);
    if (b < 0.001f) return 0.f;
    return (float)screen_w * 0.5f * (a / b);
}

static inline ImU32 IMC(Color c) {
    return IM_COL32((int)(c.r*255.f+.5f),(int)(c.g*255.f+.5f),(int)(c.b*255.f+.5f),(int)(c.a*255.f+.5f));
}
static inline ImU32 OutlineFrom(ImU32 c) {
    int a = (int)(((c >> 24) & 0xFF) * 200 / 255);
    if (a < 0) a = 0; else if (a > 255) a = 255;
    return IM_COL32(0, 0, 0, a);
}
static inline void OutlineLine(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 col, float thick) {
    dl->AddLine(a, b, OutlineFrom(col), thick + 1.f);
    dl->AddLine(a, b, col, thick);
}
static inline void OutlineRect(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 col, float thick) {
    dl->AddRect(a, b, OutlineFrom(col), 0.f, 0, thick + 1.f);
    dl->AddRect(a, b, col, 0.f, 0, thick);
}
static inline void OutlineText(ImDrawList* dl, ImFont* f, float size, ImVec2 p, ImU32 col, const char* s) {
    if (!s || !*s) return;
    const ImU32 ol = OutlineFrom(col);
    for (int ox = -1; ox <= 1; ++ox)
        for (int oy = -1; oy <= 1; ++oy)
            if (ox || oy)
                dl->AddText(f, size, ImVec2(p.x + (float)ox, p.y + (float)oy), ol, s);
    dl->AddText(f, size, p, col, s);
}

/// @brief One loot container published by the worker thread for the tab UI.
struct ChestInfo {
    std::string name;      ///< resolved class name (e.g. BP_Chest)
    float x = 0.f, y = 0.f, z = 0.f;
    float dist = 0.f;      ///< metres from local player
    int   rarity = 1;      ///< 1 common .. 4 legendary (heuristic)
    bool  opened = false;
    uintptr_t actor = 0;   ///< kept for the teleport/write path
};

struct Settings {
    int    active_tab   = 0;
    bool   esp_box       = true;
    int    box_type      = 0; // 0 full, 1 corner, 2 filled
    bool   esp_skeleton  = true;
    bool   esp_name      = true;
    bool   esp_distance  = true;
    bool   esp_weapon    = true;
    bool   esp_platform  = true;
    bool   esp_bot       = true;
    bool   esp_rank      = false;
    bool   esp_health    = true;
    bool   esp_head      = true;
    bool   esp_offscreen = true;
    bool   esp_lines     = true;    ///< crosshair-to-head lines
    Color  col_line      = { 0.95f, 0.35f, 0.35f, 0.55f };
    float  line_thick    = 1.f;
    bool   team_check    = false;
    bool   ignore_bots   = false;
    bool   visible_only  = false;
    bool   vis_colors    = true;
    float  max_dist      = 400.f;   ///< targets observed out to ~283 m

    Color  col_box       = { 0.937f, 0.267f, 0.267f, 0.92f };
    Color  col_box_vis   = { 0.20f, 0.85f, 0.95f, 0.92f };
    Color  col_box_invis = { 0.937f, 0.267f, 0.267f, 0.92f };
    Color  col_skeleton  = { 0.980f, 0.980f, 0.980f, 0.95f };
    Color  col_name      = { 0.980f, 0.980f, 0.980f, 0.95f };
    Color  col_distance  = { 0.631f, 0.631f, 0.671f, 0.90f };
    Color  col_weapon    = { 0.85f, 0.85f, 0.55f, 0.95f };
    Color  col_platform  = { 0.70f, 0.80f, 1.00f, 0.90f };

    float  skel_thick   = 1.5f;
    float  box_width_ratio = 0.38f;

    bool   aim           = true;
    bool   aim_auto      = true;   // lock + follow with no key held
    bool   aim_head_lock = false;  // opt-in; off so the FOV auto path is active
    bool   aim_global    = false;  // opt-in; overrides head lock only when enabled
    bool   no_recoil     = true;
    bool   no_spread     = true;
    bool   bullet_follow = true;
    int    aim_key       = 0x02;
    bool   aim_hold      = true;
    bool   aim_lock      = true;
    bool   aim_prediction = true;
    bool   aim_vis_check  = false;
    bool   aim_ignore_knocked = true;
    bool   aim_ignore_bots    = false;
    float  aim_fov       = 90.f;   // degrees — converted to pixels with the live camera FOV
    float  aim_smooth    = 4.f;    // lower = faster tracking (1 = instant, 20 = slow)
    float  aim_snap      = 1.f;    // 0..1, instant correction on target acquisition
    int    aim_bone      = 0;
    bool   aim_fov_ring  = true;

    // ---- continuous FOV lock -------------------------------------------
    float  fov_radius     = 30.f;   ///< pixels around crosshair for acquisition
    float  smooth_factor  = 0.35f;  ///< 0.1 = slow, 1.0 = instant
    int    lock_timeout_ms = 800;   ///< release after target unavailable this long
    bool   aim_at_head    = true;   ///< head bone vs capsule centre

    // ---- triggerbot ----------------------------------------------------
    bool   trigger_enabled = false;
    int    trigger_key     = 0;      ///< 0 = automatic, otherwise VK code
    float  trigger_fov     = 14.f;   ///< degrees around crosshair
    int    trigger_delay   = 55;     ///< ms reaction delay

    bool   radar         = true;
    bool   radar_drag    = false;
    bool   radar_names   = true;
    bool   radar_sweep   = true;
    int    radar_corner  = 1;      // 0 TL, 1 TR, 2 BL, 3 BR
    float  radar_size    = 120.f;
    float  radar_range   = 150.f;

    // ---- 11/24/2026 dump additions ---------------------------------------
    bool   debug_hud     = false;      ///< top-left live telemetry (always on when set)
    float  aim_follow_gain = 0.60f;    ///< 0..1, FOV follow vs player input
    bool   aim_smart_bone = true;      ///< head, chest after 2 misses, pelvis crouched
    bool   bullet_clip   = false;      ///< off by default — hold clip_key for a shot window
    int    clip_key      = 0x10;       ///< VK_SHIFT by default
    float  clip_hold_ms  = 150.f;      ///< per-shot clip window

    bool   crosshair     = false;
    bool   streamproof   = false;

    // ---- chest finder -------------------------------------------------
    int    chest_filter   = 2;    ///< 0 all, 1 uncommon+, 2 rare+, 3 epic+, 4 legendary
    float  chest_max_dist = 300.f;
    bool   chest_markers  = true; ///< draw markers for the listed chests
};

class Overlay {
public:
    int screen_w = 0, screen_h = 0;
    Settings cfg{};
    bool  menu_open = false;  // direct member, same as Optoware

    bool create();
    void destroy();

    /// @brief Give the window real mouse/keyboard focus for the license gate,
    ///        or restore click-through for in-game use.
    void set_interactive(bool on);
    bool interactive() const { return m_interactive; }

    void begin_frame();
    void end_frame();
    void draw_menu();

    float view_cx() const { return viewX + viewW * 0.5f; }
    float view_cy() const { return viewY + viewH * 0.5f; }

    // Real Fortnite client rect in screen coords. W2S and the FOV ring must
    // use this, not the full desktop overlay size (DPI/windowed correctness).
    float viewX = 0.f, viewY = 0.f;
    float viewW = 0.f, viewH = 0.f;

    void draw_rect       (float x, float y, float w, float h, Color c, float thick = 1.5f);
    void draw_filled_rect(float x, float y, float w, float h, Color c);
    void draw_line       (float x1, float y1, float x2, float y2, Color c, float thick = 1.f);
    void draw_circle     (float cx, float cy, float r, Color c, float thick = 1.f, int seg = 64);
    void draw_text       (float x, float y, const char* s, Color c, float size = 12.f);
    void draw_corner_box (float x, float y, float w, float h, Color c, float thick = 1.5f);

    ImFont* font_esp()  { return m_font_esp; }
    ImFont* font_ui()   { return m_font_ui ? m_font_ui : m_font_esp; }
    ImFont* font_title(){ return m_font_title ? m_font_title : font_ui(); }
    int fps() const { return m_fps; }

    // Published by the cheat worker; read by the Chests tab and markers.
    std::vector<ChestInfo> m_chests;
    int m_chest_total = 0;
    std::string m_chest_debug;   ///< actor/decoded/match counts + sample class names
    std::function<void(float, float, float)> on_teleport;   ///< set by Cheat::init

    // All members public so cursor_over_ui can access them (same as Optoware)
    bool m_interactive = false;
    HWND m_hwnd = nullptr;
    ID3D11Device*           m_dev = nullptr;
    ID3D11DeviceContext*    m_ctx = nullptr;
    IDXGISwapChain1*        m_sc  = nullptr;
    ID3D11RenderTargetView* m_rtv = nullptr;
    ID3D11BlendState*       m_blend = nullptr;
    IDCompositionTarget*    m_dcomp_target = nullptr;
    IDCompositionVisual*    m_dcomp_visual = nullptr;
    IDCompositionDevice*    m_dcomp_dev = nullptr;

    ImFont* m_font_esp   = nullptr;
    ImFont* m_font_bold  = nullptr;
    ImFont* m_font_ui    = nullptr;
    ImFont* m_font_title = nullptr;

    ImVec2 m_menu_pos{ 0, 0 };
    ImVec2 m_menu_size{ 0, 0 };
    bool m_prev_ins = false;
    int  m_fps = 0, m_fps_frames = 0;
    int  m_dbg_targets = 0;
    int  m_dbg_aim_locked = 0;
    float m_dbg_aim_cross = 0.f;
    LARGE_INTEGER m_qpf{}, m_fps_last{}, m_frame_last{};
    HHOOK m_kb_hook = nullptr;
    HHOOK m_mouse_hook = nullptr;
    HWND  m_input_hwnd = nullptr; // message-only window (not the overlay / console)
    std::thread m_input_thread;
    std::atomic<bool> m_input_run{ false };
    DWORD m_input_tid = 0;
    std::atomic<int> insert_clicks{ 0 };
    std::atomic<bool> insert_held{ false };
    // Bitmask of currently held mouse buttons (VK_LBUTTON etc)
    // Fed by dedicated LL-hook thread + Raw Input INPUTSINK (FN focus safe).
    std::atomic<uint32_t> mouse_down{ 0 };
    ULONGLONG m_last_toggle_ms = 0;

    void apply_style();
    void start_input_thread();
    void stop_input_thread();

    // True if aim_key is held — never relies on GetAsyncKeyState for mouse
    // (Fortnite exclusive raw input blanks GAKS while the game is focused).
    bool key_held(int vk) const {
        if (vk == VK_LBUTTON || vk == VK_RBUTTON || vk == VK_MBUTTON ||
            vk == VK_XBUTTON1 || vk == VK_XBUTTON2) {
            return (mouse_down.load(std::memory_order_relaxed) & (1u << (vk & 31))) != 0;
        }
        if (vk == VK_INSERT)
            return insert_held.load(std::memory_order_relaxed);
        return (GetAsyncKeyState(vk) & 0x8000) != 0;
    }
};

static Overlay* s_ov = nullptr;

static void mouse_set(int vk, bool down) {
    if (!s_ov) return;
    uint32_t bit = 1u << (vk & 31);
    if (down) s_ov->mouse_down.fetch_or(bit, std::memory_order_relaxed);
    else      s_ov->mouse_down.fetch_and(~bit, std::memory_order_relaxed);
}

static void insert_set(bool down) {
    if (!s_ov) return;
    if (!down) {
        s_ov->insert_held.store(false, std::memory_order_relaxed);
        return;
    }
    if (!s_ov->insert_held.exchange(true, std::memory_order_relaxed))
        s_ov->insert_clicks.fetch_add(1, std::memory_order_relaxed);
}

// LL hooks must live on a dedicated thread that never Sleeps. Windows silently
// removes WH_*_LL hooks when the installing thread stalls past LowLevelHooksTimeout
// (common when the render thread caps FPS with Sleep while FN is focused).
static LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && s_ov) {
        auto* info = reinterpret_cast<KBDLLHOOKSTRUCT*>(lParam);
        if (info && (info->vkCode == VK_INSERT || info->vkCode == VK_F8)) {
            const bool up = (wParam == WM_KEYUP || wParam == WM_SYSKEYUP) || (info->flags & LLKHF_UP);
            insert_set(!up);
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

static LRESULT CALLBACK LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && s_ov) {
        switch (wParam) {
        case WM_LBUTTONDOWN: mouse_set(VK_LBUTTON, true); break;
        case WM_LBUTTONUP:   mouse_set(VK_LBUTTON, false); break;
        case WM_RBUTTONDOWN: mouse_set(VK_RBUTTON, true); break;
        case WM_RBUTTONUP:   mouse_set(VK_RBUTTON, false); break;
        case WM_MBUTTONDOWN: mouse_set(VK_MBUTTON, true); break;
        case WM_MBUTTONUP:   mouse_set(VK_MBUTTON, false); break;
        case WM_XBUTTONDOWN: {
            auto* mi = reinterpret_cast<MSLLHOOKSTRUCT*>(lParam);
            int xb = (HIWORD(mi->mouseData) == XBUTTON1) ? VK_XBUTTON1 : VK_XBUTTON2;
            mouse_set(xb, true);
            break;
        }
        case WM_XBUTTONUP: {
            auto* mi = reinterpret_cast<MSLLHOOKSTRUCT*>(lParam);
            int xb = (HIWORD(mi->mouseData) == XBUTTON1) ? VK_XBUTTON1 : VK_XBUTTON2;
            mouse_set(xb, false);
            break;
        }
        default: break;
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

static void handle_raw_input(HRAWINPUT handle) {
    if (!s_ov) return;
    UINT need = 0;
    if (GetRawInputData(handle, RID_INPUT, nullptr, &need, sizeof(RAWINPUTHEADER)) == (UINT)-1 || !need)
        return;
    // Stack for typical mouse/kbd packets; heap fallback if oversized.
    alignas(RAWINPUT) unsigned char stack[512];
    unsigned char* buf = (need <= sizeof(stack)) ? stack : (unsigned char*)malloc(need);
    if (!buf) return;
    UINT got = GetRawInputData(handle, RID_INPUT, buf, &need, sizeof(RAWINPUTHEADER));
    if (got == (UINT)-1) {
        if (buf != stack) free(buf);
        return;
    }
    auto* raw = reinterpret_cast<RAWINPUT*>(buf);
    if (raw->header.dwType == RIM_TYPEMOUSE) {
        const USHORT f = raw->data.mouse.usButtonFlags;
        if (f & RI_MOUSE_LEFT_BUTTON_DOWN)   mouse_set(VK_LBUTTON, true);
        if (f & RI_MOUSE_LEFT_BUTTON_UP)     mouse_set(VK_LBUTTON, false);
        if (f & RI_MOUSE_RIGHT_BUTTON_DOWN)  mouse_set(VK_RBUTTON, true);
        if (f & RI_MOUSE_RIGHT_BUTTON_UP)    mouse_set(VK_RBUTTON, false);
        if (f & RI_MOUSE_MIDDLE_BUTTON_DOWN) mouse_set(VK_MBUTTON, true);
        if (f & RI_MOUSE_MIDDLE_BUTTON_UP)   mouse_set(VK_MBUTTON, false);
        if (f & RI_MOUSE_BUTTON_4_DOWN)      mouse_set(VK_XBUTTON1, true);
        if (f & RI_MOUSE_BUTTON_4_UP)        mouse_set(VK_XBUTTON1, false);
        if (f & RI_MOUSE_BUTTON_5_DOWN)      mouse_set(VK_XBUTTON2, true);
        if (f & RI_MOUSE_BUTTON_5_UP)        mouse_set(VK_XBUTTON2, false);
    } else if (raw->header.dwType == RIM_TYPEKEYBOARD) {
        const RAWKEYBOARD& kb = raw->data.keyboard;
        if (kb.VKey == VK_INSERT) {
            const bool up = (kb.Flags & RI_KEY_BREAK) != 0;
            insert_set(!up);
        }
    }
    if (buf != stack) free(buf);
}

// Drain Raw Input queue (in addition to WM_INPUT) — FN floods the buffer in-game.
static void drain_raw_input_buffer() {
    alignas(RAWINPUT) unsigned char stack[64 * 1024];
    UINT cb = sizeof(stack);
    int count = (int)GetRawInputBuffer(reinterpret_cast<PRAWINPUT>(stack), &cb, sizeof(RAWINPUTHEADER));
    if (count <= 0) return;
    auto* raw = reinterpret_cast<RAWINPUT*>(stack);
    for (int i = 0; i < count; ++i) {
        if (raw->header.dwType == RIM_TYPEMOUSE) {
            const USHORT f = raw->data.mouse.usButtonFlags;
            if (f & RI_MOUSE_LEFT_BUTTON_DOWN)   mouse_set(VK_LBUTTON, true);
            if (f & RI_MOUSE_LEFT_BUTTON_UP)     mouse_set(VK_LBUTTON, false);
            if (f & RI_MOUSE_RIGHT_BUTTON_DOWN)  mouse_set(VK_RBUTTON, true);
            if (f & RI_MOUSE_RIGHT_BUTTON_UP)    mouse_set(VK_RBUTTON, false);
            if (f & RI_MOUSE_MIDDLE_BUTTON_DOWN) mouse_set(VK_MBUTTON, true);
            if (f & RI_MOUSE_MIDDLE_BUTTON_UP)   mouse_set(VK_MBUTTON, false);
            if (f & RI_MOUSE_BUTTON_4_DOWN)      mouse_set(VK_XBUTTON1, true);
            if (f & RI_MOUSE_BUTTON_4_UP)        mouse_set(VK_XBUTTON1, false);
            if (f & RI_MOUSE_BUTTON_5_DOWN)      mouse_set(VK_XBUTTON2, true);
            if (f & RI_MOUSE_BUTTON_5_UP)        mouse_set(VK_XBUTTON2, false);
        } else if (raw->header.dwType == RIM_TYPEKEYBOARD) {
            const RAWKEYBOARD& kb = raw->data.keyboard;
            if (kb.VKey == VK_INSERT || kb.VKey == VK_F8) {
                const bool up = (kb.Flags & RI_KEY_BREAK) != 0;
                insert_set(!up);
            }
        }
        raw = reinterpret_cast<RAWINPUT*>(
            reinterpret_cast<unsigned char*>(raw) +
            ((raw->header.dwSize + sizeof(size_t) - 1) & ~(sizeof(size_t) - 1)));
    }
}

// Share input state with Fortnite's UI thread so GetAsyncKeyState sees in-game keys.
// Without this, FN exclusive mode makes INSERT/RMB look "dead" until cursor mode.
static void poll_attached_keys() {
    static DWORD attached_tid = 0;
    static bool prev_ins = false;
    static bool prev_f8 = false;
    static bool logged_attach = false;

    HWND game = FindWindowA("UnrealWindow", nullptr);
    if (!game) game = GetForegroundWindow();
    DWORD pid = 0;
    DWORD tid = game ? GetWindowThreadProcessId(game, &pid) : 0;

    if (tid != attached_tid) {
        if (attached_tid)
            AttachThreadInput(GetCurrentThreadId(), attached_tid, FALSE);
        attached_tid = 0;
        if (tid && tid != GetCurrentThreadId()) {
            if (AttachThreadInput(GetCurrentThreadId(), tid, TRUE)) {
                attached_tid = tid;
                if (!logged_attach) {
                    printf("[input] AttachThreadInput OK tid=%lu\n", (unsigned long)tid);
                    fflush(stdout);
                    logged_attach = true;
                }
            } else if (!logged_attach) {
                printf("[input] AttachThreadInput FAILED err=%lu (run as Admin)\n", GetLastError());
                fflush(stdout);
                logged_attach = true;
            }
        }
    }

    const bool ins = (GetAsyncKeyState(VK_INSERT) & 0x8000) != 0;
    const bool f8  = (GetAsyncKeyState(VK_F8) & 0x8000) != 0;
    if ((ins && !prev_ins) || (f8 && !prev_f8))
        insert_set(true);
    if (!ins && !f8)
        insert_set(false);
    prev_ins = ins;
    prev_f8 = f8;

    // Mouse: do NOT force-down from GAKS (exclusive RI blanks it and we never
    // got matching ups → stuck aim). Hooks/raw own downs+ups.
    // Only clear on a real GAKS falling edge while attached (cursor/UI mode).
    static uint32_t prev_gaks_mouse = 0;
    uint32_t gaks_mouse = 0;
    auto gaks_bit = [&](int vk) {
        if (GetAsyncKeyState(vk) & 0x8000) gaks_mouse |= (1u << (vk & 31));
    };
    gaks_bit(VK_LBUTTON);
    gaks_bit(VK_RBUTTON);
    gaks_bit(VK_MBUTTON);
    gaks_bit(VK_XBUTTON1);
    gaks_bit(VK_XBUTTON2);
    uint32_t released = prev_gaks_mouse & ~gaks_mouse;
    if (released && attached_tid) {
        if (released & (1u << (VK_LBUTTON & 31)))  mouse_set(VK_LBUTTON, false);
        if (released & (1u << (VK_RBUTTON & 31)))  mouse_set(VK_RBUTTON, false);
        if (released & (1u << (VK_MBUTTON & 31)))  mouse_set(VK_MBUTTON, false);
        if (released & (1u << (VK_XBUTTON1 & 31))) mouse_set(VK_XBUTTON1, false);
        if (released & (1u << (VK_XBUTTON2 & 31))) mouse_set(VK_XBUTTON2, false);
    }
    prev_gaks_mouse = gaks_mouse;

    // Focus left the game — drop any stuck buttons (missed UP while unhooking etc.)
    static HWND prev_fg = nullptr;
    HWND fg = GetForegroundWindow();
    if (prev_fg && fg != prev_fg && s_ov) {
        char cls[64]{};
        GetClassNameA(fg, cls, sizeof(cls));
        if (strcmp(cls, "UnrealWindow") != 0)
            s_ov->mouse_down.store(0, std::memory_order_relaxed);
    }
    prev_fg = fg;
}

static bool cursor_over_ui(POINT pt) {
    if (!s_ov) return false;
    if (s_ov->m_interactive) return true;   // license gate owns all clicks
    if (!s_ov->menu_open) return false;
    if (pt.x >= (LONG)s_ov->m_menu_pos.x && pt.x <= (LONG)(s_ov->m_menu_pos.x + s_ov->m_menu_size.x) &&
        pt.y >= (LONG)s_ov->m_menu_pos.y && pt.y <= (LONG)(s_ov->m_menu_pos.y + s_ov->m_menu_size.y))
        return true;
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (ctx) {
        for (ImGuiWindow* w : ctx->Windows) {
            if (!(w->Flags & ImGuiWindowFlags_Popup)) continue;
            if (!w->WasActive && !w->Active) continue;
            const ImRect& r = w->Rect();
            if (pt.x >= (LONG)r.Min.x && pt.x <= (LONG)r.Max.x &&
                pt.y >= (LONG)r.Min.y && pt.y <= (LONG)r.Max.y)
                return true;
        }
    }
    return false;
}

static LRESULT CALLBACK OvWndProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (ImGui_ImplWin32_WndProcHandler(h, msg, w, l)) return 1;
    if (msg == WM_NCHITTEST) {
        POINT pt{ (LONG)(short)LOWORD(l), (LONG)(short)HIWORD(l) };
        return cursor_over_ui(pt) ? HTCLIENT : HTTRANSPARENT;
    }
    return DefWindowProcA(h, msg, w, l);
}

// Message-only window: owns Raw Input + hotkeys. Independent of console focus
// and overlay Sleep — this is why "console open worked / minimize broke".
static LRESULT CALLBACK InputWndProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_INPUT) {
        handle_raw_input((HRAWINPUT)l);
        return 0;
    }
    if (msg == WM_HOTKEY && (w == 1 || w == 2)) {
        // 1=INSERT 2=F8 — RegisterHotKey path (focus-independent when allowed)
        insert_set(true);
        insert_set(false);
        return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}
