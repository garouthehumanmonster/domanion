# VS-05 — Modal Input Router & Simulation Session Driver (Ticket T0.6)

## Goal
Extract all UI/modal/top-bar/tactical-bar/command-card mouse-down dispatch and the fixed 20 Hz simulation tick/event-pump driver out of `src/app/dominion_main.cpp` into GLAD/SDL3-free `ron_app` modules.

## New Modules (`ron_app`, each `<= 800` LOC)
- `src/app/ui_modal_input.{hpp,cpp}`: `K_SAVE_SLOTS`, `UiClickOutcome`, `UiMouseDownContext`, and `handle_ui_mouse_down()` covering PostMatch, all 11 screens/modals, TopBar pills, Bottom-Center Tactical Bar, and Bottom-Right 3x4 Command Card.
- `src/app/sim_session.{hpp,cpp}`: `PendingCrater`, `SimFrameOutput`, and `step_simulation_frame()` advancing `SimWorld::step_match_tick()`, recording replay checkpoints, translating combat events to `SimEvent` + crater requests, publishing `RenderSnapshot`, and feeding `SfxMixer64`.

## Constraints & Invariants
- Zero changes to `SimState` POD layout, `RenderSnapshot`, `-DRON_SIM_NO_FLOAT=1`, `VramLedger`, or deterministic parity (`0xaab314453e2cc3fe`).
- Lower `src/app/dominion_main.cpp` ratchet cap in `tools/gate_check.py` to exact post-extraction LOC (`<= 3,250` LOC).
- Regenerate `docs/ARCH_MANIFEST.md` and pass all 12 `gate_check.py` stages.
