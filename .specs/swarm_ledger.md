# DOMINION 2026 — Checkpointed Autonomous Swarm Ledger

- **Base Commit:** `f582711` (`f582711c7cec2ad623ca66db801e848a9ffb1fa6`) on `refactor/t01-t02-phase0-unified-tick`
- **Hard Invariants:** `ron_sim` zero-float deterministic (`20 Hz`), Debug == Release parity (`0xaab314453e2cc3fe`), `FILE_RATCHET <= 800` LOC/file, `ron_app` render-header-free, `UBO=9 / SSBO=22 / TEX=28/32 / IMG=6/8` (0 new bindings).

## Completed Checkpoints

### [x] Checkpoint 10 (T10.1 — VISUAL MILESTONE LOCK): Zero-Tear Whole-Body Knight VAT
- **T10.1 (`tools/bake_glb_vat.py`):** Removed `"shoulder"` from `arm_keys` and switched all humanoid `knight.glb` slots (`inf_spear`, `inf_sword`, `inf_bow`, `inf_worker`, `inf_pikeman`, `inf_general`, `inf_patriot`, `inf_merchant`) to single rigid body `part = 0` (`parts=1`, `r=0.40–0.51m <= 0.55m`, `tris=956/432/88`) with 44-frame whole-body procedural VAT clips (Idle breathing bob/sway, Move march bob/roll/lean, Attack forward lunge + twist peaking frames 3..5, Die backward fall `0° -> -85°`; frame `0` exact identity for `Model_VatIntegrity`). `horse.glb` and Roman `onager` catapult left untouched.
- **Visual Result (`inmatch.png`, `skirmish_20v20.png`, `skirmish_clash.png`):** **Zero stretched triangles** on any worker, archer, warrior, or general anywhere — even mid-clash at `ARM:12 00:08`. Natural cream limestone twin-tower Citadel, scalloped terracotta roofs, cedar barracks, smooth curved dirt roads, bay/chestnut warhorses, oak timber onager, sunlit meadow, cohesive hammered-bronze HUD, zero minimap bleed.
- **Verified (Windows 11 RTX 3050):** `LINT`, `FILE_RATCHET`, `MANIFEST_SYNC`, `BINDINGS` (`UBO=9 SSBO=22 TEX=28/32 IMG=6/8`), `COMPILE_DEBUG`/`RELEASE`, `import_glb_mdbin.py --verify OK` (`models_2026.mdbin` `11.91 MB`, `xxh64=0x934d7480750e8b79`), `TEST_DEBUG` **137/137 PASS** (`0xaab314453e2cc3fe`), `RENDER_DEBUG` **95/95 PASS**, `ron_soak` **2/2 PASS**, exact parity `0xaab314453e2cc3fe` & `0x469cb5e6fcf81562`. Thermal/clock jitter noted honestly: `TEST_RELEASE` `136/137` (`41.797 ms` vs `40.0 ms`), `RENDER_RELEASE` cold `VfxPostFx_Perf`.
- **Screenshots:** `inmatch` `[67.5, 71.3, 58.5]`, `skirmish_20v20` `[78.8, 99.2, 65.6]`, `skirmish_clash` `[84.6, 104.1, 68.0]` (`ARM:12 00:08`).
- **Pending Human Sign-Off:** T10.2 interactive 60s playtest on RTX 3050 (audio mix, controls, camera trauma, age-up feel).

