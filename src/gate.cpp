/**
 * gate.cpp - pre-cheat install animation and neon-purple license gate.
 * Nothing in the cheat is initialised until this returns Result::Granted.
 */
#include "gate.h"

#include "../../include/core/license.hpp"
#include "../../include/core/updater.hpp"
#include "../../ext/imgui/imgui.h"

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <thread>

namespace gate {
namespace {

enum class Stage { Installing, UpdatePrompt, Updating, KeyMenu, Unlocking, Success, Denied, Owner };

Stage    stage = Stage::Installing;
updater::Info updateInfo;
bool     updateChecked = false;
float    downloadProgress = 0.f;
bool     downloadOk = false;
bool     downloadStarted = false;
std::thread downloadThread;
std::string newExePath;
uint64_t stageStart = 0;
bool     activationOk = false;
std::string statusText;
char     keyBuf[160] = {};
char     endpointBuf[256] = {};
bool     endpointLoaded = false;

const ImVec4 kPurple   = ImVec4(0.62f, 0.36f, 1.00f, 1.00f);
const ImVec4 kPurpleD  = ImVec4(0.36f, 0.20f, 0.62f, 1.00f);
const ImVec4 kPanel    = ImVec4(0.065f, 0.052f, 0.110f, 0.96f);
const ImVec4 kText     = ImVec4(0.94f, 0.92f, 1.00f, 1.00f);
const ImVec4 kDim      = ImVec4(0.62f, 0.56f, 0.76f, 1.00f);
const ImVec4 kLime     = ImVec4(0.74f, 1.00f, 0.42f, 1.00f);
const ImVec4 kRed      = ImVec4(1.00f, 0.36f, 0.48f, 1.00f);

const char* kInstallWords[] = {
    "ALLOCATING MEMORY", "DECRYPTING OFFSETS", "MOUNTING DRIVER INTERFACE",
    "RESOLVING ENTITY ARRAY", "SYNCING CAMERA CACHE", "HOOKING RENDER PATH",
    "LOADING ESP LAYER", "ARMING AIM CONTROLLER", "CALIBRATING RADAR",
    "SCANNING WORLD CHESTS", "VERIFYING SESSION", "FINALISING",
};
constexpr int kWordCount = sizeof(kInstallWords) / sizeof(kInstallWords[0]);

uint64_t nowMs() { return GetTickCount64(); }
float elapsed() { return static_cast<float>(nowMs() - stageStart); }

void moveTo(Stage next) {
    stage = next;
    stageStart = nowMs();
}

void pushTheme() {
    ImGui::PushStyleColor(ImGuiCol_WindowBg, kPanel);
    ImGui::PushStyleColor(ImGuiCol_Text, kText);
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, kDim);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.11f, 0.07f, 0.18f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.16f, 0.10f, 0.25f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, kPurpleD);
    ImGui::PushStyleColor(ImGuiCol_Button, kPurpleD);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kPurple);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.48f, 0.26f, 0.84f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 18.f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.f);
}

void popTheme() {
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(9);
}

void glowRect(ImDrawList* dl, const ImVec2& a, const ImVec2& b, ImU32 col, float radius) {
    dl->AddRectFilled(a, b, col, radius);
}

void drawInstall(float ms) {
    const float duration = 2600.f;
    const float t = ms / duration;
    const float shown = 1.f - std::pow(1.f - (t > 1.f ? 1.f : t), 3.f);

    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f,
                                   ImGui::GetIO().DisplaySize.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(560.f, 210.f), ImGuiCond_Always);
    pushTheme();
    if (ImGui::Begin("fnware installer", nullptr,
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();

        ImGui::TextColored(kPurple, "INSTALLING  //  fnware");
        ImGui::Spacing();

        const int word = (static_cast<int>(ms / 80.f)) % kWordCount;
        char line[128];
        std::snprintf(line, sizeof(line), "%02d / %02d   %s", word + 1, kWordCount,
                      kInstallWords[word]);
        ImGui::TextUnformatted(line);

        ImGui::Spacing();
        const ImVec2 barA = ImGui::GetCursorScreenPos();
        const ImVec2 barB(barA.x + ImGui::GetContentRegionAvail().x, barA.y + 12.f);
        glowRect(dl, barA, barB, ImGui::GetColorU32(ImVec4(0.14f, 0.09f, 0.22f, 1.f)), 6.f);
        ImVec2 fill(barA.x + (barB.x - barA.x) * shown, barB.y);
        glowRect(dl, barA, fill, ImGui::GetColorU32(kPurple), 6.f);
        glowRect(dl, ImVec2(fill.x - 6.f, barA.y - 3.f), ImVec2(fill.x + 6.f, barB.y + 3.f),
                 ImGui::GetColorU32(ImVec4(0.78f, 0.55f, 1.00f, 0.35f)), 6.f);
        ImGui::Dummy(ImVec2(1.f, 16.f));

        char percent[32];
        std::snprintf(percent, sizeof(percent), "%3.0f%%", shown * 100.f);
        ImGui::TextColored(kDim, "%s   //   do not close", percent);
        (void)p;
    }
    ImGui::End();
    popTheme();
}

