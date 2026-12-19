# DOMINION 2026

A deterministic, C++23 / OpenGL 4.6 real-time strategy engine inspired by *Rise of Nations: Extended Edition* and *Age of Empires IV*.

- **Simulation:** Fixed-point 20 Hz deterministic kernel (`-DRON_SIM_NO_FLOAT=1`, zero floats, zero exceptions/RTTI, zero runtime heap allocations inside ticks).
- **Renderer:** OpenGL 4.6 Core AZDO (Direct State Access, Reverse-Z, CDLOD terrain, JFA territory borders, persistent mapped SSBOs, compute culling, `glMultiDrawElementsIndirect`).
- **Status:** Sprints 1–8 passing `gate_check.py` natively on Windows/RTX 3050 (`104/128` models, `TEX 28/32`, `IMG 6/8`, `117/117` sim, `95/95` render, parity `0x09e6501aa254e04e`). See [`docs/MASTER_PLAN_RON_AOE_2026.md`](docs/MASTER_PLAN_RON_AOE_2026.md).

## Architecture

| Module | Path | Purpose |
| --- | --- | --- |
| `ron_core` | `src/core/` | Arenas, fixed-point math (`fx32`, `fx64`, `Angle16`), xxHash64, LZ4 compression, job system, profiler |
| `ron_sim` | `src/sim/` | Deterministic 20 Hz world, command bus, SoA entities, spatial grid, flowfields, ORCA steering, economy, borders, buildings, tech, combat, fog of war, strategic AI |
| `ron_assets` | `src/assets/` | Loaders for compiled `.mdbin`, `.tex26`, and theatre binary data |
| `ron_bridge` | `src/bridge/` | Fixed-step accumulator, `SimBridge` snapshot/VAT state machine, context command card, `SfxMixer64`, replay/save |
| `ron_render` | `src/render/` | OpenGL 4.6 DSA renderer, `VramLedger`, CDLOD terrain, ocean, JFA borders, craters, fog, entity GPU cull/draw, 4-cascade CSM shadows, PBR-lite shading, VFX particles, GPU marks/bars, HUD, minimap |
| `dominion` | `src/app/dominion_main.cpp` | Playable 3D RTS executable |
| `ron_view` | `src/render/ron_view_main.cpp` | Standalone renderer/scene viewer |
| `ron_soak` | `src/app/ron_soak_main.cpp` | Headless skirmish soak executable |

Strict separation is enforced by CMake and `tools/gate_check.py`: `ron_render` has zero link or include dependency on `ron_sim`, and `src/sim/` forbids floating-point types, `<cmath>`, `<random>`, and heap containers.

## Hard Constraints

- **Target platform:** Windows 11 x64, MinGW-W64 `g++` 15.2.0 (`-std=c++23 -march=x86-64-v2 -fno-strict-aliasing`), CMake >= 3.25, Ninja.
- **Asset toolchain:** Python 3.13, Node.js (for `tools/schema_compiler`).
- **GPU budget:** RTX 3050 Laptop 6 GB baseline, static VRAM cap `<= 2,304 MiB` enforced by `VramLedger` (no runtime GPU allocations after init).
- **Shader binding limits:** `TEX <= 32`, `IMG <= 8`, indices centralized in `src/render/gl_bindings.hpp`.
- **World coordinates:** Horizontal `[0.0m, 4096.0m)`, elevation `[-128.0m, +512.0m]`, sea level `0.0m`.
- **Sim/Render parity:** Full-arena `xxh64` hash must match identically across Debug and Release builds.

## Repository Layout

```text
assets/
  shaders/           GLSL 4.6 shaders (terrain, entities, overlays, shadows, VFX, marks, HUD, minimap)
  compiled/          Git-ignored baked asset outputs (.dbbin, .mdbin, .tex26, theatre data)
data/                JSON game database sources (ages, buildings, units, weapons, techs, sensors, resources, enums)
docs/                Master plan, render/asset contracts, gate notes, spec deviations
external/lz4/        Vendored LZ4 compression library
src/                 Engine modules (core, sim, assets, bridge, render, app)
tests/               Sim unit tests (ron_tests) and OpenGL render tests (ron_render_tests)
third_party/         Vendored glad2 and SDL3 (static)
tools/
  asset_common/      Shared Python baker helpers
  model_baker/       Procedural + glTF 2.0 (.glb) model and VAT baker
  schema_compiler/   Node.js compiler for data/*.json -> game.dbbin & C++ headers
  texture_baker/     Terrain, trim, UI, and VFX atlas baker (.tex26)
  theatre_baker/     Heightmap / theatre baker
  gate_check.py      Constitutional lint, manifest, bindings, build, parity, link audit, and render test runner
```

