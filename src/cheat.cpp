#include "../../include/core/cheat.hpp"
#include "../../include/core/driver_setup.hpp"
#include "../esp from scratch/drawing.h"
#include "../../include/sdk/fncrypto.hpp"
#include <cctype>
#include <cmath>
#include <cstring>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <unordered_map>
#include <unordered_set>
#include <array>
#include <vector>
#include <string>

// Bitmask of the aim write paths that succeeded on the last frame:
// bit0 = PC ControlRotation, bit1 = POV rotation, bit2 = LastFrame POV.
static int g_aim_write_mask = 0;

static float wrap_angle(float a) {
    while (a > 180.f) a -= 360.f;
    while (a < -180.f) a += 360.f;
    return a;
}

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
static void glue_view(mem::uptr pc, const FVector& desired, Camera& cam, D3DMATRIX& vm,
                      bool zero_input = true) {
    if (!mem::good(pc)) return;
    g_aim_write_mask = 0;
    const bool a = mem::write<FVector>(pc + off::OffsetControlRotation, desired);
    if (a) g_aim_write_mask |= 1;
    if (zero_input) {
        const FVector zero{};
        mem::write<FVector>(pc + off::RotationInputDump, zero);
    }
    bool c = true, d = true;
    const mem::uptr mgr = mem::read_ptr(pc + off::OffsetCameraManager);
    if (mem::good(mgr)) {
        const mem::uptr pov_rot = off::OffsetCameraPOVBase + 0x18; // FMinimalViewInfo::Rotation
        c = mem::write<FVector>(mgr + off::OffsetCameraCachePrivate + pov_rot, desired);
        if (c) g_aim_write_mask |= 2;
        d = mem::write<FVector>(mgr + off::OffsetLastFrameCameraCache + pov_rot, desired);
        if (d) g_aim_write_mask |= 4;
    }
    static ULONGLONG last_log = 0;
    const ULONGLONG now = GetTickCount64();
    if (!a || !c || !d) {
        if (now - last_log > 3000) {
            last_log = now;
            printf("[aim] write ctrl=%d pov=%d last=%d mask=%d err=%s\n",
                   (int)a, (int)c, (int)d, g_aim_write_mask,
                   mem::g_drv.LastError().c_str());
            fflush(stdout);
        }
    }
}

// Resolve the live component-space bone array once. Every bone reader uses
// this so a pointer change can't make one frame read a different buffer.
static mem::uptr bone_array_for(mem::uptr mesh, int32_t& count) {
    mem::uptr data = mem::read_ptr(mesh + off::CachedComponentSpaceTransforms);
    count = mem::read_i32(mesh + off::CachedComponentSpaceTransforms + 8);
    if (!mem::good(data) || count <= 0) {
        data = mem::read_ptr(mesh + off::BoneArray);
        count = mem::read_i32(mesh + off::BoneArray + 8);
        if (!mem::good(data) || count <= 0) {
            data = mem::read_ptr(mesh + off::BoneArray + 0x10);
            count = mem::read_i32(mesh + off::BoneArray + 0x10 + 8);
        }
    }
    if (!mem::good(data) || count <= 0 || count > 512) return 0;
    return data;
}

static inline double now_s() {
    static LARGE_INTEGER freq = []{ LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f; }();
    LARGE_INTEGER c; QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)freq.QuadPart;
}

static bool mesh_visible(mem::uptr mesh) {
    if (!mem::good(mesh)) return false;
    // warpfn dump: SkinnedMeshComponent::bRecentlyRendered @ 0x7E1, bit 6.
    // The old SceneProxy/LastSubmitTime chain has no offsets in this dump.
    const uint8_t flags = mem::read_u8(mesh + off::Mesh_bRecentlyRendered);
    return ((flags >> off::Mesh_bRecentlyRenderedBit) & 1u) != 0;
}

// Read the player's transform on THIS frame. Root RelativeLocation is the
// capsule centre — the box built around it stays on the player. Mesh CTW is
// only a fallback (it sits near the feet and needs a different height model).
static bool live_origin(mem::uptr rootComponent, mem::uptr mesh, FVector& out,
                        FTransform& ctw) {
    out = {};
    auto nonzero = [](const FVector& v) {
        return v.x != 0.0 || v.y != 0.0 || v.z != 0.0;
    };
    // Two attempts on each source: a single driver read can fail transiently.
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (mem::good(rootComponent)) {
            FVector centre{};
            if (mem::read_raw(rootComponent + off::USceneComponent_RelativeLocation,
                              &centre, sizeof(FVector)) && nonzero(centre)) {
                out = centre;
                return true;
            }
        }
    }
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (mem::good(mesh)) {
            FTransform transform{};
            if (mem::read_raw(mesh + off::ComponentToWorld, &transform, sizeof(FTransform)) &&
                nonzero(transform.translation)) {
                ctw = transform;
                out = transform.translation;
                out.z += 92.0; // mesh root -> capsule centre
                return true;
            }
        }
    }
    // Never return the worker-cached p.pos here: it is refreshed one player
    // per tick and is the stale value that froze boxes on screen.
    return false;
}

static std::string read_ftext(mem::uptr text_obj) {
    if (!mem::good(text_obj)) return {};
    // Common Fortnite FText -> FString buffer layout used by the example
    mem::uptr fdata = mem::read_ptr(text_obj + 0x20);
    int flen = mem::read_i32(text_obj + 0x28);
    if (!mem::good(fdata) || flen <= 0 || flen > 64) return {};
    std::vector<wchar_t> buf((size_t)flen + 1, L'\0');
    if (!mem::read_raw(fdata, buf.data(), (size_t)flen * sizeof(wchar_t))) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, buf.data(), flen, nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, buf.data(), flen, out.data(), n, nullptr, nullptr);
    return out;
}

static std::string get_weapon_name(mem::uptr pawn) {
    if (!mem::good(pawn)) return {};
    mem::uptr weapon = mem::read_ptr(pawn + off::CurrentWeapon);
    if (!mem::good(weapon)) return {};
    mem::uptr data = mem::read_ptr(weapon + off::WeaponData);
    if (!mem::good(data)) return {};
    // ItemName may be FText inline (data at +ItemName) or pointer — try pointer-style first
    mem::uptr name_obj = mem::read_ptr(data + off::ItemName);
    std::string n = read_ftext(name_obj);
    if (n.empty()) n = read_ftext(data + off::ItemName);
    if (n.empty() || n == "None") return {};
    return n;
}

static std::string get_platform_name(mem::uptr player_state) {
    if (!mem::good(player_state)) return {};
    std::string raw = mem::read_fstring(player_state + off::Platform);
    if (raw.empty()) return {};
    if (raw.find("WIN") != std::string::npos || raw.find("PC") != std::string::npos) return "Windows";
    if (raw.find("PSN") != std::string::npos || raw.find("PS5") != std::string::npos) return "PlayStation";
    if (raw.find("XBL") != std::string::npos || raw.find("XSX") != std::string::npos || raw.find("XSS") != std::string::npos) return "Xbox";
    if (raw.find("SWT") != std::string::npos) return "Switch";
    if (raw.find("AND") != std::string::npos) return "Android";
    if (raw.find("IOS") != std::string::npos) return "iOS";
    return raw;
}

static const char* rank_name(int tier) {
    switch (tier) {
    case 0: return "Bronze 1"; case 1: return "Bronze 2"; case 2: return "Bronze 3";
    case 3: return "Silver 1"; case 4: return "Silver 2"; case 5: return "Silver 3";
    case 6: return "Gold 1"; case 7: return "Gold 2"; case 8: return "Gold 3";
    case 9: return "Plat 1"; case 10: return "Plat 2"; case 11: return "Plat 3";
    case 12: return "Diamond 1"; case 13: return "Diamond 2"; case 14: return "Diamond 3";
    case 15: return "Elite"; case 16: return "Champion"; case 17: return "Unreal";
    default: return nullptr;
    }
}

static int get_rank_tier(mem::uptr player_state) {
    if (!mem::good(player_state)) return -1;
    mem::uptr hab = mem::read_ptr(player_state + off::HabaneroComponent);
    if (!mem::good(hab)) return -1;
    int tier = mem::read_i32(hab + off::RankedProgress);
    if (tier < 0 || tier > 17) return -1;
    return tier;
}

// =============================================================================
// Cheat implementation — actor loop, bones, ESP, aimbot for Fortnite
// =============================================================================

