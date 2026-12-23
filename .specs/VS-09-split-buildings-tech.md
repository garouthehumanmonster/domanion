# VS-09 — Split buildings_tech.cpp into 4 Focused Sim Modules (Ticket T1.0)

## Player-Visible Goal
Zero gameplay or determinism change; permanently eliminates the 2,386-LOC `src/sim/buildings_tech.cpp` god-file by splitting it into 4 focused modules (`<= 800` LOC each), removing it from `FILE_LOC_RATCHET`.

## Allowed Files
- `src/sim/buildings_internal.hpp` (new, <= 40 LOC: internal declaration of `apply_wonder_completed`)
- `src/sim/building_specs.cpp` (new, <= 600 LOC: static spec tables, GameDb resolvers, `BuildingStore` core, city limit/radius/tier/cost helpers)
- `src/sim/building_production.cpp` (new, <= 760 LOC: `apply_wonder_completed`, `building_place`, `building_enqueue_train`, `tech_try_research`, `tech_try_advance_age`, `senate_choose_government`, `trigger_town_alarm`)
- `src/sim/buildings_step.cpp` (new, <= 660 LOC: `buildings_step_tick`, `building_garrison_unit`, `building_ungarrison_all`)
- `src/sim/grand_systems.cpp` (new, <= 550 LOC: `step_unit_separation_tick`, `step_patriot_respawn_and_auras_1hz`, `step_wonders_periodic_1hz`, `TransportCargoStore`, `transport_*`, `step_fishing_boats_1hz`)
- `src/sim/buildings_tech.cpp` (deleted)
- `CMakeLists.txt` (replace `buildings_tech.cpp` with the 4 modules)
- `tools/gate_check.py` (delete `buildings_tech.cpp` from `FILE_LOC_RATCHET`)

## Explicitly Frozen Non-Goals
- Do NOT alter `buildings_tech.hpp` public API, `SimState` POD layout, `-DRON_SIM_NO_FLOAT=1`, or parity hash (`0xaab314453e2cc3fe`).

## Verification Steps
1. Run `python tools/gate_check.py` — verify all 12/12 stages PASS (`LINT`, `FILE_RATCHET` down to 4 ratchets, Debug+Release builds, 128/128 sim tests, hash parity `0xaab314453e2cc3fe`, `LINK_AUDIT`, 95/95 render tests).
