# VS-02: Split hud_audio.cpp & Eliminate Render world.state() Peeks (Ticket T0.3)

## Player-Visible Goal
Zero gameplay behavior change; permanently eliminates the 2,350-LOC `hud_audio.cpp` god-file and removes all render/HUD direct `world.state()` / `world.entities()` peeks in `dominion_main.cpp`.

## Allowed Files
- `src/bridge/audio_mixer.cpp`, `selection_state.cpp`, `order_dispatch.cpp`, `command_card.cpp`, `command_tooltip.cpp` (replacing `src/bridge/hud_audio.cpp`, all <= 800 LOC)
- `src/bridge/bridge_types.hpp` (add `RenderSnapshot::is_fog_explored()`)
- `src/app/dominion_main.cpp` (switch `stamp_world_decals`, resource FoW check, and Patriot readout to `RenderSnapshot`)
- `CMakeLists.txt` (register 5 bridge modules, remove `hud_audio.cpp`)
- `tools/gate_check.py` (delete `hud_audio.cpp` ratchet, lower `dominion_main.cpp` cap to `4940`)

## Explicitly Frozen Non-Goals
- Do NOT alter `hud_audio.hpp` public API, `RenderSnapshot` binary layout, or `SimState` POD layout.

## Verification Steps
1. Delete `src/bridge/hud_audio.cpp` locally after extracting patch.
2. Run `python tools/gate_check.py` (verifies `LINT`, `FILE_RATCHET` with 5 remaining ratchets, builds, `128` sim tests, `95` render tests, `xxh64` parity).
3. Launch `dominion.exe`, verify decals, resource FoW markers, selection, command card, tooltips, and audio work identically.
