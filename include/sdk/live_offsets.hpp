#pragma once

// Auto-update bridge for the live offset service.
// Fetch downloads name=hex pairs and writes them straight into the off::
// variables, so every existing off:: reference picks up new values at runtime.
// Offline = compiled defaults from the SDK dump stay.

#include <windows.h>
#include <wininet.h>
#include <cstdint>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>

#include "offsets.h"

#pragma comment(lib, "wininet.lib")

namespace Offsets {

inline constexpr const char* kUrl =
    "https://sdk.netanyahu.beauty/api/links/DWtbTXdfgfS8?format=flat";

inline void sync_aliases() {        off::GWORLD_RVA = off::OffsetWorld;
        off::UWorld_PersistentLevel = off::OffsetPersistentLevel;
        off::UWorld_GameState = off::OffsetGameState;
        off::UWorld_OwningGameInstance = off::OffsetOwningGameInstance;
        off::UGameInstance_LocalPlayers = off::OffsetLocalPlayers;
        off::UPlayer_PlayerController = off::OffsetLocalPlayerControl;
        off::APlayerController_AcknowledgedPawn = off::OffsetAcknowledgedPawn;
        off::APlayerController_PlayerCameraManager = off::OffsetCameraManager;
        off::APlayerController_ControlRotation = off::OffsetControlRotation;
        off::APlayerController_FOV = off::OffsetCamFov;
        off::APawn_PlayerState = off::OffsetPlayerState;
        off::AActor_RootComponent = off::OffsetRootComponent;
        off::ACharacter_Mesh = off::OffsetMesh;
        off::USceneComponent_RelativeLocation = off::OffsetRelativeLocation;
        off::USceneComponent_ComponentVelocity = off::OffsetComponentVelocity;
        off::APlayerState_PawnPrivate = off::OffsetPawnPrivate;
        off::APlayerState_PlayerNamePrivate = off::OffsetPlayerNamePrivate;
        off::APlayerState_bIsABot = off::OffsetIsABot;
        off::AGameStateBase_PlayerArray = off::OffsetPlayerArray;
        off::TeamIndex = off::OffsetTeamIndex;
        off::CurrentWeapon = off::OffsetCurrentWeapon;
        off::bIsDBNO = off::OffsetbIsDBNO;
        off::bIsDying = off::OffsetbIsDying;
        off::WeaponData = off::OffsetWeaponData;
        off::AmmoCount = off::OffsetAmmoCount;
        off::ProjectileSpeed = off::OffsetProjectileSpeed;
        off::ProjectileGravity = off::OffsetProjectileGravity;
        off::ItemName = off::OffsetItemName;
        off::Platform = off::OffsetPlatform;
        off::HabaneroComponent = off::OffsetHabaneroComponent;
        off::RankedProgress = off::OffsetRankedProgress;
        off::ComponentToWorld = off::OffsetComponentToWorld;
        off::BoneArray = off::OffsetBoneArray;
        off::CameraLocation = off::OffsetCamPosition;
        off::CameraRotation = off::OffsetCamRotation;
        off::CameraFOV = off::OffsetCamFov;}

inline int Fetch() {
    std::string body = "\n";
    if (HINTERNET net = InternetOpenA("Offsets", INTERNET_OPEN_TYPE_PRECONFIG,
                                      nullptr, nullptr, 0)) {
        const DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE |
                            INTERNET_FLAG_SECURE;
        if (HINTERNET req = InternetOpenUrlA(net, kUrl, nullptr, 0, flags, 0)) {
            char buf[4096];
            DWORD got = 0;
            while (InternetReadFile(req, buf, sizeof(buf), &got) && got)
                body.append(buf, got);
            InternetCloseHandle(req);
        }
        InternetCloseHandle(net);
    }

    std::unordered_map<std::string, uint64_t> parsed;
    size_t pos = 0;
    while (pos < body.size()) {
        size_t end = body.find('\n', pos);
        if (end == std::string::npos) end = body.size();
        std::string line = body.substr(pos, end - pos);
        pos = end + 1;
        const size_t eq = line.find('=');
        if (eq == std::string::npos || eq == 0) continue;
        std::string key = line.substr(0, eq);
        std::string val = line.substr(eq + 1);
        while (!key.empty() && (key.back() == '\r' || key.back() == ' ')) key.pop_back();
        while (!val.empty() && (val.front() == ' ' || val.front() == '\r')) val.erase(val.begin());
        if (key.empty() || val.empty()) continue;
        const size_t digits = (val.rfind("0x", 0) == 0 || val.rfind("0X", 0) == 0) ? 2 : 0;
        if (val.size() <= digits) continue;
        bool hex_ok = true;
        for (size_t i = digits; i < val.size(); ++i) {
            if (!std::isxdigit(static_cast<unsigned char>(val[i]))) { hex_ok = false; break; }
        }
        if (!hex_ok) continue;
        parsed[key] = static_cast<uint64_t>(_strtoui64(val.c_str() + digits, nullptr, 16));
    }

    struct Entry { const char* Key; void (*Set)(uint64_t); };
    static const Entry table[] = {            { "OffsetWorld", [](uint64_t v) { off::OffsetWorld = static_cast<decltype(off::OffsetWorld)>(v); } },
            { "OffsetNames", [](uint64_t v) { off::OffsetNames = static_cast<decltype(off::OffsetNames)>(v); } },
            { "OffsetGEngine", [](uint64_t v) { off::OffsetGEngine = static_cast<decltype(off::OffsetGEngine)>(v); } },
            { "OffsetObject", [](uint64_t v) { off::OffsetObject = static_cast<decltype(off::OffsetObject)>(v); } },
            { "OffsetObjectSize", [](uint64_t v) { off::OffsetObjectSize = static_cast<decltype(off::OffsetObjectSize)>(v); } },
            { "OffsetRarityStruct", [](uint64_t v) { off::OffsetRarityStruct = static_cast<decltype(off::OffsetRarityStruct)>(v); } },
            { "OffsetGetWorldCtxObj", [](uint64_t v) { off::OffsetGetWorldCtxObj = static_cast<decltype(off::OffsetGetWorldCtxObj)>(v); } },
            { "OffsetAccumRotation", [](uint64_t v) { off::OffsetAccumRotation = static_cast<decltype(off::OffsetAccumRotation)>(v); } },
            { "OffsetStaticFindObject", [](uint64_t v) { off::OffsetStaticFindObject = static_cast<decltype(off::OffsetStaticFindObject)>(v); } },
            { "OffsetStaticLoadObject", [](uint64_t v) { off::OffsetStaticLoadObject = static_cast<decltype(off::OffsetStaticLoadObject)>(v); } },
            { "OffsetProcessEvent", [](uint64_t v) { off::OffsetProcessEvent = static_cast<decltype(off::OffsetProcessEvent)>(v); } },
            { "OffsetFNameToString", [](uint64_t v) { off::OffsetFNameToString = static_cast<decltype(off::OffsetFNameToString)>(v); } },
            { "OffsetGetBoneMatrix", [](uint64_t v) { off::OffsetGetBoneMatrix = static_cast<decltype(off::OffsetGetBoneMatrix)>(v); } },
            { "GWORLD_MUL", [](uint64_t v) { off::GWORLD_MUL = static_cast<decltype(off::GWORLD_MUL)>(v); } },
            { "GWORLD_XOR", [](uint64_t v) { off::GWORLD_XOR = static_cast<decltype(off::GWORLD_XOR)>(v); } },
            { "GWORLD_ROL", [](uint64_t v) { off::GWORLD_ROL = static_cast<decltype(off::GWORLD_ROL)>(v); } },
            { "GWORLD_ROT_XOR", [](uint64_t v) { off::GWORLD_ROT_XOR = static_cast<decltype(off::GWORLD_ROT_XOR)>(v); } },
            { "GENGINE_FALLBACK_OUTER", [](uint64_t v) { off::GENGINE_FALLBACK_OUTER = static_cast<decltype(off::GENGINE_FALLBACK_OUTER)>(v); } },
            { "GENGINE_FALLBACK_INNER", [](uint64_t v) { off::GENGINE_FALLBACK_INNER = static_cast<decltype(off::GENGINE_FALLBACK_INNER)>(v); } },
            { "FNAME_XOR", [](uint64_t v) { off::FNAME_XOR = static_cast<decltype(off::FNAME_XOR)>(v); } },
            { "FNAME_MUL", [](uint64_t v) { off::FNAME_MUL = static_cast<decltype(off::FNAME_MUL)>(v); } },
            { "FNAME_INDEX_XOR", [](uint64_t v) { off::FNAME_INDEX_XOR = static_cast<decltype(off::FNAME_INDEX_XOR)>(v); } },
            { "FNAME_SUFFIX_XOR", [](uint64_t v) { off::FNAME_SUFFIX_XOR = static_cast<decltype(off::FNAME_SUFFIX_XOR)>(v); } },
            { "FNAME_NULL_INDEX", [](uint64_t v) { off::FNAME_NULL_INDEX = static_cast<decltype(off::FNAME_NULL_INDEX)>(v); } },
            { "FNAME_NULL_SUFFIX", [](uint64_t v) { off::FNAME_NULL_SUFFIX = static_cast<decltype(off::FNAME_NULL_SUFFIX)>(v); } },
            { "FNAMES_CHUNK_TABLE", [](uint64_t v) { off::FNAMES_CHUNK_TABLE = static_cast<decltype(off::FNAMES_CHUNK_TABLE)>(v); } },
            { "FNAME_LEN_XOR", [](uint64_t v) { off::FNAME_LEN_XOR = static_cast<decltype(off::FNAME_LEN_XOR)>(v); } },
            { "FNAME_REDIRECT_MASK", [](uint64_t v) { off::FNAME_REDIRECT_MASK = static_cast<decltype(off::FNAME_REDIRECT_MASK)>(v); } },
            { "FNAME_REDIRECT_VALUE", [](uint64_t v) { off::FNAME_REDIRECT_VALUE = static_cast<decltype(off::FNAME_REDIRECT_VALUE)>(v); } },
            { "NAME_CHAR_XOR", [](uint64_t v) { off::NAME_CHAR_XOR = static_cast<decltype(off::NAME_CHAR_XOR)>(v); } },
            { "NAME_CHAR_ROL", [](uint64_t v) { off::NAME_CHAR_ROL = static_cast<decltype(off::NAME_CHAR_ROL)>(v); } },
            { "NAME_KEY_MUL", [](uint64_t v) { off::NAME_KEY_MUL = static_cast<decltype(off::NAME_KEY_MUL)>(v); } },
            { "NAME_KEY_ADD", [](uint64_t v) { off::NAME_KEY_ADD = static_cast<decltype(off::NAME_KEY_ADD)>(v); } },
            { "NAME_KEY_SHIFT", [](uint64_t v) { off::NAME_KEY_SHIFT = static_cast<decltype(off::NAME_KEY_SHIFT)>(v); } },
            { "NAME_KEY_SUB", [](uint64_t v) { off::NAME_KEY_SUB = static_cast<decltype(off::NAME_KEY_SUB)>(v); } },
            { "NAME_STATE_ADD", [](uint64_t v) { off::NAME_STATE_ADD = static_cast<decltype(off::NAME_STATE_ADD)>(v); } },
            { "NAME_BYTE_MUL", [](uint64_t v) { off::NAME_BYTE_MUL = static_cast<decltype(off::NAME_BYTE_MUL)>(v); } },
            { "UClass_ChildProperties", [](uint64_t v) { off::UClass_ChildProperties = static_cast<decltype(off::UClass_ChildProperties)>(v); } },
            { "UClass_SuperStruct", [](uint64_t v) { off::UClass_SuperStruct = static_cast<decltype(off::UClass_SuperStruct)>(v); } },
            { "FField_Name", [](uint64_t v) { off::FField_Name = static_cast<decltype(off::FField_Name)>(v); } },
            { "FField_Next", [](uint64_t v) { off::FField_Next = static_cast<decltype(off::FField_Next)>(v); } },
            { "FField_OffsetInternal", [](uint64_t v) { off::FField_OffsetInternal = static_cast<decltype(off::FField_OffsetInternal)>(v); } },
            { "UObject_NamePrivate", [](uint64_t v) { off::UObject_NamePrivate = static_cast<decltype(off::UObject_NamePrivate)>(v); } },
            { "UObject_InternalIndex", [](uint64_t v) { off::UObject_InternalIndex = static_cast<decltype(off::UObject_InternalIndex)>(v); } },
            { "UObject_OuterPrivate", [](uint64_t v) { off::UObject_OuterPrivate = static_cast<decltype(off::UObject_OuterPrivate)>(v); } },
            { "UObject_ClassPrivate", [](uint64_t v) { off::UObject_ClassPrivate = static_cast<decltype(off::UObject_ClassPrivate)>(v); } },
            { "OffsetPrivatName", [](uint64_t v) { off::OffsetPrivatName = static_cast<decltype(off::OffsetPrivatName)>(v); } },
            { "OffsetUObjectClass", [](uint64_t v) { off::OffsetUObjectClass = static_cast<decltype(off::OffsetUObjectClass)>(v); } },
            { "OffsetUObjectIndex", [](uint64_t v) { off::OffsetUObjectIndex = static_cast<decltype(off::OffsetUObjectIndex)>(v); } },
            { "OffsetUObjectOuter", [](uint64_t v) { off::OffsetUObjectOuter = static_cast<decltype(off::OffsetUObjectOuter)>(v); } },
            { "OffsetUObjectSuperStruct", [](uint64_t v) { off::OffsetUObjectSuperStruct = static_cast<decltype(off::OffsetUObjectSuperStruct)>(v); } },
            { "OffsetClassDefaultObject", [](uint64_t v) { off::OffsetClassDefaultObject = static_cast<decltype(off::OffsetClassDefaultObject)>(v); } },
            { "OffsetPersistentLevel", [](uint64_t v) { off::OffsetPersistentLevel = static_cast<decltype(off::OffsetPersistentLevel)>(v); } },
            { "OffsetOwningGameInstance", [](uint64_t v) { off::OffsetOwningGameInstance = static_cast<decltype(off::OffsetOwningGameInstance)>(v); } },
            { "OffsetGameState", [](uint64_t v) { off::OffsetGameState = static_cast<decltype(off::OffsetGameState)>(v); } },
            { "OffsetLevels", [](uint64_t v) { off::OffsetLevels = static_cast<decltype(off::OffsetLevels)>(v); } },
            { "OffsetWorldTime", [](uint64_t v) { off::OffsetWorldTime = static_cast<decltype(off::OffsetWorldTime)>(v); } },
            { "OffsetReplicatedWorldTime", [](uint64_t v) { off::OffsetReplicatedWorldTime = static_cast<decltype(off::OffsetReplicatedWorldTime)>(v); } },
            { "OffsetCamPosition", [](uint64_t v) { off::OffsetCamPosition = static_cast<decltype(off::OffsetCamPosition)>(v); } },
            { "OffsetCamRotation", [](uint64_t v) { off::OffsetCamRotation = static_cast<decltype(off::OffsetCamRotation)>(v); } },
            { "OffsetCamFov", [](uint64_t v) { off::OffsetCamFov = static_cast<decltype(off::OffsetCamFov)>(v); } },
            { "OffsetPlayerArray", [](uint64_t v) { off::OffsetPlayerArray = static_cast<decltype(off::OffsetPlayerArray)>(v); } },
            { "OffsetTimeSecondsDelta", [](uint64_t v) { off::OffsetTimeSecondsDelta = static_cast<decltype(off::OffsetTimeSecondsDelta)>(v); } },
            { "OffsetActorCluster", [](uint64_t v) { off::OffsetActorCluster = static_cast<decltype(off::OffsetActorCluster)>(v); } },
            { "OffsetActorContainerActors", [](uint64_t v) { off::OffsetActorContainerActors = static_cast<decltype(off::OffsetActorContainerActors)>(v); } },
            { "OffsetActorsArray", [](uint64_t v) { off::OffsetActorsArray = static_cast<decltype(off::OffsetActorsArray)>(v); } },
            { "OffsetWorldSettings", [](uint64_t v) { off::OffsetWorldSettings = static_cast<decltype(off::OffsetWorldSettings)>(v); } },
            { "OffsetGravityZ", [](uint64_t v) { off::OffsetGravityZ = static_cast<decltype(off::OffsetGravityZ)>(v); } },
            { "OffsetLocalPlayers", [](uint64_t v) { off::OffsetLocalPlayers = static_cast<decltype(off::OffsetLocalPlayers)>(v); } },
            { "OffsetLocalPlayerControl", [](uint64_t v) { off::OffsetLocalPlayerControl = static_cast<decltype(off::OffsetLocalPlayerControl)>(v); } },
            { "OffsetAcknowledgedPawn", [](uint64_t v) { off::OffsetAcknowledgedPawn = static_cast<decltype(off::OffsetAcknowledgedPawn)>(v); } },
            { "OffsetCameraManager", [](uint64_t v) { off::OffsetCameraManager = static_cast<decltype(off::OffsetCameraManager)>(v); } },
            { "OffsetLocationUnderReticle", [](uint64_t v) { off::OffsetLocationUnderReticle = static_cast<decltype(off::OffsetLocationUnderReticle)>(v); } },
            { "OffsetTargetedFortPawn", [](uint64_t v) { off::OffsetTargetedFortPawn = static_cast<decltype(off::OffsetTargetedFortPawn)>(v); } },
            { "OffsetViewYawMin", [](uint64_t v) { off::OffsetViewYawMin = static_cast<decltype(off::OffsetViewYawMin)>(v); } },
            { "OffsetDefaultFOV", [](uint64_t v) { off::OffsetDefaultFOV = static_cast<decltype(off::OffsetDefaultFOV)>(v); } },
            { "OffsetPlayerState", [](uint64_t v) { off::OffsetPlayerState = static_cast<decltype(off::OffsetPlayerState)>(v); } },
            { "OffsetPawnPrivate", [](uint64_t v) { off::OffsetPawnPrivate = static_cast<decltype(off::OffsetPawnPrivate)>(v); } },
            { "OffsetPlayerNamePrivate", [](uint64_t v) { off::OffsetPlayerNamePrivate = static_cast<decltype(off::OffsetPlayerNamePrivate)>(v); } },
            { "OffsetPlayerNamePrivate2", [](uint64_t v) { off::OffsetPlayerNamePrivate2 = static_cast<decltype(off::OffsetPlayerNamePrivate2)>(v); } },
            { "OffsetPlatform", [](uint64_t v) { off::OffsetPlatform = static_cast<decltype(off::OffsetPlatform)>(v); } },
            { "OffsetIsABot", [](uint64_t v) { off::OffsetIsABot = static_cast<decltype(off::OffsetIsABot)>(v); } },
            { "OffsetMesh", [](uint64_t v) { off::OffsetMesh = static_cast<decltype(off::OffsetMesh)>(v); } },
            { "OffsetComponentToWorld", [](uint64_t v) { off::OffsetComponentToWorld = static_cast<decltype(off::OffsetComponentToWorld)>(v); } },
            { "OffsetBoneArray", [](uint64_t v) { off::OffsetBoneArray = static_cast<decltype(off::OffsetBoneArray)>(v); } },
            { "OffsetIsVisible", [](uint64_t v) { off::OffsetIsVisible = static_cast<decltype(off::OffsetIsVisible)>(v); } },
            { "OffsetGlobalAnimRateScale", [](uint64_t v) { off::OffsetGlobalAnimRateScale = static_cast<decltype(off::OffsetGlobalAnimRateScale)>(v); } },
            { "OffsetRootComponent", [](uint64_t v) { off::OffsetRootComponent = static_cast<decltype(off::OffsetRootComponent)>(v); } },
            { "OffsetRelativeLocation", [](uint64_t v) { off::OffsetRelativeLocation = static_cast<decltype(off::OffsetRelativeLocation)>(v); } },
            { "OffsetRelativeRotation", [](uint64_t v) { off::OffsetRelativeRotation = static_cast<decltype(off::OffsetRelativeRotation)>(v); } },
            { "OffsetComponentVelocity", [](uint64_t v) { off::OffsetComponentVelocity = static_cast<decltype(off::OffsetComponentVelocity)>(v); } },
            { "OffsetRelativeScale3D", [](uint64_t v) { off::OffsetRelativeScale3D = static_cast<decltype(off::OffsetRelativeScale3D)>(v); } },
            { "OffsetRelativeTransform", [](uint64_t v) { off::OffsetRelativeTransform = static_cast<decltype(off::OffsetRelativeTransform)>(v); } },
            { "OffsetTeamIndex", [](uint64_t v) { off::OffsetTeamIndex = static_cast<decltype(off::OffsetTeamIndex)>(v); } },
            { "OffsetReviveFromDBNOTime", [](uint64_t v) { off::OffsetReviveFromDBNOTime = static_cast<decltype(off::OffsetReviveFromDBNOTime)>(v); } },
            { "OffsetMovementStyle", [](uint64_t v) { off::OffsetMovementStyle = static_cast<decltype(off::OffsetMovementStyle)>(v); } },
            { "OffsetCurrentWeapon", [](uint64_t v) { off::OffsetCurrentWeapon = static_cast<decltype(off::OffsetCurrentWeapon)>(v); } },
            { "OffsetbIsDBNO", [](uint64_t v) { off::OffsetbIsDBNO = static_cast<decltype(off::OffsetbIsDBNO)>(v); } },
            { "OffsetWeaponData", [](uint64_t v) { off::OffsetWeaponData = static_cast<decltype(off::OffsetWeaponData)>(v); } },
            { "OffsetAmmoCount", [](uint64_t v) { off::OffsetAmmoCount = static_cast<decltype(off::OffsetAmmoCount)>(v); } },
            { "OffsetProjectileSpeed", [](uint64_t v) { off::OffsetProjectileSpeed = static_cast<decltype(off::OffsetProjectileSpeed)>(v); } },
            { "OffsetProjectileGravity", [](uint64_t v) { off::OffsetProjectileGravity = static_cast<decltype(off::OffsetProjectileGravity)>(v); } },
            { "OffsetIsReloadingWeapon", [](uint64_t v) { off::OffsetIsReloadingWeapon = static_cast<decltype(off::OffsetIsReloadingWeapon)>(v); } },
            { "OffsetWeaponCoreAnimation", [](uint64_t v) { off::OffsetWeaponCoreAnimation = static_cast<decltype(off::OffsetWeaponCoreAnimation)>(v); } },
            { "OffsetInfiniteMagazine", [](uint64_t v) { off::OffsetInfiniteMagazine = static_cast<decltype(off::OffsetInfiniteMagazine)>(v); } },
            { "OffsetAimPitchMin", [](uint64_t v) { off::OffsetAimPitchMin = static_cast<decltype(off::OffsetAimPitchMin)>(v); } },
            { "OffsetWeaponRecoil", [](uint64_t v) { off::OffsetWeaponRecoil = static_cast<decltype(off::OffsetWeaponRecoil)>(v); } },
            { "OffsetNoRecoil", [](uint64_t v) { off::OffsetNoRecoil = static_cast<decltype(off::OffsetNoRecoil)>(v); } },
            { "OffsetFOVMinimum", [](uint64_t v) { off::OffsetFOVMinimum = static_cast<decltype(off::OffsetFOVMinimum)>(v); } },
            { "OffsetFOVMaximum", [](uint64_t v) { off::OffsetFOVMaximum = static_cast<decltype(off::OffsetFOVMaximum)>(v); } },
            { "OffsetFortClientSettingsRecord", [](uint64_t v) { off::OffsetFortClientSettingsRecord = static_cast<decltype(off::OffsetFortClientSettingsRecord)>(v); } },
            { "OffsetSettingsFOVMinimum", [](uint64_t v) { off::OffsetSettingsFOVMinimum = static_cast<decltype(off::OffsetSettingsFOVMinimum)>(v); } },
            { "OffsetSettingsFOVMaximum", [](uint64_t v) { off::OffsetSettingsFOVMaximum = static_cast<decltype(off::OffsetSettingsFOVMaximum)>(v); } },
            { "OffsetCameraCachePrivate", [](uint64_t v) { off::OffsetCameraCachePrivate = static_cast<decltype(off::OffsetCameraCachePrivate)>(v); } },
            { "OffsetLastFrameCameraCache", [](uint64_t v) { off::OffsetLastFrameCameraCache = static_cast<decltype(off::OffsetLastFrameCameraCache)>(v); } },
            { "OffsetCameraPOVBase", [](uint64_t v) { off::OffsetCameraPOVBase = static_cast<decltype(off::OffsetCameraPOVBase)>(v); } },
            { "OffsetCameraPOVFOV", [](uint64_t v) { off::OffsetCameraPOVFOV = static_cast<decltype(off::OffsetCameraPOVFOV)>(v); } },
            { "OffsetInteractionComponent", [](uint64_t v) { off::OffsetInteractionComponent = static_cast<decltype(off::OffsetInteractionComponent)>(v); } },
            { "OffsetStartInteractTime", [](uint64_t v) { off::OffsetStartInteractTime = static_cast<decltype(off::OffsetStartInteractTime)>(v); } },
            { "OffsetTargetSource", [](uint64_t v) { off::OffsetTargetSource = static_cast<decltype(off::OffsetTargetSource)>(v); } },
            { "OffsetWhileCrouched", [](uint64_t v) { off::OffsetWhileCrouched = static_cast<decltype(off::OffsetWhileCrouched)>(v); } },
            { "OffsetWhileTargeting", [](uint64_t v) { off::OffsetWhileTargeting = static_cast<decltype(off::OffsetWhileTargeting)>(v); } },
            { "OffsetUseOverrideSpread", [](uint64_t v) { off::OffsetUseOverrideSpread = static_cast<decltype(off::OffsetUseOverrideSpread)>(v); } },
            { "OffsetbUseOverrideBaseSpread", [](uint64_t v) { off::OffsetbUseOverrideBaseSpread = static_cast<decltype(off::OffsetbUseOverrideBaseSpread)>(v); } },
            { "OffsetFirstShotAccuracy", [](uint64_t v) { off::OffsetFirstShotAccuracy = static_cast<decltype(off::OffsetFirstShotAccuracy)>(v); } },
            { "OffsetCustomTimeDilation", [](uint64_t v) { off::OffsetCustomTimeDilation = static_cast<decltype(off::OffsetCustomTimeDilation)>(v); } },
            { "OffsetCurrentVehicle", [](uint64_t v) { off::OffsetCurrentVehicle = static_cast<decltype(off::OffsetCurrentVehicle)>(v); } },
            { "OffsetMarkerComponent", [](uint64_t v) { off::OffsetMarkerComponent = static_cast<decltype(off::OffsetMarkerComponent)>(v); } },
            { "OffsetMarkerStream", [](uint64_t v) { off::OffsetMarkerStream = static_cast<decltype(off::OffsetMarkerStream)>(v); } },
            { "OffsetMarkersTArray", [](uint64_t v) { off::OffsetMarkersTArray = static_cast<decltype(off::OffsetMarkersTArray)>(v); } },
            { "OffsetMarkerBasePosition", [](uint64_t v) { off::OffsetMarkerBasePosition = static_cast<decltype(off::OffsetMarkerBasePosition)>(v); } },
            { "OffsetVehicleUseGravity", [](uint64_t v) { off::OffsetVehicleUseGravity = static_cast<decltype(off::OffsetVehicleUseGravity)>(v); } },
            { "OffsetVehicleGravityBit", [](uint64_t v) { off::OffsetVehicleGravityBit = static_cast<decltype(off::OffsetVehicleGravityBit)>(v); } },
            { "OffsetCustomDepthComponent", [](uint64_t v) { off::OffsetCustomDepthComponent = static_cast<decltype(off::OffsetCustomDepthComponent)>(v); } },
            { "OffsetChamsEnable", [](uint64_t v) { off::OffsetChamsEnable = static_cast<decltype(off::OffsetChamsEnable)>(v); } },
            { "OffsetChamsStencil1", [](uint64_t v) { off::OffsetChamsStencil1 = static_cast<decltype(off::OffsetChamsStencil1)>(v); } },
            { "OffsetChamsStencil2", [](uint64_t v) { off::OffsetChamsStencil2 = static_cast<decltype(off::OffsetChamsStencil2)>(v); } },
            { "OffsetChamsStencil3", [](uint64_t v) { off::OffsetChamsStencil3 = static_cast<decltype(off::OffsetChamsStencil3)>(v); } },
            { "OffsetPrimaryPickupItemEntry", [](uint64_t v) { off::OffsetPrimaryPickupItemEntry = static_cast<decltype(off::OffsetPrimaryPickupItemEntry)>(v); } },
            { "OffsetItemDefinition", [](uint64_t v) { off::OffsetItemDefinition = static_cast<decltype(off::OffsetItemDefinition)>(v); } },
            { "OffsetItemName", [](uint64_t v) { off::OffsetItemName = static_cast<decltype(off::OffsetItemName)>(v); } },
            { "OffsetItemType", [](uint64_t v) { off::OffsetItemType = static_cast<decltype(off::OffsetItemType)>(v); } },
            { "OffsetControlRotation", [](uint64_t v) { off::OffsetControlRotation = static_cast<decltype(off::OffsetControlRotation)>(v); } },
            { "OffsetCharacterMovement", [](uint64_t v) { off::OffsetCharacterMovement = static_cast<decltype(off::OffsetCharacterMovement)>(v); } },
            { "OffsetLastUpdateVelocity", [](uint64_t v) { off::OffsetLastUpdateVelocity = static_cast<decltype(off::OffsetLastUpdateVelocity)>(v); } },
            { "OffsetOnSetFirstPersonCamera", [](uint64_t v) { off::OffsetOnSetFirstPersonCamera = static_cast<decltype(off::OffsetOnSetFirstPersonCamera)>(v); } },
            { "OffsetAutoRunOn", [](uint64_t v) { off::OffsetAutoRunOn = static_cast<decltype(off::OffsetAutoRunOn)>(v); } },
            { "OffsetForceBinaryForward", [](uint64_t v) { off::OffsetForceBinaryForward = static_cast<decltype(off::OffsetForceBinaryForward)>(v); } },
            { "OffsetAutoRunWasHoldingForward", [](uint64_t v) { off::OffsetAutoRunWasHoldingForward = static_cast<decltype(off::OffsetAutoRunWasHoldingForward)>(v); } },
            { "OffsetAutoRunOnBit", [](uint64_t v) { off::OffsetAutoRunOnBit = static_cast<decltype(off::OffsetAutoRunOnBit)>(v); } },
            { "OffsetForceBinaryForwardBit", [](uint64_t v) { off::OffsetForceBinaryForwardBit = static_cast<decltype(off::OffsetForceBinaryForwardBit)>(v); } },
            { "OffsetAutoRunWasHoldingForwardBit", [](uint64_t v) { off::OffsetAutoRunWasHoldingForwardBit = static_cast<decltype(off::OffsetAutoRunWasHoldingForwardBit)>(v); } },
            { "OffsetChargeTime", [](uint64_t v) { off::OffsetChargeTime = static_cast<decltype(off::OffsetChargeTime)>(v); } },
            { "OffsetMinChargeTime", [](uint64_t v) { off::OffsetMinChargeTime = static_cast<decltype(off::OffsetMinChargeTime)>(v); } },
            { "OffsetMaxChargeTime", [](uint64_t v) { off::OffsetMaxChargeTime = static_cast<decltype(off::OffsetMaxChargeTime)>(v); } },
            { "OffsetLastFireTime", [](uint64_t v) { off::OffsetLastFireTime = static_cast<decltype(off::OffsetLastFireTime)>(v); } },
            { "OffsetLastFireTimeVerified", [](uint64_t v) { off::OffsetLastFireTimeVerified = static_cast<decltype(off::OffsetLastFireTimeVerified)>(v); } },
            { "OffsetCachedFuelComponent", [](uint64_t v) { off::OffsetCachedFuelComponent = static_cast<decltype(off::OffsetCachedFuelComponent)>(v); } },
            { "OffsetFuelServerFuel", [](uint64_t v) { off::OffsetFuelServerFuel = static_cast<decltype(off::OffsetFuelServerFuel)>(v); } },
            { "OffsetFuelInfiniteFuel", [](uint64_t v) { off::OffsetFuelInfiniteFuel = static_cast<decltype(off::OffsetFuelInfiniteFuel)>(v); } },
            { "OffsetVehicleAttributes", [](uint64_t v) { off::OffsetVehicleAttributes = static_cast<decltype(off::OffsetVehicleAttributes)>(v); } },
            { "OffsetSeatSwitchCooldown", [](uint64_t v) { off::OffsetSeatSwitchCooldown = static_cast<decltype(off::OffsetSeatSwitchCooldown)>(v); } },
            { "OffsetPhysicsVehicleConfigs", [](uint64_t v) { off::OffsetPhysicsVehicleConfigs = static_cast<decltype(off::OffsetPhysicsVehicleConfigs)>(v); } },
            { "OffsetPhysVehKinematic", [](uint64_t v) { off::OffsetPhysVehKinematic = static_cast<decltype(off::OffsetPhysVehKinematic)>(v); } },
            { "OffsetPhysVehFlipCooldown", [](uint64_t v) { off::OffsetPhysVehFlipCooldown = static_cast<decltype(off::OffsetPhysVehFlipCooldown)>(v); } },
            { "OffsetPhysVehHoldToExitTime", [](uint64_t v) { off::OffsetPhysVehHoldToExitTime = static_cast<decltype(off::OffsetPhysVehHoldToExitTime)>(v); } },
            { "OffsetPhysVehShallowWaterUpdate", [](uint64_t v) { off::OffsetPhysVehShallowWaterUpdate = static_cast<decltype(off::OffsetPhysVehShallowWaterUpdate)>(v); } },
            { "OffsetMotorcycleVehicleConfigs", [](uint64_t v) { off::OffsetMotorcycleVehicleConfigs = static_cast<decltype(off::OffsetMotorcycleVehicleConfigs)>(v); } },
            { "OffsetMotoMaxJumpChargeTime", [](uint64_t v) { off::OffsetMotoMaxJumpChargeTime = static_cast<decltype(off::OffsetMotoMaxJumpChargeTime)>(v); } },
            { "OffsetMotoMaxChargeJumpForce", [](uint64_t v) { off::OffsetMotoMaxChargeJumpForce = static_cast<decltype(off::OffsetMotoMaxChargeJumpForce)>(v); } },
            { "OffsetMotoMaxJumpForwardAngle", [](uint64_t v) { off::OffsetMotoMaxJumpForwardAngle = static_cast<decltype(off::OffsetMotoMaxJumpForwardAngle)>(v); } },
            { "OffsetMotoJumpChargeGrace", [](uint64_t v) { off::OffsetMotoJumpChargeGrace = static_cast<decltype(off::OffsetMotoJumpChargeGrace)>(v); } },
            { "OffsetMotoJumpGrace", [](uint64_t v) { off::OffsetMotoJumpGrace = static_cast<decltype(off::OffsetMotoJumpGrace)>(v); } },
            { "OffsetbADSWhileNotOnGround", [](uint64_t v) { off::OffsetbADSWhileNotOnGround = static_cast<decltype(off::OffsetbADSWhileNotOnGround)>(v); } },
            { "OffsetbDoNotAllowDoublePump", [](uint64_t v) { off::OffsetbDoNotAllowDoublePump = static_cast<decltype(off::OffsetbDoNotAllowDoublePump)>(v); } },
            { "OffsetbDoNotAllowDoublePumpBit", [](uint64_t v) { off::OffsetbDoNotAllowDoublePumpBit = static_cast<decltype(off::OffsetbDoNotAllowDoublePumpBit)>(v); } },
            { "OffsetViewportClient", [](uint64_t v) { off::OffsetViewportClient = static_cast<decltype(off::OffsetViewportClient)>(v); } },
            { "OffsetDisableWorldRendering", [](uint64_t v) { off::OffsetDisableWorldRendering = static_cast<decltype(off::OffsetDisableWorldRendering)>(v); } },
            { "OffsetNoSpreadVenca", [](uint64_t v) { off::OffsetNoSpreadVenca = static_cast<decltype(off::OffsetNoSpreadVenca)>(v); } },
            { "OffsetOwner", [](uint64_t v) { off::OffsetOwner = static_cast<decltype(off::OffsetOwner)>(v); } },
            { "OffsetActorOwner", [](uint64_t v) { off::OffsetActorOwner = static_cast<decltype(off::OffsetActorOwner)>(v); } },
            { "OffsetCameraRotation", [](uint64_t v) { off::OffsetCameraRotation = static_cast<decltype(off::OffsetCameraRotation)>(v); } },
            { "OffsetKillScore", [](uint64_t v) { off::OffsetKillScore = static_cast<decltype(off::OffsetKillScore)>(v); } },
            { "OffsetHabaneroComponent", [](uint64_t v) { off::OffsetHabaneroComponent = static_cast<decltype(off::OffsetHabaneroComponent)>(v); } },
            { "OffsetRankedProgress", [](uint64_t v) { off::OffsetRankedProgress = static_cast<decltype(off::OffsetRankedProgress)>(v); } },
            { "OffsetbIsTargeting", [](uint64_t v) { off::OffsetbIsTargeting = static_cast<decltype(off::OffsetbIsTargeting)>(v); } },
            { "OffsetbIsCrouched", [](uint64_t v) { off::OffsetbIsCrouched = static_cast<decltype(off::OffsetbIsCrouched)>(v); } },
            { "OffsetMovementMode", [](uint64_t v) { off::OffsetMovementMode = static_cast<decltype(off::OffsetMovementMode)>(v); } },
            { "OffsetbIsDying", [](uint64_t v) { off::OffsetbIsDying = static_cast<decltype(off::OffsetbIsDying)>(v); } },
            { "OffsetSpectatorPawn", [](uint64_t v) { off::OffsetSpectatorPawn = static_cast<decltype(off::OffsetSpectatorPawn)>(v); } },
            { "OffsetCamMgrViewTarget", [](uint64_t v) { off::OffsetCamMgrViewTarget = static_cast<decltype(off::OffsetCamMgrViewTarget)>(v); } },
            { "OffsetSpectatingTarget", [](uint64_t v) { off::OffsetSpectatingTarget = static_cast<decltype(off::OffsetSpectatingTarget)>(v); } },
            { "OffsetSpectators", [](uint64_t v) { off::OffsetSpectators = static_cast<decltype(off::OffsetSpectators)>(v); } },
            { "OffsetPlayerToSpectateOnDeath", [](uint64_t v) { off::OffsetPlayerToSpectateOnDeath = static_cast<decltype(off::OffsetPlayerToSpectateOnDeath)>(v); } },
            { "OffsetCalamariViewAngles", [](uint64_t v) { off::OffsetCalamariViewAngles = static_cast<decltype(off::OffsetCalamariViewAngles)>(v); } },
            { "OffsetWeaponOffsetCorrection", [](uint64_t v) { off::OffsetWeaponOffsetCorrection = static_cast<decltype(off::OffsetWeaponOffsetCorrection)>(v); } },
            { "OffsetCurrentHealth", [](uint64_t v) { off::OffsetCurrentHealth = static_cast<decltype(off::OffsetCurrentHealth)>(v); } },
            { "OffsetMaxHealth", [](uint64_t v) { off::OffsetMaxHealth = static_cast<decltype(off::OffsetMaxHealth)>(v); } },
            { "OffsetCurrentShield", [](uint64_t v) { off::OffsetCurrentShield = static_cast<decltype(off::OffsetCurrentShield)>(v); } },
            { "OffsetMaxShield", [](uint64_t v) { off::OffsetMaxShield = static_cast<decltype(off::OffsetMaxShield)>(v); } },
            { "OffsetCurrentOvershield", [](uint64_t v) { off::OffsetCurrentOvershield = static_cast<decltype(off::OffsetCurrentOvershield)>(v); } },
            { "OffsetMaxOvershield", [](uint64_t v) { off::OffsetMaxOvershield = static_cast<decltype(off::OffsetMaxOvershield)>(v); } },
            { "CachedComponentSpaceTransforms", [](uint64_t v) { off::CachedComponentSpaceTransforms = static_cast<decltype(off::CachedComponentSpaceTransforms)>(v); } },
            { "CachedBoneSpaceTransforms", [](uint64_t v) { off::CachedBoneSpaceTransforms = static_cast<decltype(off::CachedBoneSpaceTransforms)>(v); } },
            { "Mesh_bRecentlyRendered", [](uint64_t v) { off::Mesh_bRecentlyRendered = static_cast<decltype(off::Mesh_bRecentlyRendered)>(v); } },
            { "Mesh_bRecentlyRenderedBit", [](uint64_t v) { off::Mesh_bRecentlyRenderedBit = static_cast<decltype(off::Mesh_bRecentlyRenderedBit)>(v); } },
            { "PlayerState_bIsABotBit", [](uint64_t v) { off::PlayerState_bIsABotBit = static_cast<decltype(off::PlayerState_bIsABotBit)>(v); } },
            { "FortPawn_bIsDBNOBit", [](uint64_t v) { off::FortPawn_bIsDBNOBit = static_cast<decltype(off::FortPawn_bIsDBNOBit)>(v); } },
            { "FortPawn_bIsDyingBit", [](uint64_t v) { off::FortPawn_bIsDyingBit = static_cast<decltype(off::FortPawn_bIsDyingBit)>(v); } },
            { "RotationInput", [](uint64_t v) { off::RotationInput = static_cast<decltype(off::RotationInput)>(v); } },
            { "GWORLD_RVA", [](uint64_t v) { off::GWORLD_RVA = static_cast<decltype(off::GWORLD_RVA)>(v); } },
            { "UWorld_PersistentLevel", [](uint64_t v) { off::UWorld_PersistentLevel = static_cast<decltype(off::UWorld_PersistentLevel)>(v); } },
            { "UWorld_GameState", [](uint64_t v) { off::UWorld_GameState = static_cast<decltype(off::UWorld_GameState)>(v); } },
            { "UWorld_OwningGameInstance", [](uint64_t v) { off::UWorld_OwningGameInstance = static_cast<decltype(off::UWorld_OwningGameInstance)>(v); } },
            { "UGameInstance_LocalPlayers", [](uint64_t v) { off::UGameInstance_LocalPlayers = static_cast<decltype(off::UGameInstance_LocalPlayers)>(v); } },
            { "UPlayer_PlayerController", [](uint64_t v) { off::UPlayer_PlayerController = static_cast<decltype(off::UPlayer_PlayerController)>(v); } },
            { "APlayerController_AcknowledgedPawn", [](uint64_t v) { off::APlayerController_AcknowledgedPawn = static_cast<decltype(off::APlayerController_AcknowledgedPawn)>(v); } },
            { "APlayerController_PlayerCameraManager", [](uint64_t v) { off::APlayerController_PlayerCameraManager = static_cast<decltype(off::APlayerController_PlayerCameraManager)>(v); } },
            { "APlayerController_ControlRotation", [](uint64_t v) { off::APlayerController_ControlRotation = static_cast<decltype(off::APlayerController_ControlRotation)>(v); } },
            { "APlayerController_FOV", [](uint64_t v) { off::APlayerController_FOV = static_cast<decltype(off::APlayerController_FOV)>(v); } },
            { "APawn_PlayerState", [](uint64_t v) { off::APawn_PlayerState = static_cast<decltype(off::APawn_PlayerState)>(v); } },
            { "AActor_RootComponent", [](uint64_t v) { off::AActor_RootComponent = static_cast<decltype(off::AActor_RootComponent)>(v); } },
            { "ACharacter_Mesh", [](uint64_t v) { off::ACharacter_Mesh = static_cast<decltype(off::ACharacter_Mesh)>(v); } },
            { "USceneComponent_RelativeLocation", [](uint64_t v) { off::USceneComponent_RelativeLocation = static_cast<decltype(off::USceneComponent_RelativeLocation)>(v); } },
            { "USceneComponent_ComponentVelocity", [](uint64_t v) { off::USceneComponent_ComponentVelocity = static_cast<decltype(off::USceneComponent_ComponentVelocity)>(v); } },
            { "APlayerState_PawnPrivate", [](uint64_t v) { off::APlayerState_PawnPrivate = static_cast<decltype(off::APlayerState_PawnPrivate)>(v); } },
            { "APlayerState_PlayerNamePrivate", [](uint64_t v) { off::APlayerState_PlayerNamePrivate = static_cast<decltype(off::APlayerState_PlayerNamePrivate)>(v); } },
            { "APlayerState_bIsABot", [](uint64_t v) { off::APlayerState_bIsABot = static_cast<decltype(off::APlayerState_bIsABot)>(v); } },
            { "AGameStateBase_PlayerArray", [](uint64_t v) { off::AGameStateBase_PlayerArray = static_cast<decltype(off::AGameStateBase_PlayerArray)>(v); } },
            { "TeamIndex", [](uint64_t v) { off::TeamIndex = static_cast<decltype(off::TeamIndex)>(v); } },
            { "CurrentWeapon", [](uint64_t v) { off::CurrentWeapon = static_cast<decltype(off::CurrentWeapon)>(v); } },
            { "bIsDBNO", [](uint64_t v) { off::bIsDBNO = static_cast<decltype(off::bIsDBNO)>(v); } },
            { "bIsDying", [](uint64_t v) { off::bIsDying = static_cast<decltype(off::bIsDying)>(v); } },
            { "WeaponData", [](uint64_t v) { off::WeaponData = static_cast<decltype(off::WeaponData)>(v); } },
            { "AmmoCount", [](uint64_t v) { off::AmmoCount = static_cast<decltype(off::AmmoCount)>(v); } },
            { "ProjectileSpeed", [](uint64_t v) { off::ProjectileSpeed = static_cast<decltype(off::ProjectileSpeed)>(v); } },
            { "ProjectileGravity", [](uint64_t v) { off::ProjectileGravity = static_cast<decltype(off::ProjectileGravity)>(v); } },
            { "ItemName", [](uint64_t v) { off::ItemName = static_cast<decltype(off::ItemName)>(v); } },
            { "Platform", [](uint64_t v) { off::Platform = static_cast<decltype(off::Platform)>(v); } },
            { "HabaneroComponent", [](uint64_t v) { off::HabaneroComponent = static_cast<decltype(off::HabaneroComponent)>(v); } },
            { "RankedProgress", [](uint64_t v) { off::RankedProgress = static_cast<decltype(off::RankedProgress)>(v); } },
            { "ComponentToWorld", [](uint64_t v) { off::ComponentToWorld = static_cast<decltype(off::ComponentToWorld)>(v); } },
            { "BoneArray", [](uint64_t v) { off::BoneArray = static_cast<decltype(off::BoneArray)>(v); } },
            { "CameraLocation", [](uint64_t v) { off::CameraLocation = static_cast<decltype(off::CameraLocation)>(v); } },
            { "CameraRotation", [](uint64_t v) { off::CameraRotation = static_cast<decltype(off::CameraRotation)>(v); } },
            { "CameraFOV", [](uint64_t v) { off::CameraFOV = static_cast<decltype(off::CameraFOV)>(v); } },    };

    int count = 0;
    for (const Entry& e : table) {
        const auto it = parsed.find(e.Key);
        if (it == parsed.end()) continue;
        e.Set(it->second);
        ++count;
    }
    sync_aliases();
    return count;
}

} // namespace Offsets