#include "../../include/render/overlay.hpp"

// =============================================================================
// Overlay implementation — exact copy of Optoware's pattern
// =============================================================================

bool Overlay::create() {
    QueryPerformanceFrequency(&m_qpf);
    QueryPerformanceCounter(&m_fps_last);
    m_frame_last = m_fps_last;

    ImGui_ImplWin32_EnableDpiAwareness();
    s_ov = this;

    HINSTANCE hinst = GetModuleHandleA(nullptr);
    WNDCLASSEXA wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = OvWndProc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = "FNwareOv";
    RegisterClassExA(&wc);

    screen_w = GetSystemMetrics(SM_CXSCREEN);
    screen_h = GetSystemMetrics(SM_CYSCREEN);

    m_hwnd = CreateWindowExA(
        WS_EX_TOPMOST | WS_EX_TRANSPARENT | WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        "FNwareOv", "fnware", WS_POPUP,
        0, 0, screen_w, screen_h, nullptr, nullptr, hinst, nullptr);
    if (!m_hwnd) return false;

    MARGINS margins{ -1, -1, -1, -1 };
    DwmExtendFrameIntoClientArea(m_hwnd, &margins);
    SetLayeredWindowAttributes(m_hwnd, 0, 255, LWA_ALPHA);
    ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
    SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, screen_w, screen_h,
                 SWP_SHOWWINDOW | SWP_NOACTIVATE);

    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                   nullptr, 0, D3D11_SDK_VERSION, &m_dev, nullptr, &m_ctx);
    if (FAILED(hr)) return false;

    IDXGIDevice* dxg_dev = nullptr;
    IDXGIAdapter* ada = nullptr;
    IDXGIFactory2* fac = nullptr;
    m_dev->QueryInterface(__uuidof(IDXGIDevice), (void**)&dxg_dev);
    if (dxg_dev) dxg_dev->GetAdapter(&ada);
    if (ada) ada->GetParent(__uuidof(IDXGIFactory2), (void**)&fac);

    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = (UINT)screen_w; sd.Height = (UINT)screen_h;
    sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.Scaling = DXGI_SCALING_STRETCH;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    sd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;

    bool used_dcomp = true;
    hr = fac->CreateSwapChainForComposition(m_dev, &sd, nullptr, &m_sc);
    if (FAILED(hr)) {
        used_dcomp = false;
        sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        hr = fac->CreateSwapChainForHwnd(m_dev, m_hwnd, &sd, nullptr, nullptr, &m_sc);
        if (FAILED(hr)) { fac->Release(); ada->Release(); dxg_dev->Release(); return false; }
    }

    if (IDXGISwapChain2* sc2 = nullptr; SUCCEEDED(m_sc->QueryInterface(&sc2))) {
        sc2->SetMaximumFrameLatency(1); sc2->Release();
    }

    if (used_dcomp) {
        hr = DCompositionCreateDevice(dxg_dev, __uuidof(IDCompositionDevice), (void**)&m_dcomp_dev);
        if (SUCCEEDED(hr)) hr = m_dcomp_dev->CreateTargetForHwnd(m_hwnd, TRUE, &m_dcomp_target);
        if (SUCCEEDED(hr)) hr = m_dcomp_dev->CreateVisual(&m_dcomp_visual);
        if (SUCCEEDED(hr)) hr = m_dcomp_visual->SetContent(m_sc);
        if (SUCCEEDED(hr)) hr = m_dcomp_target->SetRoot(m_dcomp_visual);
        if (SUCCEEDED(hr)) hr = m_dcomp_dev->Commit();
        if (FAILED(hr)) { used_dcomp = false; }
    }

    if (dxg_dev) dxg_dev->Release();
    if (ada) ada->Release();
    if (fac) fac->Release();

    D3D11_BLEND_DESC bd{};
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    m_dev->CreateBlendState(&bd, &m_blend);

    ID3D11Texture2D* back = nullptr;
    m_sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&back);
    if (back) {
        D3D11_RENDER_TARGET_VIEW_DESC rtv{};
        rtv.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        rtv.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        m_dev->CreateRenderTargetView(back, &rtv, &m_rtv);
        back->Release();
    }
    D3D11_VIEWPORT vp{ 0, 0, (FLOAT)screen_w, (FLOAT)screen_h, 0.f, 1.f };
    m_ctx->RSSetViewports(1, &vp);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    ImFontConfig fc;
    fc.OversampleH = 2; fc.OversampleV = 2;
    m_font_esp   = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\consola.ttf", 14.f, &fc);
    m_font_ui    = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 15.f, &fc);
    m_font_title = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\seguisb.ttf", 19.f, &fc);
    m_font_bold  = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\arialbd.ttf", 15.f);
    if (!m_font_esp)   m_font_esp = io.Fonts->AddFontDefault();
    if (!m_font_ui)    m_font_ui = m_font_esp;
    if (!m_font_title) m_font_title = m_font_ui;
    if (!m_font_bold)  m_font_bold = m_font_title;
    io.FontDefault = m_font_ui;   // no blocky built-in bitmap font anywhere

    ImGui_ImplWin32_Init(m_hwnd);
    ImGui_ImplDX11_Init(m_dev, m_ctx);
    apply_style();

    start_input_thread();
    return true;
}

