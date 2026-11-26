#include "../../include/render/overlay.hpp"
#include "../../include/core/build_version.hpp"
#include <shlobj.h>
#include <cmath>
#include <cstdio>
#include <string>

// Clean glass control surface: soft panels, typographic labels, no block grid.

namespace {

const ImVec4 kViolet   = ImVec4(0.66f, 0.44f, 1.00f, 1.00f);
const ImVec4 kVioletD  = ImVec4(0.36f, 0.25f, 0.62f, 1.00f);
const ImVec4 kLime     = ImVec4(0.74f, 1.00f, 0.42f, 1.00f);
const ImVec4 kText     = ImVec4(0.95f, 0.94f, 0.99f, 1.00f);
const ImVec4 kMuted    = ImVec4(0.60f, 0.57f, 0.72f, 1.00f);
const ImVec4 kPanel    = ImVec4(0.085f, 0.075f, 0.135f, 0.92f);
const ImVec4 kStroke   = ImVec4(0.36f, 0.30f, 0.58f, 0.35f);

inline const wchar_t* config_path() {
    static wchar_t path[MAX_PATH]{};
    if (!path[0]) {
        wchar_t appdata[MAX_PATH]{};
        if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, appdata))) {
            wchar_t dir[MAX_PATH]{};
            std::swprintf(dir, MAX_PATH, L"%s\\fnware", appdata);
            CreateDirectoryW(dir, nullptr);
            std::swprintf(path, MAX_PATH, L"%s\\settings.bin", dir);
        } else {
            std::swprintf(path, MAX_PATH, L"C:\\fnware_settings.bin");
        }
    }
    return path;
}

inline bool save_settings(const Settings& s) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, config_path(), L"wb") != 0 || !f) return false;
    const bool ok = std::fwrite(&s, sizeof(Settings), 1, f) == 1;
    std::fclose(f);
    return ok;
}

inline bool load_settings(Settings& s) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, config_path(), L"rb") != 0) return false;
    if (!f) return false;
    Settings tmp{};
    const size_t n = std::fread(&tmp, 1, sizeof(Settings), f);
    std::fclose(f);
    if (n != sizeof(Settings)) return false;
    s = tmp;
    return true;
}

// ---- drawing helpers ------------------------------------------------------

inline void section(const char* title, const char* hint = nullptr) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    dl->AddRectFilled(p, ImVec2(p.x + 22.f, p.y + 2.f), ImGui::GetColorU32(kViolet), 1.f);
    ImGui::TextColored(kMuted, "%s", title);
    if (hint) {
        ImGui::SameLine();
        ImGui::TextDisabled("  %s", hint);
    }
    ImGui::Dummy(ImVec2(1.f, 8.f));
    (void)w; (void)dl;
}

inline ImVec2 cardStart;
inline ImDrawList* cardDl = nullptr;

// The panel is drawn retroactively at endCard() using draw-list channels, so it
// always fits the real content height instead of a guessed constant.
inline void beginCard(float) {
    cardStart = ImGui::GetCursorScreenPos();
    cardDl = ImGui::GetWindowDrawList();
    cardDl->ChannelsSplit(2);
    cardDl->ChannelsSetCurrent(1);
    ImGui::Indent(14.f);
    ImGui::Dummy(ImVec2(1.f, 12.f));
}

inline void endCard() {
    const float bottom = ImGui::GetCursorScreenPos().y + 4.f;
    ImGui::Unindent(14.f);
    if (cardDl) {
        cardDl->ChannelsSetCurrent(0);
        const float width = ImGui::GetContentRegionAvail().x;
        const ImVec2 b(cardStart.x + width, bottom);
        cardDl->AddRectFilled(cardStart, b, ImGui::GetColorU32(kPanel), 14.f);
        cardDl->AddRect(cardStart, b, ImGui::GetColorU32(kStroke), 14.f, 0, 1.f);
        cardDl->AddRectFilled(cardStart + ImVec2(18.f, 0.f), cardStart + ImVec2(52.f, 2.f),
                              ImGui::GetColorU32(kViolet), 1.f);
        cardDl->ChannelsMerge();
        cardDl = nullptr;
    }
    ImGui::Dummy(ImVec2(1.f, 8.f));
}

