# ESP + aimbot source (verbatim from src/cheat.cpp)

## look_rotation / glue_view - lines 21-59
```cpp
// Absolute UE rotation (pitch, yaw) that points from the camera at a world
// point. Writing ControlRotation directly is what actually moves the view —
// RotationInput alone is only an input accumulator the game may ignore.
static FVector look_rotation(const FVector& from, const FVector& to) {
    const double dx = to.x - from.x, dy = to.y - from.y, dz = to.z - from.z;
    const double flat = std::sqrt(dx * dx + dy * dy);
    return { std::atan2(dz, flat) * (180.0 / FN_PI),
             std::atan2(dy, dx) * (180.0 / FN_PI), 0.0 };
}

// Glue the rendered view, not just an input accumulator. PlayerController's
// ControlRotation is often overwritten by game input after our frame; the
// camera cache POV is what the renderer actually uses. Writing both, then
// syncing our own W2S state, keeps the crosshair on the target's head.
static void glue_view(mem::uptr pc, const FVector& desired, Camera& cam, D3DMATRIX& vm) {
    if (!mem::good(pc)) return;
    const bool a = mem::write<FVector>(pc + off::OffsetControlRotation, desired);
    const FVector zero{};
    const bool b = mem::write<FVector>(pc + off::RotationInput, zero);
    bool c = true, d = true;
    const mem::uptr mgr = mem::read_ptr(pc + off::OffsetCameraManager);
    if (mem::good(mgr)) {
        const mem::uptr pov_rot = off::OffsetCameraPOVBase + 0x18; // FMinimalViewInfo::Rotation
        c = mem::write<FVector>(mgr + off::OffsetCameraCachePrivate + pov_rot, desired);
        d = mem::write<FVector>(mgr + off::OffsetLastFrameCameraCache + pov_rot, desired);
    }
    static ULONGLONG last_log = 0;
    const ULONGLONG now = GetTickCount64();
    if (!a || !b || !c || !d) {
        if (now - last_log > 3000) {
            last_log = now;
            printf("[aim] write ctrl=%d input=%d pov=%d last=%d err=%s\n",
                   (int)a, (int)b, (int)c, (int)d, mem::g_drv.LastError().c_str());
            fflush(stdout);
        }
    }
    cam.rotation = desired;
    vm = rot_to_matrix(cam.rotation);
}
```

## live_origin - lines 92-118
```cpp
// Read the player's transform on THIS frame. Root RelativeLocation is the
// capsule centre — the box built around it stays on the player. Mesh CTW is
// only a fallback (it sits near the feet and needs a different height model).
static bool live_origin(const RenderPlayer& p, mem::uptr live_root, FVector& out,
                        FTransform& ctw) {
    if (mem::good(live_root)) {
        FVector centre{};
        if (mem::read_raw(live_root + off::USceneComponent_RelativeLocation,
                          &centre, sizeof(FVector)) &&
            (centre.x != 0.0 || centre.y != 0.0 || centre.z != 0.0)) {
            out = centre;
            return true;
        }
    }
    if (mem::good(p.mesh) &&
        mem::read_raw(p.mesh + off::ComponentToWorld, &ctw, sizeof(FTransform)) &&
        (ctw.translation.x != 0.0 || ctw.translation.y != 0.0 || ctw.translation.z != 0.0)) {
        out = ctw.translation;
        out.z += 92.0; // CTW is mesh root; lift to capsule centre
        return true;
    }
    if (p.pos.x != 0.0 || p.pos.y != 0.0 || p.pos.z != 0.0) {
        out = p.pos;
        return true;
    }
    return false;
}
```

## aim writer + smoothing - lines 217-272
```cpp
void Cheat::aim_writer_thread() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    while (m_aim_thread_run.load(std::memory_order_relaxed)) {
        if (m_aim_pin.load(std::memory_order_relaxed)) {
            FVector rot{};
            mem::uptr pc = 0;
            {
                std::lock_guard<std::mutex> lock(m_aim_pin_mtx);
                rot = m_aim_pin_rot;
                pc = m_aim_pin_pc;
            }
            if (mem::good(pc))
                mem::write<FVector>(pc + off::OffsetControlRotation, rot);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

void Cheat::start_aim_writer() {
    if (m_aim_thread_run.exchange(true)) return;
    m_aim_thread = std::thread([this] { aim_writer_thread(); });
}

void Cheat::stop_aim_writer() {
    m_aim_thread_run.store(false);
    m_aim_pin.store(false);
    if (m_aim_thread.joinable()) m_aim_thread.join();
}

void Cheat::set_aim_pin(mem::uptr pc, const FVector& rot, bool on) {
    {
        std::lock_guard<std::mutex> lock(m_aim_pin_mtx);
        m_aim_pin_pc = pc;
        m_aim_pin_rot = rot;
    }
    m_aim_pin.store(on, std::memory_order_relaxed);
}

FVector Cheat::smoothAimRotation(const FVector& desired, const Settings& s, bool snapNow) {
    float alpha = 1.f;
    if (!snapNow && s.aim_smooth > 1.f)
        alpha = ImClamp(1.f / s.aim_smooth, 0.08f, 1.f);
    if (!m_aim_has_current || alpha >= 1.f) {
        m_aim_current_rot = desired;
        m_aim_has_current = true;
        return desired;
    }
    FVector out{};
    out.x = m_aim_current_rot.x + (desired.x - m_aim_current_rot.x) * alpha;
    float delta = desired.y - m_aim_current_rot.y;
    while (delta > 180.f) delta -= 360.f;
    while (delta < -180.f) delta += 360.f;
    out.y = m_aim_current_rot.y + delta * alpha;
    out.z = 0.f;
    m_aim_current_rot = out;
    return out;
```

## read_bones - lines 490-518
```cpp
void Cheat::read_bones(mem::uptr mesh, FVector* out) {
    if (!mem::good(mesh) || !out) return;
    for (int i = 0; i < NBONES; ++i) out[i] = {};

    int32_t bone_count = 0;
    const mem::uptr bone_data = bone_array_for(mesh, bone_count);
    if (!mem::good(bone_data)) return;

    FTransform ctw{};
    if (!mem::read_raw(mesh + off::ComponentToWorld, &ctw, sizeof(FTransform))) return;
    D3DMATRIX ctw_mat = ctw.to_matrix_with_scale();

    // One driver read for the whole bone block instead of 17 tiny reads per
    // player — this is what keeps the render thread from queueing behind the
    // worker and drawing seconds-old skeletons.
    constexpr int kMaxBones = 128; // covers every id in BONE_IDS
    const int n = std::min<int>(bone_count, kMaxBones);
    std::vector<FTransform> transforms((size_t)n);
    if (n <= 0 || !mem::read_raw(bone_data, transforms.data(),
                                 (size_t)n * sizeof(FTransform))) return;

    for (int i = 0; i < NBONES; ++i) {
        const int id = BONE_IDS[i];
        if (id < 0 || id >= n) continue;
        const FTransform& t = transforms[(size_t)id];
        const D3DMATRIX final_mat = matrix_mult(t.to_matrix_with_scale(), ctw_mat);
        out[i] = FVector(final_mat._41, final_mat._42, final_mat._43);
    }
}
```