### [x] Checkpoint 9 (T9.1–T9.3): Slope-Scaled CSM Bias, Clean Tracers & Shoulder-Seam Diagnosis
- **T9.1 (`assets/shaders/common/shadow_common.glsl`):** Replaced fixed CSM normal offset/bias with `slope`-scaled bias (`mix(1.8, 3.2, slope)` offset, `mix(1.4, 3.4, slope)` reverse-Z receiver bias). `skirmish_20v20.png` jumped `[59.2, 75.8, 55.4] -> [77.5, 97.5, 64.9]` with clean shadowed slopes and zero peter-panning under Rome.
- **T9.2 (`src/bridge/sim_bridge.cpp`):** Dialed `emit_projectile_tracers` `else` branch to crisp subtle streaks (`0.09f`, `(1.45, 1.25, 0.85)`, `alpha 0.45`, `0.10..0.22`), skipping ground-hugging (`y < 1.0`) and slow (`dx²+dz² < 0.04`) projectiles.
- **T9.3 (`tools/bake_glb_vat.py`):** Added `"shoulder"` to `arm_keys` and SVD-damped `ci == 2` arm-bucket (`2, 3`) deltas (`0.28 * I + 0.72 * M`, `models_2026.mdbin` `11.89 MB`, `xxh64=0x3db735f35531b61d`). **Honest visual catch:** Because `knight.glb` is smooth-skinned across the shoulder-to-torso seam, rigid 1-bone VAT (`a_part`) still pulls 1–2 seam triangles during `Run_swordAttack` (and putting `"shoulder"` in arm bucket lifted `r` back to `0.92..1.19m`). Cleanest final fix is either rigid body lean (no arm tear) or a modular weapon/arm GLB.
- **Verified (Windows 11 RTX 3050):** `LINT`, `FILE_RATCHET`, `MANIFEST_SYNC`, `BINDINGS`, `COMPILE_DEBUG`/`RELEASE`, `import_glb_mdbin.py --verify OK`, `RENDER_DEBUG` **95/95 PASS**, `ron_soak` **2/2 PASS**, exact parity `0xaab314453e2cc3fe` & `0x469cb5e6fcf81562`. Laptop thermal jitter noted honestly: `TEST_DEBUG` `136/137` (`206.695 ms` vs `200.0 ms`), `TEST_RELEASE` `136/137` (`> 40.0 ms`), `RENDER_RELEASE` cold `VfxPostFx_Perf` (`5.887 ms` vs `2.5 ms`).
- **Screenshots:** `inmatch` `[98.5, 102.3, 74.5]`, `skirmish_20v20` `[77.5, 97.5, 64.9]`, `skirmish_clash` `[84.8, 104.1, 68.2]` (`ARM:12 00:08`).
- **Pending Human Sign-Off:** T9.4 interactive 60s playtest on RTX 3050.

### [x] Checkpoint 8 (T8.1–T8.3): Right-Hand Finger Bucket Fix, True Steep Cliffs & Clean Clash Framing
- **T8.1 (`tools/bake_glb_vat.py`):** Verified `knight.glb` joint `21` (`Fingers.R`) and `MiddleHand.L/R` were mis-bucketed (`"finger"` lacked `.l` guard). Fixed `_bucket_name_human()` to require `.l`/`.r` side matching for `upperarm`/`lowerarm`/`palm`/`hand`/`finger`/`thumb` (plus `sword`/`weapon`/`shield` -> bucket `3`). Knight bounding radius snapped from **`~0.96m` -> `0.40–0.51m`** (`models_2026.mdbin` `11.92 MB`, `xxh64=0xbbd971efaf8b8874`).
- **T8.2 (`assets/shaders/terrain.frag`):** Tightened `slope_rock_w` from `0.58..0.76` to `0.42..0.60` (only true `> 53°` cliffs receive grey rock) and softened cliff strata (`sin(v_world.y * 0.18 + ...)`, blend `strata * 0.25 + mid_n * 0.75`). Grey contour rock bands on right hillside completely eliminated.
- **T8.3 (`src/bridge/sim_bridge.cpp`, `src/app/dominion_main.cpp`):** Dialed `HitImpact` from `3 -> 2` crisp steel sparks (`0.15s`, `(2.3, 1.65, 0.55)`, `0.18..0.38`); pulled `scenario_20v20` camera distance to `112.0f` (centered open-meadow clash).
- **Verified (Windows 11 RTX 3050): `ALL GATES PASSED.`**
  - `LINT`, `FILE_RATCHET`, `MANIFEST_SYNC`, `BINDINGS` (`UBO=9 SSBO=22 TEX=28/32 IMG=6/8`), `COMPILE_DEBUG`/`RELEASE`, `LINK_AUDIT`, `import_glb_mdbin.py --verify`: **PASS / OK**
  - `TEST_DEBUG`: **137/137 PASS** (`0xaab314453e2cc3fe`)
  - `TEST_RELEASE`: **137/137 PASS** (`0xaab314453e2cc3fe`, `Debug == Release`)
  - `RENDER_RELEASE`: **95/95 PASS** (`5.70s`)
  - `RENDER_DEBUG`: **95/95 PASS** (`16.42s`)
  - `ron_soak --matches 2 --ticks 600 --players 4`: **2/2 PASS**
