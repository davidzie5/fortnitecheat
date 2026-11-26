#pragma once
#include <cstdint>

// warpfn SDK dump — FortniteClient-Win64-Shipping.exe
// All engine globals are module-base + RVA. GWorld / GNames / GObjects are encoded.
// Offsets below are transcribed from the supplied dump; names under "legacy aliases"
// are the ones the existing engine code consumes.

namespace off {

// ---------------------------------------------------------------------------
// Engine globals + function RVAs
// ---------------------------------------------------------------------------
inline uintptr_t OffsetWorld            = 0x1C14D610;
inline uintptr_t OffsetNames            = 0x1BFFC240;
inline uintptr_t OffsetGEngine          = 0x1C14F058;
inline uintptr_t OffsetObject           = 0x1C966F20;
inline uintptr_t OffsetObjectSize       = 0x1C966F28;
inline uintptr_t OffsetRarityStruct     = 0x19C10580;
inline uintptr_t OffsetGetWorldCtxObj   = 0xABE47BC;
inline uintptr_t OffsetAccumRotation    = 0xF69E384;
inline uintptr_t OffsetStaticFindObject = 0x23AE17;
inline uintptr_t OffsetStaticLoadObject = 0x462B4;
inline uintptr_t OffsetProcessEvent     = 0xAB778;
inline uintptr_t OffsetFNameToString    = 0x415C4;
inline uintptr_t OffsetGetBoneMatrix    = 0x959484;

// UWorldDecrypt: world = 0x4F207DBE8FB1498D * (ROL64(encoded ^ 0xC2A8FF, 16) ^ 0xF5136F13)
inline uint64_t GWORLD_MUL        = 0x4F207DBE8FB1498Dull;
inline uint64_t GWORLD_XOR        = 0xC2A8FFull;
inline int      GWORLD_ROL        = 16;
inline uint64_t GWORLD_ROT_XOR    = 0xF5136F13ull;

// GEngineFallback: read(read(GEngine + 0xB70) + 0x78)
inline uintptr_t GENGINE_FALLBACK_OUTER = 0xB70;
inline uintptr_t GENGINE_FALLBACK_INNER = 0x78;

// FNameDecrypt
inline uint32_t FNAME_XOR             = 0x00B9C081u;
inline uint32_t FNAME_MUL             = 0x8EC51E6Du;
inline uint32_t FNAME_INDEX_XOR       = 0x9575403Au;
inline uint32_t FNAME_SUFFIX_XOR      = 0xA0BA6821u;
inline uint32_t FNAME_NULL_INDEX      = 0x667B692Eu;
inline uint32_t FNAME_NULL_SUFFIX     = 0x288B59D2u;
inline uintptr_t FNAMES_CHUNK_TABLE   = 0x10;
inline uint32_t FNAME_LEN_XOR         = 0x246u;
inline uint32_t FNAME_REDIRECT_MASK   = 0xFFC0u;
inline uint32_t FNAME_REDIRECT_VALUE  = 0x9180u;
inline uint8_t  NAME_CHAR_XOR         = 0xBBu;
inline int      NAME_CHAR_ROL         = 6;
inline uint32_t NAME_KEY_MUL          = 8584u;
inline uint32_t NAME_KEY_ADD          = 4756904u;
inline int      NAME_KEY_SHIFT        = 18;
inline uint32_t NAME_KEY_SUB          = 4756912u;
inline uint32_t NAME_STATE_ADD        = 4756911u;
inline uint8_t  NAME_BYTE_MUL         = 53u;

// FField / UObject
inline uintptr_t UClass_ChildProperties   = 0x88;
inline uintptr_t UClass_SuperStruct       = 0x50;
inline uintptr_t FField_Name              = 0x10;
inline uintptr_t FField_Next              = 0x20;
inline uintptr_t FField_OffsetInternal    = 0x3C;
inline uintptr_t UObject_NamePrivate      = 0x8;
inline uintptr_t UObject_InternalIndex    = 0x10;
inline uintptr_t UObject_OuterPrivate     = 0x18;
inline uintptr_t UObject_ClassPrivate     = 0x20;

// ---------------------------------------------------------------------------
// Object / actor offsets (verbatim from the dump)
// ---------------------------------------------------------------------------
inline uintptr_t OffsetPrivatName                = 0x8;
inline uintptr_t OffsetUObjectClass              = 0x20;
inline uintptr_t OffsetUObjectIndex              = 0x10;
inline uintptr_t OffsetUObjectOuter              = 0x18;
inline uintptr_t OffsetUObjectSuperStruct        = 0x50;
inline uintptr_t OffsetClassDefaultObject        = 0xB8;
inline uintptr_t OffsetPersistentLevel           = 0x38;
inline uintptr_t OffsetOwningGameInstance        = 0x248;
inline uintptr_t OffsetGameState                 = 0x1D0;
inline uintptr_t OffsetLevels                    = 0x1E8;
inline uintptr_t OffsetWorldTime                 = 0x190;
inline uintptr_t OffsetReplicatedWorldTime       = 0x2A8;
inline uintptr_t OffsetCamPosition               = 0x170;
inline uintptr_t OffsetCamRotation               = 0x180;
inline uintptr_t OffsetCamFov                    = 0x464;
inline uintptr_t OffsetPlayerArray               = 0x290;
inline uintptr_t OffsetTimeSecondsDelta          = 0x2B0;
inline uintptr_t OffsetActorCluster              = 0xF0;
inline uintptr_t OffsetActorContainerActors      = 0x28;
inline uintptr_t OffsetActorsArray               = 0x208;
inline uintptr_t OffsetWorldSettings             = 0x2C0;
inline uintptr_t OffsetGravityZ                  = 0x2F8;
inline uintptr_t OffsetLocalPlayers              = 0x38;
inline uintptr_t OffsetLocalPlayerControl        = 0x30;
inline uintptr_t OffsetAcknowledgedPawn          = 0x320;
inline uintptr_t OffsetCameraManager             = 0x330;
inline uintptr_t OffsetLocationUnderReticle      = 0x2218;
inline uintptr_t OffsetTargetedFortPawn          = 0x1750;
inline uintptr_t OffsetViewYawMin                = 0x28C4;
inline uintptr_t OffsetDefaultFOV                = 0x28C;
inline uintptr_t OffsetPlayerState               = 0x280;
inline uintptr_t OffsetPawnPrivate               = 0x2F0;
inline uintptr_t OffsetPlayerNamePrivate         = 0x310;
inline uintptr_t OffsetPlayerNamePrivate2        = 0x9E8;
inline uintptr_t OffsetPlatform                  = 0x408;
inline uintptr_t OffsetIsABot                    = 0x282;
inline uintptr_t OffsetMesh                      = 0x2F8;
inline uintptr_t OffsetComponentToWorld          = 0x1E0;
inline uintptr_t OffsetBoneArray                 = 0x660;
inline uintptr_t OffsetIsVisible                 = 0x290;
inline uintptr_t OffsetGlobalAnimRateScale       = 0xA18;
inline uintptr_t OffsetRootComponent             = 0x1B0;
inline uintptr_t OffsetRelativeLocation          = 0x140;
inline uintptr_t OffsetRelativeRotation          = 0x158;
inline uintptr_t OffsetComponentVelocity         = 0x188;
inline uintptr_t OffsetRelativeScale3D           = 0x170;
inline uintptr_t OffsetRelativeTransform         = 0x1E0;
inline uintptr_t OffsetTeamIndex                 = 0xF81;
inline uintptr_t OffsetReviveFromDBNOTime        = 0x4E60;
inline uintptr_t OffsetMovementStyle             = 0x8CC;
inline uintptr_t OffsetCurrentWeapon             = 0xA18;
inline uintptr_t OffsetbIsDBNO                   = 0x8CA;
inline uintptr_t OffsetWeaponData                = 0x658;
inline uintptr_t OffsetAmmoCount                 = 0x1188;
inline uintptr_t OffsetProjectileSpeed           = 0x2534;
inline uintptr_t OffsetProjectileGravity         = 0x2538;
inline uintptr_t OffsetIsReloadingWeapon         = 0x371;
inline uintptr_t OffsetWeaponCoreAnimation       = 0x1768;
inline uintptr_t OffsetInfiniteMagazine          = 0x2234;
inline uintptr_t OffsetAimPitchMin               = 0x1F6C;
inline uintptr_t OffsetWeaponRecoil              = 0x23B8;
inline uintptr_t OffsetNoRecoil                  = 0x68;
inline uintptr_t OffsetFOVMinimum                = 0x22D0;
inline uintptr_t OffsetFOVMaximum                = 0x22D4;
inline uintptr_t OffsetFortClientSettingsRecord  = 0x318;
inline uintptr_t OffsetSettingsFOVMinimum        = 0xB28;
inline uintptr_t OffsetSettingsFOVMaximum        = 0xB2C;
inline uintptr_t OffsetCameraCachePrivate        = 0x15A0;
inline uintptr_t OffsetLastFrameCameraCache      = 0x1EC0;
inline uintptr_t OffsetCameraPOVBase             = 0x10;
inline uintptr_t OffsetCameraPOVFOV              = 0x34;
inline uintptr_t OffsetInteractionComponent      = 0x2958;
inline uintptr_t OffsetStartInteractTime         = 0x290;
inline uintptr_t OffsetTargetSource              = 0x10C0;
inline uintptr_t OffsetWhileCrouched             = 0x10D8;
inline uintptr_t OffsetWhileTargeting            = 0x10F0;
inline uintptr_t OffsetUseOverrideSpread         = 0x1F65;
inline uintptr_t OffsetbUseOverrideBaseSpread    = 0x1F65;
inline uintptr_t OffsetFirstShotAccuracy         = 0x261C;
inline uintptr_t OffsetCustomTimeDilation        = 0x68;
inline uintptr_t OffsetCurrentVehicle            = 0x2D10;
inline uintptr_t OffsetMarkerComponent           = 0x3450;
inline uintptr_t OffsetMarkerStream              = 0x0288;
inline uintptr_t OffsetMarkersTArray             = 0x0048;
inline uintptr_t OffsetMarkerBasePosition        = 0x0020;
inline uintptr_t OffsetVehicleUseGravity         = 0x86F;
inline uintptr_t OffsetVehicleGravityBit         = 7;
inline uintptr_t OffsetCustomDepthComponent      = 0x4EE8;
inline uintptr_t OffsetChamsEnable               = 0xD0;
inline uintptr_t OffsetChamsStencil1             = 0xF1;
inline uintptr_t OffsetChamsStencil2             = 0xF2;
inline uintptr_t OffsetChamsStencil3             = 0xF3;
inline uintptr_t OffsetPrimaryPickupItemEntry    = 0x370;
inline uintptr_t OffsetItemDefinition            = 0x10;
inline uintptr_t OffsetItemName                  = 0x38;
inline uintptr_t OffsetItemType                  = 0x98;
inline uintptr_t OffsetControlRotation           = 0x2F0;
inline uintptr_t OffsetCharacterMovement         = 0x300;
inline uintptr_t OffsetLastUpdateVelocity        = 0x378;
inline uintptr_t OffsetOnSetFirstPersonCamera    = 0x1010;
inline uintptr_t OffsetAutoRunOn                 = 0xFB9;
inline uintptr_t OffsetForceBinaryForward        = 0xFB8;
inline uintptr_t OffsetAutoRunWasHoldingForward  = 0xFE8;
inline uintptr_t OffsetAutoRunOnBit              = 0x08;
inline uintptr_t OffsetForceBinaryForwardBit     = 0x80;
inline uintptr_t OffsetAutoRunWasHoldingForwardBit = 0x01;
inline uintptr_t OffsetChargeTime                = 0x11A4;
inline uintptr_t OffsetMinChargeTime             = 0x11A8;
inline uintptr_t OffsetMaxChargeTime             = 0x11AC;
inline uintptr_t OffsetLastFireTime              = 0x1084;
inline uintptr_t OffsetLastFireTimeVerified      = 0x108C;
inline uintptr_t OffsetCachedFuelComponent       = 0x1348;
inline uintptr_t OffsetFuelServerFuel            = 0x130;
inline uintptr_t OffsetFuelInfiniteFuel           = 0x2A0;
inline uintptr_t OffsetVehicleAttributes         = 0x1320;
// The five vehicle-attribute sub-offsets arrived truncated in the dump
// ("OffsetVeh* (OffsetVehicleAttributes") — no value to transcribe.
inline uintptr_t OffsetSeatSwitchCooldown        = 0xD74;
inline uintptr_t OffsetPhysicsVehicleConfigs     = 0x1B38;
inline uintptr_t OffsetPhysVehKinematic          = 0x0601;
inline uintptr_t OffsetPhysVehFlipCooldown        = 0x03B8;
inline uintptr_t OffsetPhysVehHoldToExitTime      = 0x0110;
inline uintptr_t OffsetPhysVehShallowWaterUpdate  = 0x02BC;
inline uintptr_t OffsetMotorcycleVehicleConfigs  = 0x21B0;
inline uintptr_t OffsetMotoMaxJumpChargeTime      = 0x0A10;
inline uintptr_t OffsetMotoMaxChargeJumpForce     = 0x0A18;
inline uintptr_t OffsetMotoMaxJumpForwardAngle    = 0x0A20;
inline uintptr_t OffsetMotoJumpChargeGrace        = 0x0A58;
inline uintptr_t OffsetMotoJumpGrace              = 0x0A5C;
inline uintptr_t OffsetbADSWhileNotOnGround       = 0x5881;
inline uintptr_t OffsetbDoNotAllowDoublePump      = 0x4D8;
inline uintptr_t OffsetbDoNotAllowDoublePumpBit   = 0x80;
inline uintptr_t OffsetViewportClient             = 0x78;
inline uintptr_t OffsetDisableWorldRendering     = 0xB0;
inline uintptr_t OffsetNoSpreadVenca              = 0x68;
inline uintptr_t OffsetOwner                      = 0x158;
inline uintptr_t OffsetActorOwner                 = 0x158;
inline uintptr_t OffsetCameraRotation             = 0x2F0;
inline uintptr_t OffsetKillScore                  = 0xF98;
inline uintptr_t OffsetHabaneroComponent          = 0x920;
inline uintptr_t OffsetRankedProgress             = 0xD8;
inline uintptr_t OffsetbIsTargeting               = 0x215C;
inline uintptr_t OffsetbIsCrouched                = 0x0440;
inline uintptr_t OffsetMovementMode               = 0x0231;
inline uintptr_t OffsetbIsDying                   = 0x770;
inline uintptr_t OffsetSpectatorPawn              = 0x660;
inline uintptr_t OffsetCamMgrViewTarget           = 0x310;
inline uintptr_t OffsetSpectatingTarget           = 0xAC0;
inline uintptr_t OffsetSpectators                 = 0xAC8;
inline uintptr_t OffsetPlayerToSpectateOnDeath    = 0x33A8;
inline uintptr_t OffsetCalamariViewAngles         = 0x2F0;
inline uintptr_t OffsetWeaponOffsetCorrection     = 0x23D0;

// ---------------------------------------------------------------------------
// Class-dump extras used by the engine code (not in the flat OFFSET list)
// ---------------------------------------------------------------------------
// AFortPlayerStateZone health block (class section of the dump)
inline uintptr_t OffsetCurrentHealth      = 0xD1C;
inline uintptr_t OffsetMaxHealth          = 0xD20;
inline uintptr_t OffsetCurrentShield      = 0xD24;
inline uintptr_t OffsetMaxShield          = 0xD28;
inline uintptr_t OffsetCurrentOvershield  = 0xD2C;
inline uintptr_t OffsetMaxOvershield      = 0xD30;

inline uintptr_t CachedComponentSpaceTransforms = 0x9C8; // USkeletalMeshComponent
inline uintptr_t CachedBoneSpaceTransforms      = 0x9B8;
inline uintptr_t Mesh_bRecentlyRendered         = 0x7E1; // SkinnedMeshComponent bitfield byte
inline int       Mesh_bRecentlyRenderedBit      = 6;
inline int       PlayerState_bIsABotBit         = 3;
inline int       FortPawn_bIsDBNOBit            = 3;
inline int       FortPawn_bIsDyingBit           = 4;
inline uintptr_t RotationInput                  = 0x4B0; // retained from prior SDK — absent in this dump

// ---------------------------------------------------------------------------
// Legacy aliases consumed by src/cheat.cpp
//
// Offset provenance / live verification (FortniteClient-Win64-Shipping.exe,
// SDK dump version 43.10-live-sdk, verified in-session 2026-11-26):
//   UWorld_GameState          = OffsetGameState      = 0x1D0
//   UWorld_OwningGameInstance = OffsetOwningGameInstance = 0x248
//   AGameStateBase_PlayerArray = OffsetPlayerArray   = 0x290
//     TArray layout: data ptr +0x0, count (int32) +0x8, capacity +0xC
//   camera POV: pc + 0x330 -> mgr + 0x15A0 -> POV + 0x10  (CONFIRMED live:
//   [camera] source=pov, sane pos/rot/fov). The GameState/PlayerArray pair is
//   dump-derived and still pending the in-match [cache] log; cache_loop() now
//   prints that chain once a second and falls back to decoded PlayerState
//   actors from the level walk if this pair is stale.
// ---------------------------------------------------------------------------
inline uintptr_t GWORLD_RVA                       = OffsetWorld;
inline uintptr_t UWorld_PersistentLevel           = OffsetPersistentLevel;
inline uintptr_t UWorld_GameState                 = OffsetGameState;
inline uintptr_t UWorld_OwningGameInstance        = OffsetOwningGameInstance;
inline uintptr_t UGameInstance_LocalPlayers       = OffsetLocalPlayers;
inline uintptr_t UPlayer_PlayerController         = OffsetLocalPlayerControl;
inline uintptr_t APlayerController_AcknowledgedPawn    = OffsetAcknowledgedPawn;
inline uintptr_t APlayerController_PlayerCameraManager = OffsetCameraManager;
inline uintptr_t APlayerController_ControlRotation     = OffsetControlRotation;
inline uintptr_t APlayerController_FOV                 = OffsetCamFov;
inline uintptr_t APawn_PlayerState                 = OffsetPlayerState;
inline uintptr_t AActor_RootComponent              = OffsetRootComponent;
inline uintptr_t ACharacter_Mesh                   = OffsetMesh;
inline uintptr_t USceneComponent_RelativeLocation  = OffsetRelativeLocation;
inline uintptr_t USceneComponent_ComponentVelocity = OffsetComponentVelocity;
inline uintptr_t APlayerState_PawnPrivate          = OffsetPawnPrivate;
inline uintptr_t APlayerState_PlayerNamePrivate    = OffsetPlayerNamePrivate;
inline uintptr_t APlayerState_bIsABot              = OffsetIsABot;
inline uintptr_t AGameStateBase_PlayerArray        = OffsetPlayerArray;
inline uintptr_t TeamIndex                         = OffsetTeamIndex;
inline uintptr_t CurrentWeapon                     = OffsetCurrentWeapon;
inline uintptr_t bIsDBNO                           = OffsetbIsDBNO;
inline uintptr_t bIsDying                          = OffsetbIsDying;
inline uintptr_t WeaponData                        = OffsetWeaponData;
inline uintptr_t AmmoCount                         = OffsetAmmoCount;
inline uintptr_t ProjectileSpeed                   = OffsetProjectileSpeed;
inline uintptr_t ProjectileGravity                 = OffsetProjectileGravity;
inline uintptr_t ItemName                          = OffsetItemName;
inline uintptr_t Platform                          = OffsetPlatform;
inline uintptr_t HabaneroComponent                 = OffsetHabaneroComponent;
inline uintptr_t RankedProgress                    = OffsetRankedProgress;
inline uintptr_t ComponentToWorld                  = OffsetComponentToWorld;
inline uintptr_t BoneArray                         = OffsetBoneArray;
inline uintptr_t CameraLocation                    = OffsetCamPosition;
inline uintptr_t CameraRotation                    = OffsetCamRotation;
inline uintptr_t CameraFOV                         = OffsetCamFov;

// ---------------------------------------------------------------------------
// ADDITIONAL OFFSETS — verified against the 11/24/2026 SDK dump supplied by the
// operator. These extend (do not replace) the dump-derived table above.
// ---------------------------------------------------------------------------
inline uintptr_t CurrentDamageStart            = 0x1F20;  // FortWeaponRanged
inline uintptr_t CurrentAdjustedAimDirection   = 0x1050;  // FortWeaponRanged (operator spec)
inline uintptr_t OnProjectileSpawned           = 0x1A50;  // FortWeaponRanged delegate
inline uintptr_t OnRecoilAdded                 = 0x1A60;
inline uintptr_t CurrentNumBullets             = 0x1EEC;
inline uintptr_t FortWeapon_bIsChargingWeapon  = 0x370;
inline uintptr_t FortWeapon_bIsReloadingWeapon = 0x371;
inline uintptr_t bCheckCollisionsWithoutAbility = 0x371;  // shares the byte with bIsReloadingWeapon
inline uintptr_t WeaponDataTraceBits           = 0x4D8;   // FortWeaponRangedItemDefinition bitfield
// Bit ORDER inside 0x4D8 is NOT stated by the dump. Bits 0/1/2 below are a
// starting hypothesis for bTraceThroughPawns / bTraceThroughWorld /
// bUseNativeWeaponTrace. `bullet_clip` dumps the byte to the console once per
// second so the real positions can be confirmed in-game; see CHANGES.md.
inline uint8_t   BIT_bTraceThroughPawns        = 0;       // UNVERIFIED — dump byte first
inline uint8_t   BIT_bTraceThroughWorld        = 1;       // UNVERIFIED — dump byte first
inline uint8_t   BIT_bUseNativeWeaponTrace     = 2;       // UNVERIFIED — dump byte first

inline uintptr_t MovementComponent_Velocity    = 0xD8;    // pawn + CharacterMovement(0x300)
inline uintptr_t CharacterMovement_bIsCrouched = 0x440;   // bit 1
inline uint8_t   BIT_bIsCrouched               = 1;
inline uintptr_t CapsuleHalfHeight             = 0x590;
inline uintptr_t CapsuleRadius                 = 0x594;

// RotationInput: the 11/24/2026 dump says 0x4B0 (older code used 0x4B8).
// 0x4B0 is kept; update_camera()/HUD logs the active pair every second.
inline constexpr uintptr_t RotationInputDump   = 0x4B0;
inline constexpr uintptr_t RotationInputLegacy = 0x4B8;

// Target process
inline constexpr const wchar_t* TARGET_PROCESS = L"FortniteClient-Win64-Shipping.exe";

// Player height for 2D box
inline constexpr float PLAYER_HEIGHT = 1.80f;
inline constexpr float EYE_HEIGHT    = 1.60f;
}
