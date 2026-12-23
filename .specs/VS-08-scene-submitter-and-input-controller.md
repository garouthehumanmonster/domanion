# VS-08 — Scene Submitter & SDL3 Input Controller Extraction (Ticket T0.9)

## Player-Visible Goal
Zero visual or gameplay regression; fixes Alt-Tab stuck camera pan / drag-box bug (`SDL_EVENT_WINDOW_FOCUS_LOST` / `SDL_EVENT_WINDOW_MINIMIZED`) and shrinks `src/app/dominion_main.cpp` from 1,739 LOC to **<= 800 LOC** (removing it from `FILE_LOC_RATCHET`!).

## Allowed Files
- `src/app/scene_submitter.{hpp,cpp}` (new, <= 450 LOC: entity visuals/flight/buoyancy, minimap blips, dying corpses, construction scaffolding, resource clusters, world props, suburbs, 3D projectiles)
- `src/app/input_controller.{hpp,cpp}` (new, <= 650 LOC: SDL3 event pump, UI/minimap/world mouse & keyboard routing, Alt-Tab focus-loss reset, WASD/Alt-QE/edge-scroll camera input)
- `src/app/dominion_main.cpp` (replace inline Sections 4 and 6b with `process_input_frame()` and `populate_scene_feed()`, drop to <= 800 LOC)
- `CMakeLists.txt` (add `scene_submitter.cpp` and `input_controller.cpp` to `dominion`)
- `tools/gate_check.py` (remove `src/app/dominion_main.cpp` from `FILE_LOC_RATCHET` — now enforced by the 800-LOC default cap!)

## Explicitly Frozen Non-Goals
- Do NOT alter `SimState` POD layout, `RenderSnapshot`, `ron_app` GLAD/SDL3-free boundary, shader bindings, `VramLedger`, or parity (`0xaab314453e2cc3fe`).

## Verification Steps
1. Run `python tools/gate_check.py` — verify `LINT`, `FILE_RATCHET` (only 4 grandfathered files left!), builds, `128/128` sim tests, parity, `LINK_AUDIT`, and `95/95` render tests.
2. Playtest `.\build\dominion.exe`: verify camera/Alt-Tab focus reset, drag-box, RMB formation drag, hotkeys, and all 3D entities/resources/suburbs/projectiles render identically.