void Overlay::set_interactive(bool on) {
    // Do NOT touch the layered/DWM style here. Changing GWL_EXSTYLE on the
    // composition-backed window made the gate render as a black rectangle.
    // Input is injected from the hook state in begin_frame() instead.
    m_interactive = on;
}

void Overlay::start_input_thread() {
    if (m_input_run.load()) return;
    m_input_run = true;
    m_input_thread = std::thread([this] {
        m_input_tid = GetCurrentThreadId();
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = InputWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"FNwareInputSink";
        RegisterClassExW(&wc);

        m_input_hwnd = CreateWindowExW(
            0, L"FNwareInputSink", L"fnware-input", 0,
            0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);

        RAWINPUTDEVICE rid[2]{};
        rid[0].usUsagePage = 0x01;
        rid[0].usUsage     = 0x06;
        rid[0].dwFlags     = RIDEV_INPUTSINK;
        rid[0].hwndTarget  = m_input_hwnd;
        rid[1].usUsagePage = 0x01;
        rid[1].usUsage     = 0x02;
        rid[1].dwFlags     = RIDEV_INPUTSINK;
        rid[1].hwndTarget  = m_input_hwnd;
        BOOL raw_ok = RegisterRawInputDevices(rid, 2, sizeof(RAWINPUTDEVICE));

        BOOL hot_ins = RegisterHotKey(m_input_hwnd, 1, MOD_NOREPEAT, VK_INSERT);
        BOOL hot_f8  = RegisterHotKey(m_input_hwnd, 2, MOD_NOREPEAT, VK_F8);

        HMODULE mod = GetModuleHandleW(nullptr);
        m_kb_hook = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelKeyboardProc, mod, 0);
        m_mouse_hook = SetWindowsHookExW(WH_MOUSE_LL, LowLevelMouseProc, mod, 0);

        printf("[input] sink=%p raw=%d hotINSERT=%d hotF8=%d kb=%p mouse=%p\n",
               (void*)m_input_hwnd, (int)raw_ok, (int)hot_ins, (int)hot_f8,
               (void*)m_kb_hook, (void*)m_mouse_hook);
        printf("[input] menu: INSERT or F8  |  aim: hold RMB while FN is focused\n");
        fflush(stdout);

        ULONGLONG last_hook_check = GetTickCount64();
        while (m_input_run.load(std::memory_order_relaxed)) {
            // Always drain the queue (don't only peek after MsgWait wakes).
            MSG msg{};
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) {
                    m_input_run = false;
                    break;
                }
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (!m_input_run.load(std::memory_order_relaxed)) break;

            drain_raw_input_buffer();
            poll_attached_keys();

            // Only repair missing hooks — never Unhook/rehook on a timer.
            // Rehooking every 3s created a gap that swallowed RMB UP → stuck aim.
            ULONGLONG now = GetTickCount64();
            if (now - last_hook_check > 2000) {
                last_hook_check = now;
                if (!m_kb_hook)
                    m_kb_hook = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelKeyboardProc, mod, 0);
                if (!m_mouse_hook)
                    m_mouse_hook = SetWindowsHookExW(WH_MOUSE_LL, LowLevelMouseProc, mod, 0);
            }

            MsgWaitForMultipleObjects(0, nullptr, FALSE, 5, QS_ALLINPUT);
        }

        DWORD at_dummy = 0; (void)at_dummy;
        HWND game = FindWindowA("UnrealWindow", nullptr);
        if (game) {
            DWORD pid = 0;
            DWORD tid = GetWindowThreadProcessId(game, &pid);
            if (tid) AttachThreadInput(GetCurrentThreadId(), tid, FALSE);
        }

        if (m_kb_hook) { UnhookWindowsHookEx(m_kb_hook); m_kb_hook = nullptr; }
        if (m_mouse_hook) { UnhookWindowsHookEx(m_mouse_hook); m_mouse_hook = nullptr; }
        if (m_input_hwnd) {
            UnregisterHotKey(m_input_hwnd, 1);
            UnregisterHotKey(m_input_hwnd, 2);
            RAWINPUTDEVICE drop[2]{};
            drop[0].usUsagePage = 0x01; drop[0].usUsage = 0x06;
            drop[0].dwFlags = RIDEV_REMOVE; drop[0].hwndTarget = nullptr;
            drop[1].usUsagePage = 0x01; drop[1].usUsage = 0x02;
            drop[1].dwFlags = RIDEV_REMOVE; drop[1].hwndTarget = nullptr;
            RegisterRawInputDevices(drop, 2, sizeof(RAWINPUTDEVICE));
            DestroyWindow(m_input_hwnd);
            m_input_hwnd = nullptr;
        }
        UnregisterClassW(L"FNwareInputSink", GetModuleHandleW(nullptr));
        m_input_tid = 0;
    });
}

