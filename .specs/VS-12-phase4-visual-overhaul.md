# VS-12: Phase 4 Visual Overhaul, HUD Polish & Menu Fixes

## Goal
Fix readability, shader palette, HUD collisions, minimap presentation, DevOverlay clipping, and broken CTW / Tech Tree / Lobby menus identified in live 1280x720 screenshots.

## Scope
- **P4.1 Shaders (`terrain.frag`, `entity_draw.frag`, `world_overlay.glsl`)**:
  - Replace neon-green meadow palette (`5:1` G:R) with calm desaturated warm-olive / sage pasture (`G:R ~ 1.45-1.65`), matte roughness floor (`0.78..0.96`), calmer grass noise, warm-cool haze.
  - Lift dark unit albedo floor before team-color mixing so shadowed soldiers stay clearly readable with distinct faction colors, plus shadow-side sky fill and crisp Fresnel rim (runs before `ovl_fog` so `Entity_Fog` stays `luma <= 6.0`).
  - Slim territory border ribbon by ~35% and quiet coral saturation while preserving `sd_center = 1.25 * s` and `Territory_Visible` fill >= 8.
- **P4.2 HUD, Icons & DevOverlay (`hud_renderer.cpp`, `in_game_hud_chrome.cpp`, `hud_catalog.cpp`, `dev_tools.cpp`)**:
  - Format modifier hotkeys compactly (`SHIFT+` -> `S+`, `CTRL+` -> `C+`, `ALT+` -> `A+`), inset 22x22 dark icon frame, clamp badge x >= `btn.x + 30.0f` so zero hotkey/icon overlap occurs.
  - Map missing `BuildCityCenter` / `BuildCity` / building/unit `art_cell` icons so `CAPITAL` / `CITY` never fall back to blank white squares.
  - Rename TopBar cryptic pills (`WND` -> `WONDERS`, `F4` -> `SENATE`, `F2` -> `DIPLO`), expand pill widths in `ui_modals.cpp`, widen resource pitch to keep Knowledge `+20[0]` clean.
  - Selection Card: compact `180px` HP bar + numeric HP + role/aura line instead of stretched bar.
  - Clip `F1` DevOverlay rings/labels/dots outside the minimap and top bar rects.
- **P4.3 Minimap, Aura & Framing (`minimap_cpu.cpp`, `in_game_hud_chrome.cpp`, `in_game_hud_world.cpp`, `dominion_main.cpp`)**:
  - Soften Supply Wagon 48m aura ring (`alpha 0.16`, `fill 0.008`, selected only).
  - Minimap brass bezel, faint 4x4 grid overlay, N/E/S/W compass ticks, dark slate backdrop (`<= 12/255` to preserve `test_minimap.cpp`).
  - Pull opening camera slightly back (`dist 92.0f`) to frame Rome + surrounding scouts/resources cleanly.
- **P4.4 Broken Menus (`campaign_ctw.cpp`, `ui_modals.cpp`, `ui_modal_draw_match.cpp`, `ui_modal_draw_menus.cpp`)**:
  - Separate overlapping CTW territory nodes (`ITALY` vs `GAUL` vs `CENTRAL EUROPE`, `MIDDLE KINGDOM` vs `JAPAN`).
  - Fix Tech Tree cost string overflow (wider panel / shorter cost formatting / smaller font) so zero text escapes card borders.
  - Center button labels in `hud_renderer.cpp` / `lobby` / `ctw`, align Lobby seed & age text cleanly, keep `NATION (12)` uncramped, refine MainMenu panel opacity.

## Verification
- `python tools/gate_check.py` (all 12 gates green, including `Entity_Fog`, `Territory_Visible`, `test_minimap.cpp`, `Jfa_Perf < 4.0ms`, `dominion_main.cpp <= 800` LOC).
- Re-capture all 9 screens via `--capture-screen` + `read_file` visual inspection.