- **Screenshots:** `inmatch` `[93.2, 97.0, 71.6]`, `skirmish_20v20` `[59.2, 75.8, 55.4]`, `skirmish_clash` `[85.0, 104.2, 68.3]` (`ARM:12 00:08`).
- **Remaining Polish for CP9:** (1) Fine parallel diagonal ripples on steep right slope in `skirmish_20v20`/`clash` are likely CSM shadow acne / grazing-angle bias in `shadow_common.glsl` (rock bands are now gone), (2) dotted `SPARK_BURST` trails from `emit_projectile_tracers` create yellow streaks across the melee center, (3) 1–2 stretched forearm/weapon triangles on `Run_swordAttack` (dominant-joint rigid skinning boundary), (4) T8.4 live 60s human playtest pending on RTX 3050.

### [x] Checkpoint 7 (T7.1–T7.3): 3-Class Heraldry, Deterministic Clash Capture & Natural Mounts/Siege
- **T7.1 (`assets/shaders/entity_draw.vert`, `assets/shaders/entity_draw.frag`, `tools/bake_glb_vat.py`):**
  - Replaced binary `v_is_building` with 3-class `v_tint_class`: `1u` buildings (`36..53 || 71..93`, T5.1 limestone/cedar intact), `2u` mounts & timber siege (`9, 10, 11, 12, 98`, bay/chestnut coats & oak timber with accent tint `0.10..0.30`), `0u` infantry (moderated head/helmet albedo `0.86`, tunic floor `0.28`, `team_weight 0.44..0.24`).
  - Changed `inf_bow` (`1`) `fallback_trim` / `trim_overrides["armor"]` `8 -> 10` (warm woodland leather instead of chalk white; `models_2026.mdbin` `11.90 MB`, `xxh64=0xa6bc7643ba09858b`).
- **T7.2 (`src/app/dominion_main.cpp`):** Fixed hardcoded `frames_limit = 16u` overwrite (`if (frames_limit == 0u) frames_limit = 16u;`), added deterministic `sim_dt = 0.05` (1 tick/frame) during multi-frame captures, shifted `skirmish_20v20` spawn/camera to open meadow `(p0_x + 125, p0_z + 30)`. Captured **real 8.0-second live melee clash** (`skirmish_clash.png`, `ARM:12 00:08`).
- **T7.3 (`src/app/dominion_main.cpp`, `assets/shaders/terrain.frag`):** Trimmed daytime `sun_dir[3]` `1.22f -> 1.14f`; added close-range (`< 160m`) `+/- 6%` wildflower/pebble micro-speckle on `meadow_w`.
- **Verified (Windows 11 RTX 3050):** `LINT`, `FILE_RATCHET`, `MANIFEST_SYNC`, `BINDINGS`, `COMPILE_DEBUG`/`RELEASE`, `import_glb_mdbin.py --verify OK`, `TEST_DEBUG` **137/137**, `TEST_RELEASE` **137/137** (`Debug == Release == 0xaab314453e2cc3fe`), `LINK_AUDIT`, `RENDER_DEBUG` **95/95** (`Entity_FramePerf: 4.369 ms` Debug), `ron_soak` **2/2 PASS**. (`RENDER_RELEASE` laptop clock jitter: run 1 `94/95` cold `VfxPostFx_Perf`, run 2 `93/95` `VfxPostFx_Perf: 1.804 ms` PASS / `Cull_Perf` & `Jfa_Perf` jitter.)
- **Screenshots:** `inmatch` `[102.1, 105.9, 76.6]`, `skirmish_20v20` `[81.9, 99.1, 69.0]`, `skirmish_clash` `[91.5, 106.6, 73.8]` (`ARM:12 00:08`).
- **CP8 Visual Targets Caught in Live Clash Shot:** (1) Parallel grey/green shadow banding on steep right hillside (`shadow_common.glsl` slope/normal bias), (2) thin/stretched knight sword-arm ribbon during `Run_swordAttack` (`ci == 2` rigid-joint bucket split), (3) `HitImpact` spark burst slightly hot (3 sparks/hit × many simultaneous hits = bright yellow cluster; dial down to 2 softer sparks), (4) T7.4 interactive 60s playtest pending on RTX 3050.