void Overlay::stop_input_thread() {
    if (!m_input_run.exchange(false)) {
        if (m_input_thread.joinable()) m_input_thread.join();
        return;
    }
    if (m_input_tid)
        PostThreadMessageW(m_input_tid, WM_QUIT, 0, 0);
    if (m_input_thread.joinable())
        m_input_thread.join();
}

void Overlay::apply_style() {
    // Soft glass surfaces: generous radii, thin borders, no hard block edges.
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 16.f; s.FrameRounding = 9.f; s.GrabRounding = 9.f;
    s.ChildRounding = 12.f; s.PopupRounding = 10.f; s.TabRounding = 8.f;
    s.WindowPadding = { 18.f, 16.f }; s.FramePadding = { 10.f, 7.f };
    s.ItemSpacing = { 10.f, 9.f }; s.ItemInnerSpacing = { 8.f, 6.f };
    s.WindowBorderSize = 1.f; s.ChildBorderSize = 1.f; s.FrameBorderSize = 1.f;
    s.ScrollbarSize = 9.f; s.GrabMinSize = 12.f;
    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]        = ImVec4(0.055f, 0.052f, 0.080f, 0.97f);
    c[ImGuiCol_ChildBg]         = ImVec4(0.070f, 0.065f, 0.105f, 0.60f);
    c[ImGuiCol_PopupBg]         = ImVec4(0.075f, 0.070f, 0.115f, 0.98f);
    c[ImGuiCol_Border]          = ImVec4(0.36f, 0.30f, 0.58f, 0.35f);
    c[ImGuiCol_BorderShadow]    = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg]         = ImVec4(0.10f, 0.09f, 0.16f, 0.85f);
    c[ImGuiCol_FrameBgHovered]  = ImVec4(0.15f, 0.13f, 0.24f, 0.95f);
    c[ImGuiCol_FrameBgActive]   = ImVec4(0.21f, 0.17f, 0.34f, 1.f);
    c[ImGuiCol_CheckMark]       = ImVec4(0.74f, 1.00f, 0.42f, 1.f);
    c[ImGuiCol_SliderGrab]      = ImVec4(0.62f, 0.42f, 1.00f, 1.f);
    c[ImGuiCol_SliderGrabActive]= ImVec4(0.76f, 0.58f, 1.00f, 1.f);
    c[ImGuiCol_Header]          = ImVec4(0.22f, 0.17f, 0.36f, 0.75f);
    c[ImGuiCol_HeaderHovered]   = ImVec4(0.30f, 0.23f, 0.48f, 0.90f);
    c[ImGuiCol_HeaderActive]    = ImVec4(0.40f, 0.31f, 0.66f, 1.f);
    c[ImGuiCol_Button]          = ImVec4(0.14f, 0.12f, 0.22f, 0.95f);
    c[ImGuiCol_ButtonHovered]   = ImVec4(0.28f, 0.22f, 0.44f, 1.f);
    c[ImGuiCol_ButtonActive]    = ImVec4(0.42f, 0.32f, 0.70f, 1.f);
    c[ImGuiCol_Text]            = ImVec4(0.95f, 0.94f, 0.99f, 1.f);
    c[ImGuiCol_TextDisabled]    = ImVec4(0.60f, 0.57f, 0.72f, 1.f);
    c[ImGuiCol_ScrollbarBg]     = ImVec4(0.06f, 0.05f, 0.09f, 0.5f);
    c[ImGuiCol_ScrollbarGrab]   = ImVec4(0.30f, 0.25f, 0.46f, 0.9f);
}