bool Cheat::init() {
    if (m_ready.load()) return true;
    printf("[init] attaching to Fortnite...\n");
    fflush(stdout);

    // Self-contained deployment: extract + register the signed driver if the
    // device is missing on this machine (admin required, manifest asks for it).
    if (!driver_setup::ensure()) {
        m_status = "driver setup failed";
        printf("[init] driver setup: %s\n", driver_setup::lastError().c_str());
        fflush(stdout);
        return false;
    }

    if (!mem::g_ready) {
        m_status = "attaching to Fortnite...";
        if (!mem::attach(off::TARGET_PROCESS)) {
            m_status = "Fortnite not found / driver fail";
            printf("[init] FAIL  drv_ok=%d  pid=%u  base=0x%llX  peb=0x%llX\n",
                   (int)mem::g_drv_ok, mem::g_pid,
                   (unsigned long long)mem::g_base,
                   (unsigned long long)mem::g_peb);
            if (!mem::g_drv.LastError().empty())
                printf("[init] driver: %s\n", mem::g_drv.LastError().c_str());
            fflush(stdout);
            return false;
        }
    }
    m_status = "waiting for game...";
    m_ready = true;
    printf("[init] OK    mode=%s  pid=%u  base=0x%llX  peb=0x%llX  kbase=0x%llX\n",
           mem::g_usermode ? "USERMODE" : "DRIVER", mem::g_pid,
           (unsigned long long)mem::g_base,
           (unsigned long long)mem::g_peb,
           (unsigned long long)mem::g_kbase);
    fflush(stdout);
    start_aim_writer();
    return true;
}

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
            static ULONGLONG lastPinnedLog = 0;
            const ULONGLONG tickNow = GetTickCount64();
            if (tickNow - lastPinnedLog > 1000) {
                lastPinnedLog = tickNow;
                printf("[aim] writer PINNED pc=%llx pitch=%.1f yaw=%.1f\n",
                       (unsigned long long)pc, rot.x, rot.y);
                fflush(stdout);
            }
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
    const double t = now_s();
    double dt = m_follow_last_t > 0 ? (t - m_follow_last_t) : (1.0 / 144.0);
    m_follow_last_t = t;
    if (dt < 0.001) dt = 0.001;
    if (dt > 0.100) dt = 0.100;   // a stall must not explode the integrator

    if (!m_aim_has_current || snapNow) {
        m_aim_current_rot = desired;
        m_follow_vel = {};
        m_aim_has_current = true;
        return desired;
    }

    // Critically damped spring, integrated separately for pitch and yaw.
    // omega grows as aim_smooth falls: 1.0 is intentionally near-instant.
    const double omega = 2.0 / std::max(0.04, (double)s.aim_smooth * 0.25);
    FVector out = m_aim_current_rot;
    const double axes[2] = { desired.x, desired.y };
    double* pos[2] = { &out.x, &out.y };
    for (int i = 0; i < 2; ++i) {
        double target = axes[i];
        if (i == 1) target = m_aim_current_rot.y + wrap_angle((float)(target - m_aim_current_rot.y));
        double& p = *pos[i];
        double& v = (i == 0) ? m_follow_vel.x : m_follow_vel.y;
        const double accel = (target - p) * omega * omega - 2.0 * omega * v;
        v += accel * dt;
        p += v * dt;
        if (i == 1) p = wrap_angle((float)p);
        if (!std::isfinite(p) || !std::isfinite(v)) { p = target; v = 0; }
    }
    out.z = 0.f;
    m_aim_current_rot = out;
    return out;
}

bool Cheat::decrypt_world() {
    // UWorldDecrypt: world = 0x4F207DBE8FB1498D * (ROL64(enc ^ 0xC2A8FF, 16) ^ 0xF5136F13)
    const mem::uptr world = fncrypto::decrypt_world();
    if (!world || !world_looks_valid(world))
        return false;
    m_uworld = world;
    return true;
}

// Metadata is refreshed a couple of players per worker tick. Re-reading name,
// weapon, platform, rank and bits for every player every tick was what starved
// the driver and made ESP lag by seconds.
static void refresh_player_meta(Player& p, mem::uptr local_pawn) {
    if (!mem::good(p.player_state)) return;
    if (!mem::good(p.actor))
        p.actor = mem::read_ptr(p.player_state + off::APlayerState_PawnPrivate);
    if (!mem::good(p.actor)) return;

    p.team_id = (int)(uint8_t)mem::read<uint8_t>(p.player_state + off::TeamIndex);
    p.is_bot = ((mem::read<uint8_t>(p.player_state + off::APlayerState_bIsABot) >>
                 off::PlayerState_bIsABotBit) & 1) != 0;
    p.is_dbno = ((mem::read<uint8_t>(p.actor + off::bIsDBNO) >>
                  off::FortPawn_bIsDBNOBit) & 1) != 0;
    p.is_dead = ((mem::read<uint8_t>(p.actor + off::bIsDying) >>
                  off::FortPawn_bIsDyingBit) & 1) != 0;

    const mem::uptr mesh = mem::read_ptr(p.actor + off::ACharacter_Mesh);
    if (mem::good(mesh)) {
        p.mesh = mesh;
        p.is_visible = mesh_visible(mesh);
    }
    p.name = mem::read_fstring(p.player_state + off::APlayerState_PlayerNamePrivate);
    p.platform = get_platform_name(p.player_state);
    p.weapon = get_weapon_name(p.actor);
    p.rank_tier = get_rank_tier(p.player_state);

    const mem::uptr root = mem::read_ptr(p.actor + off::AActor_RootComponent);
    if (mem::good(root)) {
        p.root_component = root;
        mem::read_raw(root + off::USceneComponent_RelativeLocation, &p.pos, sizeof(FVector));
        mem::read_raw(root + off::USceneComponent_ComponentVelocity, &p.vel, sizeof(FVector));
    }
    (void)local_pawn;
    p.meta_t = now_s();
}

// Weapon-state modifiers. Offsets are the exact names from the warpfn dump;
// writes are throttled so they never run more than ~7x/s per feature.
void Cheat::apply_weapon_mods() {
    if (!m_ov) return;
    const Settings& s = m_ov->cfg;
    if (!s.no_recoil && !s.no_spread && !s.bullet_follow) return;

    static double last_apply = 0;
    const double t = now_s();
    if (t - last_apply < 0.15) return;
    last_apply = t;

    if (!mem::good(m_local_pawn)) return;
    const mem::uptr weapon = mem::read_ptr(m_local_pawn + off::CurrentWeapon);
    if (!mem::good(weapon)) return;

    if (s.no_recoil) {
        // Dump: OffsetNoRecoil / OffsetWeaponRecoil on the held weapon.
        mem::write<uint8_t>(weapon + off::OffsetNoRecoil, 1);
        mem::write<float>(weapon + off::OffsetWeaponRecoil, 0.f);
    }
    if (s.no_spread) {
        // bUseOverrideBaseSpread is bit 4 of the 0x1F65 flag byte in this dump.
        uint8_t flags = mem::read_u8(weapon + off::OffsetUseOverrideSpread);
        flags |= (uint8_t)(1u << 4);
        mem::write<uint8_t>(weapon + off::OffsetUseOverrideSpread, flags);
        mem::write<uint8_t>(weapon + off::OffsetFirstShotAccuracy, 1);
    }
    if (s.bullet_follow) {
        // Zero projectile drop; the aim loop then walks the shell straight
        // onto the live target bone with ballistic lead.
        const mem::uptr wdata = mem::read_ptr(weapon + off::WeaponData);
        if (mem::good(wdata))
            mem::write<float>(wdata + off::OffsetProjectileGravity, 0.f);
    }
}

bool Cheat::world_looks_valid(mem::uptr world) const {
    if (!mem::good(world)) return false;
    // Reject decrypt flakes: a real UWorld has a sane OwningGameInstance pointer.
    mem::uptr gi = mem::read_ptr(world + off::UWorld_OwningGameInstance);
    return mem::good(gi) && gi > 0x100000000ull;
}