void drawKeyMenu() {
    if (!endpointLoaded) {
        std::snprintf(endpointBuf, sizeof(endpointBuf), "%s", fnlic::endpoint().c_str());
        std::snprintf(keyBuf, sizeof(keyBuf), "%s", fnlic::cached_key().c_str());
        endpointLoaded = true;
    }
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f,
                                   ImGui::GetIO().DisplaySize.y * 0.5f),
                            ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(860.f, 500.f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(620.f, 400.f), ImVec2(1400.f, 900.f));
    pushTheme();
    if (ImGui::Begin("fnware license", nullptr, ImGuiWindowFlags_NoCollapse)) {
        ImGui::TextColored(kPurple, "fnware  //  LICENSE GATE");
        ImGui::TextDisabled("cheat features stay locked until a valid key is accepted");
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::SetKeyboardFocusHere();
        ImGui::InputText("LICENSE KEY", keyBuf, sizeof(keyBuf));
        ImGui::InputText("AUTHORITY URL", endpointBuf, sizeof(endpointBuf));
        if (ImGui::Button("PASTE KEY", ImVec2(140.f, 28.f))) {
            if (OpenClipboard(nullptr)) {
                if (HGLOBAL handle = GetClipboardData(CF_TEXT)) {
                    if (char* text = static_cast<char*>(GlobalLock(handle))) {
                        std::snprintf(keyBuf, sizeof(keyBuf), "%s", text);
                        GlobalUnlock(handle);
                    }
                }
                CloseClipboard();
            }
        }
        ImGui::SameLine();
        ImGui::TextDisabled("paste from clipboard, or type with the keyboard");
        ImGui::Spacing();

        if (ImGui::Button("ACTIVATE  >>", ImVec2(220.f, 34.f)) && keyBuf[0]) {
            activationOk = fnlic::activate(keyBuf, endpointBuf);
            statusText = fnlic::status().message;
            moveTo(Stage::Unlocking);
        }
        ImGui::SameLine();
        ImGui::TextDisabled("any active key works - it does not have to be yours");

        ImGui::Spacing();
        ImGui::TextDisabled("revoked and expired keys are rejected by the authority");
    }
    ImGui::End();
    popTheme();
}

void drawSpinner(const char* label, float ms, float duration) {
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f,
                                   ImGui::GetIO().DisplaySize.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(460.f, 190.f), ImGuiCond_Always);
    pushTheme();
    if (ImGui::Begin("fnware progress", nullptr,
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar)) {
        const float t = ms / duration;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 center = ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f,
                                     ImGui::GetIO().DisplaySize.y * 0.5f - 18.f);
        const float a0 = -1.5707963f;
        dl->AddCircle(center, 34.f, ImGui::GetColorU32(ImVec4(0.20f, 0.12f, 0.32f, 1.f)), 48, 4.f);
        dl->PathArcTo(center, 34.f, a0, a0 + 6.2831853f * (t > 1.f ? 1.f : t), 48);
        dl->PathStroke(ImGui::GetColorU32(kPurple), false, 4.f);
        ImGui::SetCursorPosY(120.f);
        ImGui::TextColored(kPurple, "%s", label);
    }
    ImGui::End();
    popTheme();
}

void drawUpdatePrompt() {
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f,
                                   ImGui::GetIO().DisplaySize.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(680.f, 360.f), ImGuiCond_Always);
    pushTheme();
    if (ImGui::Begin("fnware update", nullptr,
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar)) {
        ImGui::TextColored(kPurple, "UPDATE AVAILABLE");
        ImGui::Text("version %s   //   %.2f MB", updateInfo.version.c_str(),
                    updateInfo.size / 1048576.0);
        ImGui::Separator();
        if (!updateInfo.notes.empty()) ImGui::TextUnformatted(updateInfo.notes.c_str());
        ImGui::Spacing();
        ImGui::TextDisabled("delivered by the authority installer - the new exe replaces this one");
        ImGui::Spacing();
        if (ImGui::Button("INSTALL UPDATE  >>", ImVec2(240.f, 34.f))) {
            wchar_t temp[MAX_PATH]{};
            GetTempPathW(MAX_PATH, temp);
            char narrow[MAX_PATH]{};
            WideCharToMultiByte(CP_UTF8, 0, temp, -1, narrow, MAX_PATH, nullptr, nullptr);
            newExePath = std::string(narrow) + "fnware-update.exe";
            downloadProgress = 0.f;
            moveTo(Stage::Updating);
        }
        ImGui::SameLine();
        if (ImGui::Button("SKIP", ImVec2(140.f, 34.f)))
            moveTo(fnlic::is_owner() ? Stage::Owner : Stage::KeyMenu);
    }
    ImGui::End();
    popTheme();
}

