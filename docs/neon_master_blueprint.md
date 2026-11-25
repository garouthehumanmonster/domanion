# Gemini 4 Neon — Live Verification (`0367d5a`) & Master Gates 14–30 Blueprint

**Reviewer:** Gemini 4 Neon (`Thinking Level: High`, `URL context` + Grounding ON)  
**Verified Commit:** [`0367d5a`](https://github.com/garouthehumanmonster/domanion/tree/0367d5a) (`gate-13-lock`)  
**Coverage:** 15 live repository files fetched and audited (`44,117` conversation tokens)

---

## 1. Verification & Re-Rating of Commit `0367d5a`

| Subsystem | Score | Verdict & Evidence at `0367d5a` |
|---|---|---|
| Core & Sim Kernel | **9.2 / 10** | `isqrt_u128`, `fx32`/`fx64` `INT_MIN` negation, `turn_towards_bam`, `EntityStore::pad_meta[56]`, `CommandBus::reset_for_snapshot()`, and Debug == Release hash parity (`0x2417d09413502c9d`) verified solid. Docked -0.8 for parallel data race in `Sim_Kinematics` (`src/sim/sim_world.cpp`) and `default:` swallowing `-Werror=switch`. |
| AZDO Render Pipeline | **9.3 / 10** | `LightingSystem` non-movable RAII, `TheatreData` in `src/assets/` (zero `ron_sim` dependency in `ron_render`), `TexFmt::R11G11B10F` present, Release 88/88 passing. Docked -0.7 for per-file `-O3` workaround on `territory_sdf.cpp`/`test_jfa.cpp` and Debug GL perf assertions. |
| CMake & Firewalls | **8.8 / 10** | Static MinGW linkage, `-mstackrealign`, 16 MiB stack, `-fwrapv`, `-DRON_SIM_NO_FLOAT=1`, and `tools/gate_check.py`. Docked -1.2 for C++ digit-separator lexer bug and missing `f32`/`f64` bans in `gate_check.py`. |
| Docs & Contracts | **9.5 / 10** | Auto-generated `docs/ARCH_MANIFEST.md`, updated `GEMINI.md`, and `docs/render_contracts.md` synchronized. Verify §11 `m[10]` sign in `render_contracts.md`. |
| Workflow & Tooling | **9.0 / 10** | `gate_check.py` + `gen_manifest.py` + SHA-pinned Neon reviews. Add `--check` manifest sync, static DLL `LINK_AUDIT`, and subprocess timeouts. |

### Verified Clean & Remaining Pre-Gate 14 Fixes
- **Verified Clean:** `isqrt_u128` across full `u128` domain; `INT32_MIN`/`INT64_MIN` negation in `fx32`/`fx64`/`atan2_bam`; `turn_towards_bam` across `0..65535`; `EntityStore::pad_meta[56]` + `SimState` unique object representations; `LightingSystem` deleted copy/move; `CommandBus::reset_for_snapshot()`.
- **Pre-Gate 14 Mini-Hotfix Items:**
  1. **`src/sim/sim_world.cpp` (`Sim_Kinematics`) Parallel Data Race [HIGH]:** Replace `entities.curr_pos[td].xz()` with `entities.prev_pos[td].xz()` (frozen read-only in `Sim_BeginTick`).
  2. **`src/sim/sim_world.cpp` (`Sim_CommandIngest`) `-Werror=switch`:** Replace `default:` with explicit unhandled `CommandType` cases so compiler enforces exhaustiveness.
  3. **`tools/gate_check.py` Hardening:** Fix digit-separator quote lexing (`not (i > 0 and text[i - 1].isalnum())`), ban `f32`/`f64`/`std::string`/`std::unique_ptr`/`std::shared_ptr`/`std::function`/`<random>`/`std::deque`/`std::list`/`delete`, add `MANIFEST_SYNC` (`gen_manifest.py --check`), `LINK_AUDIT` (zero MinGW runtime DLLs in `ron_view.exe`/`ron_tests.exe` + `RON_EXPORT_GPU_PREFERENCE()` check), and subprocess timeouts (`300s` build / `120s` test).
  4. **`tools/gen_manifest.py`:** Widen unsigned suffix regex `(?:[uU][lL]{0,2})?` and add `--check` mode.
  5. **Debug Perf Tests (`RON_DEBUG`) & `CMakeLists.txt`:** Remove per-file `-O3` on `territory_sdf.cpp`/`test_jfa.cpp`; gate hard GPU frame-time ceilings (`< 4.0f`, `< 0.6f`, `< 4.0f`) on `!RON_DEBUG` while still executing full GPU passes + checking finite positive timing and zero GL debug errors in Debug, and document in `docs/render_contracts.md` §2.

---

## 2. Recovered Phase IV–VII Safeguards (Precautions 4–6)

### Precaution 4: Command Bus Batching & `MAX_REPLAY_COMMANDS` Scaling
- Keep `sizeof(SimCommand) == 32`.
- Add `EntityHandle player_selection[MAX_PLAYERS][256]` + `u16 player_selection_count[MAX_PLAYERS]` (`8.02 KiB` cache-line padded inside `SimState`) + `CommandFlags::UsePlayerSelection = 1u << 2` + batched `SetSelection` referencing flat sidecar `EntityHandle batch_pool[524288]` (2 MiB) in `CommandBus` (serialized with `history_` in LZ4 replays).
- Add AI `squad_id` (`u16` per entity) + `CommandFlags::TargetSquad = 1u << 3`.
- Bump `MAX_REPLAY_COMMANDS` to `262144` (8 MiB).

### Precaution 5: Multi-Worker & `gate_check.py` Firewall
- `LINT`, `MANIFEST_SYNC`, `LINK_AUDIT`, subprocess timeouts, and Multi-Worker 1 vs 4 vs 8 thread determinism tests (specifically exercising `AttackTarget` on moving units across chunk boundaries).

### Precaution 6: AI Studio Neon Handoff Protocol
- Pin exact commit SHAs, feed `docs/ARCH_MANIFEST.md` + 2–4 target headers (<12 KiB), require 6-Block Blueprint Contract, escalate failures via ≤25-line `gate_check.py` Failure Capsules, and execute Gate-Lock Ritual (`gen_manifest` → `gate_check` → update contracts → `git tag gate-XX-lock` → push).

---

## 3. Verified Gate 14 Blueprint (Stage B — 6-Block Contract)

*(Path adaptation: shaders in this repo reside under `assets/shaders/`.)*

### Block 1: File Manifest
- **New (`src/render/`):** `vfx_types.hpp`, `vfx_atlas.{hpp,cpp}`, `particle_system.{hpp,cpp}`, `postfx_system.{hpp,cpp}`
- **New Shaders (`assets/shaders/`):** `vfx_spawn.comp`, `vfx_sim.comp`, `vfx_finalize.comp`, `particle.vert`, `particle.frag`, `bloom_prefilter.comp`, `bloom_down.comp`, `bloom_up.comp`
- **New Test (`tests/render/`):** `test_vfx_postfx.cpp` (5 tests)
- **Modified:** `src/render/gl_bindings.hpp`, `src/render/gl_objects.cpp` (verify `R11G11B10F`), `src/render/shader_library.{hpp,cpp}` (add 8 `ProgramId`s; keep legacy `ProgramId::Tonemap` untouched), `assets/shaders/tonemap.frag` (`#ifdef RON_POSTFX`), `src/render/ron_view_main.cpp`, `CMakeLists.txt`, `docs/render_contracts.md`.
- **Forbidden:** `src/core/*`, `src/sim/*`, `tests/render/test_targets.cpp` (`Present_Tonemap` Test 12 unmodified).

### Block 2: Bindings, PODs & VRAM Deltas

#### Bindings (`src/render/gl_bindings.hpp` — zero duplicate slots)
- UBO: `BIND_UBO_VFX = 7`, `BIND_UBO_TONEMAP = 8` (next free: 9)
- SSBO: `BIND_SSBO_PARTICLES = 15`, `BIND_SSBO_PARTICLE_SPAWN = 16`, `BIND_SSBO_PARTICLE_ALIVE_A = 17`, `BIND_SSBO_PARTICLE_ALIVE_B = 18`, `BIND_SSBO_PARTICLE_FREE = 19`, `BIND_SSBO_PARTICLE_CTRL = 20` (next free: 21)
- Textures: `TEX_SCENE_DEPTH = 22`, `TEX_VFX_ATLAS = 23`, `TEX_BLOOM_SRC = 24` (next free: 25; 7 free / 32)
- Images: `IMG_BLOOM_DST = 5` (`r11f_g11f_b10f`; next free: 6; 2 free / 8 — never alias `IMG_0`/`IMG_1`)

#### POD Structs (`src/render/vfx_types.hpp`)
- `Particle` (64 B, `alignas(16)`): `pos[3]`, `age`, `vel[3]`, `lifetime`, `color_rgb[3]`, `alpha_start`, `size_start`, `size_end`, `gravity`, `packed_meta`
- `ParticleSpawn` (64 B, `alignas(16)`): identical layout for zero-conversion copy
- `ParticleControl` (64 B, `alignas(16)`): `draw_count`, `draw_instance_count`, `draw_first`, `draw_base_instance`, `free_top`, `alive_in_count`, `alive_out_count`, `spawn_count`, `sim_groups_x/y/z`, `dropped_spawns`, `pad[4]`
- `VfxUbo` (128 B, `std140`), `TonemapUbo` (64 B, `std140`)

#### VRAM Delta at 1920×1080
- `bloom_down_` + `bloom_up_` (2× 5-mip `R11G11B10F`, 960×540→60×33): `5.27 MiB` (`VramCat::PostFx`)
- `particles_` (`65536 * 64 B`): `4.00 MiB` (`VramCat::PostFx`)
- `alive_a_`, `alive_b_`, `free_stack_`, `ctrl_`, UBOs: `0.75 MiB` (`VramCat::PostFx`)
- `spawn_ring_` (`3 * 4096 * 64 B`): `0.75 MiB` (`VramCat::Staging`)
- `vfx_atlas_` (`256*256*8 + 9 mips RGBA8`): `2.67 MiB` (`VramCat::VfxAtlas`)
- **Total Gate 14 Delta:** `+13.44 MiB` (`0.58%` of 2,304 MiB cap)

### Block 3 & 4: Pass Order, Formulas & Resolved Tensions
- Pass Order: Shadow Maps → Terrain → Entities → Ocean (`glDepthMask(GL_FALSE)`) → VFX Compute (`Spawn → Sim → Finalize`) → Particle Draw (`glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA)` premultiplied dual alpha/additive) → Bloom Compute (Karis prefilter + 13-tap CoD downsample + 9-tap tent upsample across separate `bloom_down_`/`bloom_up_`) → `ProgramId::TonemapAces` (Exposure + Bloom + Stephen Hill ACES col-major + IGN dither + IEC sRGB OETF, `GL_FRAMEBUFFER_SRGB` OFF) → Marks → Minimap.
- Test 12 Compatibility: Keep legacy `ProgramId::Tonemap` untouched; new `ProgramId::TonemapAces` uses `-DRON_POSTFX=1`.
- Ocean Soft Particles: Analytic ray/`y = 0` plane distance combined with `min(scene_z, water_z)` (confirm Reverse-Z projection formula in `rmath.cpp`).
- `RON_ENTITY_ALBEDO_DECODE`: Verify `texture_baker` byte encoding before changing entity albedo math so all 88 existing render tests remain green.

### Block 5 & 6: Groups A–E & 5 Quantitative Tests
- Groups: **A** Pre-flight hotfixes + `vfx_types` + bindings → **B** `vfx_atlas` + GPU particle compute → **C** Soft-particle draw → **D** Bloom compute + `TonemapAces` + `ron_view_main` wiring → **E** `test_vfx_postfx.cpp` + manifest + `gate_check.py` (`gate-14-lock`).
- 5 Tests: `Vfx_LifecycleConservation`, `Vfx_SoftParticleOceanFade`, `Bloom_EnergyAndHalo`, `Tonemap_AcesCurveAndCompat`, `VfxPostFx_Perf` (`< 2.5 ms` Release @ 1080p for 32k particles + bloom + tonemap; Debug finite positive + 0 GL errors).

---

## 4. Master Phase IV–VII Blueprint (Gates 15–30)

- **Gate 15 (`ron_bridge`):** `src/bridge/` owns double-buffered POD `RenderSnapshot` (~2.8 MiB × 2), `SimEvent[2048]` ring, `to_render_f32()`, fixed-step accumulator (20 Hz / max 4 steps), zero `sim/` includes anywhere inside `src/render/`.
- **Gates 16–20 (Phase IV):**
  - **16:** 256×256 Spatial Hash Grid (16 m cells, CSR `384 KiB`, deterministic dense ordering).
  - **17:** 16-slot LRU Flowfield cache (`4.0 MiB` on `512×512` `surface_grid`), integer Dijkstra + dirty sector rebuilds.
  - **18:** Fixed-point ORCA velocity-obstacle steering reading only `prev_pos` + `prev_vel` (`parallel_for_deterministic`-safe).
  - **19:** 6-Resource `PlayerEconState[8]` (`i64` milli-units/Q16.16) + `u8 territory_owner[512×512]` (`256 KiB` in `SimState`) synced via Gate 15 bridge.
  - **20:** `BuildingStore` (2,048 max) + `TechState[8]` bitmasks + Age I–VIII data tables in `game_db.cpp`.
- **Gates 21–25 (Phase V–VI):**
  - **21:** `ProjectileStore` SoA (8,192 max, parabolic terrain collision + directional armor).
  - **22:** Hard-Kill APS, C-RAM, Laser SHORAD using `EntityStore`'s `aps_charges` & `capacitor_energy`.
  - **23:** Stealth, EW Jamming, UCAVs, FPV Drones, Supply UGVs + stealth/radar Fog-of-War feed.
  - **24:** `armageddon_clock`, silos, read-only 3-tier AI (`const SimState&`, `CommandFlags::TargetSquad`).
  - **25:** Clay UI + `miniaudio` 64-voice SFX consuming `SimEvent` ring & emitting batched `SimCommand`s.
- **Gates 26–30 (Phase VII):**
  - **26:** `ron_soak.exe` (100× 45-min 8-player skirmishes under `ScopedNoHeapAlloc`).
  - **27:** Lockstep `.rp26` replay & 100-tick subsystem hash bisector.
  - **28:** 16k units + 32k particles + 2k projectiles RTX 3050 perf lock (`< 12 ms` GPU, `< 15 ms` sim tick, `< 1,600 MiB` VRAM).
  - **29:** Atomic save/load + settings + crash minidump.
  - **30:** Self-contained static Windows 11 release package (`v1.0-release-lock`).