inline void toggleCell(const char* label, bool* value, float width) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 size(width - 8.f, 36.f);
    ImGui::InvisibleButton(label, size);
    if (ImGui::IsItemClicked()) *value = !*value;
    const bool hot = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (hot)
        dl->AddRectFilled(p, p + size, IM_COL32(120, 90, 200, 26), 10.f);
    ImFont* font = ImGui::GetFont();
    dl->AddText(font, ImGui::GetFontSize(), ImVec2(p.x + 12.f, p.y + 9.f),
                ImGui::GetColorU32(*value ? kText : kMuted), label);
    const ImVec2 track(p.x + size.x - 46.f, p.y + 11.f);
    const ImVec2 trackEnd(track.x + 34.f, track.y + 15.f);
    dl->AddRectFilled(track, trackEnd,
                      ImGui::GetColorU32(*value ? kVioletD : ImVec4(0.20f, 0.19f, 0.28f, 1.f)),
                      8.f);
    const float knobX = *value ? trackEnd.x - 8.f : track.x + 8.f;
    dl->AddCircleFilled(ImVec2(knobX, (track.y + trackEnd.y) * 0.5f), 5.5f,
                        ImGui::GetColorU32(*value ? kLime : ImVec4(0.55f, 0.53f, 0.62f, 1.f)), 12);
}

inline void toggleRow(const char* a, bool* va, const char* b, bool* vb, const char* c, bool* vc) {
    const float w = ImGui::GetContentRegionAvail().x;
    const int count = c ? 3 : 2;
    const float cell = w / static_cast<float>(count);
    toggleCell(a, va, cell);
    ImGui::SameLine();
    toggleCell(b, vb, cell);
    if (c && vc) {
        ImGui::SameLine();
        toggleCell(c, vc, cell);
    }
    ImGui::Dummy(ImVec2(1.f, 4.f));
}

inline void toggleRow(const char* a, bool* va, const char* b, bool* vb) {
    const float cell = ImGui::GetContentRegionAvail().x * 0.5f;
    toggleCell(a, va, cell);
    ImGui::SameLine();
    toggleCell(b, vb, cell);
    ImGui::Dummy(ImVec2(1.f, 4.f));
}

inline void toggleRow(const char* a, bool* va) {
    toggleCell(a, va, ImGui::GetContentRegionAvail().x);
    ImGui::Dummy(ImVec2(1.f, 4.f));
}

