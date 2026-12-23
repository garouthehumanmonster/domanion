# VS-01: Unify Simulation Tick into SimWorld::step_match_tick() (Ticket T0.2)

## Player-Visible Goal
Zero behavior change in gameplay; unifies the playable match tick pipeline with headless sim tests so `ron_tests` and `dominion` execute the exact same 20 Hz + 1 Hz tick order.

## Allowed Files
- `src/sim/sim_world.hpp` (declare `MatchRuleset`, `MatchTickConfig`, `MatchTickOutput`, `SimWorld::step_match_tick`)
- `src/sim/sim_match_tick.cpp` (new module <= 120 LOC implementing `SimWorld::step_match_tick`)
- `CMakeLists.txt` (add `src/sim/sim_match_tick.cpp` to `RON_SIM_SOURCES`)
- `src/app/dominion_main.cpp` (replace 12 loose sim calls at L2789-L2839 with `world.step_match_tick`)
- `tools/gate_check.py` (lower `dominion_main.cpp` ratchet cap)

## Explicitly Frozen Non-Goals
- Do NOT alter `SimState` POD layout or weaken `has_unique_object_representations_v<SimState>`.
- Keep `SimWorld::step_tick()` intact for all 57 existing unit test call sites.

## Verification Steps
1. Compile `ron_sim` with strict `-DRON_SIM_NO_FLOAT=1 -Wall -Wextra -Wpedantic -Wshadow -Werror=switch`.
2. Run `python tools/gate_check.py` (Debug + Release builds, `ron_tests.exe`, `xxh64` parity, `FILE_RATCHET`).
3. Launch `dominion.exe`, play 60 seconds of skirmish, confirm AI, combat, city capture, ruins, and toasts work identically.