void Overlay::begin_frame() {
    // Track the real Fortnite client rect in desktop coordinates. Projection
    // uses this, not the full-screen overlay size (fixes windowed/DPI offsets).
    HWND game = FindWindowA("UnrealWindow", nullptr);
    if (!game) game = FindWindowA(nullptr, "FortniteClient-Win64-Shipping");
    if (game) {
        RECT client{};
        if (GetClientRect(game, &client)) {
            POINT origin{};
            ClientToScreen(game, &origin);
            const float width = static_cast<float>(client.right - client.left);
            const float height = static_cast<float>(client.bottom - client.top);
            if (width > 100.f && height > 100.f) {
                viewX = static_cast<float>(origin.x);
                viewY = static_cast<float>(origin.y);
                viewW = width;
                viewH = height;
            }
        }
    }
    if (viewW <= 0.f || viewH <= 0.f) {
        viewX = 0.f; viewY = 0.f;
        viewW = static_cast<float>(screen_w);
        viewH = static_cast<float>(screen_h);
    }

    // Overlay hwnd pump — Raw Input WM_INPUT is delivered here.
    // LL-hook callbacks are pumped on the dedicated input thread.
    MSG msg{};
    while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg); DispatchMessageA(&msg);
    }

    int clicks = insert_clicks.exchange(0, std::memory_order_relaxed);
    const ULONGLONG now_ms = GetTickCount64();
    if (clicks > 0 && now_ms - m_last_toggle_ms > 200) {
        menu_open = !menu_open;
        m_last_toggle_ms = now_ms;
        printf("[input] INSERT -> menu %s\n", menu_open ? "OPEN" : "closed");
        fflush(stdout);
    }

    static ULONGLONG last_input_dbg = 0;
    if (now_ms - last_input_dbg > 2000) {
        last_input_dbg = now_ms;
        uint32_t md = mouse_down.load(std::memory_order_relaxed);
        char fg[128] = "?";
        HWND f = GetForegroundWindow();
        if (f) GetClassNameA(f, fg, sizeof(fg));
        printf("[input] rmb=%d lmb=%d insert=%d menu=%d fg=%s\n",
               (md >> (VK_RBUTTON & 31)) & 1,
               (md >> (VK_LBUTTON & 31)) & 1,
               (int)insert_held.load(std::memory_order_relaxed),
               (int)menu_open,
               fg);
        fflush(stdout);
    }

    ++m_fps_frames;
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2((float)screen_w, (float)screen_h);

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();

    // Mouse always comes from the low-level hook: the overlay window stays
    // click-through for the game, so WM_LBUTTONDOWN never reaches its WndProc.
    const uint32_t md = mouse_down.load(std::memory_order_relaxed);
    io.MouseDown[0] = (md & (1u << (VK_LBUTTON & 31))) != 0;
    io.MouseDown[1] = (md & (1u << (VK_RBUTTON & 31))) != 0;
    POINT pt{}; GetCursorPos(&pt);
    io.MousePos.x = (float)pt.x; io.MousePos.y = (float)pt.y;

    // Same for keyboard during the gate: inject characters from key transitions
    // so InputText works even when the console/game owns the real keyboard focus.
    if (m_interactive) {
        static bool previous[256] = {};
        BYTE keyboardState[256] = {};
        GetKeyboardState(keyboardState);
        for (int vk = 8; vk < 256; ++vk) {
            const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
            if (down && !previous[vk]) {
                if (vk == VK_BACK) io.AddKeyEvent(ImGuiKey_Backspace, true);
                else if (vk == VK_RETURN) io.AddKeyEvent(ImGuiKey_Enter, true);
                else {
                    WCHAR unicode[4] = {};
                    const UINT scan = MapVirtualKeyW(static_cast<UINT>(vk), MAPVK_VK_TO_VSC);
                    const int count = ToUnicode(static_cast<UINT>(vk), scan, keyboardState,
                                                unicode, 4, 0);
                    if (count == 1) io.AddInputCharacter(static_cast<unsigned int>(unicode[0]));
                }
            } else if (!down && previous[vk]) {
                if (vk == VK_BACK) io.AddKeyEvent(ImGuiKey_Backspace, false);
                else if (vk == VK_RETURN) io.AddKeyEvent(ImGuiKey_Enter, false);
            }
            previous[vk] = down;
        }
    }

    ImGui::NewFrame();

    // Clear
    float clr[4] = { 0, 0, 0, 0 };
    m_ctx->OMSetRenderTargets(1, &m_rtv, nullptr);
    m_ctx->ClearRenderTargetView(m_rtv, clr);
    m_ctx->OMSetBlendState(m_blend, nullptr, 0xFFFFFFFF);
}

