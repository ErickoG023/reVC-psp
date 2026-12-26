# reVC-psp (`opt-render` Build) — GTA: Vice City Native Port for PSP

> **Important Disclaimers**
> - **No Rockstar Games assets are included.** Neither the Windows installer (`.exe`) nor the `manual/` folder contains any *Grand Theft Auto: Vice City* game data (`.img`, `.txd`, `.dff`, `main.scm`, audio, `.gxt`, or maps). You must supply your own legitimate PC copy of *GTA: Vice City* (v1.0).
> - **PSP-1000 is NOT supported or tested.** This build targets **PSP-2000, PSP-3000, PSP Go, and PSP Street (E1000)** (64 MB RAM). It is **not** designed or tested for PSP-1000 — primarily because I do not own a PSP-1000 to test on, and its 32 MB RAM limit vs. 64 MB on later models means this build will very likely run out of memory or fail to boot on it.
> - **QoL Menu is BETA.** The Quality-of-Life settings menu (`MENUPAGE_QOL_SETTINGS`: auto-aim tweaks, aim sensitivity, third-person aim override, move-while-firing heavy weapons, camera tweaks, bike grip, auto-flip, auto-sprint, radar zoom, keep radio, keep weapons) is **BETA** and still needs broader real-hardware testing across missions and weapons.
> - **Latest additions pending longer hardware runs.** The Mission Selector, 2DFX LOD Lights, Night Lights block, QoL menu, and the water clipping fix compile cleanly and are included in this `EBOOT.PBP`, but have not yet been benchmarked in long PSP-2000 sessions with `psp_perf.log`.

---

## Installation