inline void sliderRow(const char* label, float* value, float lo, float hi,
                      const char* format = "%.0f") {
    ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float labelWidth = 168.f;
    const float trackX = p.x + labelWidth;
    const float trackWidth = w - labelWidth - 78.f;
    const ImVec2 size(w, 30.f);
    ImGui::InvisibleButton(label, size);
    if (ImGui::IsItemClicked() || ImGui::IsItemActive()) {
        const ImVec2 mouse = ImGui::GetMousePos();
        float t = (mouse.x - trackX) / (trackWidth > 1.f ? trackWidth : 1.f);
        t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
        *value = lo + t * (hi - lo);
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    dl->AddText(font, ImGui::GetFontSize(), ImVec2(p.x + 4.f, p.y + 6.f), ImGui::GetColorU32(kMuted), label);
    const ImVec2 track(trackX, p.y + 13.f);
    const ImVec2 trackEnd(trackX + trackWidth, p.y + 17.f);
    dl->AddRectFilled(track, trackEnd, IM_COL32(70, 60, 110, 150), 2.f);
    const float t = (*value - lo) / (hi - lo > 0.f ? hi - lo : 1.f);
    const ImVec2 fillEnd(trackX + trackWidth * (t < 0.f ? 0.f : (t > 1.f ? 1.f : t)), trackEnd.y);
    dl->AddRectFilled(track, fillEnd, ImGui::GetColorU32(kViolet), 2.f);
    dl->AddCircleFilled(ImVec2(fillEnd.x, (track.y + trackEnd.y) * 0.5f), 5.f,
                        ImGui::GetColorU32(kLime), 12);
    char text[48];
    std::snprintf(text, sizeof(text), format, *value);
    dl->AddText(font, ImGui::GetFontSize(), ImVec2(p.x + w - 70.f, p.y + 6.f),
                ImGui::GetColorU32(kText), text);
    ImGui::Dummy(ImVec2(1.f, 2.f));
}

inline void comboRow(const char* label, int* index, const char* items, int count) {
    const float w = ImGui::GetContentRegionAvail().x;
    ImGui::TextColored(kMuted, "%s", label);
    ImGui::SameLine(168.f);
    ImGui::SetNextItemWidth(w - 168.f);
    char id[96];
    std::snprintf(id, sizeof(id), "##%s", label);
    ImGui::Combo(id, index, items, count);
    ImGui::Dummy(ImVec2(1.f, 2.f));
}

inline void colorRow(const char* label, float* color) {
    ImGui::TextColored(kMuted, "%s", label);
    ImGui::SameLine(168.f);
    ImGui::SetNextItemWidth(120.f);
    char id[96];
    std::snprintf(id, sizeof(id), "##%s", label);
    ImGui::ColorEdit4(id, color, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel);
}

inline void navRow(Overlay* overlay, const char* label, const char* sub, int id, int& active) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 size(ImGui::GetContentRegionAvail().x - 8.f, 48.f);
    ImGui::InvisibleButton(label, size);
    const bool selected = active == id;
    const bool hovered = ImGui::IsItemHovered();
    if (ImGui::IsItemClicked()) active = id;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (selected || hovered) {
        dl->AddRectFilled(p, p + size,
                          ImGui::GetColorU32(selected ? ImVec4(0.34f, 0.25f, 0.58f, 0.55f)
                                                      : ImVec4(0.20f, 0.17f, 0.32f, 0.35f)),
                          11.f);
    }
    if (selected)
        dl->AddRectFilled(p, p + ImVec2(3.f, size.y), ImGui::GetColorU32(kLime), 2.f);
    ImFont* font = overlay->font_ui();
    dl->AddText(font, ImGui::GetFontSize(), ImVec2(p.x + 16.f, p.y + 8.f),
                ImGui::GetColorU32(selected ? kText : kMuted), label);
    ImFont* smallFont = overlay->font_ui();
    dl->AddText(smallFont, ImGui::GetFontSize() - 3.f, ImVec2(p.x + 16.f, p.y + 27.f),
                ImGui::GetColorU32(ImVec4(0.46f, 0.43f, 0.58f, 1.f)), sub);
}

inline bool softButton(const char* label, float width, bool primary = false) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(label, ImVec2(width, 32.f));
    const bool hot = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec4 bg = primary ? (hot ? ImVec4(0.52f, 0.36f, 0.86f, 1.f) : kVioletD)
                              : (hot ? ImVec4(0.28f, 0.23f, 0.42f, 1.f)
                                     : ImVec4(0.14f, 0.12f, 0.22f, 1.f));
    dl->AddRectFilled(p, p + ImVec2(width, 32.f), ImGui::GetColorU32(bg), 9.f);
    ImFont* font = ImGui::GetFont();
    const ImVec2 ts = font->CalcTextSizeA(ImGui::GetFontSize(), 1e9f, 0.f, label);
    dl->AddText(ImVec2(p.x + (width - ts.x) * 0.5f, p.y + (32.f - ts.y) * 0.5f),
                ImGui::GetColorU32(kText), label);
    return clicked;
}

} // namespace