void Overlay::end_frame() {
    LARGE_INTEGER now; QueryPerformanceCounter(&now);
    double el = (double)(now.QuadPart - m_fps_last.QuadPart) / m_qpf.QuadPart;
    if (el >= 1.0) { m_fps = m_fps_frames; m_fps_frames = 0; m_fps_last = now; }

    D3D11_VIEWPORT vp{ 0, 0, (FLOAT)screen_w, (FLOAT)screen_h, 0.f, 1.f };
    m_ctx->RSSetViewports(1, &vp);
    m_ctx->OMSetRenderTargets(1, &m_rtv, nullptr);
    m_ctx->OMSetBlendState(m_blend, nullptr, 0xFFFFFFFF);

    ImGui::Render();
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    m_sc->Present(0, 0);

    // Cap to 144 FPS
    QueryPerformanceCounter(&now);
    const double target = 1.0 / 144.0;
    double elapsed = (double)(now.QuadPart - m_frame_last.QuadPart) / (double)m_qpf.QuadPart;
    if (elapsed < target) {
        const double remain_ms = (target - elapsed) * 1000.0;
        if (remain_ms > 2.0) Sleep((DWORD)(remain_ms - 1.0));
    }
    m_frame_last = now;
}

void Overlay::destroy() {
    if (ImGui::GetCurrentContext()) {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
    }
    if (m_rtv) { m_rtv->Release(); m_rtv = nullptr; }
    if (m_sc)  { m_sc->Release();  m_sc  = nullptr; }
    if (m_blend){ m_blend->Release(); m_blend = nullptr; }
    if (m_dcomp_visual) { m_dcomp_visual->Release(); m_dcomp_visual = nullptr; }
    if (m_dcomp_target) { m_dcomp_target->Release(); m_dcomp_target = nullptr; }
    if (m_dcomp_dev)    { m_dcomp_dev->Release();    m_dcomp_dev = nullptr; }
    if (m_ctx) { m_ctx->Release(); m_ctx = nullptr; }
    if (m_dev) { m_dev->Release(); m_dev = nullptr; }
    stop_input_thread();
    if (m_hwnd) { DestroyWindow(m_hwnd); m_hwnd = nullptr; }
    UnregisterClassA("FNwareOv", GetModuleHandleA(nullptr));
    if (s_ov == this) s_ov = nullptr;
}

// ESP primitives
void Overlay::draw_rect(float x, float y, float w, float h, Color c, float thick) {
    OutlineRect(ImGui::GetBackgroundDrawList(), ImVec2(x,y), ImVec2(x+w,y+h), IMC(c), thick);
}
void Overlay::draw_filled_rect(float x, float y, float w, float h, Color c) {
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(x,y), ImVec2(x+w,y+h), IMC(c));
}
void Overlay::draw_corner_box(float x, float y, float w, float h, Color c, float thick) {
    float l = std::min(w, h) * 0.28f; if (l < 4.f) l = 4.f;
    if (l > w * 0.45f) l = w * 0.45f; if (l > h * 0.45f) l = h * 0.45f;
    auto L = [&](float x1, float y1, float x2, float y2) { draw_line(x1, y1, x2, y2, c, thick); };
    L(x, y, x+l, y); L(x, y, x, y+l);
    L(x+w, y, x+w-l, y); L(x+w, y, x+w, y+l);
    L(x, y+h, x+l, y+h); L(x, y+h, x, y+h-l);
    L(x+w, y+h, x+w-l, y+h); L(x+w, y+h, x+w, y+h-l);
}
void Overlay::draw_line(float x1, float y1, float x2, float y2, Color c, float thick) {
    OutlineLine(ImGui::GetBackgroundDrawList(), ImVec2(x1,y1), ImVec2(x2,y2), IMC(c), thick);
}
void Overlay::draw_circle(float cx, float cy, float r, Color c, float thick, int seg) {
    auto* dl = ImGui::GetBackgroundDrawList();
    dl->AddCircle(ImVec2(cx,cy), r, OutlineFrom(IMC(c)), seg, thick + 1.f);
    dl->AddCircle(ImVec2(cx,cy), r, IMC(c), seg, thick);
}
void Overlay::draw_text(float x, float y, const char* s, Color c, float size) {
    ImFont* f = m_font_esp ? m_font_esp : ImGui::GetFont();
    OutlineText(ImGui::GetBackgroundDrawList(), f, size, ImVec2(x, y), IMC(c), s);
}