void drawUpdating() {
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f,
                                   ImGui::GetIO().DisplaySize.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(620.f, 210.f), ImGuiCond_Always);
    pushTheme();
    if (ImGui::Begin("fnware updater", nullptr,
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar)) {
        ImGui::TextColored(kPurple, "INSTALLING UPDATE");
        ImGui::Spacing();
        ImGui::ProgressBar(downloadProgress, ImVec2(-1.f, 14.f), "");
        ImGui::Spacing();
        ImGui::TextDisabled("downloading and verifying %.0f%%", downloadProgress * 100.f);
    }
    ImGui::End();
    popTheme();
}

void drawOwner(float ms) {
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f,
                                   ImGui::GetIO().DisplaySize.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(520.f, 180.f), ImGuiCond_Always);
    pushTheme();
    if (ImGui::Begin("fnware owner", nullptr,
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar)) {
        ImGui::TextColored(kLime, "OWNER SESSION");
        ImGui::TextDisabled("machine verified - no key required");
        ImGui::Spacing();
        const float t = ms / 900.f;
        ImGui::ProgressBar(t > 1.f ? 1.f : t, ImVec2(-1.f, 12.f), "");
    }
    ImGui::End();
    popTheme();
}

void drawResult(bool ok, float ms) {
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f,
                                   ImGui::GetIO().DisplaySize.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(520.f, 250.f), ImGuiCond_Always);
    pushTheme();
    if (ImGui::Begin("fnware result", nullptr,
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 center = ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f,
                                     ImGui::GetIO().DisplaySize.y * 0.5f - 24.f);
        const ImVec4 color = ok ? kLime : kRed;
        dl->AddCircle(center, 38.f, ImGui::GetColorU32(ImVec4(color.x, color.y, color.z, 0.18f)),
                      48, 2.f);
        if (ok) {
            const ImVec2 a(center.x - 15.f, center.y + 2.f);
            const ImVec2 b(center.x - 4.f, center.y + 13.f);
            const ImVec2 c(center.x + 17.f, center.y - 13.f);
            dl->AddLine(a, b, ImGui::GetColorU32(color), 4.f);
            dl->AddLine(b, c, ImGui::GetColorU32(color), 4.f);
        } else {
            dl->AddLine(ImVec2(center.x - 14.f, center.y - 14.f),
                        ImVec2(center.x + 14.f, center.y + 14.f), ImGui::GetColorU32(color), 4.f);
            dl->AddLine(ImVec2(center.x + 14.f, center.y - 14.f),
                        ImVec2(center.x - 14.f, center.y + 14.f), ImGui::GetColorU32(color), 4.f);
        }
        ImGui::SetCursorPosY(112.f);
        ImGui::TextColored(color, ok ? "ACCESS GRANTED" : "ACCESS DENIED");
        if (!ok && !statusText.empty()) ImGui::TextUnformatted(statusText.c_str());
        if (!ok && ImGui::Button("TRY AGAIN", ImVec2(180.f, 30.f))) moveTo(Stage::KeyMenu);
        (void)ms;
    }
    ImGui::End();
    popTheme();
}

} // namespace

void reset() {
    stage = Stage::Installing;
    stageStart = nowMs();
    activationOk = false;
    statusText.clear();
}

Result frame() {
    switch (stage) {
        case Stage::Installing:
            drawInstall(elapsed());
            if (elapsed() >= 2600.f) {
                if (!updateChecked) {
                    updateChecked = true;
                    updater::Info info;
                    if (updater::check(fnlic::endpoint(), info) && info.available) {
                        updateInfo = info;
                        moveTo(Stage::UpdatePrompt);
                    } else {
                        moveTo(fnlic::is_owner() ? Stage::Owner : Stage::KeyMenu);
                    }
                }
            }
            break;
        case Stage::UpdatePrompt:
            drawUpdatePrompt();
            break;
        case Stage::Updating:
            if (!downloadStarted) {
                downloadStarted = true;
                downloadThread = std::thread([] {
                    downloadOk = updater::download(
                        fnlic::endpoint(), updateInfo, newExePath,
                        [](float value) { downloadProgress = value; });
                });
            }
            drawUpdating();
            if (downloadProgress >= 1.f && downloadThread.joinable()) {
                downloadThread.join();
                if (downloadOk) {
                    updater::install(newExePath);
                    ExitProcess(0);
                } else {
                    statusText = "update download or checksum failed";
                    moveTo(Stage::Denied);
                }
            }
            break;
        case Stage::KeyMenu:
            drawKeyMenu();
            break;
        case Stage::Unlocking:
            drawSpinner("VALIDATING ENTITLEMENT", elapsed(), 900.f);
            if (elapsed() >= 900.f) moveTo(activationOk ? Stage::Success : Stage::Denied);
            break;
        case Stage::Success:
            drawResult(true, elapsed());
            if (elapsed() >= 1400.f) return Result::Granted;
            break;
        case Stage::Denied:
            drawResult(false, elapsed());
            break;
        case Stage::Owner:
            drawOwner(elapsed());
            if (elapsed() >= 900.f) return Result::Granted;
            break;
    }
    return Result::Waiting;
}

} // namespace gate