void Cheat::update_camera(mem::uptr world, mem::uptr pc) {
    Camera next{};
    const char* source = "invalid";
    bool valid = false;

    // 11/24/2026 dump: the world slots at +0x170/+0x180/+0x464 are live again.
    // Try the DIRECT read first, with a ±1e7 sanity window around the last
    // good camera. If it is garbage, fall through to the camera-cache POV
    // (the renderer's actual view, equivalent to the old ProcessEvent route).
    if (mem::good(world)) {
        FVector loc{};
        FNRot fn{};
        if (mem::read_raw(world + off::OffsetCamPosition, &loc, sizeof(FVector)) &&
            mem::read_raw(world + off::OffsetCamRotation, &fn, sizeof(FNRot)) &&
            finite_vector(loc) && (loc.x || loc.y || loc.z) &&
            std::isfinite(fn.a) && std::isfinite(fn.b) && std::isfinite(fn.c) &&
            std::abs(fn.a) <= 1.0 && std::abs(fn.b) <= 1.0 && std::abs(fn.c) <= 1.0) {
            const bool nearLast = !camera_valid(m_cam) ||
                (std::abs(loc.x - m_cam.location.x) < 1e7 &&
                 std::abs(loc.y - m_cam.location.y) < 1e7 &&
                 std::abs(loc.z - m_cam.location.z) < 1e7);
            if (nearLast) {
                const float directFov = mem::read_f32(world + off::OffsetCamFov);
                next.location = loc;
                next.rotation = { std::asin(fn.c) * (180.0 / FN_PI),
                                  std::atan2(-fn.a, fn.b) * (180.0 / FN_PI), 0.0 };
                next.fov = (directFov >= 20.f && directFov <= 160.f) ? directFov : 80.f;
                valid = camera_valid(next);
                if (valid) source = "direct-world";
            }
        }
    }

    // Small aligned reads instead of one 52-byte bulk read. The bulk read is
    // rejected on some kernel read paths; that made camera_valid() fail and
    // the old render() early-return suppressed EVERY ESP draw, not just W2S.
    const mem::uptr mgr = mem::good(pc)
        ? mem::read_ptr(pc + off::OffsetCameraManager) : 0;
    if (!valid && mem::good(mgr)) {
        const mem::uptr pov = mgr + off::OffsetCameraCachePrivate + off::OffsetCameraPOVBase;
        FVector loc{}, rot{};
        const bool gotLoc = mem::read_raw(pov, &loc, sizeof(FVector));
        const bool gotRot = mem::read_raw(pov + 0x18, &rot, sizeof(FVector));
        const float fov = mem::read_f32(pov + 0x30);
        if (gotLoc && gotRot && finite_vector(loc) && finite_vector(rot) &&
            (loc.x != 0.0 || loc.y != 0.0 || loc.z != 0.0) &&
            (rot.x != 0.0 || rot.y != 0.0 || rot.z != 0.0)) {
            next = { loc, rot, (fov >= 20.f && fov <= 160.f) ? fov : 80.f };
            valid = camera_valid(next);
            if (valid) source = "pov";
        }
    }

    // Legacy world slots: quaternion -> pitch/yaw.
    if (!valid && mem::good(pc) && mem::good(world)) {
        const mem::uptr loc_ptr = mem::read_ptr(world + off::CameraLocation);
        const mem::uptr rot_ptr = mem::read_ptr(world + off::CameraRotation);
        FNRot rot{};
        if (mem::good(loc_ptr) && mem::good(rot_ptr) &&
            mem::read_raw(loc_ptr, &next.location, sizeof(next.location)) &&
            mem::read_raw(rot_ptr, &rot, sizeof(rot)) &&
            std::isfinite(rot.a) && std::isfinite(rot.b) && std::isfinite(rot.c) &&
            std::abs(rot.a) <= 1.0 && std::abs(rot.b) <= 1.0 &&
            std::abs(rot.c) <= 1.0 && (rot.a != 0.0 || rot.b != 0.0)) {
            next.rotation = { std::asin(rot.c) * (180.0 / FN_PI),
                              std::atan2(-rot.a, rot.b) * (180.0 / FN_PI), 0.0 };
            next.fov = 80.f; // Legacy world slots do not provide a verified live FOV.
            valid = camera_valid(next);
            if (valid) source = "world-default-fov";
        }
    }

    // Never gate ESP on the camera. Reuse the last good view; if there never
    // was one, seed a finite view from the local pawn so W2S still projects.
    if (!valid) {
        if (camera_valid(m_cam)) {
            next = m_cam;
            source = "last-good";
        } else {
            next = m_cam;
            if (!finite_vector(next.location)) next.location = {};
            if (!finite_vector(next.rotation)) next.rotation = {};
            next.fov = 80.f;
            if (mem::good(m_local_pawn)) {
                const mem::uptr root = mem::read_ptr(m_local_pawn + off::AActor_RootComponent);
                FVector loc{};
                if (mem::good(root) &&
                    mem::read_raw(root + off::USceneComponent_RelativeLocation,
                                  &loc, sizeof(FVector)) &&
                    finite_vector(loc) &&
                    (loc.x != 0.0 || loc.y != 0.0 || loc.z != 0.0))
                    next.location = loc;
            }
            source = "fallback";
        }
        valid = true;
    }

    m_cam = next;
    m_view_matrix = rot_to_matrix(m_cam.rotation);
    m_cam_source = source;

    static ULONGLONG lastLog = 0;
    const ULONGLONG now = GetTickCount64();
    if (now - lastLog >= 1000) {
        lastLog = now;
        printf("[camera] source=%s pc=%llX mgr=%llX offsets=%llX/%llX/%llX "
               "pos=(%.2f,%.2f,%.2f) rot=(%.2f,%.2f,%.2f) fov=%.2f\n",
               source, (unsigned long long)pc, (unsigned long long)mgr,
               (unsigned long long)off::OffsetCameraManager,
               (unsigned long long)off::OffsetCameraCachePrivate,
               (unsigned long long)off::OffsetCameraPOVBase,
               next.location.x, next.location.y, next.location.z,
               next.rotation.x, next.rotation.y, next.rotation.z, next.fov);
        fflush(stdout);
    }
}
void Cheat::cache_loop() {
    // Lightweight worker: enumerate PlayerArray in ONE bulk read, keep every
    // player, and refresh deep metadata for one player per tick. The old
    // version re-read ~20 fields per player every 2 ms, saturated the single
    // kernel read channel and made the render thread wait seconds for camera
    // and transform reads. Positions are read live on the render thread.
    const ULONGLONG dbgNow = GetTickCount64();
    const bool dbg = dbgNow - m_lastCacheDbg >= 1000;
    if (dbg) m_lastCacheDbg = dbgNow;

    const bool dec = decrypt_world();
    mem::uptr dbgGI = 0, dbgLP = 0, dbgPL = 0, dbgPC = 0, dbgGS = 0, dbgArr = 0;
    int dbgN = -1, dbgGood = 0;
    auto logCache = [&]() {
        if (!dbg) return;
        printf("[cache] world=%llX dec=%d gi=%llX lp=%llX pl=%llX pc=%llX gs=%llX "
               "arr=%llX n=%d good=%d\n",
               (unsigned long long)m_uworld, (int)dec,
               (unsigned long long)dbgGI, (unsigned long long)dbgLP,
               (unsigned long long)dbgPL, (unsigned long long)dbgPC,
               (unsigned long long)dbgGS, (unsigned long long)dbgArr,
               dbgN, dbgGood);
        fflush(stdout);
    };

    if (!dec && !world_looks_valid(m_uworld)) { logCache(); return; } // keep last good world

    const mem::uptr game_instance = mem::read_ptr(m_uworld + off::UWorld_OwningGameInstance);
    dbgGI = game_instance;
    if (!mem::good(game_instance)) { logCache(); return; }
    const mem::uptr local_players = mem::read_ptr(game_instance + off::UGameInstance_LocalPlayers);
    dbgLP = local_players;
    if (!mem::good(local_players)) { logCache(); return; }
    const mem::uptr local_player = mem::read_ptr(local_players);
    dbgPL = local_player;
    if (!mem::good(local_player)) { logCache(); return; }
    const mem::uptr pc = mem::read_ptr(local_player + off::UPlayer_PlayerController);
    dbgPC = pc;
    if (!mem::good(pc)) { logCache(); return; }
    m_player_controller = pc;

    m_local_pawn = mem::read_ptr(pc + off::APlayerController_AcknowledgedPawn);
    apply_weapon_mods();
    m_local_player_state = 0;
    m_local_team = -1;
    if (mem::good(m_local_pawn)) {
        m_local_player_state = mem::read_ptr(m_local_pawn + off::APawn_PlayerState);
        if (mem::good(m_local_player_state))
            m_local_team = (int)mem::read<uint8_t>(m_local_player_state + off::TeamIndex);
    }

    const mem::uptr game_state = mem::read_ptr(m_uworld + off::UWorld_GameState);
    dbgGS = game_state;
    if (!mem::good(game_state)) { m_players.clear(); m_player_count = 0; logCache(); return; }

    // A new world or game state invalidates every old entry: rebuild, don't merge.
    if (m_uworld != m_last_world || game_state != m_last_game_state) {
        m_players.clear();
        m_last_world = m_uworld;
        m_last_game_state = game_state;
        m_fallback_ps.clear();
    }

    const mem::uptr array = mem::read_ptr(game_state + off::AGameStateBase_PlayerArray);
    const int count = mem::read_i32(game_state + off::AGameStateBase_PlayerArray + 8);
    dbgArr = array;
    dbgN = count;

    std::vector<mem::uptr> ps_list;
    if (mem::good(array) && count > 0 && count <= 300) {
        ps_list.assign((size_t)count, 0);
        if (mem::read_raw(array, ps_list.data(), ps_list.size() * sizeof(mem::uptr))) {
            m_player_array = array;
            m_player_count = count;
        } else {
            ps_list.clear();
            m_player_array = 0;
            m_player_count = 0;
        }
    } else {
        m_player_array = 0;
        m_player_count = 0;
    }

    // Fallback: a GameState whose PlayerArray stays at 0/1 for 5s (common on a
    // pre-match state or a moved TArray) -> use PlayerState actors from the
    // throttled level-actor walk in scan_chests(). No extra kernel reads.
    static ULONGLONG lowSince = 0;
    if (ps_list.size() < 2) {
        if (!lowSince) lowSince = dbgNow;
        if (dbgNow - lowSince >= 5000) {
            std::vector<mem::uptr> fb;
            if (scan_player_states(fb) && fb.size() > ps_list.size()) {
                ps_list = std::move(fb);
                m_player_array = 0;
                m_player_count = (int)ps_list.size();
            }
        }
    } else {
        lowSince = 0;
    }

    if (ps_list.empty()) { m_players.clear(); logCache(); return; }

    std::unordered_map<mem::uptr, size_t> previous;
    previous.reserve(m_players.size() * 2 + 1);
    for (size_t i = 0; i < m_players.size(); ++i)
        previous[m_players[i].player_state] = i;

    std::vector<Player> next;
    next.reserve(ps_list.size());
    int added = 0;
    for (mem::uptr ps : ps_list) {
        if (!mem::good(ps)) continue;
        ++dbgGood;
        const auto it = previous.find(ps);
        if (it != previous.end()) {
            next.push_back(std::move(m_players[it->second]));
            continue;
        }
        // New player: two reads only. Deep fields come from the round-robin.
        if (added < 4) {
            Player p{};
            p.player_state = ps;
            p.actor = mem::read_ptr(ps + off::APlayerState_PawnPrivate);
            if (!mem::good(p.actor)) continue;
            p.mesh = mem::read_ptr(p.actor + off::ACharacter_Mesh);
            p.team_id = (int)mem::read<uint8_t>(ps + off::TeamIndex);
            p.dist = 1e9f;
            next.push_back(std::move(p));
            ++added;
        }
    }

    // Refresh every player's metadata each worker tick (round-robin start so
    // no single slot is starved). p.pos/p.dist published this way are now only
    // a convenience for the UI; ESP and aim always re-read live pointers.
    static size_t rotate = 0;
    if (!next.empty()) {
        rotate %= next.size();
        // 11/24/2026: a lobby-sized roster (<64) gets a FULL deep refresh every
        // tick. Draw no longer depends on stale per-player cached pointers.
        constexpr size_t kMaxMetaPerTick = 48;
        const size_t budget = next.size() <= 64
            ? next.size()
            : std::min(kMaxMetaPerTick, next.size());
        for (size_t i = 0; i < budget; ++i) {
            const size_t index = (rotate + i) % next.size();
            refresh_player_meta(next[index], m_local_pawn);
        }
        rotate = (rotate + budget) % next.size();
    }

    m_players = std::move(next);
    m_last_good_cache_t = now_s();
    m_cache_fail_streak = 0;
    logCache();
}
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

