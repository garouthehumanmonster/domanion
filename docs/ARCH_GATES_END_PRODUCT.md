# DOMINION 2026 — End-Product Architecture Blueprint (Gates 31–43) & Rise of Nations Entity/Control Specification

This document defines the post-Milestone 1 end-product architecture (**Gates 31–43**) and the canonical **Rise of Nations Entity, Stance, Economy, and Control Specification** for `domanion`. All milestones remain bound by the engine invariants:

- **Simulation Determinism (`RON_SIM_NO_FLOAT=1`)**: Zero `float`, `double`, `<cmath>`, or heap allocations in `src/sim/`. `sizeof(SimCommand) == 32`, `sizeof(PlayerEconState) == 256`, `EntityStore` and `SimState` 64-byte aligned, trivially copyable, and bit-identical across replay/lockstep runs.
- **GPU & Binding Budget**: `TEX <= 32`, `IMG <= 8`, `VRAM <= 2304 MiB` (RTX 4050 6 GB target, zero runtime shader/texture leaks).

---

## 1. Rise of Nations Entity & Gameplay Specification

### 1.1 Canonical Unit Archetypes (`src/sim/buildings_tech.cpp`, `src/sim/economy_territory.hpp`)

| Archetype ID | Role | Producer | Min Age | Cost (FD/TM/MT/OL/WL/KN) | HP | Speed | Special Mechanics |
| :--- | :--- | :--- | :---: | :--- | :---: | :---: | :--- |
| `0` | Infantry Squad | Barracks | I | 40 / 20 / 10 / 0 / 0 / 0 | 100 | 7 m/s | Evolves Spear → Sword → Musket → Rifle |
| `1` | Cavalry / Armor | Barracks | I | 50 / 20 / 20 / 0 / 0 / 0 | 150 | 12 m/s | Evolves Light Cav → Heavy Cav → Early Tank |
| `2` | Siege / MBT | ArmorFactory | VI | 20 / 0 / 120 / 40 / 60 / 0 | 450 | 9 m/s | 4 Hard-Kill APS charges, 75 m cannon |
| `3` | Laser SHORAD | ArmorFactory | VII | 20 / 0 / 110 / 30 / 90 / 20 | 280 | 8 m/s | 90 m laser & 60 m C-RAM intercept |
| `4` | UCAV Strike Drone | Airbase | VII | 0 / 0 / 80 / 40 / 80 / 30 | 140 | 18 m/s | Low-altitude strike air |
| `5` | FPV Loitering Drone | Airbase | VII | 0 / 0 / 30 / 10 / 30 / 10 | 40 | 22 m/s | High-speed swarm |
| `6` | Supply Wagon (`ARCHETYPE_SUPPLY_WAGON`) | Barracks / City | I | 20 / 60 / 20 / 0 / 0 / 0 | 180 | 9 m/s | 48 m anti-attrition & +4 HP/s heal aura |
| `7` | Stealth Fighter | Airbase | VIII | 0 / 0 / 180 / 80 / 160 / 80 | 320 | 30 m/s | High-altitude air superiority |
| `8` | Citizen (`ARCHETYPE_CITIZEN`) | CityCenter | I | 50 / 0 / 0 / 0 / 0 / 0 | 60 | 8 m/s | Auto-gather nodes + 3× build boost |
| `9` | Trade Caravan (`ARCHETYPE_CARAVAN`) | Market (auto) | I | 30 / 40 / 0 / 0 / 0 / 0 | 120 | 9 m/s | Shuttles City ↔ Market for Wealth & Food |
| `10` | **General (`ARCHETYPE_GENERAL`)** | Fort / Barracks / City | I | 60 / 0 / 0 / 0 / 80 / 0 | 220 | 10 m/s | 38 m golden aura (+20% dmg, +2 HP/s), 100 Craft (+5/s), Forced March (40 Craft, +35% speed for 8 s) |

### 1.2 Six Combat Stances (`StanceType`) & Hotkeys

| Enum | Value | Hotkey | Tactical Behavior |
| :--- | :---: | :--- | :--- |
| `Aggressive` | `0` | `Shift+E` | Freely pursue and engage all hostile units in range. |
| `Defensive` | `1` | `Shift+G` | Engage enemies in range with restrained pursuit. |
| `HoldGround` | `2` | `Shift+H` | Root in place; suppress chase movement while firing at enemies in weapon range. |
| `HoldFire` | `3` | `Shift+F` | Suppress all weapon discharge (stealth / ambush discipline). |
| `Raid` | `4` | `Shift+R` | Prioritize enemy economic units (`Citizen`, `Caravan`, `Supply Wagon`) over combat troops. |
| `Raze` | `5` | `Shift+Z` | Prioritize enemy Cities and Buildings (`Static_Building` / `arch >= 100`) over escort troops. |

### 1.3 Core Controls & Live Systems