## bone readers + w2s + skeleton - lines 679-760
```cpp
bool Cheat::read_bones_live(mem::uptr mesh, FVector* out) {
    if (!out) return false;
    for (int i = 0; i < NBONES; ++i) out[i] = {};
    read_bones(mesh, out);
    // No temporal cache: a stale bone copy is exactly what makes the skeleton
    // and aim point trail a moving player. Reject bad frames outright instead.
    auto ok = [](const FVector& v) { return v.x != 0.0 || v.y != 0.0 || v.z != 0.0; };
    int good = 0;
    for (int i = 0; i < NBONES; ++i) if (ok(out[i])) ++good;
    return ok(out[HEAD]) && good >= 8;
}

bool Cheat::read_head_live(mem::uptr mesh, FVector& out) {
    out = {};
    if (!mem::good(mesh)) return false;
    int32_t count = 0;
    const mem::uptr data = bone_array_for(mesh, count);
    const int id = BONE_IDS[HEAD];
    if (!mem::good(data) || id < 0 || id >= count) return false;
    FTransform local{}, ctw{};
    if (!mem::read_raw(data + static_cast<uintptr_t>(id) * sizeof(FTransform),
                       &local, sizeof(FTransform))) return false;
    if (!mem::read_raw(mesh + off::ComponentToWorld, &ctw, sizeof(FTransform))) return false;
    const D3DMATRIX final_mat = matrix_mult(local.to_matrix_with_scale(),
                                            ctw.to_matrix_with_scale());
    out = { final_mat._41, final_mat._42, final_mat._43 };
    return (out.x != 0.0 || out.y != 0.0 || out.z != 0.0);
}

FVector Cheat::live_root(const RenderPlayer& p) {
    // RelativeLocation ≈ capsule center (matches the tuned ±90 static box)
    if (mem::good(p.root_component)) {
        FVector loc{};
        if (mem::read_raw(p.root_component + off::USceneComponent_RelativeLocation, &loc, sizeof(FVector))) {
            if (loc.x != 0.0 || loc.y != 0.0 || loc.z != 0.0)
                return loc;
        }
    }
    if (mem::good(p.mesh)) {
        FTransform ctw{};
        if (mem::read_raw(p.mesh + off::ComponentToWorld, &ctw, sizeof(FTransform))) {
            if (ctw.translation.x != 0.0 || ctw.translation.y != 0.0 || ctw.translation.z != 0.0)
                return ctw.translation;
        }
    }
    return p.pos;
}

bool Cheat::w2s_world(const FVector& world, const Camera& cam, const D3DMATRIX& vm, FVector2D& out) {
    return w2s(world, cam.location, vm, cam.fov, m_ov->screen_w, m_ov->screen_h, out);
}

void Cheat::draw_skeleton(const RenderBones& bc, const D3DMATRIX& vm, const Camera& cam,
                           float ox, float oy, float oz, Color col, float thick) {
    if (!bc.ok) return;
    (void)ox; (void)oy; (void)oz;

    auto draw_bone_line = [&](int a, int b) {
        FVector2D sa, sb;
        if (!w2s(bc.pos[a], cam.location, vm, cam.fov, m_ov->screen_w, m_ov->screen_h, sa)) return;
        if (!w2s(bc.pos[b], cam.location, vm, cam.fov, m_ov->screen_w, m_ov->screen_h, sb)) return;
        if (sa.x < -200 || sa.y < -200 || sb.x < -200 || sb.y < -200) return;
        m_ov->draw_line((float)sa.x, (float)sa.y, (float)sb.x, (float)sb.y, col, thick);
    };

    draw_bone_line(HEAD, NECK);
    draw_bone_line(NECK, CHEST);
    draw_bone_line(CHEST, SPINE);
    draw_bone_line(SPINE, PELVIS);
    draw_bone_line(NECK, L_SHOULDER);
    draw_bone_line(L_SHOULDER, L_ELBOW);
    draw_bone_line(L_ELBOW, L_HAND);
    draw_bone_line(NECK, R_SHOULDER);
    draw_bone_line(R_SHOULDER, R_ELBOW);
    draw_bone_line(R_ELBOW, R_HAND);
    draw_bone_line(PELVIS, L_HIP);
    draw_bone_line(L_HIP, L_KNEE);
    draw_bone_line(L_KNEE, L_FOOT);
    draw_bone_line(PELVIS, R_HIP);
    draw_bone_line(R_HIP, R_KNEE);
    draw_bone_line(R_KNEE, R_FOOT);
}
```