// Shared level-actor walk for the chest finder and the PlayerArray fallback.
// Same chain, same +8/+0x10 TArray assumptions — no new kernel reads.
bool Cheat::read_level_actors(std::vector<mem::uptr>& actors) {
    actors.clear();
    if (!mem::good(m_uworld)) return false;

    auto readArray = [&](mem::uptr array) -> bool {
        if (!mem::good(array)) return false;
        const int count = mem::read_i32(array + 8);
        if (count <= 0 || count > 30000) return false;
        const mem::uptr data = mem::read_ptr(array);
        if (!mem::good(data)) return false;
        actors.assign((size_t)count, 0);
        mem::read_raw(data, actors.data(), actors.size() * sizeof(mem::uptr));
        return !actors.empty();
    };

    const mem::uptr level = mem::read_ptr(m_uworld + off::OffsetPersistentLevel);
    if (mem::good(level)) {
        const mem::uptr cluster = mem::read_ptr(level + off::OffsetActorCluster);
        if (mem::good(cluster)) {
            readArray(cluster + off::OffsetActorContainerActors);
            if (actors.empty()) readArray(cluster + 0x28);
        }
        if (actors.empty()) readArray(level + off::OffsetActorsArray);
        if (actors.empty()) readArray(level + 0x208);
        if (actors.empty()) readArray(level + 0xE0 + 0x28);   // dump's cluster offset
    }
    if (actors.empty()) {
        const mem::uptr levels = mem::read_ptr(m_uworld + off::OffsetLevels);
        mem::uptr firstLevel = 0;
        if (mem::good(levels)) firstLevel = mem::read_ptr(levels);
        if (mem::good(firstLevel)) {
            const mem::uptr cluster = mem::read_ptr(firstLevel + off::OffsetActorCluster);
            if (mem::good(cluster)) readArray(cluster + off::OffsetActorContainerActors);
            if (actors.empty()) readArray(firstLevel + off::OffsetActorsArray);
        }
    }
    return !actors.empty();
}

// PlayerState actors harvested by scan_chests' single 500ms pass. Since the
// chest scan already reads every actor's class name, this path costs nothing
// extra and survives a wrong/stale AGameStateBase_PlayerArray offset.
bool Cheat::scan_player_states(std::vector<mem::uptr>& out) {
    out = m_fallback_ps;
    return !out.empty();
}

void Cheat::scan_chests() {
    const ULONGLONG now = GetTickCount64();
    if (now - m_lastChestScan < 500) return;
    m_lastChestScan = now;
    if (!mem::good(m_uworld) || !m_ov) return;
    m_fallback_ps.clear();

    std::vector<mem::uptr> actors;
    if (!read_level_actors(actors)) {
        m_chests.clear();
        m_fallback_ps.clear();
        m_chest_debug = "no actor array resolved";
        return;
    }

    static std::unordered_map<uint32_t, std::string> nameCache;
    std::unordered_map<std::string, int> classCounts;
    std::vector<ChestInfo> found;
    int decoded = 0;
    int matched = 0;

    for (mem::uptr actor : actors) {
        if (!mem::good(actor)) continue;
        const mem::uptr cls = mem::read_ptr(actor + 0x20);
        if (!mem::good(cls)) continue;
        const uint32_t nameIndex = mem::read_u32(cls + 0x8);
        if (!nameIndex) continue;

        std::string name;
        auto cached = nameCache.find(nameIndex);
        if (cached != nameCache.end()) {
            name = cached->second;
        } else {
            name = fncrypto::decode_name(nameIndex);
            if (nameCache.size() < 4096) nameCache[nameIndex] = name;
        }
        if (name.empty()) continue;
        ++decoded;
        ++classCounts[name];

        std::string lower = name;
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](unsigned char ch) { return (char)std::tolower(ch); });
        // Same decoded class name already pays for itself here: keep every
        // AFortPlayerState* for the PlayerArray fallback (no extra reads).
        if (lower.find("playerstate") != std::string::npos && m_fallback_ps.size() < 128)
            m_fallback_ps.push_back(actor);
        const bool isContainer =
            lower.find("chest") != std::string::npos ||
            lower.find("container") != std::string::npos ||
            lower.find("cache") != std::string::npos ||
            lower.find("loot") != std::string::npos ||
            lower.find("supply") != std::string::npos ||
            lower.find("llama") != std::string::npos ||
            lower.find("ammo") != std::string::npos;
        if (!isContainer) continue;
        ++matched;

        const mem::uptr root = mem::read_ptr(actor + off::AActor_RootComponent);
        if (!mem::good(root)) continue;
        FVector location{};
        if (!mem::read_raw(root + off::USceneComponent_RelativeLocation, &location,
                           sizeof(FVector))) continue;
        if (location.x == 0.0 && location.y == 0.0 && location.z == 0.0) continue;

        ChestInfo entry;
        entry.actor = (uintptr_t)actor;
        entry.name = name;
        entry.x = (float)location.x;
        entry.y = (float)location.y;
        entry.z = (float)location.z;
        const double dx = location.x - m_cam.location.x;
        const double dy = location.y - m_cam.location.y;
        const double dz = location.z - m_cam.location.z;
        entry.dist = (float)(std::sqrt(dx * dx + dy * dy + dz * dz) / 100.0);

        int rarity = 2;
        if (lower.find("legend") != std::string::npos ||
            lower.find("gold") != std::string::npos ||
            lower.find("exotic") != std::string::npos ||
            lower.find("mythic") != std::string::npos) rarity = 4;
        else if (lower.find("epic") != std::string::npos ||
                 lower.find("purple") != std::string::npos ||
                 lower.find("rare") != std::string::npos ||
                 lower.find("blue") != std::string::npos) rarity = 3;
        else if (lower.find("common") != std::string::npos ||
                 lower.find("green") != std::string::npos) rarity = 1;
        entry.rarity = rarity;
        entry.opened = lower.find("open") != std::string::npos;
        found.push_back(entry);
    }

    std::vector<std::pair<int, std::string>> ranked;
    ranked.reserve(classCounts.size());
    for (const auto& item : classCounts) ranked.emplace_back(item.second, item.first);
    std::sort(ranked.begin(), ranked.end(),
              [](const std::pair<int, std::string>& a, const std::pair<int, std::string>& b) {
                  return a.first > b.first;
              });
    char debug[2048];
    int written = std::snprintf(debug, sizeof(debug),
                                "actors %d  decoded %d  containers %d  | ",
                                (int)actors.size(), decoded, matched);
    for (size_t i = 0; i < ranked.size() && written < (int)sizeof(debug) - 80; ++i) {
        written += std::snprintf(debug + written, sizeof(debug) - (size_t)written,
                                 "%s(%d)  ", ranked[i].second.c_str(), ranked[i].first);
    }
    m_chest_debug = debug;

    std::sort(found.begin(), found.end(),
              [](const ChestInfo& a, const ChestInfo& b) { return a.dist < b.dist; });
    m_chests = std::move(found);
}

void Cheat::teleport_to(float x, float y, float z) {
    const mem::uptr pawn = m_local_pawn;
    if (!mem::good(pawn)) return;
    const mem::uptr root = mem::read_ptr(pawn + off::AActor_RootComponent);
    if (!mem::good(root)) return;

    FVector destination{};
    destination.x = x;
    destination.y = y;
    destination.z = z + 110.0;   // land just above the chest, not inside it
    mem::write<FVector>(root + off::USceneComponent_RelativeLocation, destination);

    FTransform world{};
    if (mem::read_raw(root + off::ComponentToWorld, &world, sizeof(FTransform))) {
        world.translation = destination;
        mem::write<FTransform>(root + off::ComponentToWorld, world);
    }
}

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
    // Kept for compatibility only. It has no per-frame pointers to work with,
    // so it must never hand out the stale worker-cached p.pos.
    (void)p;
    return {};
}

bool Cheat::w2s_world(const FVector& world, const Camera& cam, const D3DMATRIX& vm, FVector2D& out) {
    (void)vm;
    return w2s_camera(world, cam.location, cam.rotation, cam.fov,
                      static_cast<int>(m_ov->viewW), static_cast<int>(m_ov->viewH), out,
                      m_ov->viewX, m_ov->viewY);
}

bool Cheat::project(const FVector& world, FVector2D& out) const {
    return w2s_camera(world, m_cam.location, m_cam.rotation, m_cam.fov,
                      static_cast<int>(m_ov->viewW), static_cast<int>(m_ov->viewH), out,
                      m_ov->viewX, m_ov->viewY);
}

float Cheat::aimRingRadius() const {
    // fov_to_pixels takes an *angle* in degrees; the live camera FOV is the
    // half-angle reference. Clamp so a weird FOV read cannot blow up the ring.
    const float degrees = m_ov->cfg.fov_radius;
    const float clamped = (degrees < 4.f) ? 4.f : (degrees > 120.f ? 120.f : degrees);
    return fov_to_pixels(clamped, m_cam.fov, static_cast<int>(m_ov->viewW));
}