- **Camera**: `WASD` / Arrow keys / Edge scroll / MMB drag = Pan; `HOME` = Jump to Capital; `SPACE` = Pause / Resume; `ALT+Q` / `ALT+E` = Rotate Yaw.
- **Command & Selection**: LMB / Drag = Select; RMB = Context Move / Attack / Set Rally; `Ctrl+1..9` / `1..9` = Control Groups; `.` = Cycle Citizen; `,` = Select All Military.
- **General & Escort**: `Q` = Train General (`ARCHETYPE_GENERAL`); `E` = General Forced March (`CommandType::ForcedMarch`, 40 Craft, +35% speed for 160 ticks); `R` = Guard VIP (`CommandType::GuardTarget`, escorts nearest friendly General / Caravan / Supply Wagon / Citizen within 14 m).
- **Live Market Commodity Exchange**: `[` = Sell 100 units of active commodity for Wealth (80% of buy price, price -10); `]` = Buy 100 units of active commodity for Wealth (price +10); `Shift+[` / `Shift+]` = Cycle commodity (`Food`, `Timber`, `Metal`, `Oil`, price clamped `[25, 350]`).
- **City Capture & Placement Rings**: Weakened enemy `CityCenter` (`<= 15% HP`) with a living enemy mobile unit within `42 m` flips ownership immediately, resets HP to 50%, clears garrison/queue, and marks `territory_dirty = 1` for instant Voronoi border recomputation. Placing a `CityCenter` or `Fort` projects live border-radius (`220 m` / `150 m`) and defensive fire-range (`65 m`) preview rings.

---

## 2. Visual & Rendering Pipeline (Milestone 1 v2)

- **Golden-Hour PBR Lighting**: Low-angle golden-hour sun (`32°` elevation, `132°` azimuth, warm key light `vec3(3.65, 3.05, 2.22)`), painterly terrain biome enrichment, warm sun rim-lighting + sky/ground bounce on entities, and warm horizon reflection + sun glint on ocean water.
- **Ground Decals (Zero Extra Bindings / Zero Extra VRAM)**: Cobblestone/dirt city plazas, roads, and tilled golden-earth farm furrows are stamped via `crater_splat.comp` (`pad == 1` plaza/road → `B`, `pad == 2` farm → `A`) into the existing `TEX_CRATER` (`slot 9`, `2048x2048 RGBA8`) and blended in `terrain.frag` via `ovl_ground_decal`.
- **MSDF Typography (`TEX_MSDF`, slot 21)**: `HudRenderer` binds `UiAtlas` (`1024x512 RGBA8`, 95 ASCII glyphs in `48x48` cells + 32 icons in `64x64` cells) for resolution-independent screen-space anti-aliased text via `msdf_median(r,g,b)` + `fwidth`, falling back seamlessly to the built-in 5×7 bitmap atlas when `UiAtlas` is unbound.
- **Foliage & Framing Props**: 5-lobe oak canopies and 5-tier pine cones (`tools/model_baker/gen_props.py`), populated with 1,500+ framing capital woodlands, temperate groves, coastal palms, and highland boulder outcrops.

---

## 3. Gates 31–43 End-Product Blueprint

| Gate | Milestone | Core Scope & Acceptance Criteria |
| :--- | :--- | :--- |
| **Gate 31** | Naval & Amphibious Warfare | Coastal/deep-water pathfinding (`Naval_Coastal`, `Naval_Deep`), Docks, Frigate/Destroyer/Carrier classes, and amphibious transport embark/disembark. |
| **Gate 32** | Wonders & National Borders | 8 Age-gated World Wonders with unique global bonuses, border push multipliers, and Wonder Victory countdown timer. |
| **Gate 33** | Diplomacy & Alliances | 8-player alliance/war/peace matrix, shared allied vision, tribute transfers, and team victory conditions. |
| **Gate 34** | Advanced Air & Missile Defense | Airbase sortie staging, combat air patrol (CAP) orbits, AWACS radar detection cones, and SAM/C-RAM layered interception UI. |
| **Gate 35** | Deterministic Lockstep Networking | UDP transport with rollback/lockstep input frame buffer, per-tick `xxh64` desync detection, and automatic replay dump on mismatch. |
| **Gate 36** | Skirmish Lobby & Map Generator | Multi-biome procedural map scripts (Continent, Archipelago, Mediterranean, Highlands), AI personality profiles, and match-rules configuration. |
| **Gate 37** | Campaign World Map ("Conquer the World") | Persistent strategic theatre map with territory bonuses, supply cards, and tactical skirmish launch hooks. |
| **Gate 38** | Full Audio & Dynamic Music Engine | Age-adaptive orchestral/ambient music stems, 3D spatialized combat/explosion mix, and voice acknowledgment barks. |
| **Gate 39** | Replay Theater & Observer Mode | Scrubbable timeline playback from `.dn26` / LZ4 replays, multi-player resource/army telemetry graphs, and free-cam observer mode. |
| **Gate 40** | Modding & Data-Driven Balance | Hot-reloadable JSON/TOML balance tables compiled to fixed-point POD tables at startup with schema validation. |
| **Gate 41** | Accessibility & Localization | Scalable MSDF UI themes, colorblind-safe faction palettes, remappable hotkey profiles, and UTF-8 glyph atlas extensions. |
| **Gate 42** | Performance & Stress Certification | 10,000-entity 20 Hz sim tick `< 4.0 ms`, 4K/1440p render frame `< 8.3 ms` (120 FPS), VRAM strictly `<= 2304 MiB`, zero memory leaks over 6-hour soak. |
| **Gate 43** | Release Packaging & Gold Master | Signed Windows/Linux installers, automated CI gate matrix (Gates 0–42), crash-dump telemetry, and deterministic regression suite. |
