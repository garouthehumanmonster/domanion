# VS-07 — In-Game HUD Overlay & World Markers Extraction (Ticket T0.8)

## Player-Visible Goal
Zero gameplay or visual regression; extracts all in-viewport 2D world markers and in-game HUD chrome (Section 7 of `dominion_main.cpp`) into two focused `dominion` translation units, shrinking `dominion_main.cpp` by ~800+ LOC.

## Allowed Files
- `src/app/in_game_hud.hpp` (new, <= 120 LOC: `InGameHudContext` + `draw_world_hud_markers()` / `draw_in_game_hud()` declarations)
- `src/app/in_game_hud_world.cpp` (new, <= 450 LOC: resource pills, trade dots/badges, aura/attrition rings, selection decals, city nameplates, order marker, build/nuke ghost, drag-box, RMB formation preview)
- `src/app/in_game_hud_chrome.cpp` (new, <= 550 LOC: minimap frame, top bar, toast banner, selection card, tactical bar, 3x4 command card + tooltip, pause/capital/victory banners, production queue strip, alert pills, tactical alert feed)
- `src/app/dominion_main.cpp` (replace inline Section 7a–7m blocks with calls to `draw_world_hud_markers()` / `draw_in_game_hud()`, lower LOC from 2,601 to ~1,760)
- `CMakeLists.txt` (add `in_game_hud_world.cpp` and `in_game_hud_chrome.cpp` to `dominion`)
- `tools/gate_check.py` (lower `src/app/dominion_main.cpp` ratchet cap)
- `docs/ARCH_MANIFEST.md` (regenerate if needed)

## Explicitly Frozen Non-Goals
- Do NOT alter `SimState` POD layout, `RenderSnapshot`, `ron_app` GLAD/SDL3-free boundary, shader bindings, `VramLedger`, or deterministic parity (`0xaab314453e2cc3fe`).
- Do NOT change any visual colors, sizes, positions, or gameplay logic.

## Verification Steps
1. Run `python tools/gate_check.py` — verify all 12/12 stages PASS (`LINT`, `FILE_RATCHET`, `MANIFEST_SYNC`, `BINDINGS`, Debug+Release builds, 128/128 sim tests, hash parity, `LINK_AUDIT`, 95/95 render tests).
2. Playtest `.\build\dominion.exe` for 60 seconds: verify resource labels, city nameplates, selection decals, drag-box, top bar, command card + tooltips, formation preview, alerts, and modals render identically.