### Option 1: Quick Windows Installer (`reVC-PSP-OptRender-Installer.exe`)
1. Run `reVC-PSP-OptRender-Installer.exe` on Windows (single standalone static binary; embeds `EBOOT.PBP`, `README_en.md`, and `README_es.md`, and **zero** Rockstar files).
2. Choose your own PC *GTA: Vice City 1.0* folder (must contain `models\gta3.img`, `models\gta3.dir`, `AUDIO\`, `data\`, and `TEXT\`).
3. Choose an output folder (e.g., `E:\PSP\GAME` on your Memory Stick, or any local PC folder).
4. Click **Convert & Install to reVC\**. Wait 1–2 minutes while `pspconv` converts textures and `models\gta3.img` directly from your PC copy.
5. If you exported to a PC folder, copy the entire `reVC\` folder to `ms0:/PSP/GAME/reVC/` on your PSP.

### Option 2: Manual Installation (`manual/` folder)
1. Copy your own PC *GTA: Vice City 1.0* folders (`anim\`, `Audio\`, `data\`, `models\`, `TEXT\`) into a new folder `ms0:/PSP/GAME/reVC/`. (Audio is optional: copy only `SFX.RAW`/`SFX.SDT` for SFX only, or the whole `Audio\` folder for radio and speech.)
2. Run `manual\pspconv.exe` on Windows to convert textures and `gta3.img` from your PC folder:
   ```cmd
   pspconv.exe "C:\path\to\GTA Vice City" "C:\VC-PSP-out"
   ```
   Copy the generated `models\` and `txd\` folders from `C:\VC-PSP-out\` into `ms0:/PSP/GAME/reVC/`, overwriting the PC versions.
3. Copy `manual\EBOOT.PBP` into `ms0:/PSP/GAME/reVC/EBOOT.PBP`.
4. Optional: copy `manual\reVC.ini.example` to `reVC.ini` (the game generates `reVC.ini` and `psp_settings.txt` automatically on first launch anyway).
5. Note: if you need upstream `reVC-psp` UI button/font extras (`gamefiles/`), grab them directly from the upstream `PSPNATIVEPORTS/reVC-psp` repository. This release omits `gamefiles/` intentionally to stay strictly free of `.gxt`/`.txd`/`.scm` files.

### Controls & Shortcuts
- Standard VCS-style PSP layout (D-pad / analog nub, Cross accelerate/sprint, Square brake/jump, Circle fire, Triangle enter/exit, R target/handbrake, L recenter camera, Select camera mode, Start pause).
- **`L + R + SELECT`**: toggle the compact on-screen FPS counter (also toggleable in Graphics Settings).
- **`L + R + START`**: open/close the live in-game Dev/Cheat & Mission Selector overlay (`PLAYER`, `VEHICLE`, `WORLD`, `WARP`, `MISSIONS`).

---

## Troubleshooting

- **Missing assets / crash right at boot / unconverted textures error:** Make sure `models\gta3.img`, `models\gta3.dir`, `models\*.txd`, and `txd\*.txd` inside `ms0:/PSP/GAME/reVC/` are the *converted* PSP versions from `pspconv.exe`, not raw PC files. Also make sure `anim\`, `data\`, and `TEXT\` are present.
- **Black screen, freeze, or sudden XMB exit:** Check `ms0:/psp_crash.log` at the **root** of your Memory Stick (written by `revccrash.prx` and the 3-second watchdog). Turn off extra CFW plugins (cheat plugins, screenshotters, music overlays) if memory is tight.
- **Weird settings or menu glitch after updating:** Delete `reVC.ini` (and/or `psp_settings.txt`) inside `ms0:/PSP/GAME/reVC/` and relaunch so clean defaults are recreated.
- **Low FPS in heavy gunfights, rain, or dense traffic:** In **Options → Graphics**, switch `FOG PRESET` to `MEDIUM` or `LOW`, keep `CAR REFLECT` set to `OFF`, try toggling `ENHANCED LIGHTS` or `2DFX LIGHTS` to `OFF`, or switch `FPS LIMIT` to `20 FPS` for steadier pacing.
- **Saves & Mission Selector warning:** **Do not overwrite your main story save after using the Mission Selector.** The build locks saving for the current session once the selector is launched (to protect progression and bridge states), but you should still back up `PSP/SAVEDATA/REVC00001SLOT*` before experimenting.

---

Let's be upfront: this build is pure **vibecoding** fueled by an unhealthy obsession with seeing how much could be squeezed out of a PSP-2000. It is not a polished commercial remaster, and I am not promising a magic locked 30 FPS everywhere — just a tweaked, more playable, better-looking personal branch built on top of `PSPNATIVEPORTS`'s `reVC-psp` V5.5 port.

What's in here compared to base V5.5:
- **Draw-distance & fog presets (`LOW`, `MEDIUM`, `HIGH`, `DYNAMIC`, `PS2`, `PC`)** plus live toggles for **car reflections**, **PS2/VCS-style colour filter**, and **motion trails**.
- **Distant night lights (`2DFX LIGHTS`)**: Vice City's distant streetlamps, beacons, and traffic lights show up across the skyline at night instead of popping in right in front of you.
- **Night lighting, bloom & car shadows (`ENHANCED LIGHTS`)**: deeper night contrast (less washed-out grey), softer neon bloom, stronger headlights/taillights, and slightly longer ground shadows.
- **In-game overlay (`L + R + START`)**: a readable Cheat/Dev menu with a **Mission Selector** (35 curated missions, including heavy ones like *The Job*) for quick testing and messing around.
- **Water clipping fix**: attempts to fix the missing-water / sky-cutout rectangle bug on real PSP-2000 hardware when looking across large water quads at wide angles or from bridges.
- **QoL Menu (BETA)**: optional toggles under **Options → QoL** (all `OFF` by default), including improved lock-on, aim sensitivity, third-person aiming for rifles/heavy weapons (sniper stays first-person), walking while firing heavy weapons, higher car camera, no screen shake, bike grip, auto-flip, auto-sprint, wider radar, keep radio, and keep weapons when wasted/busted.

**Approximate real-world FPS ranges observed on a real PSP-2000 (333/166 MHz):**
These come from `psp_perf*.log` captures during testing (mainly `MEDIUM` preset, *not* locked 30 FPS guarantees, and before the latest 2DFX/Night Lights/QoL/water builds):
- **Idle / quiet roaming:** roughly **28–30 FPS**.
- **Normal driving / rain escape:** roughly **27–30 FPS** in lighter stretches (dips happen during streaming spikes or heavy rain + reflections).
- **Missions & 3-star chase (*Sir, Yes Sir!*):** roughly **27–29 FPS** averaged across the improved build (`psp_perf4.log`), though earlier builds hovered around **22–25 FPS**.
- **Heavy gunfights (many soldiers onscreen at once):** roughly **17–20 FPS** in the last on-disk `psp_perf4.log` capture (down from **12–15 FPS** in earlier captures).
- **Note:** Turning `CAR REFLECT` `ON` or using `PS2`/`PC` presets in dense rain/combat costs extra frame time.

---

## Section B — Technical Breakdown

*Warning: past this line lives the spaghetti factory of late-night C++, 16 KB L1 cache guesswork, and duct-taped MIPS profiling that somehow boots on real hardware.*

### 1. Target Hardware Constraints & Build Configuration
- **Hardware:** Sony PSP-2000/3000/Go/Street — 333 MHz MIPS Allegrex CPU (`clk:333/166`), single-precision hardware FPU only, 64 MB RAM (`~41,216 KB` `heapTotal` measured post-`LIST_SIZE` shrink), **2 MB eDRAM**, fixed-function GE (no programmable shaders), 16-bit Z-buffer, `480×272` RGB565 (`BUF_WIDTH = 512`).
- **Compiler / Linker (`src/CMakeLists.txt`, `vendor/librw/src/CMakeLists.txt`):** Release (`-O3 -DNDEBUG`), `-G0 -ffast-math -fsingle-precision-constant -fno-exceptions -fno-rtti -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-strict-aliasing`, plus linker `--wrap` hooks for `malloc`/`calloc`/`realloc`/`memalign`/`free`/`sinf`/`cosf`/`sceKernelCreateThread`/`sceGeListUpdateStallAddr`/`abort`/`exit`/`__cxa_throw`.
- **Binary size (`build-psp/src/reVC`):** `.text` `4,794,300 B`, `.rodata` `335,652 B`, `.data` `89,900 B`, `.bss` `3,834,680 B` (`EBOOT.PBP` `7,170,838 B`).
- **eDRAM allocation (~1,428 KB / 2,048 KB):** `3 × 272 KB` colour buffers (`fbRel[0..2]`), `1 × 272 KB` 16-bit depth buffer, `BLUR_REL` (`4 * FB_SIZE`, `272 KB`), `BLOOM_REL` (`5 * FB_SIZE`, `240×136` stride `256`, `~68 KB`).
- **Static GE & audio buffers:** `LIST_SIZE = 640 KB` (reduced from `1,536 KB`; peak observed `208 KB`), `BAKE_POOL_BYTES = 640 KB` (up from `448 KB`), `OVERLAY_MAX_WORDS = 16,384` (`64 KB`, `halfRateHud = 1`), `IM2D_BATCH_MAX = 512`, `sfxArena = 3,072 KB` contiguous `memalign(64, ...)`, `MIX_SAMPLES = 768` @ `16 kHz` (up from `384`).
- **Streaming budget:** `PSP_STREAMING_MEMORY = 24 MB` minus `(sfxCacheKB + 1536 KB)`, hard-capped at **`18 MB` (`18,432 KB`)** in `pspStreamingBudget()`. `CdStream_posix.cpp` keeps upstream I/O intact except adding `pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, NULL)` in `CdStreamThread` (and `__sync_synchronize()` in `CdStreamShutdown()`). `FileMgr.cpp`, `FileMgr.h`, and `vendor/librw/src/base.cpp` remain identical to upstream `0df9811`.

### 2. `opt-render` Pipeline, Lote 3A/3B & Stability Fixes
- **Real-hardware GE deadlock & eviction safety (`pspdevice.cpp`, `psp.cpp`):** `geFlushFreesNow()`, `geDeferFree()`, and `grabFrameBuffer()` skip `geSync()` while `frameOpen == true`; `memFailed()` caps mid-frame unloads (`2` models, aborts if `geFreeCount >= GEFREE_MAX - 256`). `evictRaster()` calls `overlayDiscard()` and increments `bakeEpoch++`.
- **Audio eviction race (`sampman_psp.cpp`):** `lockMix()` guards sample pointer lookup / `pendingCh[]` staging and `sampleInUse()` checks. Contiguous `sfxArena` isolates SFX allocations from the main heap.
- **Lote 3A:** Fixed 10 kHz `sem_wait()` busy-poll in `pthread-embedded` (`CdStreamThread` CPU time `tC` dropped from `7.49 ms` avg to `0.27 ms` avg), shrank `LIST_SIZE` `1,536 → 640 KB`, rewrote `CTimer::Update()` using integer/float math (`frameTimeLogicalX3`), cached `Radar.cpp` streaming tile indices (`s_lastRadarX/Y`), and gated `doSpec` on `envMapEnabled` so vehicles stay on `bakeReplay` when reflections are off.
- **Lote 3B:** Greedy `clusterSkinTriangles()` (`<= 8` bones/batch, `nT <= 4096`, `numBones <= 128`) in `psppipe.cpp`; static BSS pools for `CAnimBlendAssociation` (`192` slots) and `CAnimBlendNode` (`256 × 32` nodes, 64 B aligned); `ANIM_COMPRESSION` enabled on PSP-2000 + `s_ifpKfBuf[4096]` batched `.IFP` reads; fast `Nlerp` without `Acos/Sin`; `FrameUpdateCallBackOffscreenCompressed()`; `World.cpp` staggered pose updates (`>22 m` / `>36 m`) and collision pass caps on distant/offscreen peds; `PreRender()` skips invisible non-player peds; `s_pspSortBuf` in 16 B-aligned BSS with 3 Early-Z bands; `GU_SPRITES` batching (`drawSprites2DBatch`) for coronas and particles (`s_pspPartSprites[64]`).
- **Fog / Draw-Distance Presets (`PSP_FGP`, `psp.cpp` & `Timecycle.cpp`):**

  | ID | Preset | FG (m) | LOD (m) | `farClip` | `fogEnd` | `fogStart` | Veh (m) | Ped (m) | Dens | PropPx |
  |---:|---|---:|---:|---:|---:|---|---:|---:|---:|---:|
  | 0 | `LOW` | 105 | 200 | 210 | 192 | `0.45×` | 65 | 48 | 0.75 | 6.0 |
  | 1 | `MEDIUM` | 95 | 380 | 390 | 372 | `0.62×` | 78 | 56 | 0.90 | 6.2 |
  | 2 | `HIGH` | 160 | 420 | 430 | 412 | `0.62×` | 105 | 78 | 1.00 | 4.0 |
  | 3 | `DYNAMIC` | 95–160 | 320–580 | `+10 m` | `-8 m` | `0.45×` | 52–105 | 38–78 | 0.42–1.00 | 4.5–7.0 |
  | 4 | `PS2` | 160 | 580 | 590 | 572 | `timecyc` `[0.18, 0.48]` | 105 | 78 | 1.00 | 4.0 |
  | 5 | `PC` | 195 | 720 | 730 | 712 | `0.80×` | 120 | 85 | 1.00 | 3.0 |

  Airborne cap (`camZ > 20 m`, heli, or Skimmer): `FG <= 175 m`, `LOD <= 420 m`.

### 3. Clean-Room 2DFX LOD Lights (`Coronas.cpp`)
- Built once from loaded `C2dEffect` map entries (`AREA_MAIN_MAP`) with zero external `.dat` files (`PSP_2DF` / `LodLights`, default `ON`).
- Static BSS footprint: `PSP_LOD_MAX_LIGHTS = 2560` (`40,960 B`), `16×16` spatial grid covering `X ∈ [-1800, 1000]`, `Y ∈ [-1900, 1700]` (`1,024 B`), `PSP_LOD_MAX_VISIBLE = 256` sprite scratch (`10,240 B`) — `52,224 B` total, `0 B` heap/frame.
- Traffic-bulb collapsing, time-of-day gating (`19:00–07:00`, early return during day/cutscenes/interiors), rendered as one `GU_SPRITES` batch via `rw::psp::drawSprites2DBatch()`.

### 4. Night Lighting, Bloom, Shadows & Water Clipping Fix
- **Night Lights (`PSP_NLT` / `EnhancedLights`, default `ON`):**
  - `Timecycle.cpp`: replaces per-channel `0.24f`/`0.22f` grey clamp with a chroma-preserving proportional luminance floor (`minLum = 0.15f` world / `0.16f` objects, channel floor `0.09f`).
  - `MBlur.cpp` + `pspdevice.cpp`: `neonBloom(alpha, thresh)` interpolates day `(18, 148)` → night `(40, 108)` (capped `alpha = 32` when `colourFilter == 3`); `OFF` uses `(24, 0x3A)`.
  - `Shadows.cpp` + `Coronas.cpp`: static shadows `28 → 36 m` (`24 → 32` slots), dynamic `22 → 26 m`, vehicle `15 → 22 m`, `StoreCarLightShadow()` enabled at `shadows >= 1` (`24 m` player / `22 m` NPC, RGB565 gain `~1.65×`), wet-road corona ground pool boost up to `1.30×` size / `1.45×` intensity.
- **Water clipping fix (`pspdevice.cpp`, `WaterLevel.cpp`):**
  - Exact 5-plane Sutherland-Hodgman CPU clipper in `im3DRenderIndexedPrimitive()` for world-space `PRIMTYPETRILIST` (`world == nil`), preventing real PSP-2000 GE 12-bit guard-band drops (`±2048 px` / `z < nearZ`) on `64 m` / `128 m` / `256 m` water quads (`7,680 B` BSS scratch, `0 B` heap/frame, `0` soft-double symbols).
  - Disabled 4:3 `_GetCamBounds()` sector cutoff on widescreen PSP, added `+128 m` margin to `EXTRAHUGE` bounds, matched opaque `ONE/ZERO` state in `RenderTransparentWater()` when `detailWater == 0` (no seabed under-pass), scoped `setWaterWaveLayer(1)` to near water only (`s_pspAllowWaveLayer`), set `rsStateDirty = true` in `setWaterWaveLayer()`, and added a `60/40` water/fog solid tint fallback if `gpWaterRaster == nil`.

### 5. Hardened Mission Selector & Telemetry
- **`ScriptDebug.cpp` / `pspcheats.cpp`:** Hardened `CTheScripts::SwitchToMission(int32)` (saves `pNext` before `ProcessOneCommand()`, `4096`-opcode guard, clears `OnAMissionFlag`, runs `MissionCleanUp`), 5-tab overlay (`L + R + START`), 35 curated missions, model-name-checked bridge barrier cleanup (`$7120/$7124/$7128`), `pspMissionSelectorUsed` session save lock, `ms:<name>` tag, and 12 s launch watchdog grace.
- **Telemetry (`psp_perf.log` / `ms0:/psp_crash.log`):** 120-frame 3-line summary (`F:/S:/D:`), single `sceIoWrite`, zero per-frame `malloc`; `revccrash.prx` (embedded in `revccrash_prx.h`) + 3 s freeze watchdog + low-level `sceIo*` wrappers for `abort`/`exit`/`__cxa_throw` + `ALLOC_FAIL` heap hole probing (`holes[...]`) + `CUTSCENE_PIN`.

### 6. Approximate Measured Log Summary (Real PSP-2000, `MEDIUM` Preset)
| Log file (on disk) | Windows (120F) | Avg FPS | Min FPS | `W` avg (ms) | `R` avg (ms) | `tC` CdStream (ms) | Min `H` (KB) | `ALLOC_FAIL` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `psp_perf.log` (Dec 21, pre-Lote 2) | 65 | 24.55 | 14.7 | 7.29 | 23.71 | — | 2,097 | 2+ (logged in `psp_crash.log`) |
| `psp_perf1.log` (Dec 22, Lote 2) | 80 | 25.32 | 12.2 | 6.14 | 23.53 | — | 4,412 | 0 |
| `psp_perf3.log` (Dec 26, Lote 2+3L) | 57 | 22.51 | 12.2 | 9.74 | 25.77 | 7.49 | 4,407 | 0 |
| `psp_perf4.log` (Dec 26, Lote 3A) | 45 | 27.73 | 17.5 | 7.93 | 16.01 | 0.27 | 5,199 | 0 |

*(Note: Lote 3B ~28.3 FPS avg and `HIGH` ~29.3 / 28.2 FPS with `CAR REFLECT` OFF/ON were recorded in earlier session prompts whose `.log` files are no longer present on disk. Newer builds — Mission Selector, 2DFX LOD Lights, Night Lights, QoL menu, and water clipping fix — have not yet been logged on hardware.)*

### 7. Known Limitations
- 19 of 305 `.obj` files still reference software `double` helpers (some cold/logging, full per-function audit pending).
- Persistent heap fragmentation still shows up as multiple free blocks (`holes[3239/1113/752 >=64:32 n:32]` in `psp_crash4.log`).
- No FMVs; objects pop in instead of fading in; PSP-1000 (32 MB) unsupported.

---

## Credits & Licenses

- **reVC / re3 team** (Copyright © 2020–2026 `mrxenginner` and the reVC contributors) — reverse-engineered *GTA: Vice City* engine (`LICENSE.md` in the upstream repository).
- **librw** by **`aap`** (Copyright © 2014 `aap`) — RenderWare replacement under the MIT License (see `LICENSE_librw.txt`).
- **reVC-psp** (base V5.5, commit `0df9811`) by **`PSPNATIVEPORTS`** (`https://github.com/PSPNATIVEPORTS/reVC-psp`, `@PSPNATIVEPORTS` on Instagram/YouTube) — native PSP platform layer, GE backend, audio backend, `pspconv`, and `revccrash.prx`.
- **pspdev** — Sony PSP toolchain and SDK.
- **Conceptual / Clean-Room References (no code or external data copied):**
  - *Project2DFX* (`III.VC.SA.IV.Project2DFX` — clean-room conceptual study for distant 2DFX LOD coronas; no GPLv3 code or `.dat` files copied).
  - *CheatDevice* — UI inspiration for the live in-game overlay menu.
  - *WidescreenFixesPack / GTAVC.FusionFix* — reference study for cutscene framing/near-clip behavior.
  - *GTA: Vice City Stories* (PSP) — control layout inspiration.
- *Grand Theft Auto: Vice City* © Rockstar Games / Take-Two Interactive. This is an unofficial fan project not affiliated with Rockstar Games or Take-Two Interactive. No game data is included.