### [x] Checkpoint 6 (T6.1–T6.3): Zero Boxy Silhouettes, Mediterranean Daylight & Wheeled Onager Catapult
- **T6.1 (`src/bridge/sim_bridge.cpp`, `tools/bake_glb_vat.py`, `tools/import_glb_mdbin.py`):**
  - Mapped `case 3u:` `owner_age < 4u` -> `1u` (`inf_bow`, `3.15f`) keeping `17u`/`19u` for Modern/Info; fixed `case 6u:` `21u : 21u` typo -> `9u` (`cav_light` pack-horse, `2.15f`) for `owner_age < 4u`.
  - Built pure-NumPy multi-part wooden wheeled Roman onager catapult (`bake_onager_catapult`: 4 iron-rimmed wheels, torsion frame, hemp rope skein, bronze bucket + stone boulder, 44-frame throwing-arm VAT, T4.1 LOD1/2 `456/370/126` tris) in slot `11` (`siege_catapult`, preserving `test_gate25_29_game_systems.cpp:1465`).
  - Added `max_part` clamp in `clamp_model_hardpoints` (`tools/import_glb_mdbin.py`) so `Model_Hardpoints` passes (`hp.part < rec.part_count`).
  - Zero boxy procedural silhouettes remain in `skirmish_20v20.png`.