## draw_esp - lines 762-1211
```cpp
void Cheat::draw_esp(const Snapshot& snap) {
    Settings& s = m_ov->cfg;
    float cx = m_ov->view_cx(), cy = m_ov->view_cy();
    const Camera& cam = m_cam;
    const D3DMATRIX& vm = m_view_matrix;

    int drawn = 0;
    int skel_drawn = 0;
    constexpr int kMaxDraw = 80;
    constexpr int kMaxSkel = 12;
    const int sw = m_ov->screen_w, sh = m_ov->screen_h;
    const double now = now_s();

    struct EspEntry {
        const RenderPlayer* p = nullptr;
        mem::uptr mesh = 0;
        float dist = 0.f;
        bool headOk = false;
        bool vis = false;
        FVector head{};
        float health = 0.f, maxHealth = 100.f, shield = 0.f, maxShield = 100.f;
    };

    // Cheap pass: use the worker-published pointers and one small bone read per
    // player. The old code re-read pawn/mesh/root for all 80 players every
    // frame and then read the full bone block twice for skeletons.
    std::vector<EspEntry> entries;
    entries.reserve(snap.players.size());

    // No pre-filter on p.pos/p.dist here: the worker refreshes those one
    // player per tick, so a fresh player has dist=1e9 and pos={0,0,0}. Using
    // them as a cheap reject hides the entire lobby until metadata warms up.
    std::unordered_set<mem::uptr> seen;
    for (const auto& p : snap.players) {
        // The actor array can contain the local player more than once, and
        // snap.local_pawn may lag behind m_local_pawn. Skip by both pawn and
        // player state, and de-duplicate the rest.
        if (p.is_dead || p.actor == snap.local_pawn || p.actor == m_local_pawn ||
            p.player_state == m_local_player_state) continue;
        if (!mem::good(p.player_state) || !seen.insert(p.player_state).second) continue;
        if (s.team_check && snap.local_team >= 0 && p.team_id == snap.local_team) continue;
        if (s.ignore_bots && p.is_bot) continue;

        // Re-read the deep pointers on this frame. The worker publishes them
        // but only refreshes metadata for one player per tick, so cached
        // mesh/root pointers go stale and silently drop most of the lobby.
        const mem::uptr pawn = mem::good(p.player_state)
            ? mem::read_ptr(p.player_state + off::APlayerState_PawnPrivate) : 0;
        if (!mem::good(pawn)) continue;
        mem::uptr mesh = mem::read_ptr(pawn + off::ACharacter_Mesh);
        const mem::uptr root = mem::read_ptr(pawn + off::AActor_RootComponent);
        if (!mem::good(mesh) && !mem::good(root)) continue;

        EspEntry e;
        e.p = &p;
        e.mesh = mesh;
        e.vis = mesh_visible(mesh);
        if (s.visible_only && !e.vis) continue;
        e.headOk = read_head_live(mesh, e.head);

        FVector origin = e.head;
        if (e.headOk) origin.z -= 90.0;   // head bone -> capsule centre
        else origin = live_root(p);
        e.dist = (float)(cam.location.distance(origin) / 100.0);
        if (e.dist > s.max_dist || e.dist < 0.05f) continue;

        if (mem::good(p.player_state)) {
            e.health = mem::read_f32(p.player_state + off::OffsetCurrentHealth);
            e.maxHealth = mem::read_f32(p.player_state + off::OffsetMaxHealth);
            e.shield = mem::read_f32(p.player_state + off::OffsetCurrentShield) +
                       mem::read_f32(p.player_state + off::OffsetCurrentOvershield);
            e.maxShield = mem::read_f32(p.player_state + off::OffsetMaxShield);
        }
        if (e.maxHealth <= 0.f) e.maxHealth = 100.f;
        if (e.maxShield <= 0.f) e.maxShield = 100.f;
        entries.push_back(e);
    }
    // Far to near: close targets draw on top and win the skeleton budget.
    std::sort(entries.begin(), entries.end(),
              [](const EspEntry& a, const EspEntry& b) { return a.dist > b.dist; });

    ImFont* font = ImGui::GetFont();
    for (const auto& e : entries) {
        const RenderPlayer& p = *e.p;

        // Full bone block only for the few players that get a skeleton.
        FVector bones[NBONES]{};
        bool bonesOk = false;
        if (s.esp_skeleton && skel_drawn < kMaxSkel && mem::good(e.mesh)) {
            bonesOk = read_bones_live(e.mesh, bones);
            if (bonesOk) ++skel_drawn;
        }

        // Prefer animated bones, but reject obviously bad bone data (wrong
        // build / wrong skeleton ids) and fall back to the capsule model.
        FVector topW{}, botW{};
        bool usedBones = false;
        if (bonesOk) {
            topW = bones[HEAD];
            botW = bones[L_FOOT];
            const double height = topW.z - botW.z;
            if ((topW.x != 0.0 || topW.y != 0.0) &&
                (botW.x != 0.0 || botW.y != 0.0) &&
                height > 100.0 && height < 260.0)
                usedBones = true;
        }
        if (!usedBones) {
            FVector origin = live_root(p);
            if (e.headOk) {
                origin = e.head;
                origin.z -= 90.0;
            }
            topW = origin;
            topW.z += 98.0;
            botW = origin;
            botW.z -= 90.0;
        }

        FVector2D head_s{}, feet_s{};
        if (!w2s(topW, cam.location, vm, cam.fov, sw, sh, head_s) ||
            !w2s(botW, cam.location, vm, cam.fov, sw, sh, feet_s)) continue;

        if (head_s.x < 0.f || head_s.x > sw || head_s.y < 0.f || head_s.y > sh) {
            if (s.esp_offscreen) {
                const float mx = ImClamp((float)head_s.x, 22.f, (float)sw - 22.f);
                const float my = ImClamp((float)head_s.y, 22.f, (float)sh - 22.f);
                const Color ac = e.vis ? s.col_box_vis : s.col_box_invis;
                m_ov->draw_circle(mx, my, 5.f, ac, 1.5f, 12);
                char od[16];
                std::snprintf(od, sizeof(od), "%.0fm", e.dist);
                m_ov->draw_text(mx + 9.f, my - 6.f, od, s.col_distance, 11.f);
            }
            if (feet_s.x < -200 || feet_s.x > sw + 200 ||
                feet_s.y < -200 || feet_s.y > sh + 200) continue;
        }

        float top = (float)std::min(head_s.y, feet_s.y);
        float bot = (float)std::max(head_s.y, feet_s.y);
        float bh = bot - top;
        if (bh < 3.f || bh > (float)sh * 1.8f) continue;
        float bw = bh * s.box_width_ratio;
        float mid_x = (float)((head_s.x + feet_s.x) * 0.5);
        float bx = mid_x - bw * 0.5f;

        Color box_col = s.col_box;
        if (s.vis_colors) box_col = e.vis ? s.col_box_vis : s.col_box_invis;
        Color skel_col = s.vis_colors ? box_col : s.col_skeleton;

        if (s.esp_box) {
            if (s.box_type == 1)
                m_ov->draw_corner_box(bx, top, bw, bh, box_col, 1.5f);
            else if (s.box_type == 2) {
                Color fill = box_col; fill.a *= 0.25f;
                m_ov->draw_filled_rect(bx, top, bw, bh, fill);
                m_ov->draw_rect(bx, top, bw, bh, box_col, 1.2f);
            } else {
                m_ov->draw_rect(bx, top, bw, bh, box_col, 1.5f);
            }
        }
        if (s.esp_head)
            m_ov->draw_circle(head_s.x, head_s.y, 3.f, box_col, 1.f, 12);
        if (s.esp_lines)
            m_ov->draw_line(cx, cy, head_s.x, head_s.y, s.col_line, s.line_thick);

        float text_y = top - 4.f;
        auto draw_centered = [&](const char* txt, Color col, float fs) {
            if (!txt || !*txt) return;
            const ImVec2 ts = font->CalcTextSizeA(fs, FLT_MAX, 0.f, txt);
            text_y -= ts.y + 2.f;
            m_ov->draw_text(bx + bw * 0.5f - ts.x * 0.5f, text_y, txt, col, fs);
        };
        if (s.esp_name && !p.name.empty()) draw_centered(p.name.c_str(), s.col_name, 12.f);
        if (s.esp_bot && p.is_bot) draw_centered("BOT", { 1.f, 0.55f, 0.15f, 1.f }, 11.f);
        if (s.esp_platform && !p.platform.empty())
            draw_centered(p.platform.c_str(), s.col_platform, 11.f);
        if (s.esp_rank) {
            if (const char* rn = rank_name(p.rank_tier))
                draw_centered(rn, { 0.95f, 0.85f, 0.35f, 1.f }, 11.f);
        }

        float below = bot + 3.f;
        if (s.esp_distance) {
            char d[16]; std::snprintf(d, sizeof(d), "%.0fm", e.dist);
            const ImVec2 ts = font->CalcTextSizeA(12.f, FLT_MAX, 0.f, d);
            m_ov->draw_text(bx + bw * 0.5f - ts.x * 0.5f, below, d, s.col_distance, 12.f);
            below += ts.y + 1.f;
        }
        if (s.esp_weapon && !p.weapon.empty()) {
            const ImVec2 ts = font->CalcTextSizeA(11.f, FLT_MAX, 0.f, p.weapon.c_str());
            m_ov->draw_text(bx + bw * 0.5f - ts.x * 0.5f, below, p.weapon.c_str(), s.col_weapon, 11.f);
            below += ts.y + 1.f;
        }
        if (s.esp_health) {
            const float hp = ImClamp(e.health / e.maxHealth, 0.f, 1.f);
            const Color hc = hp > 0.5f ? Color{ 0.29f, 0.87f, 0.50f, 0.95f }
                                        : Color{ 0.97f, 0.44f, 0.44f, 0.95f };
            m_ov->draw_filled_rect(bx, below, bw, 3.f, { 0.05f, 0.05f, 0.06f, 0.85f });
            m_ov->draw_filled_rect(bx, below, bw * hp, 3.f, hc);
            below += 4.f;
            const float sp = ImClamp(e.shield / e.maxShield, 0.f, 1.f);
            if (sp > 0.f) {
                m_ov->draw_filled_rect(bx, below, bw, 2.f, { 0.05f, 0.05f, 0.06f, 0.85f });
                m_ov->draw_filled_rect(bx, below, bw * sp, 2.f, { 0.30f, 0.70f, 1.00f, 0.95f });
            }
        }
        if (p.is_dbno) {
            const ImVec2 ts = font->CalcTextSizeA(11.f, FLT_MAX, 0.f, "KNOCKED");
            m_ov->draw_text(bx + bw * 0.5f - ts.x * 0.5f, top + bh * 0.5f - ts.y * 0.5f,
                            "KNOCKED", { 1.f, 0.3f, 0.3f, 0.95f }, 11.f);
        }

        if (bonesOk) {
            RenderBones rb{};
            rb.ok = true;
            for (int i = 0; i < NBONES; ++i) rb.pos[i] = bones[i];
            draw_skeleton(rb, vm, cam, 0.f, 0.f, 0.f, skel_col, s.skel_thick);
        }
        if (++drawn >= kMaxDraw) break;
    }
    m_dbg_drawn = drawn;
    m_ov->m_dbg_targets = drawn;

    static double last_esp_dbg = 0;
    if (now - last_esp_dbg > 3.0) {
        last_esp_dbg = now;
        printf("[esp] players=%d drawn=%d skel=%d\n",
               (int)snap.players.size(), drawn, skel_drawn);
        fflush(stdout);
    }

    // Chest markers from the worker's level scan.
    if (s.chest_markers && !m_ov->m_chests.empty()) {
        int markerCount = 0;
        for (const auto& chest : m_ov->m_chests) {
            if (chest.dist > s.chest_max_dist) continue;
            if (chest.rarity < s.chest_filter) continue;
            if (++markerCount > 24) break;
            FVector position{ chest.x, chest.y, chest.z };
            FVector2D screen{};
            if (!w2s(position, cam.location, vm, cam.fov, sw, sh, screen)) continue;
            if (screen.x < 0.f || screen.x > sw || screen.y < 0.f || screen.y > sh) continue;
            Color col{ 0.75f, 0.75f, 0.80f, 0.95f };
            if (chest.rarity == 1) col = { 0.45f, 0.90f, 0.45f, 0.95f };
            else if (chest.rarity == 2) col = { 0.40f, 0.70f, 1.00f, 0.95f };
            else if (chest.rarity == 3) col = { 0.76f, 0.48f, 1.00f, 0.95f };
            else if (chest.rarity >= 4) col = { 1.00f, 0.76f, 0.26f, 0.95f };
            m_ov->draw_circle(screen.x, screen.y, 5.f, col, 1.5f, 12);
            char tag[96];
            std::snprintf(tag, sizeof(tag), "CHEST T%d  %.0fm", chest.rarity, chest.dist);
            m_ov->draw_text(screen.x + 8.f, screen.y - 7.f, tag, col, 11.f);
        }
    }

    if (s.crosshair) {
        float g = 5.f;
        Color cc = { 1, 1, 1, 0.5f };
        m_ov->draw_line(cx - g, cy, cx - 2, cy, cc, 1.f);
        m_ov->draw_line(cx + 2, cy, cx + g, cy, cc, 1.f);
        m_ov->draw_line(cx, cy - g, cx, cy - 2, cc, 1.f);
        m_ov->draw_line(cx, cy + 2, cx, cy + g, cc, 1.f);
    }

    if (s.aim && s.aim_fov_ring) {
        const float ring_r = fov_to_pixels(s.aim_fov, cam.fov, sw);
        m_ov->draw_circle(cx, cy, ring_r, { 1, 1, 1, 0.25f }, 1.f, 64);
    }

    // Radar — compass, range rings, sweep, live dots and optional names.
    if (s.radar) {
        const float R = s.radar_size;
        const float pad = 12.f;
        const ImVec2 size(R * 2.f + pad * 2.f, R * 2.f + pad * 2.f + 16.f);
        const float margin = 24.f;
        ImVec2 corner_pos{ margin, margin };
        if (s.radar_corner == 1) corner_pos = { sw - size.x - margin, margin };
        else if (s.radar_corner == 2) corner_pos = { margin, sh - size.y - margin };
        else if (s.radar_corner == 3) corner_pos = { sw - size.x - margin, sh - size.y - margin };

        ImGuiWindowFlags rf = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground;
        if (!s.radar_drag) rf |= ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                                 ImGuiWindowFlags_NoInputs;
        ImGui::SetNextWindowPos(corner_pos, s.radar_drag ? ImGuiCond_FirstUseEver
                                                       : ImGuiCond_Always);
        ImGui::SetNextWindowSize(size);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        if (ImGui::Begin("##Radar", nullptr, rf)) {
            const ImVec2 wp = ImGui::GetWindowPos();
            const ImVec2 c(wp.x + pad + R, wp.y + pad + R);
            ImDrawList* dl = ImGui::GetWindowDrawList();

            dl->AddRectFilled(wp, wp + size, IM_COL32(11, 13, 18, 215), 10.f);
            dl->AddRect(wp, wp + size, IM_COL32(126, 110, 240, 150), 10.f, 0, 1.f);
            for (int i = 1; i <= 4; ++i)
                dl->AddCircle(c, R * (float)i / 4.f, IM_COL32(126, 110, 240, 80), 72, 1.f);
            dl->AddLine(ImVec2(c.x - R, c.y), ImVec2(c.x + R, c.y), IM_COL32(126, 110, 240, 55), 1.f);
            dl->AddLine(ImVec2(c.x, c.y - R), ImVec2(c.x, c.y + R), IM_COL32(126, 110, 240, 55), 1.f);

            const ImU32 compass = IM_COL32(180, 255, 90, 220);
            dl->AddText(ImGui::GetFont(), 11.f, ImVec2(c.x - 3.f, c.y - R + 2.f), compass, "N");
            dl->AddText(ImGui::GetFont(), 11.f, ImVec2(c.x + R - 12.f, c.y - 5.f), compass, "E");
            dl->AddText(ImGui::GetFont(), 11.f, ImVec2(c.x - 3.f, c.y + R - 14.f), compass, "S");
            dl->AddText(ImGui::GetFont(), 11.f, ImVec2(c.x - R + 3.f, c.y - 5.f), compass, "W");

            // North-up radar: blips stay world-aligned, the arrow and view
            // cone rotate with the player's yaw.
            const float yaw = (float)(cam.rotation.y * FN_PI / 180.0);
            const float heading = atan2f(-cosf(yaw), sinf(yaw));
            const float half_fov = (cam.fov * 0.5f) * (float)(FN_PI / 180.0);
            const float len = R * 0.94f;
            const ImVec2 le(c.x + cosf(heading - half_fov) * len,
                            c.y + sinf(heading - half_fov) * len);
            const ImVec2 re(c.x + cosf(heading + half_fov) * len,
                            c.y + sinf(heading + half_fov) * len);
            dl->AddTriangleFilled(c, le, re, IM_COL32(126, 110, 240, 45));

            if (s.radar_sweep) {
                const float ang = (float)(now * 1.7);
                const ImVec2 tip(c.x + cosf(ang) * R, c.y + sinf(ang) * R);
                dl->AddLine(c, tip, IM_COL32(180, 255, 90, 110), 1.5f);
            }
            const ImVec2 arrowTip(c.x + cosf(heading) * 8.f, c.y + sinf(heading) * 8.f);
            const ImVec2 arrowLeft(c.x + cosf(heading + 2.5f) * 6.f,
                                   c.y + sinf(heading + 2.5f) * 6.f);
            const ImVec2 arrowRight(c.x + cosf(heading - 2.5f) * 6.f,
                                    c.y + sinf(heading - 2.5f) * 6.f);
            dl->AddTriangleFilled(arrowTip, arrowLeft, arrowRight, IM_COL32(180, 255, 90, 255));

            const float range = s.radar_range * 100.f;
            const FVector local = cam.location;

            struct RadarEntry {
                const RenderPlayer* p = nullptr;
                FVector origin{};
                ImU32 col = 0;
                float dist = 0.f;
                int index = 0;
            };
            std::vector<RadarEntry> radar;
            radar.reserve(snap.players.size());
            std::unordered_set<mem::uptr> radarSeen;
            int index = 0;
            for (const auto& p : snap.players) {
                if (p.is_dead || p.actor == snap.local_pawn || p.actor == m_local_pawn ||
                    p.player_state == m_local_player_state) continue;
                if (!mem::good(p.player_state) || !radarSeen.insert(p.player_state).second) continue;
                if (s.team_check && snap.local_team >= 0 && p.team_id == snap.local_team) continue;
                if (s.ignore_bots && p.is_bot) continue;
                ++index;

                // Live origin: p.pos/root are refreshed one player per tick,
                // so read this frame's pawn pointers before plotting the blip.
                const mem::uptr radarPawn = mem::good(p.player_state)
                    ? mem::read_ptr(p.player_state + off::APlayerState_PawnPrivate) : 0;
                if (!mem::good(radarPawn)) continue;
                const mem::uptr radarRoot = mem::read_ptr(radarPawn + off::AActor_RootComponent);
                const mem::uptr radarMesh = mem::read_ptr(radarPawn + off::ACharacter_Mesh);
                FTransform ctw{};
                FVector origin{};
                if (!live_origin(p, radarRoot, origin, ctw)) continue;
                if (origin.x == 0.0 && origin.y == 0.0 && origin.z == 0.0) continue;
                if (mem::good(radarMesh)) {
                    FVector head{};
                    if (read_head_live(radarMesh, head)) {
                        head.z -= 90.0;
                        origin = head;
                    }
                }
                const float rx = (float)(origin.y - local.y);
                const float ry = (float)(origin.x - local.x);
                const float dist_m = sqrtf(rx * rx + ry * ry) / 100.f;
                if (dist_m > s.radar_range) continue;   // only who's in the area

                RadarEntry re;
                re.p = &p;
                re.origin = origin;
                re.dist = dist_m;
                re.index = index;
                re.col = mesh_visible(p.mesh) ? IM_COL32(0, 230, 255, 255)
                                              : IM_COL32(255, 92, 92, 255);
                if (p.is_bot) re.col = IM_COL32(255, 170, 60, 255);
                if (snap.local_team >= 0 && p.team_id == snap.local_team)
                    re.col = IM_COL32(120, 255, 140, 255);
                radar.push_back(re);
            }
            const int total_in_range = (int)radar.size();
            std::sort(radar.begin(), radar.end(),
                      [](const RadarEntry& a, const RadarEntry& b) { return a.dist < b.dist; });
            constexpr int kMaxRadar = 14;               // keep the widget readable
            if ((int)radar.size() > kMaxRadar) radar.resize(kMaxRadar);

            std::vector<ImVec2> labelPos;
            for (const auto& re : radar) {
                const float rx = (float)(re.origin.y - local.y);
                const float ry = (float)(re.origin.x - local.x);
                const float dx = rx;
                const float dy = ry;
                const ImVec2 dot(c.x + (dx / range) * R, c.y - (dy / range) * R);

                dl->AddCircleFilled(dot, 4.f, re.col);
                const RenderPlayer& p = *re.p;
                if (mem::good(p.player_state)) {
                    const float hp = mem::read_f32(p.player_state + off::OffsetCurrentHealth);
                    const float mx = mem::read_f32(p.player_state + off::OffsetMaxHealth);
                    if (mx > 0.f && hp > 0.f) {
                        const float frac = ImClamp(hp / mx, 0.f, 1.f);
                        dl->PathArcTo(dot, 6.5f, -IM_PI * 0.5f,
                                      -IM_PI * 0.5f + 2.f * IM_PI * frac, 16);
                        dl->PathStroke(re.col, false, 1.5f);
                    }
                }

                if (s.radar_names) {
                    bool blocked = false;
                    for (const ImVec2& lp : labelPos) {
                        if (std::fabs(lp.x - dot.x) < 70.f && std::fabs(lp.y - dot.y) < 13.f) {
                            blocked = true;
                            break;
                        }
                    }
                    if (!blocked) {
                        char label[80];
                        if (!p.name.empty()) std::snprintf(label, sizeof(label), "%s", p.name.c_str());
                        else std::snprintf(label, sizeof(label), "P%d", re.index);
                        if (p.is_bot) std::strncat(label, " [BOT]", sizeof(label) - std::strlen(label) - 1);
                        const ImVec2 lp(dot.x + 8.f, dot.y - 13.f);
                        dl->AddText(ImGui::GetFont(), 10.f, lp, re.col, label);
                        char dist_txt[24];
                        std::snprintf(dist_txt, sizeof(dist_txt), "%.0fm", re.dist);
                        dl->AddText(ImGui::GetFont(), 9.f, ImVec2(lp.x, lp.y + 11.f),
                                    IM_COL32(170, 170, 200, 230), dist_txt);
                        labelPos.push_back(lp);
                    }
                }
            }

            char count_txt[48];
            std::snprintf(count_txt, sizeof(count_txt), "%d in range / %d shown",
                          total_in_range, (int)radar.size());
            dl->AddText(ImGui::GetFont(), 10.f, ImVec2(wp.x + pad, wp.y + size.y - 27.f),
                        IM_COL32(180, 255, 90, 220), count_txt);
            char range_txt[32];
            std::snprintf(range_txt, sizeof(range_txt), "%.0fm", s.radar_range);
            dl->AddText(ImGui::GetFont(), 10.f, ImVec2(wp.x + pad, wp.y + size.y - 13.f),
                        IM_COL32(150, 145, 185, 255), range_txt);
        }
        ImGui::End();
        ImGui::PopStyleVar();
    }
}
```

