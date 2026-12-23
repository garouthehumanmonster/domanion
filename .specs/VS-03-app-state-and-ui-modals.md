# VS-03: ron_app Static Lib, ScreenState/OverlayModal & Single-Source UI Modal Rects (Ticket T0.4)

## Player-Visible Goal
Zero gameplay or visual regression; replaces 10 error-prone modal/screen booleans in `dominion_main.cpp` with a single `ScreenState`/`OverlayModal` state machine and eliminates all duplicated draw/click rect math across all 11 modals via `ron_app`.

## Allowed Files
- `src/app/app_state.hpp` (new, <= 120 LOC: `ScreenState`, `OverlayModal`, `UiRect`, `AppUiState`)
- `src/app/ui_modals.hpp` & `src/app/ui_modals.cpp` (new, <= 300 LOC each: single-source layout structs & hit-test helpers for TopBar + all 11 modals)
- `src/app/dominion_main.cpp` (adopt `AppUiState` + `compute_*_layout` in both click handlers and render blocks)
- `CMakeLists.txt` (add `ron_app` static library linked into `dominion`)
- `tools/gate_check.py` (lower `src/app/dominion_main.cpp` ratchet cap)

## Explicitly Frozen Non-Goals
- Do NOT alter `SimState` POD layout, `RenderSnapshot` layout, shader bindings, or gameplay rules.
- No files deleted in this ticket.

## Verification Steps
1. Extract patch at repo root and run `python tools/gate_check.py`.
2. Confirm `LINT`, `FILE_RATCHET`, `MANIFEST_SYNC`, `BINDINGS`, `COMPILE_DEBUG`, `COMPILE_RELEASE`, `TEST_DEBUG`, `TEST_RELEASE`, `LINK_AUDIT`, `RENDER_DEBUG`, and `RENDER_RELEASE` pass.
3. Launch `dominion.exe` and verify Main Menu, CTW, Pause, Settings, Save/Load, Tech Tree, Diplomacy, Senate, Lobby, Wonders, and Post-Match buttons highlight and click identically.