void Cheat::draw_esp(const Snapshot& snap) {
    Settings& s = m_ov->cfg;
    const Camera& cam = m_cam;
    const D3DMATRIX& vm = m_view_matrix;
    const int sw = static_cast<int>(m_ov->viewW);
    const int sh = static_cast<int>(m_ov->viewH);
    const float ox = m_ov->viewX;
    const float oy = m_ov->viewY;
    const float cx = m_ov->view_cx();
    const float cy = m_ov->view_cy();
    const double nowSeconds = now_s();

    int filteredDead = 0, filteredLocal = 0, filteredTeam = 0, filteredBot = 0;
    int filteredDuplicate = 0, filteredPointer = 0, filteredPawnBad = 0;
    int filteredMeshBad = 0, filteredOrigin = 0;
    int filteredVisibility = 0, filteredDistance = 0, filteredProjection = 0;

    struct EspEntry {
        const RenderPlayer* player = nullptr;
        mem::uptr mesh = 0;
        mem::uptr root = 0;
        FVector origin{};
        FVector head{};
        bool headOk = false;
        bool visible = false;
        float distance = 0.f;
        float health = 0.f, maxHealth = 100.f;
        float shield = 0.f, maxShield = 100.f;
    };

    std::vector<EspEntry> entries;
    entries.reserve(snap.players.size());
    std::unordered_set<mem::uptr> seen;
    auto readPointer = [](mem::uptr address) -> mem::uptr {
        mem::uptr value = mem::read_ptr(address);
        if (!mem::good(value)) value = mem::read_ptr(address);
        return value;
    };

    // Live reads only; p.pos / p.dist are worker-cached one player per tick.
    for (const auto& p : snap.players) {
        if (p.is_dead) { ++filteredDead; continue; }
        if (p.actor == snap.local_pawn || p.actor == m_local_pawn ||
            p.player_state == m_local_player_state) { ++filteredLocal; continue; }
        if (!mem::good(p.player_state)) { ++filteredPointer; continue; }
        if (!seen.insert(p.player_state).second) { ++filteredDuplicate; continue; }
        if (s.team_check && snap.local_team >= 0 && p.team_id == snap.local_team) {
            ++filteredTeam;
            continue;
        }
        if (s.ignore_bots && p.is_bot) { ++filteredBot; continue; }

        const mem::uptr pawn = readPointer(p.player_state + off::APlayerState_PawnPrivate);
        if (!mem::good(pawn)) { ++filteredPawnBad; continue; }
        const mem::uptr mesh = readPointer(pawn + off::ACharacter_Mesh);
        const mem::uptr root = readPointer(pawn + off::AActor_RootComponent);
        if (!mem::good(mesh) && !mem::good(root)) { ++filteredMeshBad; continue; }

        EspEntry e;
        e.player = &p;
        e.mesh = mesh;
        e.root = root;
        FTransform ctw{};
        if (!live_origin(root, mesh, e.origin, ctw)) { ++filteredOrigin; continue; }
        e.visible = mem::good(mesh) && mesh_visible(mesh);
        if (s.visible_only && !e.visible) { ++filteredVisibility; continue; }

        if (mem::good(mesh) && read_head_live(mesh, e.head)) {
            const double height = e.head.z - e.origin.z;
            if (height >= 40.0 && height <= 170.0) e.headOk = true;
            else e.head = {};
        }

        e.distance = (float)(cam.location.distance(e.origin) / 100.0);
        if (e.distance > s.max_dist || e.distance < 0.05f) { ++filteredDistance; continue; }
        e.health = mem::read_f32(p.player_state + off::OffsetCurrentHealth);
        e.maxHealth = mem::read_f32(p.player_state + off::OffsetMaxHealth);
        e.shield = mem::read_f32(p.player_state + off::OffsetCurrentShield) +
                   mem::read_f32(p.player_state + off::OffsetCurrentOvershield);
        e.maxShield = mem::read_f32(p.player_state + off::OffsetMaxShield);
        if (e.maxHealth <= 0.f) e.maxHealth = 100.f;
        if (e.maxShield <= 0.f) e.maxShield = 100.f;
        entries.push_back(e);
    }

    std::sort(entries.begin(), entries.end(),
              [](const EspEntry& a, const EspEntry& b) { return a.distance > b.distance; });

    int drawn = 0;
    int skeletonDrawn = 0;
    constexpr int kMaxDraw = 80;
    constexpr int kMaxSkeleton = 12;

    // Frozen-entry guard: a real world point moves on screen whenever the
    // camera rotates. A box that stays pixel-identical across two turning
    // frames is a stale coordinate set from a killed/despawned player.
    struct ProjTrack { FVector2D pos{}; FVector rot{}; int stuck = 0; };
    static std::unordered_map<mem::uptr, ProjTrack> tracks;
    if (tracks.size() > 512) tracks.clear();

    for (const auto& e : entries) {
        const RenderPlayer& p = *e.player;
        FVector topWorld = e.origin;
        FVector bottomWorld = e.origin;
        topWorld.z += 98.0;
        bottomWorld.z -= 90.0;

        FVector bones[NBONES]{};
        bool bonesOk = false;
        if (s.esp_skeleton && skeletonDrawn < kMaxSkeleton && mem::good(e.mesh)) {
            bonesOk = read_bones_live(e.mesh, bones);
            if (bonesOk) {
                ++skeletonDrawn;
                const double height = bones[HEAD].z - bones[L_FOOT].z;
                if (height <= 100.0 || height >= 260.0 || bones[HEAD].x == 0.0)
                    bonesOk = false;
            }
        }
        if (e.headOk) topWorld = e.head;
        if (bonesOk) {
            topWorld = bones[HEAD];
            bottomWorld = bones[L_FOOT];
        }

        FVector2D headScreen{}, feetScreen{};
        if (!project(topWorld, headScreen) || !project(bottomWorld, feetScreen)) {
            ++filteredProjection;
            continue;
        }

        ProjTrack& tr = tracks[e.player->player_state];
        const double rotDelta = std::abs(cam.rotation.x - tr.rot.x) +
                                std::abs(cam.rotation.y - tr.rot.y);
        if (rotDelta > 0.05 &&
            std::abs(headScreen.x - tr.pos.x) < 0.1 &&
            std::abs(headScreen.y - tr.pos.y) < 0.1) {
            if (++tr.stuck >= 2) { ++filteredProjection; continue; }
        } else {
            tr.stuck = 0;
        }
        tr.pos = headScreen;
        tr.rot = cam.rotation;

        const bool offscreen = headScreen.x < ox || headScreen.x > ox + sw ||
                               headScreen.y < oy || headScreen.y > oy + sh;
        if (offscreen) {
            if (s.esp_offscreen) {
                const float mx = ImClamp((float)headScreen.x, ox + 22.f, ox + sw - 22.f);
                const float my = ImClamp((float)headScreen.y, oy + 22.f, oy + sh - 22.f);
                const Color marker{ s.col_box.r, s.col_box.g, s.col_box.b, s.col_box.a };
                m_ov->draw_circle(mx, my, 5.f, marker, 1.5f, 12);
                char distText[24];
                std::snprintf(distText, sizeof(distText), "%.0fm", e.distance);
                m_ov->draw_text(mx + 9.f, my - 6.f, distText, marker, 11.f);
            }
            if (feetScreen.x < ox - 200.f || feetScreen.x > ox + sw + 200.f ||
                feetScreen.y < oy - 200.f || feetScreen.y > oy + sh + 200.f) continue;
        }

        const float top = (float)std::min(headScreen.y, feetScreen.y);
        const float bottom = (float)std::max(headScreen.y, feetScreen.y);
        const float height = bottom - top;
        if (height < 3.f || height > (float)sh * 1.8f) { ++filteredProjection; continue; }
        const float width = height * s.box_width_ratio;
        const float left = (float)((headScreen.x + feetScreen.x) * 0.5) - width * 0.5f;

        Color boxColor = s.col_box;
        if (s.vis_colors) boxColor = e.visible ? s.col_box_vis : s.col_box_invis;

        if (s.esp_box) {
            if (s.box_type == 1) m_ov->draw_corner_box(left, top, width, height, boxColor, 1.5f);
            else if (s.box_type == 2) {
                Color fill = boxColor; fill.a *= 0.25f;
                m_ov->draw_filled_rect(left, top, width, height, fill);
                m_ov->draw_rect(left, top, width, height, boxColor, 1.2f);
            } else m_ov->draw_rect(left, top, width, height, boxColor, 1.5f);
        }
        if (s.esp_head)
            m_ov->draw_circle((float)headScreen.x, (float)headScreen.y, 3.f, boxColor, 1.f, 12);
        if (s.esp_lines)
            m_ov->draw_line(cx, cy, (float)headScreen.x, (float)headScreen.y, s.col_line,
                            s.line_thick);

        auto drawCentered = [&](const char* text, Color color, float size, float& y) {
            if (!text || !*text) return;
            const ImVec2 textSize = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.f, text);
            y -= textSize.y + 2.f;
            m_ov->draw_text(left + width * 0.5f - textSize.x * 0.5f, y, text, color, size);
        };
        float labelY = top - 4.f;
        if (s.esp_name && !p.name.empty()) drawCentered(p.name.c_str(), s.col_name, 12.f, labelY);
        if (s.esp_bot && p.is_bot) drawCentered("BOT", { 1.f, 0.55f, 0.15f, 1.f }, 11.f, labelY);
        if (s.esp_platform && !p.platform.empty())
            drawCentered(p.platform.c_str(), s.col_platform, 11.f, labelY);
        if (s.esp_rank) {
            if (const char* rank = rank_name(p.rank_tier))
                drawCentered(rank, { 0.95f, 0.85f, 0.35f, 1.f }, 11.f, labelY);
        }

        char distText[24];
        std::snprintf(distText, sizeof(distText), "%.0fm", e.distance);
        float belowY = bottom + 3.f;
        if (s.esp_distance) {
            const ImVec2 size = ImGui::GetFont()->CalcTextSizeA(12.f, FLT_MAX, 0.f, distText);
            m_ov->draw_text(left + width * 0.5f - size.x * 0.5f, belowY, distText,
                            s.col_distance, 12.f);
            belowY += size.y + 1.f;
        }
        if (s.esp_weapon && !p.weapon.empty()) {
            const ImVec2 size = ImGui::GetFont()->CalcTextSizeA(11.f, FLT_MAX, 0.f, p.weapon.c_str());
            m_ov->draw_text(left + width * 0.5f - size.x * 0.5f, belowY, p.weapon.c_str(),
                            s.col_weapon, 11.f);
            belowY += size.y + 1.f;
        }
        if (s.esp_health) {
            const float hp = ImClamp(e.health / e.maxHealth, 0.f, 1.f);
            const Color hpColor = hp > 0.5f ? Color{ 0.29f, 0.87f, 0.50f, 0.95f }
                                             : Color{ 0.97f, 0.44f, 0.44f, 0.95f };
            m_ov->draw_filled_rect(left, belowY, width, 3.f, { 0.05f, 0.05f, 0.07f, 0.85f });
            m_ov->draw_filled_rect(left, belowY, width * hp, 3.f, hpColor);
            belowY += 4.f;
            const float shield = ImClamp(e.shield / e.maxShield, 0.f, 1.f);
            if (shield > 0.f) {
                m_ov->draw_filled_rect(left, belowY, width, 2.f, { 0.05f, 0.05f, 0.07f, 0.85f });
                m_ov->draw_filled_rect(left, belowY, width * shield, 2.f,
                                       { 0.30f, 0.70f, 1.00f, 0.95f });
            }
        }
        if (p.is_dbno) {
            const ImVec2 size = ImGui::GetFont()->CalcTextSizeA(11.f, FLT_MAX, 0.f, "KNOCKED");
            m_ov->draw_text(left + width * 0.5f - size.x * 0.5f,
                            top + height * 0.5f - size.y * 0.5f, "KNOCKED",
                            { 1.f, 0.3f, 0.3f, 0.95f }, 11.f);
        }

        if (bonesOk) {
            const int pairs[][2] = {
                { HEAD, NECK }, { NECK, CHEST }, { CHEST, SPINE }, { SPINE, PELVIS },
                { NECK, L_SHOULDER }, { L_SHOULDER, L_ELBOW }, { L_ELBOW, L_HAND },
                { NECK, R_SHOULDER }, { R_SHOULDER, R_ELBOW }, { R_ELBOW, R_HAND },
                { PELVIS, L_HIP }, { L_HIP, L_KNEE }, { L_KNEE, L_FOOT },
                { PELVIS, R_HIP }, { R_HIP, R_KNEE }, { R_KNEE, R_FOOT },
            };
            for (const auto& pair : pairs) {
                FVector2D a{}, b{};
                if (!project(bones[pair[0]], a) || !project(bones[pair[1]], b)) continue;
                m_ov->draw_line((float)a.x, (float)a.y, (float)b.x, (float)b.y,
                                s.col_skeleton, s.skel_thick);
            }
        }

        if (++drawn >= kMaxDraw) break;
    }

    m_dbg_drawn = drawn;
    m_ov->m_dbg_targets = drawn;
    m_dbg_filters[0] = filteredDead;
    m_dbg_filters[1] = filteredLocal;
    m_dbg_filters[2] = filteredDuplicate;
    m_dbg_filters[3] = filteredTeam;
    m_dbg_filters[4] = filteredBot;
    m_dbg_filters[5] = filteredPawnBad;
    m_dbg_filters[6] = filteredMeshBad;
    m_dbg_filters[7] = filteredProjection;
    m_dbg_filters[8] = drawn;

    // Aim FOV ring - must be drawn every frame, independent of ESP entries.
    if (s.aim && s.aim_fov_ring) {
        const float radius = aimRingRadius();
        m_ov->draw_circle(cx, cy, radius, { 1.f, 1.f, 1.f, 0.28f }, 1.f, 64);
    }

    // Radar - north-up, centre arrow follows yaw.
    if (s.radar) {
        const float R = s.radar_size;
        const float pad = 12.f;
        const ImVec2 size(R * 2.f + pad * 2.f, R * 2.f + pad * 2.f + 16.f);
        const float margin = 24.f;
        ImVec2 cornerPos(margin, margin);
        if (s.radar_corner == 1) cornerPos = ImVec2(sw - size.x - margin, margin);
        else if (s.radar_corner == 2) cornerPos = ImVec2(margin, sh - size.y - margin);
        else if (s.radar_corner == 3)
            cornerPos = ImVec2(sw - size.x - margin, sh - size.y - margin);

        ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                                 ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground;
        if (!s.radar_drag) flags |= ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                                    ImGuiWindowFlags_NoInputs;
        ImGui::SetNextWindowPos(cornerPos, s.radar_drag ? ImGuiCond_FirstUseEver
                                                       : ImGuiCond_Always);
        ImGui::SetNextWindowSize(size);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        if (ImGui::Begin("##Radar", nullptr, flags)) {
            const ImVec2 windowPos = ImGui::GetWindowPos();
            const ImVec2 centre(windowPos.x + pad + R, windowPos.y + pad + R);
            ImDrawList* radarDl = ImGui::GetWindowDrawList();

            radarDl->AddRectFilled(windowPos, windowPos + size, IM_COL32(11, 13, 18, 215), 10.f);
            radarDl->AddRect(windowPos, windowPos + size, IM_COL32(126, 110, 240, 150), 10.f,
                             0, 1.f);
            for (int ring = 1; ring <= 4; ++ring)
                radarDl->AddCircle(centre, R * (float)ring / 4.f, IM_COL32(126, 110, 240, 80),
                                   72, 1.f);
            radarDl->AddLine(ImVec2(centre.x - R, centre.y),
                             ImVec2(centre.x + R, centre.y), IM_COL32(126, 110, 240, 55), 1.f);
            radarDl->AddLine(ImVec2(centre.x, centre.y - R),
                             ImVec2(centre.x, centre.y + R), IM_COL32(126, 110, 240, 55), 1.f);

            const ImU32 compass = IM_COL32(180, 255, 90, 220);
            radarDl->AddText(ImGui::GetFont(), 11.f, ImVec2(centre.x - 3.f, centre.y - R + 2.f),
                             compass, "N");
            radarDl->AddText(ImGui::GetFont(), 11.f, ImVec2(centre.x + R - 12.f, centre.y - 5.f),
                             compass, "E");
            radarDl->AddText(ImGui::GetFont(), 11.f, ImVec2(centre.x - 3.f, centre.y + R - 14.f),
                             compass, "S");
            radarDl->AddText(ImGui::GetFont(), 11.f, ImVec2(centre.x - R + 3.f, centre.y - 5.f),
                             compass, "W");

            const float yaw = (float)(cam.rotation.y * FN_PI / 180.0);
            const float heading = atan2f(-cosf(yaw), sinf(yaw));
            const float halfFov = (cam.fov * 0.5f) * (float)(FN_PI / 180.0);
            const float coneLength = R * 0.94f;
            const ImVec2 leftEdge(centre.x + cosf(heading - halfFov) * coneLength,
                                  centre.y + sinf(heading - halfFov) * coneLength);
            const ImVec2 rightEdge(centre.x + cosf(heading + halfFov) * coneLength,
                                   centre.y + sinf(heading + halfFov) * coneLength);
            radarDl->AddTriangleFilled(centre, leftEdge, rightEdge, IM_COL32(126, 110, 240, 45));

            if (s.radar_sweep) {
                const float angle = (float)(nowSeconds * 1.7);
                const ImVec2 tip(centre.x + cosf(angle) * R, centre.y + sinf(angle) * R);
                radarDl->AddLine(centre, tip, IM_COL32(180, 255, 90, 110), 1.5f);
            }
            const ImVec2 arrowTip(centre.x + cosf(heading) * 8.f,
                                  centre.y + sinf(heading) * 8.f);
            const ImVec2 arrowLeft(centre.x + cosf(heading + 2.5f) * 6.f,
                                   centre.y + sinf(heading + 2.5f) * 6.f);
            const ImVec2 arrowRight(centre.x + cosf(heading - 2.5f) * 6.f,
                                    centre.y + sinf(heading - 2.5f) * 6.f);
            radarDl->AddTriangleFilled(arrowTip, arrowLeft, arrowRight,
                                       IM_COL32(180, 255, 90, 255));

            const float range = s.radar_range * 100.f;
            int shown = 0;
            for (const auto& p : snap.players) {
                if (p.is_dead || p.actor == snap.local_pawn || p.actor == m_local_pawn ||
                    p.player_state == m_local_player_state) continue;
                if (!mem::good(p.player_state)) continue;
                const mem::uptr pawn = readPointer(p.player_state + off::APlayerState_PawnPrivate);
                if (!mem::good(pawn)) continue;
                const mem::uptr root = readPointer(pawn + off::AActor_RootComponent);
                const mem::uptr mesh = readPointer(pawn + off::ACharacter_Mesh);
                FVector origin{};
                FTransform transform{};
                if (!live_origin(root, mesh, origin, transform)) continue;
                const float dx = (float)(origin.y - cam.location.y);
                const float dy = (float)(origin.x - cam.location.x);
                const float distanceMetres = sqrtf(dx * dx + dy * dy) / 100.f;
                if (distanceMetres > s.radar_range) continue;
                const bool clamped = distanceMetres > s.radar_range;
                const float scale = clamped ? s.radar_range / distanceMetres : 1.f;
                const ImVec2 dot(centre.x + (dx * scale / range) * R,
                                 centre.y - (dy * scale / range) * R);
                ImU32 dotColor = IM_COL32(255, 92, 92, 255);
                if (mesh_visible(mesh)) dotColor = IM_COL32(0, 230, 255, 255);
                if (p.is_bot) dotColor = IM_COL32(255, 170, 60, 255);
                radarDl->AddCircleFilled(dot, clamped ? 2.5f : 4.f, dotColor);
                if (s.radar_names && shown < 12) {
                    char label[80];
                    if (!p.name.empty())
                        std::snprintf(label, sizeof(label), "%s", p.name.c_str());
                    else
                        std::snprintf(label, sizeof(label), "P%d", shown + 1);
                    radarDl->AddText(ImGui::GetFont(), 10.f, ImVec2(dot.x + 8.f, dot.y - 13.f),
                                     dotColor, label);
                    ++shown;
                }
            }
            char countText[48];
            std::snprintf(countText, sizeof(countText), "%d / %.0fm", shown, s.radar_range);
            radarDl->AddText(ImGui::GetFont(), 10.f,
                             ImVec2(windowPos.x + pad, windowPos.y + size.y - 13.f),
                             IM_COL32(150, 145, 185, 255), countText);
        }
        ImGui::End();
        ImGui::PopStyleVar();
    }

    static double lastEspDebug = 0;
    if (nowSeconds - lastEspDebug > 1.0) {
        lastEspDebug = nowSeconds;
        printf("[esp] total=%d drawn=%d skel=%d | dead=%d local=%d team=%d bot=%d dup=%d "
               "pointer=%d pawnBad=%d meshBad=%d origin=%d vis=%d dist=%d w2sFail=%d\n",
               (int)snap.players.size(), drawn, skeletonDrawn, filteredDead, filteredLocal,
               filteredTeam, filteredBot, filteredDuplicate, filteredPointer, filteredPawnBad,
               filteredMeshBad, filteredOrigin, filteredVisibility, filteredDistance,
               filteredProjection);
        fflush(stdout);
    }
}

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
        if (live_origin(root, mesh, origin, ctw))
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
            if (project(approximate, screen)) {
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
            if (!project(approximate, screen)) continue;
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
        if (live_origin(root, mesh, origin, ctw)) {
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
        if (!project(head, screen)) continue;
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

void Cheat::do_aim(const Snapshot& snap) {
    Settings& s = m_ov->cfg;

    auto release = [&]() {
        set_aim_pin(0, {}, false);
        m_aim_target = 0;
        m_lockState = 0;
        m_lockLostMs = 0;
        m_aim_has_current = false;
        m_switch_votes = 0;
        m_ease_frames = 0;
        m_pending_target = 0;
        m_dbg_lock_name.clear();
        m_dbg_follow_err = 0.f;
        m_ov->m_dbg_aim_locked = 0;
    };

    if (!s.aim || !snap.world_ok) { release(); return; }
    const mem::uptr pc = snap.player_controller ? snap.player_controller : m_player_controller;
    if (!mem::good(pc)) { release(); return; }

    const uint64_t now = GetTickCount64();
    const float cx = m_ov->view_cx();
    const float cy = m_ov->view_cy();
    const float aimPx = aimRingRadius();
    const float stickyPx = aimPx * 2.2f;

    static const int aim_slots[4] = { HEAD, NECK, CHEST, PELVIS };

    // Live aim point with 11/24/2026 smart-bone + velocity lead.
    auto aimPoint = [&](const RenderPlayer& p, FVector& out) -> bool {
        if (p.is_dead || p.actor == snap.local_pawn || p.actor == m_local_pawn) return false;
        if (s.team_check && snap.local_team >= 0 && p.team_id == snap.local_team) return false;
        if (s.aim_ignore_bots && p.is_bot) return false;
        if (s.aim_ignore_knocked && p.is_dbno) return false;
        if (s.aim_vis_check && !p.is_visible) return false;

        const mem::uptr pawn = mem::good(p.player_state)
            ? mem::read_ptr(p.player_state + off::APlayerState_PawnPrivate) : 0;
        if (!mem::good(pawn)) return false;
        const mem::uptr mesh = mem::read_ptr(pawn + off::ACharacter_Mesh);
        const mem::uptr root = mem::read_ptr(pawn + off::AActor_RootComponent);
        FTransform transform{};
        FVector origin{};
        if (!live_origin(root, mesh, origin, transform)) return false;
        const double distCm = m_cam.location.distance(origin);
        if (distCm / 100.0 > s.max_dist) return false;

        int slot = aim_slots[(s.aim_bone < 0 || s.aim_bone > 3) ? 0 : s.aim_bone];
        if (s.aim_smart_bone) {
            const mem::uptr mv = mem::read_ptr(pawn + off::OffsetCharacterMovement);
            const bool crouched = mem::good(mv) &&
                ((mem::read_u8(mv + off::CharacterMovement_bIsCrouched) >> off::BIT_bIsCrouched) & 1);
            slot = crouched ? PELVIS : (m_head_miss_streak >= 2 ? CHEST : HEAD);
        }

        bool gotBone = false;
        FVector point{};
        if (mem::good(mesh) && (s.aim_smart_bone || s.aim_at_head)) {
            FVector bones[NBONES]{};
            if (read_bones_live(mesh, bones) && slot >= 0 && slot < NBONES &&
                (bones[slot].x || bones[slot].y || bones[slot].z)) {
                point = bones[slot];
                gotBone = true;
            }
        }
        if (gotBone) {
            m_head_miss_streak = 0;
        } else {
            if (slot == HEAD) ++m_head_miss_streak;
            point = { origin.x, origin.y, origin.z + (slot == PELVIS ? 55.0 : 90.0) };
        }

        // Ballistic + movement lead against the LIVE bone position.
        if (s.aim_prediction && mem::good(m_local_pawn)) {
            const mem::uptr weapon = mem::read_ptr(m_local_pawn + off::CurrentWeapon);
            const mem::uptr wdata = mem::good(weapon)
                ? mem::read_ptr(weapon + off::WeaponData) : 0;
            const float speed = mem::good(wdata)
                ? mem::read_f32(wdata + off::ProjectileSpeed) : 45000.f;
            const float grav = mem::good(wdata)
                ? mem::read_f32(wdata + off::ProjectileGravity) : 0.f;
            if (speed > 500.f) {
                FVector vel{};
                const mem::uptr mv = mem::read_ptr(pawn + off::OffsetCharacterMovement);
                if (mem::good(mv))
                    mem::read_raw(mv + off::MovementComponent_Velocity, &vel, sizeof(FVector));
                if (!vel.x && !vel.y && !vel.z && mem::good(root))
                    mem::read_raw(root + off::USceneComponent_ComponentVelocity, &vel, sizeof(FVector));
                const double travel = distCm / (double)speed;
                point.x += vel.x * travel;
                point.y += vel.y * travel;
                point.z += vel.z * travel + 0.5 * (double)grav * 980.0 * travel * travel;
            }
        }
        out = point;
        return true;
    };

    const RenderPlayer* target = nullptr;
    FVector targetPoint{};
    float targetCross = 0.f;

    if (mem::good(m_aim_target)) {
        for (const auto& p : snap.players) {
            if (p.actor != m_aim_target) continue;
            if (p.is_dead || p.is_dbno) { release(); return; }
            target = &p;
            break;
        }
        if (!target) { release(); return; }

        FVector point{};
        FVector2D screen{};
        if (!aimPoint(*target, point) || !project(point, screen)) {
            if (m_lockLostMs == 0) m_lockLostMs = now;
            if (now - m_lockLostMs > static_cast<uint64_t>(s.lock_timeout_ms)) {
                release(); return;
            }
            set_aim_pin(pc, m_aim_pin_rot, true);
            m_ov->m_dbg_aim_locked = 1;
            return;
        }
        m_lockLostMs = 0;
        targetPoint = point;
        targetCross = (float)std::sqrt((screen.x - cx) * (screen.x - cx) +
                                      (screen.y - cy) * (screen.y - cy));
        m_dbg_follow_err = targetCross;

        if (targetCross > stickyPx) { release(); return; }

        // A rival must be >40% closer for 3 consecutive frames to steal lock.
        const RenderPlayer* rival = nullptr;
        float rivalCross = 1e9f;
        FVector rivalPoint{};
        for (const auto& p : snap.players) {
            if (p.actor == m_aim_target) continue;
            FVector rp{}; FVector2D rs{};
            if (!aimPoint(p, rp) || !project(rp, rs)) continue;
            const float c = (float)std::sqrt((rs.x - cx) * (rs.x - cx) +
                                            (rs.y - cy) * (rs.y - cy));
            if (c < rivalCross) { rivalCross = c; rival = &p; rivalPoint = rp; }
        }
        if (rival && rivalCross < targetCross * 0.6f) {
            if (++m_switch_votes >= 3) {
                m_aim_target = rival->actor;
                m_lockState = rival->player_state;
                target = rival;
                targetPoint = rivalPoint;
                targetCross = rivalCross;
                m_dbg_follow_err = rivalCross;
                m_switch_votes = 0;
                m_ease_frames = 3;            // 3-frame ease-in, no teleport
            }
        } else {
            m_switch_votes = 0;
        }
    } else {
        float bestCross = aimPx;
        for (const auto& p : snap.players) {
            FVector point{}; FVector2D screen{};
            if (!aimPoint(p, point) || !project(point, screen)) continue;
            const float cross = (float)std::sqrt((screen.x - cx) * (screen.x - cx) +
                                                (screen.y - cy) * (screen.y - cy));
            if (cross > aimPx || cross >= bestCross) continue;
            bestCross = cross;
            target = &p;
            targetPoint = point;
            targetCross = cross;
        }
        if (!target) { release(); return; }
        m_aim_target = target->actor;
        m_lockState = target->player_state;
        m_lockLostMs = 0;
        m_dbg_follow_err = targetCross;
        m_ease_frames = 3;
    }

    m_dbg_lock_name = target->name.empty() ? std::string("player") : target->name;
    m_dbg_lock_dist = m_cam.location.distance(targetPoint) / 100.0;

    // Critically damped follow; a switch eases in over 3 frames.
    Settings follow = s;
    if (m_ease_frames > 0) { follow.aim_smooth = 0.12f; --m_ease_frames; }
    const FVector desired = look_rotation(m_cam.location, targetPoint);
    const FVector applied = smoothAimRotation(desired, follow, !m_aim_has_current);

    // FOV follow gain: the player can still nudge the view with RotationInput.
    const float gain = ImClamp(s.aim_follow_gain, 0.f, 1.f);
    const FVector ri = mem::read<FVector>(pc + off::RotationInputDump);
    m_user_rot.x += ri.x;
    m_user_rot.y += ri.y;
    FVector finalRot = applied;
    finalRot.x += m_user_rot.x * (1.f - gain);
    finalRot.y = wrap_angle(applied.y + m_user_rot.y * (1.f - gain));
    finalRot.z = 0.f;
    m_user_rot = {};

    // ---- bullet_clip: per-shot wall penetration window --------------------
    bool clipActive = false;
    if (s.bullet_clip) {
        if (m_ov->key_held(s.clip_key))
            m_clip_until_ms = now + static_cast<uint64_t>(s.clip_hold_ms);
        clipActive = now < m_clip_until_ms;
    }
    if (clipActive) {
        const mem::uptr weapon = mem::read_ptr(m_local_pawn + off::CurrentWeapon);
        if (mem::good(weapon)) {
            FVector dir = targetPoint - m_cam.location;
            const double len = dir.distance({ 0, 0, 0 });
            if (len > 1.0) { dir.x /= len; dir.y /= len; dir.z /= len; }
            const bool w1 = mem::write<FVector>(weapon + off::CurrentDamageStart, m_cam.location);
            const bool w2 = mem::write<FVector>(weapon + off::CurrentAdjustedAimDirection, dir);
            uint8_t flags = mem::read_u8(weapon + off::bCheckCollisionsWithoutAbility);
            flags &= static_cast<uint8_t>(~1u);
            const bool w3 = mem::write<uint8_t>(weapon + off::bCheckCollisionsWithoutAbility, flags);
            const mem::uptr wdata = mem::read_ptr(weapon + off::WeaponData);
            bool w4 = false;
            uint8_t bits = 0;
            if (mem::good(wdata)) {
                bits = mem::read_u8(wdata + off::WeaponDataTraceBits);
                bits |= static_cast<uint8_t>(1u << off::BIT_bTraceThroughPawns);
                bits |= static_cast<uint8_t>(1u << off::BIT_bTraceThroughWorld);
                bits |= static_cast<uint8_t>(1u << off::BIT_bUseNativeWeaponTrace);
                w4 = mem::write<uint8_t>(wdata + off::WeaponDataTraceBits, bits);
            }
            static ULONGLONG lastClipLog = 0;
            if (now - lastClipLog >= 1000) {
                lastClipLog = now;
                printf("[clip] wdata=%llX bits=0x%02X write=%d flags=0x%02X write=%d "
                       "dmg=%d dir=%d  (bit order UNVERIFIED — dump byte first)\n",
                       (unsigned long long)wdata, bits, (int)w4, flags, (int)w3,
                       (int)w1, (int)w2);
                fflush(stdout);
            }
        }
    }

    glue_view(pc, finalRot, m_cam, m_view_matrix);
    set_aim_pin(pc, finalRot, true);
    m_ov->m_dbg_aim_locked = 1;
    m_ov->m_dbg_aim_cross = targetCross;

    // Verification line: green while the clip window is active, white otherwise.
    if (s.bullet_clip) {
        FVector2D impact{};
        if (project(targetPoint, impact)) {
            const Color trace = clipActive ? Color{ 0.20f, 1.f, 0.30f, 0.75f }
                                           : Color{ 1.f, 1.f, 1.f, 0.35f };
            m_ov->draw_line(cx, cy, (float)impact.x, (float)impact.y, trace, 1.f);
        }
    }

    std::snprintf(m_dbg_aim_info, sizeof(m_dbg_aim_info),
                  "lock=%s %.0fm err=%.0fpx gain=%.2f switch=%d ease=%d writes=%d clip=%d",
                  m_dbg_lock_name.c_str(), m_dbg_lock_dist, m_dbg_follow_err,
                  gain, m_switch_votes, m_ease_frames, g_aim_write_mask, (int)clipActive);
}

void Cheat::publish() {
    auto snap = std::make_shared<Snapshot>();
    snap->uworld = m_uworld;
    snap->player_controller = m_player_controller;
    snap->local_pawn = m_local_pawn;
    snap->world_ok = mem::good(m_uworld) && mem::good(m_player_controller);
    snap->local_team = m_local_team;
    snap->array_count = m_player_count;

    snap->players.reserve(m_players.size());
    for (auto& p : m_players) {
        RenderPlayer rp;
        rp.actor = p.actor;
        rp.player_state = p.player_state;
        rp.mesh = p.mesh;
        rp.root_component = p.root_component;
        rp.team_id = p.team_id;
        rp.rank_tier = p.rank_tier;
        rp.is_bot = p.is_bot;
        rp.is_dbno = p.is_dbno;
        rp.is_dead = p.is_dead;
        rp.is_visible = p.is_visible;
        rp.name = p.name;
        rp.weapon = p.weapon;
        rp.platform = p.platform;
        rp.dist = (float)p.dist;
        rp.pos = p.pos;
        rp.vel = p.vel;
        snap->players.push_back(std::move(rp));
    }

    snap->t = now_s();
    { std::lock_guard<std::mutex> lk(m_mtx); m_snap = std::move(snap); }
}

void Cheat::tick() {
    if (!m_ready.load()) return;
    // Worker only refreshes entity list — camera is read on the render thread.
    cache_loop();
    publish();
    scan_chests();
}

void Cheat::worker_loop() {
    while (m_worker_run.load()) {
        tick();
        // Worker only enumerates + rotates one metadata read. 12 ms keeps the
        // kernel driver free for the render thread's live camera/bone reads.
        Sleep(12);
    }
}

void Cheat::start() {
    if (m_worker_run.load()) return;
    m_worker_run = true;
    auto th = std::thread([this]{ worker_loop(); });
    m_worker.swap(th);
}

void Cheat::stop() {
    m_worker_run = false;
    stop_aim_writer();
    if (m_worker.joinable()) m_worker.join();
}

void Cheat::render() {
    if (!m_ov) return;
    std::shared_ptr<const Snapshot> snap;
    { std::lock_guard<std::mutex> lk(m_mtx); snap = m_snap; }
    if (!snap) return;

    // Sync pointers from latest cache snapshot, then read camera on THIS frame
    // (matches example overlay.h: camera_postion = game_helper.get_camera()).
    m_uworld = snap->uworld;
    m_player_controller = snap->player_controller;
    m_local_pawn = snap->local_pawn;
    // Camera acquisition never blocks drawing. update_camera() falls back to
    // the last good view (or a finite seeded view), so a single failed driver
    // read can no longer blank the entire ESP.
    update_camera(snap->uworld, snap->player_controller);

    // Streamproof — hide overlay from capture (example WDA_MONITOR / exclude)
    {
        static bool last_sp = false;
        if (m_ov->cfg.streamproof != last_sp) {
            last_sp = m_ov->cfg.streamproof;
            if (m_ov->m_hwnd) {
#ifndef WDA_EXCLUDEFROMCAPTURE
                const DWORD WDA_EXCLUDEFROMCAPTURE = 0x00000011;
#endif
                SetWindowDisplayAffinity(m_ov->m_hwnd, last_sp ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE);
            }
        }
    }

    Settings& s = m_ov->cfg;
    // Aim first: glue_view() rewrites the view matrix to the rotation we just
    // pinned. Drawing ESP before that used the previous frame's matrix and made
    // boxes slide sideways whenever the view was being corrected.
    if (s.aim) do_aim(*snap);
    run_triggerbot(*snap);

    // Publish the worker's chest scan for the tab UI and world markers.
    m_ov->m_chests = m_chests;
    m_ov->m_chest_total = (int)m_chests.size();
    m_ov->m_chest_debug = m_chest_debug;

    draw_esp(*snap);

    if (m_ov->menu_open) {
        char buf[160];
        snprintf(buf, sizeof(buf), "world %s  array %d  drawn %d  fov %.1f",
                 snap->world_ok ? "ok" : "no", snap->array_count,
                 m_dbg_drawn, m_cam.fov);
        m_ov->draw_text(16.f, 16.f, buf, { 1.f, 1.f, 1.f, 0.85f }, 14.f);
    }

    // Debug HUD — always visible when enabled, independent of the menu.
    if (s.debug_hud) {
        char l1[256], l2[256], l3[256];
        std::snprintf(l1, sizeof(l1),
            "world_ok=%d players=%d pawn=%llX ps=%llX cam=(%.1f,%.1f,%.1f) fov=%.1f src=%s",
            (int)snap->world_ok, (int)snap->players.size(),
            (unsigned long long)m_local_pawn, (unsigned long long)m_local_player_state,
            m_cam.location.x, m_cam.location.y, m_cam.location.z, m_cam.fov, m_cam_source);
        std::snprintf(l2, sizeof(l2),
            "filters dead=%d local=%d dup=%d team=%d bot=%d pawnBad=%d meshBad=%d w2s=%d drawn=%d",
            m_dbg_filters[0], m_dbg_filters[1], m_dbg_filters[2], m_dbg_filters[3],
            m_dbg_filters[4], m_dbg_filters[5], m_dbg_filters[6], m_dbg_filters[7],
            m_dbg_filters[8]);
        const Color hud{ 0.75f, 1.f, 0.55f, 0.95f };
        m_ov->draw_text(8.f, 8.f, l1, hud, 12.f);
        m_ov->draw_text(8.f, 24.f, l2, hud, 12.f);
        if (m_dbg_aim_info[0]) m_ov->draw_text(8.f, 40.f, m_dbg_aim_info, hud, 12.f);
    }
}
