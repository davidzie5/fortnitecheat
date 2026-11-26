#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>
#include <thread>
#include <mutex>
#include <atomic>
#include <memory>

#include "../core/memory.hpp"
#include "../sdk/sdk.h"
#include "../sdk/offsets.h"
#include "../render/overlay.hpp"

// Bone IDs from the working example actor loop.
enum BoneSlot : int {
    ROOT = 0, HEAD, NECK, CHEST, SPINE, PELVIS,
    L_SHOULDER, L_ELBOW, L_HAND,
    R_SHOULDER, R_ELBOW, R_HAND,
    L_HIP, L_KNEE, L_FOOT,
    R_HIP, R_KNEE, R_FOOT,
    NBONES
};
static constexpr int BONE_IDS[NBONES] = {
    0, 110, 67, 66, 3, 2,
    9, 10, 11,
    38, 39, 40,
    71, 72, 75,
    78, 79, 82
};

struct Player {
    mem::uptr actor = 0;
    mem::uptr mesh = 0;
    mem::uptr player_state = 0;
    mem::uptr root_component = 0;
    int team_id = -1;
    int rank_tier = -1;
    bool is_bot = false;
    bool is_dbno = false;
    bool is_dead = false;
    bool is_visible = false;
    std::string name;
    std::string weapon;
    std::string platform;
    double dist = 0;
    FVector pos{};
    FVector vel{};
    double meta_t = 0; // last metadata refresh (round-robin, not every tick)
};

struct RenderPlayer {
    mem::uptr actor = 0;
    mem::uptr player_state = 0;
    mem::uptr mesh = 0;
    mem::uptr root_component = 0;
    int team_id = -1;
    int rank_tier = -1;
    bool is_bot = false;
    bool is_dbno = false;
    bool is_dead = false;
    bool is_visible = false;
    std::string name;
    std::string weapon;
    std::string platform;
    float dist = 0;
    FVector pos{};
    FVector vel{};
};

struct RenderBones {
    bool ok = false;
    FVector pos[NBONES]{};
};

struct Snapshot {
    std::vector<RenderPlayer> players;
    mem::uptr uworld = 0;
    mem::uptr player_controller = 0;
    mem::uptr local_pawn = 0;
    bool world_ok = false;
    int local_team = -1;
    int array_count = 0;
    double t = 0;
};

class Cheat {
public:
    bool init();
    void set_overlay(Overlay* o) {
        m_ov = o;
        if (o) o->on_teleport = [this](float x, float y, float z) { teleport_to(x, y, z); };
    }
    void start();
    void stop();
    void render();

    bool ready() const { return m_ready.load(); }
    const char* status() const { return m_status; }

    /// @brief Move the local pawn to a world position (server may correct it).
    void teleport_to(float x, float y, float z);

private:
    Overlay* m_ov = nullptr;
    std::atomic<bool> m_ready{ false };
    std::atomic<const char*> m_status{ "booting" };
    std::thread m_worker;
    std::atomic<bool> m_worker_run{ false };
    std::mutex m_mtx;
    std::shared_ptr<const Snapshot> m_snap;

    // Cached pointers
    mem::uptr m_uworld = 0;
    mem::uptr m_local_pawn = 0;
    mem::uptr m_player_controller = 0;
    mem::uptr m_local_player_state = 0;
    mem::uptr m_player_array = 0;
    int m_player_count = 0;
    int m_local_team = -1;
    int m_dbg_drawn = 0;
    mem::uptr m_last_world = 0;
    mem::uptr m_last_game_state = 0;
    ULONGLONG m_lastCacheDbg = 0;

    // Debug HUD telemetry (published every frame, drawn top-left).
    int  m_dbg_filters[9]{};   // dead, local, dup, team, bot, pawn-bad, mesh-bad, w2s-fail, drawn
    const char* m_cam_source = "pov";
    char m_dbg_aim_info[256]{};
    float m_dbg_follow_err = 0.f;
    std::vector<mem::uptr> m_fallback_ps;  ///< PlayerState actors from the throttled level scan

    Camera m_cam{};
    D3DMATRIX m_view_matrix{};

    std::vector<Player> m_players;
    double m_last_good_cache_t = 0;
    int    m_cache_fail_streak = 0;

    void worker_loop();
    void tick();
    void publish();
    void cache_loop();
    void apply_weapon_mods();
    bool read_level_actors(std::vector<mem::uptr>& actors);
    bool scan_player_states(std::vector<mem::uptr>& out);
    void update_camera(mem::uptr world, mem::uptr pc);
    bool decrypt_world();
    bool world_looks_valid(mem::uptr world) const;
    void read_bones(mem::uptr mesh, FVector* out);
    bool read_bones_live(mem::uptr mesh, FVector* out);
    bool read_head_live(mem::uptr mesh, FVector& out);   ///< one transform, for ESP boxes/head dots
    FVector live_root(const RenderPlayer& p);
    bool w2s_world(const FVector& world, const Camera& cam, const D3DMATRIX& vm,
                  FVector2D& out);
    /// @brief Project with the live camera FRotator (no matrix row/col confusion).
    bool project(const FVector& world, FVector2D& out) const;
    /// @brief FOV ring radius in pixels, derived from the live camera FOV.
    float aimRingRadius() const;
    void draw_esp(const Snapshot& snap);
    void do_aim(const Snapshot& snap);
    void run_triggerbot(const Snapshot& snap);
    void do_head_lock(const Snapshot& snap);
    void do_global_lock(const Snapshot& snap);

    // Aimbot state
    mem::uptr m_aim_target = 0;
    mem::uptr m_lockState = 0;
    uint64_t  m_lockLostMs = 0;
    mem::uptr m_head_lock_target = 0;
    mem::uptr m_global_target = 0;
    FVector   m_aim_smooth_pos{};
    bool      m_aim_have_smooth = false;
    float     m_aim_last_tx = 0.f, m_aim_last_ty = 0.f;

    // Critically damped follow state + sticky-lock arbitration (11/24/2026).
    FVector   m_follow_vel{};          // pitch/yaw angular velocity
    double    m_follow_last_t = 0;     // seconds, for the exponential step
    int       m_head_miss_streak = 0;  // smart-bone: 2 misses -> chest
    int       m_switch_votes = 0;      // 3 consecutive better-target frames
    int       m_ease_frames = 0;       // 3-frame ease-in on target switch
    mem::uptr m_pending_target = 0;
    FVector   m_user_rot{};            // accumulated player input since last frame
    std::string m_dbg_lock_name;
    double    m_dbg_lock_dist = 0;
    uint64_t  m_clip_until_ms = 0;     // per-shot bullet_clip window

    // High-priority writer re-applies the last rotation between render frames
    // so the game cannot drift the view off the locked head.
    std::thread        m_aim_thread;
    std::atomic<bool>  m_aim_thread_run{false};
    std::atomic<bool>  m_aim_pin{false};
    std::mutex         m_aim_pin_mtx;
    FVector            m_aim_pin_rot{};
    mem::uptr          m_aim_pin_pc = 0;
    void scan_chests();
    std::vector<ChestInfo> m_chests;
    std::string m_chest_debug;
    uint64_t m_lastChestScan = 0;

    void aim_writer_thread();
    void start_aim_writer();
    void stop_aim_writer();
    void set_aim_pin(mem::uptr pc, const FVector& rot, bool on);
    FVector m_aim_current_rot{};
    bool    m_aim_has_current = false;
    FVector smoothAimRotation(const FVector& desired, const Settings& s, bool snapNow);
};
