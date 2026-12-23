# VS-04 — HUD Catalog, Command Executor & Match Setup Extraction (Ticket T0.5)

## Goal
Extract pure HUD metadata/theme/feedback feeds, command-card action execution, and GLAD/SDL3-free terrain picking + world props + skirmish match bootstrap out of `src/app/dominion_main.cpp` into `ron_app`.

## New Modules (`ron_app`, each `<= 800` LOC)
- `src/app/hud_catalog.{hpp,cpp}`: `ui_theme` tokens, `HudToast`, `OrderMarker`, `TacticalAlertItem`, `TacticalAlertFeed`, `NationSpec`, `K_NATIONS`, `K_NATION_POWERS`, and pure UI naming/icon/cost/era/wonder helpers.
- `src/app/command_executor.{hpp,cpp}`: `CommandExecContext` and `execute_command_action()`.
- `src/app/match_setup.{hpp,cpp}`: `raycast_terrain()`, `project_world_to_screen()`, `sample_building_ground_y()`, `WorldProp`, `populate_world_props()`, `rasterize_surface_grid()`, and `setup_skirmish_match()` (taking pre-picked `std::span<const render::Site>` so `ron_app` remains GLAD/SDL3/render-link free).

## Constraints & Invariants
- Zero changes to `SimState` POD layout, `RenderSnapshot`, `-DRON_SIM_NO_FLOAT=1`, `VramLedger`, or deterministic parity (`0xaab314453e2cc3fe`).
- Lower `src/app/dominion_main.cpp` ratchet cap in `tools/gate_check.py` to exact post-extraction LOC (`<= 3,750` LOC).
- Regenerate `docs/ARCH_MANIFEST.md` and pass all 12 `gate_check.py` stages.