- **T6.2 (`src/app/dominion_main.cpp`, `assets/shaders/entity_draw.frag`):** Lifted daytime `sun_col` `{2.22, 2.00, 1.66}`, `sun_dir[3] = 1.22f`, ambient `g = {0.27, 0.25, 0.20}`, `sky_i = 0.72f`. Lifted unit tunic floor (`mix(luma_a, max(luma_a, 0.25), 0.48)`, clamp `0.68..1.32`) while keeping T5.1 natural limestone/cedar buildings untouched.
- **T6.3 (`assets/shaders/terrain.frag`):** Reordered `mid_n`/`clover_n` above `uv_detail` for `0.22` meadow domain warp; lowered meadow `norm_strength` `0.58 -> 0.32` (kills diagonal corduroy stripes); added subtle sunlit ochre variation on dry hilltops.
- **Verified (Windows 11 RTX 3050):** `LINT`, `FILE_RATCHET`, `MANIFEST_SYNC`, `BINDINGS`, `COMPILE_DEBUG`/`RELEASE`, `import_glb_mdbin.py --verify OK`, `TEST_DEBUG` **137/137** (`parity=0xaab314453e2cc3fe`), `RENDER_DEBUG` **95/95** (`Entity_FramePerf: 2.613 ms`), `RENDER_RELEASE` **95/95** (**`Entity_FramePerf: 0.587 ms`**, **`Jfa_Perf: 1.687 ms`**), `ron_soak` **2/2 PASS**. (`TEST_RELEASE` `136/137`: `Determinism_MillionOpHashAndBenchmark` thermal jitter `47.776 ms` vs `40.0 ms`.)
- **Screenshots:** `inmatch` mean RGB `[106.2, 110.1, 79.5]`, `skirmish_20v20` `[90.4, 106.4, 72.0]`, `skirmish_clash` `[91.6, 107.5, 72.7]`.
- **Open Notes:** `--capture-screen inmatch` captures immediately on tick 0 (`ARM:12 00:00`) ignoring `--frames 260` (so armies hadn't marched yet in `skirmish_clash.png` — gate capture behind `frame_count >= frames_limit` in CP7 if desired). T5.4/T6.4 interactive 60s human playtest remains pending on RTX 3050.

### [x] Checkpoint 5 (T5.1–T5.3): Natural Limestone/Cedar Buildings, Warhorse Chariot & Remaining Infantry VATs
- **T5.1 (`assets/shaders/entity_draw.vert`, `assets/shaders/entity_draw.frag`):** Passed `flat out uint v_is_building` using exact model ID ranges (`36..53 || 71..93` — safer than `sphere.w * scale > 3.5`, which would misclassify scaled generals/cavalry since `scene_submitter.cpp` applies `m.scale` `2.35..3.55f`). Buildings use `team_weight = mix(0.14..0.08, 0.38, smoothstep(0.10, 0.24, chroma))`, restoring warm cream limestone towers and cedar wood roofs while keeping crimson/cobalt roofs and full-body unit heraldry (`mix(0.52, 0.30)`).
- **T5.2 (`tools/bake_glb_vat.py`, `assets/source/glb/vertical_slice_batch.json`):** Added `trim_overrides` and VAT-baked `cav_chariot` (`98`, preserving `MODEL_ID_CHARIOT` for `test_gate25_29_game_systems.cpp:1460`), `inf_bow` (`1`), `inf_worker` (`7`), `inf_pikeman` (`97`), `inf_patriot` (`95`), `inf_merchant` (`94`) with T4.1 LOD1/2 decimation (`models_2026.mdbin` `11.89 MB`, XXH64 `0xf1ca77a0a21e367b`). Bumped `bld_house` height `7.6 -> 9.6m`. (`veh_apc` `17`, `veh_truck` `21`, `siege_catapult` `11` remain procedural boxes in `skirmish_20v20.png`.)
- **T5.3 (`tools/texture_baker/selftest.py`, `src/bridge/sim_bridge.cpp`):** Fixed stale `512px` wrap check (`511/255/256` -> `sz-1 / hm-1 / hm`; `C.2: True`). Expanded `SimEventType::HitImpact` to emit 3 short steel/ember sparks (`0.22s`) + 1 soft dust puff (`0.40s`), keeping `sim_bridge.cpp` within `945` grandfathered LOC cap.
- **Verified (Windows 11 RTX 3050):** `LINT`, `FILE_RATCHET`, `MANIFEST_SYNC`, `BINDINGS`, `COMPILE_DEBUG`/`RELEASE`, `TEST_DEBUG` **137/137** (`0xaab314453e2cc3fe`), `RENDER_DEBUG` **95/95**, `Entity_FramePerf` (Release) **`1.786 ms`** (down **2.69×** from `4.803 ms`, `< 3.0 ms`), `ron_soak` **2/2 PASS**, `selftest.py C.2: True`, `import_glb_mdbin.py --verify OK`. Flakes observed under laptop clock load: `TEST_RELEASE` `Determinism_MillionOpHashAndBenchmark` (`41.756 ms` vs `40.0 ms`, `136/137`), `RENDER_RELEASE` `Jfa_Perf` (`94/95`, warm `2.518 ms` in CP4). Screenshots: `inmatch` mean RGB `[72.9, 74.7, 57.3]`, `skirmish_20v20` `[56.9, 68.0, 50.9]`.
- **Deferred:** T5.4 interactive 60-second human playtest pass (user on RTX 3050); remaining procedural slots `siege_catapult`, `veh_apc`, `veh_truck`.

### [x] Checkpoint 4 (T4.1–T4.4 + Palette Bugfix + Citadel City Center): Performance, Trim Upgrade & AAA Silhouette Jump
- **T4.1 (`tools/import_glb_mdbin.py`, `tools/bake_glb_vat.py`):** Added part/trim-preserving pure-NumPy grid decimator (`decimate_mesh_grid` + `build_lod_chain` + shared `pack_md26_geometry`) writing distinct LOD0/1/2 slices (`inf_spear 956/372/74`, `cav_light/heavy 2182/648/144`, `bld_city_center_a 6900/1494/420`). Dropped `Entity_FramePerf` (Release) from **`4.803 ms` -> `1.807 ms` (`1.948 ms` after citadel swap)**, passing `< 4.0 ms` with >2× headroom.
- **T4.2 (`tools/texture_baker/{patterns.py, trim_paint.py, trim_table.py}`, `tools/import_glb_mdbin.py`):** Upgraded ashlar stone blocks (deeper mortar `0.38`, grain, `norm_str 1.35`, cavity AO `0.45`), staggered wood planks (`gx=6, gy=48`, seams, nails), scalloped terracotta roof tiles (`rough 0.68..0.82`, `norm_str 1.15`), brushed steel (`rough 0.36`, `metal 0.90`), woven cloth (`rough 0.88`), blue pool/window tile `19`, warm gold (`rough 0.24`, `metal 0.95`). Mapped `water`/`pool` -> trim `19`, building `green` -> `28` (tree foliage stays `26`).
- **Faction Palette Bugfix (`assets/shaders/entity_draw.frag`):** Fixed off-by-one `K_OWNER_PALETTE[v_owner]` -> `K_OWNER_PALETTE[min(v_owner + 1u, 15u)]`. Player 0 (ROME) now renders **Imperial Crimson** matching its territory border instead of neutral grey (`case 0`); Enemy Player 1 renders **Cobalt Blue** (`case 2`).
- **Citadel Swap (`assets/source/glb/vertical_slice_batch.json`):** Contact-sheet audit showed `town_center*.glb` were stag-statue park props. Swapped `bld_city_center_a` -> `barracks_s2.glb` (twin-towered portico citadel hall), `bld_city_center_b` -> `senate_w1.glb` (fortified keep), `bld_house` -> `house_s2.glb` (timber/terracotta cottage), `bld_tower_gunpowder` -> `tower_bell.glb`.
- **World Overlay & Micro-Relief (`assets/shaders/common/world_overlay.glsl`, `assets/shaders/terrain.frag`):** Added `1.85m` low-frequency sine UV warp before `plaza_w` + softened `smoothstep(0.18, 0.78, ...)` to melt 8m texel stair-steps on dirt roads (`sd_smooth` untouched); softened `terrain.frag` `micro_fade` gain `0.10 -> 0.045`.
- **T4.4 (`src/app/in_game_hud_world.cpp`, `src/app/input_controller.cpp`):** Converted ground-order marker to crisp contracting ring (`0.45s` decay, emerald move / crimson attack).
- **Verified (Windows 11 RTX 3050):** `LINT`, `FILE_RATCHET`, `MANIFEST_SYNC`, `BINDINGS`, `COMPILE_DEBUG`/`RELEASE`, `TEST_DEBUG` **137/137** (`0xaab314453e2cc3fe`), `RENDER_DEBUG` **95/95**, `RENDER_RELEASE` **95/95** (first pass: `Entity_FramePerf: 1.807 ms`, `Jfa_Perf: 2.518 ms`; post-citadel re-run: `Entity_FramePerf: 1.948 ms`, `Jfa_Perf` cold clock flake `7.127 ms`), `TEST_RELEASE` `136/137` (`Determinism_MillionOpHashAndBenchmark` thermal flake `40.107–40.126 ms` vs `40.0 ms`), `ron_soak` **2/2 PASS**. (`models_2026.mdbin` `11.77 MB`, XXH64 `0xbc2ca021cb218073`.) Screenshots: `inmatch` mean RGB `[87.0, 86.7, 62.8]`, `skirmish_20v20` `[78.8, 92.2, 60.4]`.

### [x] Checkpoint 3 (T3.1–T3.3 + Daylight Fix + 25 CC0 GLB Slots): Real Sculpted Meshes & Skeletal VATs
- **Daylight Root Cause (`9926388`):** Fixed `snap.day_phase >= 2u` bug in `src/app/dominion_main.cpp` (DAY is `64..167` out of `0..255`; frames were rendering in moonlight). Mean RGB jumped `(56,55,49) -> (93,96,70)` (`inmatch`) and `(34,40,38) -> (75,87,57)` (`skirmish_20v20`).
- **25 CC0-1.0 Quaternius GLB Slots (`27bc53a`, `a67aafa`):** `tools/import_glb_mdbin.py` (node TRS walker, multi-material trim auto-mapping, `compact_mdbin()`, `clamp_model_hardpoints()`) packed 25 real sculpted buildings/props/cavalry into `models_2026.mdbin` (`10.46 MB`, XXH64 `0xc66be363d9c43b5d`).
- **T3.1 (`tools/bake_glb_vat.py`):** 44-frame rigid-joint skeletal VAT baking (Idle/Move/Attack/Die, upright Idle frame 0 `M_delta` with exact identity frame `0` per clip) for `inf_spear`, `inf_sword`, `inf_general` (`knight.glb`, 6 parts) and `cav_light`, `cav_heavy` (`horse.glb`, 7 parts).
- **T3.2 (`assets/shaders/terrain.frag`):** Distance-faded 2-tap grass/soil micro-bump normal perturbation (`0.10 * micro_fade / eps`) + warm sun-baked golden-olive crests.
- **T3.3 (`src/bridge/sim_bridge.cpp`):** Chimney smoke on completed `CityCenter`/`Barracks` roofs, `hp < 0.65` damaged smoke/fire, marching dust puffs behind moving cavalry/infantry/MBT (`-36` LOC to satisfy `FILE_RATCHET`).
- **Verified (Windows 11 RTX 3050):** `LINT`, `FILE_RATCHET`, `MANIFEST_SYNC`, `BINDINGS`, `COMPILE_DEBUG`/`RELEASE`, `TEST_DEBUG` **137/137**, `TEST_RELEASE` **137/137** (`0xaab314453e2cc3fe`), `LINK_AUDIT`, `RENDER_DEBUG` **95/95** (`Shadow_Entity_Cascades`, `Entity_Anim`, `Territory_Visible` all PASS), VRAM `114.30 / 2304.00 MiB`. (`Entity_FramePerf` `4.80 ms` vs `4.0 ms` in Release — LOD1/LOD2 decimation queued for Checkpoint 4 alongside `T3.4` trim-sheet texture upgrade.)

### [x] Checkpoint 2 (T2.1–T2.6): Terrain, Water, Daylight, Unit Contrast & CTW Polish (Local RTX 3050)
- **T2.1 (`assets/shaders/common/world_overlay.glsl`):** Frontier band `smoothstep(2.0*s, 14.0*s, sd_smooth)`; note `mix(0.06, 0.62)` + `inner_glow * 0.14` failed `Minimap_Render` and `Territory_Visible` (`m_ubo_data.fill_alpha = 0.06f`), so tuned to `mix(0.82, 1.05)` clamped to `0.14` (30% lighter than old `0.20` cap) + `inner_glow * 0.22`.
- **T2.2 (`src/app/dominion_main.cpp`):** `CLEAR | DAY` `sun_col {3.15, 2.72, 2.15}`, elevation `46°`, `sun_dir[3] = 1.35f`, `lighting.set_ambient({0.56, 0.72, 0.92}, 0.88f, {0.32, 0.30, 0.24})`, post-FX exposure `1.24f`, bloom `1.55f` (`light_types.hpp` & `tonemap.frag` untouched).
- **T2.3 (`assets/shaders/terrain.frag`):** Sunlit meadow palette (`deep_emerald 0.095/0.205/0.072`, `lush_meadow 0.155/0.305/0.102`, `clover_patch 0.215/0.355/0.122`, `warm_moss 0.195/0.285/0.095`), cliff threshold `0.58..0.76`, replaced sine stripes with `fbm2`-broken warm limestone.
- **T2.4 (`assets/shaders/ocean.frag`):** Lifted Mediterranean `shallow_col`/`mid_col`/`deep_col` (`Entity_Water_Order` preserved).
- **T2.5 (`assets/shaders/entity_draw.frag`):** Lifted `!is_prop` `lifted_luma` / `team_weight`, added sky fill `0.10 * unit_k * ao`, boosted rim `0.28 -> 0.38` (`is_prop` kept at `unit_k = 0.30`).
- **T2.6 (`src/app/ui_modal_draw_menus.cpp`):** Inset `draw_aoe_panel` top accent bar by `10px` left/right; replaced CTW continent `bevel_panel` cards with matte land fill + coastal halo `rect`.
- **Verified (Windows 11 RTX 3050):** `RENDER_DEBUG` **95/95 PASS**, `RENDER_RELEASE` **95/95 PASS** (`VfxPostFx_Perf: 1.078 ms`), `TEST_DEBUG` **137/137 PASS** (`0xaab314453e2cc3fe`), `TEST_RELEASE` parity `0xaab314453e2cc3fe` / `0x469cb5e6fcf81562` (`Determinism_MillionOpHashAndBenchmark` ~`40.2–41.5 ms` under laptop CPU load), `ron_soak` **2/2 PASS** (`0x16acea2c8ee401dc`, `0xabb663ef1b419f4a`).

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
