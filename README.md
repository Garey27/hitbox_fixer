# Hitbox Fixer

Metamod module for GoldSrc dedicated servers that synchronizes server-side player hitboxes and animation state with what clients render on screen.

## What it fixes

- **Gait & blending desync**: Client-matched `StudioProcessGait`, yaw/pitch blending, 9-way aim blending (CS/CZ), 2-way pitch blending (HL1/AG), 0.2s sequence transition blending.
- **Full-state lag compensation**: Rewinds origin, angles, duck/crouch hull (`mins`/`maxs`/`FL_DUCKING`), sequence, frame, `animtime` (`DT_TIMEWINDOW_8`), and animation state using per-host snapshot history, `sv.time`, and client `ex_interp`.
- **Broadphase culling**: Expands target `absmin`/`absmax` during trace evaluation so head and limb hitboxes protruding outside the physical hull during crouch, plant, or reload are not skipped.
- **Viewangle exploits**: Clamps pitch to `[-89, 89]`, zeroes roll, and strips `NaN`/`Inf` viewangles.
- **Studio cache & non-player entities**: Disables broken `r_cachestudio` and fixes bone evaluation for non-player studio entities (hostages, NPCs, props).

## Installation

1. Download the latest archive from [Releases](../../releases).
2. Extract `addons/hitbox_fixer/` into your game directory (`cstrike/`, `valve/`, `ag/`, etc.).
3. Add the module to `addons/metamod/plugins.ini`:

```ini
; Windows
win32 addons/hitbox_fixer/hitbox_fixer_mm.dll

; Linux
linux addons/hitbox_fixer/hitbox_fixer_mm_i386.so
```

4. Restart the server and verify with `meta list`.

## Configuration (`addons/hitbox_fixer/hbf.cfg`)

| Cvar | Default | Description |
| :--- | :---: | :--- |
| `hbf_enabled` | `1` | Master switch (`0` = off, `1` = on) |
| `hbf_fix_gait` | `1` | Client-matched gait, blending, and 0.2s sequence transitions |
| `hbf_fix_lagcomp` | `1` | Full-state lag compensation rewind |
| `hbf_fix_duck` | `1` | Rewind crouch hull (`mins`/`maxs`/`FL_DUCKING`) and relink edict |
| `hbf_fix_broadphase` | `1` | Expand `absmin`/`absmax` during trace evaluation |
| `hbf_fix_angles` | `1` | Sanitize player viewangles (pitch clamp, zero roll, NaN guard) |
| `hbf_fix_studio_cache` | `1` | Disable engine `r_cachestudio` |
| `hbf_debug` | `0` | Debug hitbox streaming for `hitbox_vis.asi` (`0` = off, `1` = on) |
| `hbf_log_level` | `2` | Log level (`0` = off, `1` = debug, `2` = info, `3` = warn, `4` = error) |

## Client visualizer (`hitbox_vis.asi`)

Optional Windows x86 debug plugin (drop `hitbox_vis.asi` next to `hl.exe`, start the game with `-insecure`, and set `hbf_debug 1` on the server).

- **Green**: Fixed server hitboxes
- **Red**: Vanilla server hitboxes
- **Cyan**: Local client hitboxes

| Client Cvar | Default | Description |
| :--- | :---: | :--- |
| `hbf_debug_vis` | `1` | Subscribe to server hitbox debug stream |
| `hbf_vis_fixed` | `1` | Draw fixed server hitboxes |
| `hbf_vis_vanilla` | `1` | Draw vanilla server hitboxes |
| `hbf_vis_client` | `0` | Draw local client hitboxes |
| `hbf_vis_wireframe` | `1` | Wireframe overlay |
| `hbf_vis_xray` | `1` | Render through walls |
| `hbf_vis_hud` | `1` | Show head-delta HUD |
| `hbf_vis_alpha` | `0.28` | Box fill opacity |

## Building from source

### Windows

```powershell
cmake -S . -B build/windows -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/windows --parallel
ctest --test-dir build/windows --output-on-failure
```

### Linux

```bash
docker run --rm -v "$PWD:/work" -w /work hun1er/oracle-7-cxx-build-env-gnu:latest bash -lc '
  cmake -S . -B build/linux -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ \
    -DCMAKE_C_FLAGS="-m32" -DCMAKE_CXX_FLAGS="-m32" \
    -DCMAKE_EXE_LINKER_FLAGS="-m32" -DCMAKE_SHARED_LINKER_FLAGS="-m32"
  cmake --build build/linux --parallel
  ctest --test-dir build/linux --output-on-failure
'
```