## global lock, head lock, triggerbot - lines 1213-1412
```cpp
void Cheat::do_global_lock(const Snapshot& snap) {
    // Global bullet lock: no FOV, no screen test, no key, no range limit.
    // The view is pointed at one player's head every frame from world-space
    // pitch/yaw, so a shot fired in any direction travels at that player.
    Settings& s = m_ov->cfg;
    auto clear = [&] {
        m_global_target = 0;
        set_aim_pin(0, {}, false);
        m_aim_has_current = false;
        m_ov->m_dbg_aim_locked = 0;
    };
    if (!s.aim || !s.aim_global) { clear(); return; }

    const RenderPlayer* target = nullptr;
    if (mem::good(m_global_target)) {
        for (const auto& p : snap.players) {
            if (p.player_state == m_global_target && !p.is_dead) { target = &p; break; }
        }
    }
    if (!target) {
        double best = 1e18;
        for (const auto& p : snap.players) {
            if (p.is_dead) continue;
            if (s.team_check && snap.local_team >= 0 && p.team_id == snap.local_team) continue;
            const double d = m_cam.location.distance(p.pos);
            if (d < best) { best = d; m_global_target = p.player_state; target = &p; }
        }
        if (!target) { clear(); return; }
    }

    const mem::uptr pawn = mem::good(target->player_state)
        ? mem::read_ptr(target->player_state + off::APlayerState_PawnPrivate) : 0;
    if (!mem::good(pawn)) { clear(); return; }
    const mem::uptr mesh = mem::read_ptr(pawn + off::ACharacter_Mesh);

    FVector head{};
    if (mem::good(mesh)) {
        FVector bones[NBONES]{};
        if (read_bones_live(mesh, bones)) head = bones[HEAD];
    }
    if (head.x == 0.0 && head.y == 0.0 && head.z == 0.0) {
        FVector origin{};
        FTransform ctw{};
        const mem::uptr root = mem::read_ptr(pawn + off::AActor_RootComponent);
        if (live_origin(*target, root, origin, ctw))
            head = { origin.x, origin.y, origin.z + 90.0 };
    }
    if (head.x == 0.0 && head.y == 0.0 && head.z == 0.0) { clear(); return; }

    const mem::uptr pc = snap.player_controller ? snap.player_controller : m_player_controller;
    const FVector desired = look_rotation(m_cam.location, head);
    const FVector applied = smoothAimRotation(desired, s, false);
    glue_view(pc, applied, m_cam, m_view_matrix);
    set_aim_pin(pc, applied, true);
    m_ov->m_dbg_aim_locked = 1;
    m_ov->m_dbg_aim_cross = 0.f;

    // Instant kill: dump's AFortPlayerStateZone health/shield block. Zeroing
    // it on the locked target's state drops them as soon as they are acquired.
    const mem::uptr ps = target->player_state;
    if (mem::good(ps)) {
        mem::write<float>(ps + off::OffsetCurrentHealth, 0.f);
        mem::write<float>(ps + off::OffsetCurrentShield, 0.f);
        mem::write<float>(ps + off::OffsetCurrentOvershield, 0.f);
    }
}
void Cheat::do_head_lock(const Snapshot& snap) {
    // Head lock: sticks to one target's head while it lives, but acquisition
    // is limited to the aim FOV and prefers the target closest to the crosshair.
    Settings& s = m_ov->cfg;
    const float fovPixels = fov_to_pixels(s.aim_fov, m_cam.fov, m_ov->screen_w);
    const ImVec2 center(m_ov->view_cx(), m_ov->view_cy());
    auto clear = [&] {
        m_head_lock_target = 0;
        set_aim_pin(0, {}, false);
        m_aim_has_current = false;
        m_ov->m_dbg_aim_locked = 0;
    };
    if (!s.aim) { clear(); return; }

    const RenderPlayer* target = nullptr;
    if (mem::good(m_head_lock_target)) {
        for (const auto& p : snap.players) {
            if (p.player_state != m_head_lock_target || p.is_dead) continue;
            FVector approximate = p.pos;
            approximate.z += 90.0;
            FVector2D screen{};
            if (w2s(approximate, m_cam.location, m_view_matrix, m_cam.fov,
                    m_ov->screen_w, m_ov->screen_h, screen)) {
                const float dx = screen.x - center.x;
                const float dy = screen.y - center.y;
                if (std::sqrt(dx * dx + dy * dy) > fovPixels * 1.4f) break;
            }
            target = &p;
            break;
        }
    }
    if (!target) {
        double best = 1e18;
        for (const auto& p : snap.players) {
            if (p.is_dead) continue;
            if (s.team_check && snap.local_team >= 0 && p.team_id == snap.local_team) continue;
            if (s.aim_ignore_bots && p.is_bot) continue;
            const mem::uptr pawn = mem::good(p.player_state)
                ? mem::read_ptr(p.player_state + off::APlayerState_PawnPrivate) : 0;
            if (!mem::good(pawn) || pawn == snap.local_pawn) continue;
            const double d = m_cam.location.distance(p.pos) / 100.0;
            if (d > s.max_dist || d < 0.05) continue;

            FVector approximate = p.pos;
            approximate.z += 90.0;
            FVector2D screen{};
            if (!w2s(approximate, m_cam.location, m_view_matrix, m_cam.fov,
                     m_ov->screen_w, m_ov->screen_h, screen)) continue;
            const float dx = screen.x - center.x;
            const float dy = screen.y - center.y;
            const float crosshair = std::sqrt(dx * dx + dy * dy);
            if (crosshair > fovPixels) continue;

            const double score = crosshair + d * 0.15;
            if (score < best) { best = score; m_head_lock_target = p.player_state; target = &p; }
        }
        if (!target) { clear(); return; }
    }

    const mem::uptr pawn = mem::good(target->player_state)
        ? mem::read_ptr(target->player_state + off::APlayerState_PawnPrivate) : 0;
    if (!mem::good(pawn)) { clear(); return; }
    const mem::uptr mesh = mem::read_ptr(pawn + off::ACharacter_Mesh);

    // One transform per frame, not the whole bone block: the head never trails
    // and the render thread stops queueing behind 17 bone reads per player.
    FVector head{};
    bool got = mem::good(mesh) && read_head_live(mesh, head);
    if (!got) {
        FTransform ctw{};
        FVector origin{};
        const mem::uptr root = mem::read_ptr(pawn + off::AActor_RootComponent);
        if (live_origin(*target, root, origin, ctw)) {
            head = origin;
            head.z += 90.0;
            got = true;
        }
    }
    if (!got) { clear(); return; }

    const mem::uptr pc = snap.player_controller ? snap.player_controller : m_player_controller;
    if (!mem::good(pc)) return;
    const FVector desired = look_rotation(m_cam.location, head);
    const FVector applied = smoothAimRotation(desired, s, false);
    glue_view(pc, applied, m_cam, m_view_matrix);
    set_aim_pin(pc, applied, true);
    m_ov->m_dbg_aim_locked = 1;
    m_ov->m_dbg_aim_cross = 0.f;
}
void Cheat::run_triggerbot(const Snapshot& snap) {
    Settings& s = m_ov->cfg;
    if (!s.trigger_enabled || !snap.world_ok || !mem::good(m_local_pawn)) return;
    if (s.trigger_key && !(GetAsyncKeyState(s.trigger_key) & 0x8000)) return;

    const float radius = fov_to_pixels(s.trigger_fov, m_cam.fov, m_ov->screen_w);
    const ImVec2 center(m_ov->view_cx(), m_ov->view_cy());
    bool onTarget = false;
    for (const auto& p : snap.players) {
        if (p.is_dead || p.actor == m_local_pawn) continue;
        if (s.team_check && snap.local_team >= 0 && p.team_id == snap.local_team) continue;
        const mem::uptr pawn = mem::good(p.player_state)
            ? mem::read_ptr(p.player_state + off::APlayerState_PawnPrivate) : 0;
        if (!mem::good(pawn)) continue;

        FVector head = p.pos;
        head.z += 90.0;
        FVector2D screen{};
        if (!w2s(head, m_cam.location, m_view_matrix, m_cam.fov,
                 m_ov->screen_w, m_ov->screen_h, screen)) continue;
        const float dx = screen.x - center.x;
        const float dy = screen.y - center.y;
        if (std::sqrt(dx * dx + dy * dy) <= radius) { onTarget = true; break; }
    }

    static uint64_t armedAt = 0;
    static uint64_t lastShot = 0;
    const uint64_t now = GetTickCount64();
    if (!onTarget) { armedAt = 0; return; }
    if (armedAt == 0) { armedAt = now; return; }
    if (now - armedAt < static_cast<uint64_t>(s.trigger_delay)) return;
    if (now - lastShot < 90) return;

    INPUT press{};
    press.type = INPUT_MOUSE;
    press.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    SendInput(1, &press, sizeof(press));
    INPUT release{};
    release.type = INPUT_MOUSE;
    release.mi.dwFlags = MOUSEEVENTF_LEFTUP;
    SendInput(1, &release, sizeof(release));
    lastShot = now;
    armedAt = 0;
}

```

