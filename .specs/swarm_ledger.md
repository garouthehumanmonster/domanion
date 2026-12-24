# DOMINION 2026 — Checkpointed Autonomous Swarm Ledger

- **Base Commit:** `2f8fb84` (`2f8fb84a32e3b6fcb0d49a25d7aa9b53d65e89d0`) on `refactor/t01-t02-phase0-unified-tick`
- **Hard Invariants:** `ron_sim` zero-float deterministic (`20 Hz`), Debug == Release parity (`0xaab314453e2cc3fe`), `FILE_RATCHET <= 800` LOC/file, `ron_app` render-header-free, `UBO=9 / SSBO=22 / TEX=28/32 / IMG=6/8` (0 new bindings).

## Completed Checkpoints

### [x] Checkpoint 0 (Waves 17–20): Live 5-Screenshot Visual Overhaul
- **Daylight & Unit Readability:** Live `CLEAR | DAY` sun (`38°`), ambient sky/ground, and post-FX exposure (`1.18f`) in `src/app/dominion_main.cpp` (`light_types.hpp` untouched to protect `Shadow_Entity_Cascades`); meadow albedo lift in `assets/shaders/terrain.frag`; `!is_prop` unit luma floor, team pop, bounce, and rim light in `assets/shaders/entity_draw.frag`.
- **Territory Border Ribbon:** Slimmer core + inward territory glow in `assets/shaders/common/world_overlay.glsl` (`core_line` `0.84` for `Territory_Visible`).
- **Chamfered Bronze HUD (Mode `6.0`):** Wired `HudRenderer::bevel_panel` in `src/render/hud_renderer.hpp/.cpp`, `src/app/in_game_hud_chrome.cpp`, and `src/app/dominion_main.cpp`.
- **Minimap Clip & Debug Clutter:** Added `in_minimap` clip guard (with `48 px` pill margin) in `src/app/in_game_hud_world.cpp`; defaulted `debug_overlay_enabled = false` (`F1` toggles); restricted `"A%u %u%%"` to selected units + connected facing line in `src/app/dev_tools.cpp`.
- **Camera Trauma & 20 Hz Tracers:** Added `u8 pending_shake` in `src/app/sim_session.hpp/.cpp` wired to `camera_add_trauma` in `src/app/dominion_main.cpp`; gated `emit_projectile_tracers` to 20 Hz.
- **CTW Cartography:** Deep-sea fill, lat/lon graticule, 8 continent silhouettes, compass rose, bronze double frame, bold invasion routes, emerald invadable / gold selected cards in `src/app/ui_modal_draw_menus.cpp`.

### [x] Checkpoint 1 (Swarm Loop 01): Living Foliage, Combat/Selection Readability & Chamfered Match Modals
- **Entity Shaders (`assets/shaders/entity_draw.vert`, `assets/shaders/entity_draw.frag`):**
  - Added height-weighted canopy wind sway gated strictly to tree props (`(flags & 128u) != 0u && model_id >= 54u && model_id <= 56u && u_time_p.x > 0.0 && posed_pos.y > 1.2`).
  - Added golden-emerald Fresnel selection rim highlight (`(v_flags & 1u) != 0u && !is_prop`) and warm amber-white combat hit flash (`mix(color, vec3(1.25, 0.98, 0.74), 0.52)`).
  - Validated with `glslangValidator` (`RON_LIT=1/0`, `RON_OVERLAYS=1/0` — all PASS).
- **Match Modals (`src/app/ui_modal_draw_match.cpp`, `408` LOC):**
  - Upgraded `draw_tech_tile`, `draw_post_match_modal`, `draw_diplo_modal`, `draw_senate_modal` (using `draw_close_x_btn`), and `draw_lobby_modal` to chamfered `bevel_panel` cards with inset track/status accent strips (no 90° `rect_outline` corner poke).
- **In-Game HUD Chrome (`src/app/in_game_hud_chrome.cpp`, `604` LOC):**
  - Upgraded selection emblem box and multi-selection unit cards to chamfered `bevel_panel`, restored `ctx.toast.color` as an inset top semantic bar on the warm bronze toast banner, and replaced 90° command-grid outlines with inset emerald/gold semantic top bars.
- **Drop-In Patch:** `DOMINION_2026_SWARM_LOOP_01_2f8fb84.zip` (`14` modified tracked files + `.specs/swarm_ledger.md`).

## Verified Hashes & Gates (Headless Linux, GCC 12.2 / Ninja)
- `LINT`: `[PASS]` (`sim=31, render=105, docs=12`)
- `FILE_RATCHET`: `[PASS]` (`209` src files within LOC caps)
- `MANIFEST_SYNC`: `[PASS]` (`docs/ARCH_MANIFEST.md`)
- `BINDINGS`: `[PASS]` (`UBO=9 SSBO=22 TEX=28/32 IMG=6/8`)
- `ron_tests` Debug & Release: `137/137 PASS`
  - `[PARITY] SimWorld_16k_100t`: `0xaab314453e2cc3fe`
  - `[PARITY] SimWorld_MovingAttackTarget_2k_60t (1v4v8)`: `0x469cb5e6fcf81562`
  - `[SOAK] 4P_24000t`: `0xbbd2923f1d22f5af`
- `ron_soak --matches 2 --ticks 600 --players 4`: `2/2 [PASS]` (`0x16acea2c8ee401dc`, `0xabb663ef1b419f4a`)

## Windows 11 + RTX 3050 GPU Verification Needed
- [ ] Extract `DOMINION_2026_SWARM_LOOP_01_2f8fb84.zip` onto `2f8fb84` and run `python tools/gate_check.py` (`RENDER_DEBUG` & `RENDER_RELEASE` `95/95`, `Shadow_Entity_Cascades`, `Territory_Visible`, `dominion.exe`).
- [ ] Recapture 5 live screenshots (`inmatch.png`, `skirmish_20v20.png` at `--frames 120`, `main_menu.png`, `ctw_map.png`, `tech_modal.png`) + human playtest feel check (20 Hz tracers, foliage sway, chamfered HUD, combat audio).

## Next Unchecked Queue (Highest-Impact Gaps Toward 2026 RTS Bar)
- [ ] **Checkpoint 2 — Terrain, Water & Battlefield Atmosphere:**
  - Worker A: `assets/shaders/ocean.frag` (animated shoreline foam, subtle Fresnel sky reflection, depth-based coastal turquoise-to-navy tint — 0 new bindings, verify `Entity_Water_Order` test safety).
  - Worker B: `assets/shaders/terrain.frag` (subtle slope-based cliff rock micro-detail + gentle grass/meadow macro-variation to break flat green patches without failing `Shadow_Entity_Cascades` or `Territory_Visible`).
  - Worker C: `src/app/scene_submitter.cpp` (combat muzzle/impact smoke & dust burst polish + cleaner building damage smoke cues on damaged buildings `hp < 0.65`).
- [ ] **Checkpoint 3 — Combat Feel, Unit Responsiveness & Audio Feedback:**
  - Wire distinct era-appropriate weapon/impact audio cues and unit order confirmation feedback without fatigue, plus floating combat/capture feedback polish.
- [ ] **Checkpoint 4 — Historical UI & Minimap/HUD Clarity:**
  - Top resource bar iconography/rate readability, minimap camera frustum trapezoid + attack-alert ping rings, and Diplomacy/Senate/Wonders visual polish.