void Overlay::draw_menu() {
    if (!menu_open) { m_menu_size = ImVec2(0, 0); return; }

    const float W = 1080.f, H = 700.f, HEADER = 74.f, SIDE = 214.f;
    ImGui::SetNextWindowPos(ImVec2(screen_w * 0.5f, screen_h * 0.5f),
                            ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(W, H), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 18.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    ImGui::Begin("fnware", nullptr, flags);
    ImGuiWindow* win = ImGui::GetCurrentWindow();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 origin = win->Pos;

    // header ----------------------------------------------------------------
    ImGui::SetCursorPos(ImVec2(0.f, 0.f));
    ImGui::InvisibleButton("##header", ImVec2(W, HEADER));
    if (ImGui::IsItemActive()) {
        const ImVec2 delta = ImGui::GetMouseDragDelta(0);
        if (delta.x || delta.y) {
            ImGui::SetWindowPos(ImVec2(origin.x + delta.x, origin.y + delta.y));
            ImGui::ResetMouseDragDelta();
        }
    }
    dl->AddRectFilled(origin, origin + ImVec2(W, HEADER),
                      ImGui::GetColorU32(ImVec4(0.075f, 0.065f, 0.125f, 0.97f)), 18.f,
                      ImDrawFlags_RoundCornersTop);
    dl->AddCircleFilled(origin + ImVec2(40.f, 37.f), 17.f, ImGui::GetColorU32(kVioletD), 24);
    dl->AddCircleFilled(origin + ImVec2(40.f, 37.f), 7.f, ImGui::GetColorU32(kLime), 20);
    dl->AddText(font_title(), 20.f, ImVec2(origin.x + 70.f, origin.y + 14.f),
                ImGui::GetColorU32(kText), "FNWARE");
    dl->AddText(font_ui(), 12.f, ImVec2(origin.x + 70.f, origin.y + 42.f),
                ImGui::GetColorU32(kMuted), "control surface");
    char build[48];
    std::snprintf(build, sizeof(build), "BUILD  %s", kBuildVersion);
    const ImVec2 bs = font_ui()->CalcTextSizeA(ImGui::GetFontSize(), 1e9f, 0.f, build);
    dl->AddText(font_ui(), ImGui::GetFontSize(),
                ImVec2(origin.x + W - bs.x - 24.f, origin.y + 28.f),
                ImGui::GetColorU32(kMuted), build);
    dl->AddLine(ImVec2(origin.x + 22.f, origin.y + HEADER - 1.f),
                ImVec2(origin.x + W - 22.f, origin.y + HEADER - 1.f),
                ImGui::GetColorU32(kStroke), 1.f);

    // sidebar ---------------------------------------------------------------
    ImGui::SetCursorPos(ImVec2(0.f, HEADER + 10.f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.045f, 0.040f, 0.075f, 0.75f));
    ImGui::BeginChild("##nav", ImVec2(SIDE, H - HEADER - 10.f), false,
                      ImGuiWindowFlags_NoScrollbar);
    ImGui::SetCursorPos(ImVec2(14.f, 14.f));
    ImGui::TextColored(kMuted, "WORKSPACE");
    ImGui::Dummy(ImVec2(1.f, 6.f));
    navRow(this, "Visuals", "esp · appearance", 0, cfg.active_tab);
    navRow(this, "Aim Assist", "lock · tracking", 1, cfg.active_tab);
    navRow(this, "Radar", "awareness", 2, cfg.active_tab);
    navRow(this, "Chests", "loot finder", 3, cfg.active_tab);
    navRow(this, "Profiles", "config", 4, cfg.active_tab);
    navRow(this, "Settings", "system", 5, cfg.active_tab);

    ImGui::SetCursorPos(ImVec2(14.f, H - HEADER - 118.f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.09f, 0.075f, 0.15f, 0.65f));
    ImGui::BeginChild("##profile", ImVec2(SIDE - 28.f, 104.f), false,
                      ImGuiWindowFlags_NoScrollbar);
    ImGui::TextColored(kMuted, "ACTIVE PROFILE");
    ImGui::TextColored(kLime, "Default");
    ImGui::TextDisabled("saved locally");
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::EndChild();
    ImGui::PopStyleColor();

    // content ---------------------------------------------------------------
    ImGui::SameLine();
    ImGui::SetCursorPos(ImVec2(SIDE + 16.f, HEADER + 16.f));
    ImGui::BeginChild("##content", ImVec2(W - SIDE - 30.f, H - HEADER - 28.f),
                      false, ImGuiWindowFlags_NoBackground);

    if (cfg.active_tab == 0) {
        section("PLAYER ESP");
        beginCard(156.f);
        toggleRow("Box", &cfg.esp_box, "Skeleton", &cfg.esp_skeleton, "Name", &cfg.esp_name);
        toggleRow("Distance", &cfg.esp_distance, "Weapon", &cfg.esp_weapon, "Platform", &cfg.esp_platform);
        toggleRow("Bot tag", &cfg.esp_bot, "Rank", &cfg.esp_rank, "Target lines", &cfg.esp_lines);
        toggleRow("Health bar", &cfg.esp_health, "Head dot", &cfg.esp_head, "Offscreen", &cfg.esp_offscreen);
        endCard();

        section("LAYOUT");
        beginCard(190.f);
        comboRow("Box style", &cfg.box_type, "Full\0Corner\0Filled\0", 3);
        sliderRow("Max distance", &cfg.max_dist, 50.f, 500.f, "%.0f m");
        sliderRow("Box width", &cfg.box_width_ratio, 0.20f, 0.60f, "%.2f");
        sliderRow("Bone thickness", &cfg.skel_thick, 0.5f, 4.f, "%.1f");
        sliderRow("Line thickness", &cfg.line_thick, 0.5f, 3.f, "%.1f");
        endCard();

        section("FILTERS & APPEARANCE");
        beginCard(150.f);
        toggleRow("Team check", &cfg.team_check, "Ignore bots", &cfg.ignore_bots, "Visible only", &cfg.visible_only);
        toggleRow("Vis colours", &cfg.vis_colors, "Crosshair", &cfg.crosshair, "Streamproof", &cfg.streamproof);
        colorRow("Box", &cfg.col_box.r);
        colorRow("Visible", &cfg.col_box_vis.r);
        colorRow("Hidden", &cfg.col_box_invis.r);
        colorRow("Skeleton", &cfg.col_skeleton.r);
        endCard();
    }

    else if (cfg.active_tab == 1) {
        section("AIM MODES", "head lock wins over global");
        beginCard(92.f);
        toggleRow("Enable aimbot", &cfg.aim, "Auto lock + follow", &cfg.aim_auto);
        toggleRow("Total head lock", &cfg.aim_head_lock, "Global bullet lock", &cfg.aim_global);
        endCard();

        section("TRACKING", "FOV angle - ring scales with camera FOV");
        beginCard(165.f);
        sliderRow("FOV angle", &cfg.fov_radius, 4.f, 120.f, "%.0f deg");
        float smoothFactor = cfg.smooth_factor;
        sliderRow("Smooth factor", &smoothFactor, 0.05f, 1.f, "%.2f");
        cfg.smooth_factor = smoothFactor;
        float lockTimeout = static_cast<float>(cfg.lock_timeout_ms);
        sliderRow("Lock timeout", &lockTimeout, 100.f, 5000.f, "%.0f ms");
        cfg.lock_timeout_ms = static_cast<int>(lockTimeout);
        toggleRow("Aim at head", &cfg.aim_at_head, "FOV ring", &cfg.aim_fov_ring);
        float followGain = cfg.aim_follow_gain;
        sliderRow("Follow gain", &followGain, 0.f, 1.f, "%.2f");
        cfg.aim_follow_gain = followGain;
        endCard();

        section("TARGET & WEAPON");
        beginCard(220.f);
        comboRow("Bone", &cfg.aim_bone, "Head\0Neck\0Chest\0Pelvis\0", 4);
        toggleRow("Smart bone", &cfg.aim_smart_bone);
        int keyIndex = cfg.aim_key == 0x01 ? 0 : cfg.aim_key == 0x02 ? 1 :
                       cfg.aim_key == 0x04 ? 2 : cfg.aim_key == 0x05 ? 3 : 4;
        const int beforeKey = keyIndex;
        comboRow("Manual key", &keyIndex, "LMB\0RMB\0MMB\0Side 1\0Side 2\0", 5);
        if (keyIndex != beforeKey) {
            static const int values[] = { 0x01, 0x02, 0x04, 0x05, 0x06 };
            cfg.aim_key = values[keyIndex];
        }
        toggleRow("Hold not toggle", &cfg.aim_hold, "No recoil", &cfg.no_recoil, "No spread", &cfg.no_spread);
        toggleRow("Bullet follow", &cfg.bullet_follow, "Prediction", &cfg.aim_prediction);
        toggleRow("Visible only", &cfg.aim_vis_check, "Ignore knocked", &cfg.aim_ignore_knocked,
                  "Ignore bots", &cfg.aim_ignore_bots);
        endCard();

        section("TRIGGERBOT", "auto fire on crosshair");
        beginCard(150.f);
        toggleRow("Enabled", &cfg.trigger_enabled);
        int triggerKeyIndex = cfg.trigger_key == 0 ? 0 : cfg.trigger_key == 0x01 ? 1 :
                              cfg.trigger_key == 0x02 ? 2 : 3;
        const int beforeTriggerKey = triggerKeyIndex;
        comboRow("Key", &triggerKeyIndex, "Auto (no key)\0LMB\0RMB\0MMB\0", 4);
        if (triggerKeyIndex != beforeTriggerKey) {
            static const int triggerValues[] = { 0, 0x01, 0x02, 0x04 };
            cfg.trigger_key = triggerValues[triggerKeyIndex];
        }
        sliderRow("FOV", &cfg.trigger_fov, 2.f, 45.f, "%.0f deg");
        float triggerDelay = static_cast<float>(cfg.trigger_delay);
        sliderRow("Delay", &triggerDelay, 10.f, 400.f, "%.0f ms");
        cfg.trigger_delay = static_cast<int>(triggerDelay);
        endCard();

        section("WALLPENETRATION", "hold key for one shot window");
        beginCard(150.f);
        toggleRow("Bullet clip", &cfg.bullet_clip);
        int clipKeyIndex = cfg.clip_key == VK_SHIFT ? 0 : cfg.clip_key == VK_CONTROL ? 1 :
                           cfg.clip_key == VK_MENU ? 2 : 3;
        const int beforeClipKey = clipKeyIndex;
        comboRow("Clip key", &clipKeyIndex, "Shift\0Ctrl\0Alt\0LMB\0", 4);
        if (clipKeyIndex != beforeClipKey) {
            static const int clipValues[] = { VK_SHIFT, VK_CONTROL, VK_MENU, VK_LBUTTON };
            cfg.clip_key = clipValues[clipKeyIndex];
        }
        float clipHold = cfg.clip_hold_ms;
        sliderRow("Window", &clipHold, 50.f, 400.f, "%.0f ms");
        cfg.clip_hold_ms = clipHold;
        ImGui::TextDisabled("green trace line = clip window active");
        endCard();
    }

    else if (cfg.active_tab == 2) {
        section("RADAR LAYER");
        beginCard(150.f);
        toggleRow("Radar enabled", &cfg.radar, "Names", &cfg.radar_names, "Sweep", &cfg.radar_sweep);
        toggleRow("Draggable", &cfg.radar_drag);
        sliderRow("World range", &cfg.radar_range, 50.f, 400.f, "%.0f m");
        sliderRow("Radar size", &cfg.radar_size, 70.f, 240.f, "%.0f px");
        endCard();

        section("ON-SCREEN PLACEMENT");
        beginCard(110.f);
        const char* corners[] = { "TOP LEFT", "TOP RIGHT", "BOTTOM LEFT", "BOTTOM RIGHT" };
        for (int i = 0; i < 4; ++i) {
            if (softButton(corners[i], 170.f, cfg.radar_corner == i)) cfg.radar_corner = i;
            if (i % 2 == 0) ImGui::SameLine();
        }
        ImGui::TextDisabled("lime = you   ·   green = team   ·   cyan = visible   ·   red = hidden");
        endCard();
    }

    else if (cfg.active_tab == 3) {
        section("CHEST FINDER", "live level scan");
        beginCard(120.f);
        ImGui::Text("found %d chests  /  refreshed every 500 ms", m_chest_total);
        if (!m_chest_debug.empty()) ImGui::TextWrapped("%s", m_chest_debug.c_str());
        comboRow("Rarity filter", &cfg.chest_filter,
                 "all\0uncommon +\0rare +\0epic +\0legendary\0", 5);
        sliderRow("Max distance", &cfg.chest_max_dist, 25.f, 500.f, "%.0f m");
        toggleRow("World markers", &cfg.chest_markers);
        endCard();

        std::vector<const ChestInfo*> shown;
        shown.reserve(m_chests.size());
        for (const auto& chest : m_chests) {
            if (chest.rarity < cfg.chest_filter) continue;
            if (chest.dist > cfg.chest_max_dist) continue;
            shown.push_back(&chest);
        }
        section("NEAREST FIRST", "click to teleport");
        beginCard(360.f);
        if (shown.empty()) ImGui::TextDisabled("no chests match the current filter");
        for (size_t i = 0; i < shown.size(); ++i) {
            const ChestInfo& chest = *shown[i];
            ImGui::PushID(static_cast<int>(i));
            ImVec4 rc{ 0.75f, 0.75f, 0.80f, 1.f };
            if (chest.rarity == 1) rc = ImVec4(0.45f, 0.90f, 0.45f, 1.f);
            else if (chest.rarity == 2) rc = ImVec4(0.40f, 0.70f, 1.00f, 1.f);
            else if (chest.rarity == 3) rc = ImVec4(0.76f, 0.48f, 1.00f, 1.f);
            else if (chest.rarity >= 4) rc = ImVec4(1.00f, 0.76f, 0.26f, 1.f);
            ImGui::TextColored(rc, "%-28s", chest.name.c_str());
            ImGui::SameLine(300.f);
            ImGui::Text("%6.0f m", chest.dist);
            ImGui::SameLine(400.f);
            ImGui::TextDisabled("T%d%s", chest.rarity, chest.opened ? "  opened" : "");
            ImGui::SameLine(500.f);
            if (softButton("TELEPORT", 120.f) && on_teleport)
                on_teleport(chest.x, chest.y, chest.z);
            ImGui::PopID();
        }
        endCard();
    }

    else if (cfg.active_tab == 4) {
        section("PROFILE", "default");
        beginCard(180.f);
        ImGui::Text("Settings are stored in your AppData folder.");
        ImGui::TextDisabled("%ls", config_path());
        ImGui::Dummy(ImVec2(1.f, 8.f));
        if (softButton("Save profile", 170.f)) save_settings(cfg);
        ImGui::SameLine();
        if (softButton("Load profile", 170.f)) load_settings(cfg);
        ImGui::SameLine();
        if (softButton("Reset defaults", 170.f)) {
            static const Settings defaults{};
            cfg = defaults;
        }
        endCard();
        section("BUILD");
        beginCard(120.f);
        ImGui::Text("fnware  %s", kBuildVersion);
        ImGui::TextDisabled("warpfn / encrypted global set");
        ImGui::TextDisabled("ESP reads are live-frame; aim is angle-locked.");
        endCard();
    }

    else {
        section("SYSTEM");
        beginCard(160.f);
        ImGui::Text("FPS        %d", m_fps);
        ImGui::Text("Targets    %d", m_dbg_targets);
        ImGui::Text("Aim lock   %s  (%.0f px)", m_dbg_aim_locked ? "YES" : "NO", m_dbg_aim_cross);
        ImGui::Text("Mode       %s", cfg.aim_auto ? "AUTO (no key)" : "MANUAL");
        ImGui::Text("Driver     ACE-ADVT kernel read");
        endCard();
        section("DEBUG");
        beginCard(90.f);
        toggleRow("Debug HUD", &cfg.debug_hud);
        ImGui::TextDisabled("top-left: world/players/pointers/camera/filters");
        endCard();
        section("CONTROLS");
        beginCard(120.f);
        ImGui::BulletText("INSERT / F8  -  toggle menu");
        ImGui::BulletText("Aim Assist  -  auto mode needs no key");
        ImGui::BulletText("Run as administrator for driver reads");
        endCard();
    }

    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::End();
    m_menu_pos = ImGui::GetWindowPos();
    m_menu_size = ImGui::GetWindowSize();

    // Auto-persist the new 11/24/2026 toggles (this project stores the full
    // Settings struct in %APPDATA%\fnware\settings.bin; imgui.ini only keeps
    // the window rectangle). Throttled so slider drags don't thrash the disk.
    static Settings prev{};
    static bool havePrev = false;
    static ULONGLONG lastSave = 0;
    if (!havePrev) { prev = cfg; havePrev = true; }
    const bool changed =
        cfg.debug_hud != prev.debug_hud ||
        cfg.aim_follow_gain != prev.aim_follow_gain ||
        cfg.aim_smart_bone != prev.aim_smart_bone ||
        cfg.bullet_clip != prev.bullet_clip ||
        cfg.clip_key != prev.clip_key ||
        cfg.clip_hold_ms != prev.clip_hold_ms;
    if (changed && GetTickCount64() - lastSave > 400) {
        save_settings(cfg);
        prev = cfg;
        lastSave = GetTickCount64();
    }
}