## do_aim - lines 1413-1677
```cpp
void Cheat::do_aim(const Snapshot& snap) {
    Settings& s = m_ov->cfg;

    auto zero_aim_write = [&] {
        const mem::uptr pc = snap.player_controller ? snap.player_controller : m_player_controller;
        if (mem::good(pc)) {
            FVector zero{};
            mem::write<FVector>(pc + off::RotationInput, zero);
        }
    };

    if (!s.aim) {
        static bool was_active = false;
        if (was_active) { zero_aim_write(); was_active = false; }
        set_aim_pin(0, {}, false);
        m_aim_has_current = false;
        m_ov->m_dbg_aim_locked = 0;
        m_head_lock_target = 0;
        m_global_target = 0;
        return;
    }

    // Head lock owns the view. Global lock must be explicitly the only mode
    // when both are on, otherwise its instant-kill target switching makes the
    // camera jump off the head the user is trying to track.
    if (s.aim_head_lock) { do_head_lock(snap); return; }
    if (s.aim_global) { do_global_lock(snap); return; }

    auto reset_aim = [&] {
        m_aim_target = 0;
        m_aim_have_smooth = false;
        m_aim_smooth_pos = {};
        m_aim_last_tx = m_aim_last_ty = 0.f;
    };

    bool key_down = m_ov->key_held(s.aim_key);
    static bool aim_toggle = false;
    static bool prev_key = false;
    static bool was_aiming = false;

    auto stop_aim_write = [&] {
        // Zero RotationInput so the view doesn't keep drifting after a missed key-up.
        mem::uptr pc = snap.player_controller ? snap.player_controller : m_player_controller;
        if (mem::good(pc) && was_aiming) {
            FVector zero{};
            mem::write<FVector>(pc + off::RotationInput, zero);
        }
        was_aiming = false;
        set_aim_pin(0, {}, false);
        m_aim_has_current = false;
        reset_aim();
    };

    // Auto mode ignores the key entirely: anything inside the FOV circle is
    // locked and followed frame-by-frame, with no press and no toggle.
    if (!s.aim_auto) {
        if (!s.aim_hold) {
            if (key_down && !prev_key) aim_toggle = !aim_toggle;
            prev_key = key_down;
            if (!aim_toggle) { stop_aim_write(); return; }
        } else {
            prev_key = key_down;
            if (!key_down) { stop_aim_write(); return; }
        }
    } else {
        prev_key = key_down;
        aim_toggle = true;
    }
    was_aiming = true;

    float cx = m_ov->view_cx(), cy = m_ov->view_cy();
    const Camera& cam = m_cam;
    const D3DMATRIX& vm = m_view_matrix;

    static const double kBoneZ[4] = { 70.0, 55.0, 20.0, -25.0 };
    const int bone_i = (s.aim_bone < 0 || s.aim_bone > 3) ? 0 : s.aim_bone;
    static const int aim_slots[4] = { HEAD, NECK, CHEST, PELVIS };

    // Local weapon projectile speed for prediction (example path)
    float proj_speed = 0.f, proj_grav = 0.f;
    if (s.aim_prediction && mem::good(snap.local_pawn)) {
        mem::uptr weapon = mem::read_ptr(snap.local_pawn + off::CurrentWeapon);
        if (mem::good(weapon)) {
            mem::uptr wdata = mem::read_ptr(weapon + off::WeaponData);
            if (mem::good(wdata)) {
                proj_speed = mem::read_f32(wdata + off::ProjectileSpeed);
                proj_grav  = mem::read_f32(wdata + off::ProjectileGravity);
            }
        }
        if (proj_speed < 500.f) { proj_speed = 45000.f; proj_grav = 0.f; } // AR-ish fallback
    }

    auto sample_aim = [&](const RenderPlayer& p, FVector& out) -> bool {
        if (s.aim_ignore_bots && p.is_bot) return false;
        if (s.aim_ignore_knocked && p.is_dbno) return false;
        if (s.aim_vis_check && !p.is_visible) return false;
        if (p.is_dead) return false;

        const mem::uptr pawn = mem::good(p.player_state)
            ? mem::read_ptr(p.player_state + off::APlayerState_PawnPrivate) : 0;
        if (!mem::good(pawn)) return false;
        const mem::uptr mesh = mem::read_ptr(pawn + off::ACharacter_Mesh);
        const mem::uptr root_comp = mem::read_ptr(pawn + off::AActor_RootComponent);
        FVector root{};
        FTransform ctw{};
        if (!live_origin(p, root_comp, root, ctw)) return false;
        float world_dist = (float)(cam.location.distance(root) / 100.0);
        if (world_dist > s.max_dist || world_dist < 0.05f) return false;

        FVector aim_pos{};
        bool got = false;
        if (mem::good(mesh)) {
            FVector bones[NBONES]{};
            if (read_bones_live(mesh, bones)) {
                aim_pos = bones[aim_slots[bone_i]];
                got = (aim_pos.x != 0 || aim_pos.y != 0 || aim_pos.z != 0);
            }
        }
        if (!got)
            aim_pos = { root.x, root.y, root.z + kBoneZ[bone_i] };

        // Ballistic lead (example prediction)
        if (s.aim_prediction && proj_speed > 500.f) {
            FVector vel = p.vel;
            float travel = (float)(cam.location.distance(aim_pos) / (proj_speed));
            // proj_speed from item def is often cm/s already; example divides by 100 for m
            // Match example: distance(m) / (speed/100) when speed is large
            if (proj_speed > 1000.f)
                travel = world_dist / (proj_speed / 100.f);
            aim_pos.x += vel.x * travel;
            aim_pos.y += vel.y * travel;
            aim_pos.z += vel.z * travel + (0.5 * proj_grav * 980.0 * travel * travel);
        }

        FVector2D screen;
        if (!w2s(aim_pos, cam.location, vm, cam.fov, m_ov->screen_w, m_ov->screen_h, screen))
            return false;
        out = aim_pos;
        (void)screen;
        return true;
    };

    auto crosshair_dist = [&](const FVector& world) -> float {
        FVector2D sc;
        if (!w2s(world, cam.location, vm, cam.fov, m_ov->screen_w, m_ov->screen_h, sc))
            return 1e9f;
        float dx = (float)sc.x - cx, dy = (float)sc.y - cy;
        return std::sqrt(dx * dx + dy * dy);
    };

    mem::uptr best_actor = 0;
    FVector best_pos{};
    // One radius for the ring and target acquisition — no more "aim outside
    // the circle" mismatch when the game FOV changes (scope, sprint, settings).
    const float fov_px = fov_to_pixels(s.aim_fov, cam.fov, m_ov->screen_w);
    float best_cross = fov_px;
    const float sticky_fov = fov_px * 1.75f;   // aggressive: keep the current target

    // Sticky lock: keep current target until they leave expanded FOV
    if (s.aim_lock && m_aim_target) {
        for (const auto& p : snap.players) {
            if (p.actor != m_aim_target) continue;
            if (p.is_dead) break;
            FVector pos{};
            if (!sample_aim(p, pos)) break;
            float cross = crosshair_dist(pos);
            if (cross <= sticky_fov) {
                best_actor = p.actor;
                best_pos = pos;
                best_cross = cross;
            }
            break;
        }
        if (!best_actor) m_aim_target = 0;
    }

    if (!best_actor) {
        if (s.aim_auto) zero_aim_write();
        set_aim_pin(0, {}, false);
        m_aim_has_current = false;
        reset_aim();
        m_ov->m_dbg_aim_locked = 0;
        return;
    }

    bool fresh_target = (best_actor != m_aim_target);
    m_aim_target = best_actor;

    // Force instant snap on fresh target acquisition — disable smoothing
    // and max out snap amount so the aim snaps immediately to the target.
    if (fresh_target) {
        m_aim_last_tx = m_aim_last_ty = 0.f;
        m_aim_have_smooth = false;
    }
    float snap_amt = 1.f;

    // Second pass: find best target if aim_lock isn't keeping one
    if (!best_actor) {
        for (const auto& p : snap.players) {
            if (p.actor == snap.local_pawn) continue;
            if (p.is_dead) continue;
            if (s.team_check && snap.local_team >= 0 && p.team_id == snap.local_team) continue;

            FVector pos{};
            if (!sample_aim(p, pos)) continue;
            float cross = crosshair_dist(pos);
            if (cross < best_cross) {
                best_cross = cross;
                best_actor = p.actor;
                best_pos = pos;
            }
        }
    }

    if (!best_actor) {
        if (s.aim_auto) zero_aim_write();
        set_aim_pin(0, {}, false);
        m_aim_has_current = false;
        reset_aim();
        m_ov->m_dbg_aim_locked = 0;
        return;
    }

    // Recalculate fresh_target after second pass
    fresh_target = (best_actor != m_aim_target);

    // Aim straight at the LIVE bone. The old world-space lerp added a frame
    // of latency and made the crosshair chase a ghost of the target.
    FVector2D head2d;
    if (!w2s(best_pos, cam.location, vm, cam.fov, m_ov->screen_w, m_ov->screen_h, head2d))
        return;

    float deltaX = (float)head2d.x - cx;
    float deltaY = (float)head2d.y - cy;
    float distance = std::sqrt(deltaX * deltaX + deltaY * deltaY);

    if (fresh_target) {
        m_aim_last_tx = m_aim_last_ty = 0.f;
        m_aim_have_smooth = false;
    }
    // No "close enough" bail-out: the view is re-pinned to the live head every
    // frame. Returning early here is what let the game drift the camera off a
    // moving target between writes.

    mem::uptr pc = snap.player_controller ? snap.player_controller : m_player_controller;
    if (!mem::good(pc)) return;

    // Glue the rendered camera cache AND control rotation to the live head.
    // Force instant rotation write — no smoothing, no interpolation.
    const FVector desired = look_rotation(cam.location, best_pos);
    const FVector applied = smoothAimRotation(desired, s, fresh_target);
    glue_view(pc, applied, m_cam, m_view_matrix);
    set_aim_pin(pc, applied, true);
    // Zero rotation input so the view snaps exactly where we write it.
    if (mem::good(pc)) {
        FVector zero{};
        mem::write<FVector>(pc + off::RotationInput, zero);
    }
    m_aim_last_tx = 0.f;
    m_aim_last_ty = 0.f;
    m_aim_have_smooth = false;
    m_ov->m_dbg_aim_locked = 1;
    m_ov->m_dbg_aim_cross = distance;
}

```

