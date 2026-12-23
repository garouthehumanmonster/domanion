# VS-10 — Inner-Loop Dev Tools: Shader Hot-Reload, Debug Overlay & 20v20 Scenario (Ticket T1.1)

## Player-Visible Goal
Gives instant <2-second iteration on RTS feel, combat readability, and shaders — with zero external deps, zero `VramLedger` delta, and zero `ron_sim` changes:
- **`--scenario skirmish_20v20`**: boots directly into an active 20v20 Ancient/Classical battle (bypassing Main Menu).
- **`F1`**: toggles a lightweight projected debug overlay (telemetry strip, unit facing/collision circles, archetype/HP labels, hotkey legend).
- **`Ctrl+Shift+R`**: forces immediate shader reload via existing `ShaderLibrary::reload_all()` (plus automatic 0.5 s mtime polling).
- **`Ctrl+F5`**: instant deterministic in-place scenario reset back to tick 0.

## Allowed Files
- `src/app/dev_tools.{hpp,cpp}` (new, <= 320 LOC total)
- `src/app/scene_submitter.{hpp,cpp}` (absorb `stamp_world_decals` & `reveal_initial_capital`)
- `src/app/input_controller.{hpp,cpp}` (wire `F1`, `Ctrl+Shift+R`, `Ctrl+F5`)
- `src/app/dominion_main.cpp` (parse `--scenario`, hook hot-reload & `draw_debug_overlay`, drop `< 800` LOC!)
- `CMakeLists.txt` (add `src/app/dev_tools.cpp` to `dominion`)
- `tools/gate_check.py` (remove `src/app/dominion_main.cpp` from `FILE_LOC_RATCHET` — down to 3 grandfathered files!)

## Explicitly Frozen Non-Goals
- Zero changes to `src/sim/`, `SimState` POD layout, `RenderSnapshot`, `VramLedger`, or `0xaab314453e2cc3fe` parity.

## Verification Steps
1. Run `python tools/gate_check.py` — verify all 12/12 stages PASS (`FILE_RATCHET` drops to 3 ratchets!).
2. Run `.\build\dominion.exe --scenario skirmish_20v20 --frames 120` — confirm clean boot & exit code `0`.