## Baking Assets

Compiled outputs live in `assets/compiled/` and are git-ignored. Run bakers from the repo root:

```powershell
# Compile data/*.json into game.dbbin
node tools/schema_compiler/compile_db.mjs

# Bake terrain, trim, UI, and 2048px VFX textures (.tex26)
python tools/texture_baker/bake_textures.py

# Bake theatre/heightmap data
python tools/theatre_baker/bake_theatre.py

# Bake models and VAT textures (.mdbin)
python tools/model_baker/bake_models.py --no-preview
```

## Building

Configure and build Release and Debug with Ninja and MinGW-W64:

```powershell
# Release
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target dominion ron_tests ron_render_tests ron_view ron_soak

# Debug
cmake -B build-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build-debug --target dominion ron_tests ron_render_tests ron_view ron_soak
```

## Verification

Run the full constitutional gate suite:

```powershell
python tools/gate_check.py
```

Stages checked: `LINT`, `MANIFEST_SYNC`, `BINDINGS`, `COMPILE_DEBUG`, `COMPILE_RELEASE`, `TEST_DEBUG`, `TEST_RELEASE`, `HASH_PARITY`, `LINK_AUDIT`, `RENDER_RELEASE`, `RENDER_DEBUG`.

Useful flags:

```powershell
python tools/gate_check.py --skip-build
python tools/gate_check.py --skip-render-debug
python tools/gate_check.py --skip-render
python tools/gate_check.py --json
```

## Running the Game

```powershell
.\build\dominion.exe
```

Optional CLI flags:

- `--players <2..8>` set active player count
- `--nation <0..3>` select starting nation
- `--seed <u64>` set map generation seed
- `--fullscreen` launch fullscreen
- `--frames <u64>` exit after N frames
- `--record-replay <path>` write replay checkpoint stream

### Controls & Hotkeys

- **Camera:** `WASD` pan, mouse wheel zoom
- **Selection / Orders:** `LMB` / drag box select, `RMB` move/attack/gather, `Ctrl+1..9` control groups, minimap `LMB`/`RMB`
- **Quick Build (Citizen):** `F` Farm, `L` Lumber, `M` Mine, `P` Market, `C` City, `B` Barracks, `O` Fort, `U` University, `X` Missile Silo
- **Quick Train:** `K` Citizen, `T` Infantry, `I` Cavalry, `J` Supply, `Y` Siege/MBT
- **Global & Modals:** `SPACE` pause, `.` idle citizen, `,` all military, `G` age up, `N` nuke, `TAB` Tech Tree, `F2` Diplomacy & Scoreboard, `F4` Senate Governments, `F10` Skirmish Lobby

The bottom-right 3×4 command card switches dynamically based on the selected unit or building and includes cost/requirement tooltips.

## Roadmap

Tracked in [`docs/MASTER_PLAN_RON_AOE_2026.md`](docs/MASTER_PLAN_RON_AOE_2026.md):

| Sprint | Focus | Status |
| --- | --- | --- |
| 1 | Sim correctness, Flowfield + ORCA navigation, `GameDb` wiring | Done (`f1e731d`) |
| 2 | Context-sensitive 3×4 command card, tooltips, `F2`/`F4`/`F10`/`TAB` modals, Future Techs | Done (`e1c892c`) |
| 3 | Emerald terrain PBR, 1024px biomes, resource clusters, cartographic minimap | Done (`87750f6`) |
| 4 | VAT clip state machine, 2048px `VfxAtlas`, GPU marks/bars, full `SfxMixer64` | Done (`7e83f07`) |
| 5 | Hybrid `.glb` + procedural kitbash art overhaul, Era progression, scaffolding | Done |
| 6 | 14 Wonders, 6 Governments + Patriots, Merchants/Rare Resources, Scout Ruins | Done |
| 7 | Naval warfare, amphibious transports, air sorties, combined-arms counter matrix | Done |
| 8 | Terrain-aware strategic AI, match loop, 20-min determinism soak, 1080p/60 FPS polish | Done |

## Key Documents

- [`GEMINI.md`](GEMINI.md) — Engine constitution and invariants
- [`docs/MASTER_PLAN_RON_AOE_2026.md`](docs/MASTER_PLAN_RON_AOE_2026.md) — Full 8-sprint roadmap and asset strategy
- [`docs/render_contracts.md`](docs/render_contracts.md) — OpenGL 4.6 rendering contracts
- [`docs/asset_contracts.md`](docs/asset_contracts.md) — Texture/model binary format contracts
- [`docs/spec_deviations.md`](docs/spec_deviations.md) — Recorded deviations from original specs
