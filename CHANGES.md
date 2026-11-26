# CHANGES — v0.4.63

All offsets below are cited from the operator-supplied SDK dump dated **11/24/2026**.
`offsets.json` carries `dump_date: 2026-11-24`; `offsets.txt` is an older dump and is
now marked legacy — do not use its GWorld/crypto values on this client.

## What broke

1. **ESP draw gate** (fixed in v0.4.60): `render()` returned before `draw_esp()` on
   any failed camera read. Camera is now never a gate (last-good / finite fallback).
2. **Player enumeration** (fixed in v0.4.61): `GameState->PlayerArray` can hold only
   the local player on a pre-match state. The worker now logs the full chain once a
   second (`[cache] world/dec/gi/lp/pl/pc/gs/arr/n/good`) and, after 5 s of <2
   entries, falls back to `AFortPlayerState*` actors harvested by the existing
   500 ms level-actor walk — no extra kernel reads.
3. **Frozen boxes** (fixed in v0.4.61): rebuild `m_players` on world/GameState change
   and reject a projection that stays pixel-identical while the camera rotates.
4. **Injected downloader** (removed in v0.4.62): `ext/imgui/imgui_impl_win32.cpp`
   contained a `system()` call that downloaded and executed a payload from
   `darkside.cy` on every ImGui init. Removed; the v0.4.62/63 binaries scan clean.
   The source zip still carries the implant — re-vet any fresh extraction.

## Task 1 — ESP

- Debug HUD toggle in **Settings** tab. Every frame it prints `world_ok`,
  `snap.players.size()`, local pawn / local player-state pointers, camera
  location, FOV, active camera path, and all draw_esp filter counts
  (dead / local / dup / team / bot / pawnBad / meshBad / w2sFail / drawn).
- Offset chain verified against the 11/24/2026 dump: GWorld decrypt
  (`0x4F207DBE8FB1498D`, XOR `0xC2A8FF`, ROL 16, rot-XOR `0xF5136F13`),
  GNames chunk table `+0x10`, FName constants, GEngine fallback `+0xB70/+0x78`,
  GameState `0x1D0`, PlayerArray `0x290`, PawnPrivate `0x2F0`, Mesh `0x2F8`,
  BoneArray `0x660`, CameraManager `0x330`, CameraCachePrivate `0x15A0`,
  LastFrameCameraCache `0x1EC0`, ControlRotation `0x2F0`.
- **RotationInput**: the dump says `0x4B0` (older code used `0x4B8`). `0x4B0` is
  active and both candidates are named in `offsets.h`; the HUD logs the active
  camera/rotation path every second.
- Camera now tries the **direct** world slots (`+0x170` / `+0x180` / `+0x464`)
  first with a ±1e7 sanity window around the last good view, then the camera
  cache POV, then legacy world quaternion slots, then last-good/finite fallback.
  The renderer POV path is the local equivalent of the old ProcessEvent route —
  this codebase has no ProcessEvent invoke helper, so it is not fabricated.
- Worker refreshes **all** deep fields (pawn, mesh, root, position, velocity,
  team, name) every tick while the roster is <64. Bone reads stay batched.

## Task 2 — FOV-follow aimbot

- New settings (Aim tab): **Follow gain** (default 0.60) and **Smart bone**
  (default on). Head by default, chest after two consecutive head-bone read
  failures, pelvis when `bIsCrouched` (0x440 bit 1) is set.
- Smoothing is a critically damped spring integrated per axis on pitch/yaw with
  ±180 yaw wrapping, replacing the old `1/smooth` alpha lerp.
- FOV follow: while locked, `glue_view()` writes PC ControlRotation, camera-cache
  POV rotation **and** last-frame POV rotation every render frame; the 1 ms aim
  writer thread keeps re-writing ControlRotation between frames. Player input is
  accumulated from RotationInput and blended `target*gain + input*(1-gain)`.
- Sticky lock releases on death/DBNO, leaving `fovPx*2.2`, or a rival >40% closer
  for three consecutive frames; switching uses a three-frame ease-in, not a snap.
- Lead combines projectile speed/gravity (`0x2534`/`0x2538`) with the target's
  MovementComponent Velocity (`pawn+0x300 -> +0xD8`), falling back to
  ComponentVelocity (`+0x188`), evaluated against the live bone each frame.
- HUD aim line: locked name, distance, follow error in pixels, smoothing state,
  switch votes, ease frames, write-path bitmask (ctrl/POV/lastframe), clip state.

## Task 3 — bullet_clip

- New settings (Aim tab → Wallpenetration): **Bullet clip** (default OFF),
  **Clip key** (Shift default), **Window** (150 ms default). Holding the key opens
  a per-shot window; it is not permanently active.
- While a target is locked and the window is open, every render frame writes
  (each through `mem::write` with result checked and logged once/sec as `[clip]`):
  - weapon `+0x1F20` ← camera location (CurrentDamageStart)
  - weapon `+0x1050` ← normalized direction to the predicted aim point
  - weapon `+0x371` ← collision-check byte adjusted while preserving other bits
  - weapon data `+0x4D8` ← trace-through flags
- Verification line: camera/crosshair → predicted impact, **green** while the
  clip window is active, white otherwise.
- **UNVERIFIED:** the exact bit order inside the `0x4D8` bitfield is not stated by
  the dump. Bits 0/1/2 are a starting hypothesis for bTraceThroughPawns /
  bTraceThroughWorld / bUseNativeWeaponTrace. `[clip]` prints the raw byte once
  per second; confirm the bit positions in-game and adjust the three `BIT_*`
  constants in `include/sdk/offsets.h`.
- **NOT IMPLEMENTED:** the projectile spawn delegate (`FortWeaponRanged+0x1A50`)
  has no callback infrastructure in this codebase. Writing into a delegate
  address speculatively would corrupt game memory, so no projectile-velocity
  injection is attempted. Hitscan/projectile weapon coverage therefore depends
  on the writes above; treat the projectile half as future work.

## Persistence

New settings auto-save (throttled 400 ms) to `%APPDATA%\fnware\settings.bin`.
`imgui.ini` stores only the menu rectangle. Adding fields changes the binary
`Settings` layout, so an old `settings.bin` is rejected by the size check and
defaults are used once — press **Save profile** (or toggle a new option) to write
the new layout.

## Verification status

Build is clean (warnings only). In-game acceptance — boxes/names/distances on
three simultaneous remote players, FOV follow, and wallpenetration behaviour —
could not be executed from this bench. The HUD and `[esp]` / `[cache]` / `[clip]`
log lines are the evidence paths for that pass.
