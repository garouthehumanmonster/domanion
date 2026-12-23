# VS-06 — UI Modal & Screen Drawers Extraction (Ticket T0.7)

## Goal
Extract all 11 modal/screen 2D HUD drawers and shared Atmospheric Elevation HUD draw primitives out of `src/app/dominion_main.cpp` into two focused `dominion` translation units, while keeping `ron_app` 100% GLAD/SDL3-free.

## New Modules (each `<= 800` LOC)
- `src/app/ui_modal_draw.hpp`: shared HUD primitives (`draw_text_shadow`, `draw_aoe_panel`, `draw_close_x_btn`, `draw_resource_icon`) and drawer declarations for all 11 modals/screens.
- `src/app/ui_modal_draw_match.cpp`: `draw_tech_modal`, `draw_post_match_modal`, `draw_diplo_modal`, `draw_senate_modal`, `draw_lobby_modal`.
- `src/app/ui_modal_draw_menus.cpp`: shared primitives plus `draw_main_menu_screen`, `draw_wonders_modal`, `draw_ctw_map_screen`, `draw_pause_modal`, `draw_settings_modal`, `draw_saveload_modal`.

## Constraints & Invariants
- Zero changes to `SimState` POD layout, `RenderSnapshot`, `-DRON_SIM_NO_FLOAT=1`, `VramLedger`, or deterministic parity (`0xaab314453e2cc3fe`).
- Lower `src/app/dominion_main.cpp` ratchet cap in `tools/gate_check.py` to exact post-extraction LOC (`2,601` LOC, down from `3,239` LOC).
- Regenerate `docs/ARCH_MANIFEST.md` and pass all 12 `gate_check.py` stages.
