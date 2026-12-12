DOMINION 2026 — Master Development Plan (Rise of Nations × Age of Empires IV)
Baseline: Commit 72c1783 + domanion_ron2026_v6.patch
Target Platform & Performance Floor: Windows x64, OpenGL 4.6 DSA, 60+ FPS @ 1080p on RTX 3050 6 GB
Hard Engine Ceilings: TEX <= 32 (currently 26/32), IMG <= 8 (currently 6/8), VRAM <= 2304 MiB, RON_SIM_NO_FLOAT=1 deterministic 20 Hz simulation (SimState POD, 64B cache-aligned).
1. Target Game Vision (Rise of Nations × Age of Empires IV in 2026)
DOMINION 2026 fuses the grand historical macro loop of Rise of Nations: Extended Edition (8 Ages from Ancient to Information, dynamic national borders, territory attrition, supply wagons, 14 Wonders, Senate/Governments/Patriots, Rare Resources, and combined land/sea/air/nuclear warfare) with the tactile visual readability, crisp silhouette hierarchy, audio punch, and modern UX of Age of Empires II: DE / IV.
1.1 The First-5-Minute Player Loop (T=0:00 → T=5:00)
T=0:00 (Opening 3/4 Hero Frame): The player sees a lush emerald-green river valley with a detailed Ancient City Center on a cobblestone plaza, 5 Citizens standing ready, a dense forest grove and gleaming metallic ore vein within immediate screen view, an Ancient Ruin and Rare Resource visible just beyond the starting border, and a clear golden-hour sun casting soft shadows.
T=0:05–1:00 (Immediate Macro Rhythm): Selecting a Citizen flips the bottom-right 3×4 Context-Sensitive Command Card to Economic/Military buildings with clear hotkeys and hover tooltips. The player places Farms (with visible tilled wheat furrows), a Woodcutter's Camp against the forest, a University, and a Market. Citizens auto-assign on completion; an idle-citizen alert pulses cleanly if anyone stops working.
T=1:00–2:30 (Scouting, Ruins & Rare Resources): The starting Scout sweeps the fog, uncovering Ancient Ruins (instant Food/Timber/Wealth/Knowledge bursts scaled by Science) and Rare Resources (e.g., Silk, Spice, Silver). The player trains a Merchant at the Market and dispatches them to unpack on the Rare Resource for continuous trickle and an empire-wide buff.
T=2:30–4:00 (Classical Age & Second City): Researching Civic 1 + Commerce 1 unlocks the Classical Age (Age II). Advancing triggers an unmistakable brass fanfare, automatic global era upgrades (+HP/attack & architectural tier shift), and expands the City Limit to 2. The player founds a second city toward a contested Rare Resource, visibly pushing the glowing national border outward.
T=4:00–5:00 (First Combined-Arms Skirmish): Barracks + Stable/Factory produce a balanced Hoplite/Archer/Cavalry force led by a General (golden command aura + Forced March). Enemy raiders probing the border trigger the Under-Attack alert (Backspace jumps straight to the fight) and optional Town Alarm Bell (Shift+B) to garrison Citizens and turn the City Center into a firing stronghold.
1.2 Core Pillars & Systems Matrix
Economy, Borders & Attrition:
6 resources: Food, Timber, Metal, Oil (Age VI+), Wealth, Knowledge, bounded by a live Commerce Cap raised by Commerce techs, Markets, and Rare Resources.
Escalating Duplicate Costs on military buildings/units and Cities (preventing spam and rewarding balanced infrastructure).
City Growth (Small → Large → Major) driven by surrounding economic structures, expanding national borders and city HP.
National Territory & Attrition: Enemy units inside your borders suffer continuous attrition unless shielded by a Supply Wagon or General/Patriot supply aura.
8-Age Unit Counter Lines (Ages I–VIII):
Ages: I Ancient → II Classical → III Medieval → IV Gunpowder → V Enlightenment → VI Industrial → VII Modern → VIII Information.
Counter Triangle: Heavy Infantry (Hoplite → Pikeman → Rifleman → Assault Inf) beats Heavy Cavalry / Armor (Knight → Lancer → MBT); Heavy Cav / Armor crushes Light Infantry / Ranged (Archer → Musketeer → AT/Recon) & Siege; Light Infantry / Ranged kites and shreds Heavy Infantry; Siege / Artillery levels Buildings/Forts; SHORAD / SAM counters Air.
Specialists: General (command aura, Forced March, Entrench, Ambush), Patriot (unique government hero, auto-respawns at Senate), Spy (stealth, bribe, sabotage, counter-intel), Scout (high LOS, ruin bonuses, stealth detection), Merchant (unpacks on Rare Resources), Supply Wagon (negates attrition + heals with Versailles).
Wonders, Senate, Diplomacy & Victory Conditions:
14 Distinct Wonders (2 per Age from Age II to Age VIII), globally unique, max 1 per City, granting signature empire bonuses and Wonder Points.
Senate + 6 Governments in 3 era pairs: Classical (Despotism vs Republic), Gunpowder (Monarchy vs Democracy), Industrial (Socialism vs Capitalism) — bonuses stack across eras and grant the corresponding Patriot.
5 Victory Paths: Conquest, Capital Countdown (hold enemy capital), 70% Territory Control, Wonder Points Victory, and Armageddon Clock (nuclear deterrence / mutual defeat).
Visual Readability & Value Hierarchy (AoE IV Standard):
Ground (Low-Mid Value, Rich Hue): Deep emerald/forest-green meadows, damp riverbanks, subtle clover/moss micro-texture, smooth normal filtering (zero diagonal heightmap faceting, zero washed-out beige/olive clipping).
Architecture (Mid-High Value, Warm Materials): Crisp stone, timber, brick, and glass structures grounded on cobblestone plazas and dirt roads, with construction scaffolding and progressive damage smoke/fire.
Units (High Contrast, Instant Silhouette): Bold faction banners/shields/armor trim, clean ground contact shadows, subtle selection rings (never neon hoops), GPU-instanced crisp health bars, and readable 1:1 VAT animations.
2. Hard Engine Invariants & Test Contract Policy
Every Sprint MUST preserve these invariants (verified by python tools/gate_check.py and C++23 -DRON_SIM_NO_FLOAT=1):
Deterministic Fixed-Point Sim (src/sim/): Zero float/double, zero <cmath>, zero heap allocations during ticks.
POD & Alignment Contracts: SimState trivially copyable with unique object representations; sizeof(SimCommand) == 32, sizeof(PlayerEconState) == 256, sizeof(TechState) == 64, sizeof(StrategicState) == 64, offsetof(RenderSnapshot, entities) == 64.
GPU Binding Headroom: TEX <= 32 (currently 26/32 — 6 slots free), IMG <= 8 (currently 6/8 — 2 slots free).
VRAM Ledger Caps (src/render/vram_ledger.cpp, Total = 2304 MiB):
TrimTextures <= 64 MiB | TerrainTextures <= 64 MiB | VfxAtlas <= 32 MiB | UiAtlas <= 16 MiB
ModelGeometry <= 128 MiB | VatTextures <= 32 MiB | EntityBuffers <= 192 MiB | TerrainMaps <= 192 MiB
Test Contract Discipline:
Entity_Fog (tests/render/test_entity_draw.cpp:548: mean_luma <= 6.0f) MUST remain strictly passing.
test_minimap.cpp (unexplored RGB <= 12/255 at (400, 400)): Rather than breaking the test, Sprint 3 will preserve <= 12/255 on truly unexplored fog while giving explored-but-shrouded terrain rich dark-parchment cartographic readability and adding a starting scout/reveal radius + crisp bright borders/icons so the minimap never looks like a 95% black square in live play.
3. Sequenced Engineering Sprints (Sprints 1–8)
Dependency Chain (Why This Order)
Sprint 1 (Sim & Pathfinding Foundation) fixes correctness bugs and wires terrain/water navigation + GameDb first, so UI, Navy, and AI never build on broken simulation physics or hardcoded tables.
Sprint 2 (Interactive UI & Context Command Card) makes every unit, building, tech, government, diplomacy action, and skirmish option actually playable and testable by hand.
Sprint 3 (Terrain PBR, Biomes, Resources & Minimap) fixes the #1 visual complaint immediately (washed-out olive-tan hills, bare resources, dark minimap).
Sprint 4 (VAT Animation, 2048px VFX, GPU Marks/Bars & Full Audio) brings the world to life with working animations, battle VFX, crisp health bars, and complete audio feedback.
Sprint 5 (Hybrid .glb + Procedural Art & Era Progression) upgrades all 71+ models and adds Era visual tiers on top of the now-calibrated lighting and working VAT/VFX pipeline.
Sprint 6 (Deep RoN Macro: 14 Wonders, 6 Governments/Patriots, Rare Resources/Merchants, Ruins) builds rich historical gameplay on top of the interactive UI and GameDb.
Sprint 7 (Naval, Amphibious Transports, Air Sorties & Counter Matrix) leverages Sprint 1's water-domain flowfields and Sprint 5's ship/air models.
Sprint 8 (Terrain-Aware Strategic AI, Match Loop & 1080p/60FPS Polish) teaches the AI to play the complete, finalized game and locks down performance/determinism.
Sprint 1: Core Simulation Correctness, Flowfield/ORCA Navigation & GameDb Wiring
Goal: Eliminate every simulation correctness bug and wire the existing FlowfieldCache, step_orca_parallel, surface_grid, and GameDb into SimWorld::step_tick so land units respect water/cliffs, ships stay in water, and data tables come from game.dbbin.
Exact Scope & Repo Files:
src/sim/buildings_tech.cpp:
Fix tech_try_advance_age (lines 458–478): accept u8 player_id (or read player.player_id) and strictly filter buildings.owner_id[b] == player_id and entities.owner_id[d] == player_id so Age advances only buff the advancing player.
Fix garrison/ungarrison (building_garrison, building_ungarrison_all): add a fixed-size POD array u16 garrison_archetype[MAX_BUILDINGS][6] + u16 garrison_hp[MAX_BUILDINGS][6] in BuildingStore (maintaining 64B alignment) so ungarrisoned units respawn with their exact original archetype_id and HP instead of hardcoded 0 (Infantry).
Enforce coastal water-adjacency check on BuildingType::Dock placement using surface_grid_or_null (must border at least one Surface::Water cell within 24 m).
src/sim/sim_world.hpp & src/sim/sim_world.cpp:
Add non-POD runtime pointers FlowfieldCache* flowfield_, const u8* surface_grid_, and const GameDb* game_db_ to SimWorld (keeping SimState 100% pointer-free POD!).
Initialize FlowfieldCache from match_arena and expose SimWorld::set_surface_grid(std::span<const u8>) and SimWorld::set_game_db(const GameDb*).
Pass surface_grid_ into buildings_step_tick(...) (replacing nullptr) so territory rasterization and Dock checks see real coastlines.
Replace raw straight-line movement in SimWorld::step_tick with FlowfieldCache::acquire(..., domain) sampling (Land blocked by water/cliffs, Naval restricted to water, Air unrestricted) followed by step_orca_parallel(...) for smooth, clump-free local avoidance.
src/app/dominion_main.cpp:
Build the 512×512 surface_grid from the loaded terrain heightmap (y < 0.5m = Water, slope > 38° = Cliff, else Land) and pass it to world.set_surface_grid(...); load assets/compiled/game.dbbin via GameDb::load_file and bind it to world.set_game_db(...).
src/sim/buildings_tech.cpp & src/sim/combat_projectiles.cpp:
Read unit/building/tech costs, HP, speed, and weapon stats from GameDb when bound (falling back to compiled defaults for standalone unit tests).
VRAM / Binding Delta: 0 MiB VRAM, 0 TEX, 0 IMG.
Acceptance & Playtest Gate:
Automated: New tests in tests/test_gate25_29_game_systems.cpp verifying (a) P0 Age-up does NOT buff P1 units/buildings, (b) garrisoning a Cavalry/Citizen/General and ungarrisoning returns the exact same archetype & HP, (c) Land units path around a water channel instead of walking across it, (d) Naval units cannot enter land cells, (e) Dock placement fails inland and succeeds on coastline, (f) SimWorld hash determinism holds across 200 ticks with Flowfield + ORCA active.
Live Playtest: Drag-select 20 units and right-click across a bay—they route smoothly around the shoreline in formation without overlapping or walking on water.
Sprint 2: Context-Sensitive RTS Command Card & Interactive Modals (F2, F4, F10, TAB)
Goal: Make every single building, unit, tech, government, diplomacy treaty, and skirmish option reachable and playable through a responsive AoE IV / RoN HUD.
Exact Scope & Repo Files:
src/bridge/hud_audio.hpp & src/bridge/hud_audio.cpp:
Replace the static 12-slot build_command_card() (lines 593–631) with a Context-Sensitive Command Card driven by the primary selected entity (SelectionContext):
Citizen selected (Page 1 — Economy / Civic): City [C], Farm [F], Lumber [L], Mine [M], Oil Well [O], Market [K], University [U], Senate [S], Dock [D], Wonder [W], Next Page [Tab], Repair [R].
Citizen selected (Page 2 — Military): Barracks [B], Armor Factory [A], Airbase [I], Fort / Tower [T], Missile Silo [X], Back [Tab].
City Center selected: Citizen [K], Advance Age [G], Town Alarm [Shift+B], Upgrade City, Rally Point, Ungarrison [U].
Barracks selected: Heavy Inf [Q], Light Inf [W], Scout [E], General [R], Spy [T].
Armor Factory / Stable selected: Cavalry / MBT [Q], Light Armor / Recon [W], Artillery / Siege [E], Supply Wagon [R], SHORAD [T].
Dock selected: Fishing Boat [Q], Transport [W], Warship [E], Submarine [R].
Airbase selected: Fighter [Q], Bomber [W], Helo [E], UCAV [R], FPV Swarm [T].
Market selected: Caravan [Q], Merchant [W], Buy/Sell Food, Buy/Sell Timber, Buy/Sell Metal, Buy/Sell Oil.
Military Unit selected: 6 Combat Stances (Aggressive, Defensive, HoldGround, HoldFire, Raid, Raze), Formation Cycle, Guard VIP, Attack-Move, plus General/Spy/Patriot active abilities.
Add rich Hover Tooltip payload (CommandCardTooltip: title, hotkey, exact Food/Timber/Metal/Oil/Wealth/Knowledge costs, Age requirement, counter hint, and disabled reason like "REQUIRES AGE II").
src/render/hud_renderer.hpp & src/render/hud_renderer.cpp:
Render interactive hit-tested buttons, hover highlights, disabled greyed-out states, and anchored tooltip cards using crisp TEX_MSDF typography.
Render production queue icons + radial/bar progress timers on selected production buildings.
src/app/dominion_main.cpp:
Wire click + hotkey handling for all 4 modals:
F2 Diplomacy & Scoreboard: Clickable ALLY, PEACE, WAR, and SEND TRIBUTE (+100) buttons per rival player, dispatching SimCommand::SetDiplomacy / SendTribute.
F4 Senate Government Modal: Clickable era pairs (Despotism/Republic, Monarchy/Democracy, Socialism/Capitalism) with bonus descriptions and active Patriot readout.
F10 Skirmish Lobby Modal: Clickable selectors for Map Seed/Type, Player Count (2–4), AI Difficulty (Easy/Moderate/Tough/Tougher), Starting Age, Victory Rules, and LAUNCH NEW MATCH button that cleanly resets SimWorld + terrain/entities.
TAB Tech Tree Modal: Add the 4 Future Techs (16..19) in Age VIII (Artificial Intelligence, Global Prosperity, Missile Shield, World Government) with clickable research triggers.
VRAM / Binding Delta: 0 MiB VRAM, 0 TEX, 0 IMG.
Acceptance & Playtest Gate:
Automated: Unit tests in tests/test_gate25_29_game_systems.cpp validating context-card switching across all building/unit types, tooltip disable reasons, Future Tech 16..19 research, and interactive diplomacy/senate/lobby command dispatch.
Live Playtest: Without memorizing a single hidden key, a player can select a Citizen, build a Barracks/Market/Dock/Senate/ArmorFactory, train every unit class, declare war or ally in F2, pick a government in F4, research Future Techs in TAB, and restart a custom match in F10.
Sprint 3: Lush AoE/RoN Terrain PBR, 1024px Biomes, Rich Resource Clusters & Readable Minimap
Goal: Transform the visual first impression from sparse olive-tan hills and a pitch-black minimap into a vibrant, lush emerald AoE IV / Rise of Nations world.
Exact Scope & Repo Files:
assets/shaders/terrain.frag & assets/shaders/common/pbr_lite.glsl (or terrain lighting callsite in src/app/dominion_main.cpp):
Calibrate diffuse albedo energy (albedo / PBR_PI in terrain shading or calibrated sun_color/sky_i in dominion_main.cpp while keeping Lit_Programs, Shadow_*, and Tonemap_* render tests 100% green).
Shift playable grassland palette (2.5m..220m) from dry olive-tan to rich emerald/meadow green with multi-octave clover/moss/soil variation, damp darker riverbanks (2.0..6.0m), and bicubic/5-tap smooth heightmap normal filtering to eliminate diagonal 8 m grid facets.
Sharpen cobblestone city plazas, worn dirt roads connecting cities/mines, and golden furrowed wheat fields around Farms.
tools/texture_baker/terrain_tiles.py & tools/texture_baker/bake_textures.py:
Upgrade all 8 terrain texture layers (seabed, beach, grass, forest_floor, arid, tundra, rock, cliff) from low-frequency 512×512 to high-frequency 1024×1024 (BC1/BC5 mipmapped, ~16 MiB total—well inside the 64 MiB TerrainTextures cap) with crisp grass blades, pebbles, stratified rock, and rich normal relief.
src/app/dominion_main.cpp & src/bridge/sim_bridge.cpp:
Upgrade Resource Node visual clusters:
TIMBER: dense 10–14 tree harvestable stand with forest-floor undergrowth & stumps (not 3 lonely trees).
METAL: multi-boulder rocky outcrop with specular iron/copper veins (not 1 gray sphere).
OIL: dark bubbling seep / industrial wellhead pad.
Rare Resources (4..7): distinct visual props + floating world-space badges (SILK, SPICE, SILVER, DIAMONDS, TITANIUM, URANIUM) instead of generic res_relic labeled "RUINS".
assets/shaders/minimap_comp.frag & src/app/dominion_main.cpp:
Keep truly unexplored pixels strictly <= 12/255 (preserving tests/render/test_minimap.cpp:82–83 100% green!), while rendering explored-but-shrouded terrain as crisp muted topographic cartography (emerald land, deep sapphire water, bright gold/team borders, clear star icons for Cities, diamond markers for Rare Resources) and revealing a generous initial scouting radius around the starting Capital so the minimap is immediately informative at T=0:00.
VRAM / Binding Delta: TerrainTextures +12 MiB (~16 / 64 MiB); 0 TEX, 0 IMG.
Acceptance & Playtest Gate:
Automated: ron_render_tests.exe 93/93 PASS (including Minimap_Render, Entity_Fog, Lit_Programs, Shadow_*, Tonemap_*), bake_textures.py PASS, glslangValidator PASS.
Live Screenshot Gate: Hills read as lush emerald grass with zero diagonal grid facets; Timber looks like a real grove, Metal looks like an ore vein, Rare Resources show their true names, and the minimap shows clear geography, borders, and unit blips.
Sprint 4: VAT Animation State Machine Fix, 2048px VfxAtlas, GPU Marks/Bars & Full SfxMixer64
Goal: Fix broken unit animations, replace placeholder 256px VFX with the real 2048px atlas, activate GPU-instanced health bars/icons, and wire every silent audio event.
Exact Scope & Repo Files:
VAT Animation Fix:
assets/shaders/entity_common.glsl:93: fix clip 2 (Attack) loop from 1u to 0u to match src/render/entity_types.hpp:26.
src/sim/entity_soa.hpp / src/bridge/sim_bridge.cpp: track per-entity prev_clip and clip_start_tick inside SimBridge (zero SimState layout risk!) so out.anim_t = (current_tick - clip_start_tick) * DT_S resets cleanly to 0.0f on every state transition (Idle → Move → Attack → Die). Dying units now play their full 12-frame fall animation before fading/despawning instead of snapping to the final frame.
Real 2048×2048 VfxAtlas & World Life VFX:
src/render/vfx_atlas.hpp & src/render/vfx_atlas.cpp: load the pre-baked 2048×2048 BC3 vfx_atlas from .tex26 (using ~5.3 MiB of the 32 MiB VfxAtlas cap) with clean fallback to procedural only in headless unit tests lacking .tex26.
src/render/particle_system.cpp & src/bridge/sim_bridge.cpp: emit construction dust/sparks on incomplete buildings, rising dark smoke & ember fire on damaged buildings (HP < 50%), muzzle flashes, arrow/shell tracers, impact explosions, ship water wakes, and Age VIII nuclear mushroom cloud.
GPU Marks, Health Bars & Icons (MarksCull, IconDraw, BarDraw):
src/render/shader_library.cpp & src/render/marks_renderer.cpp: replace the unused placeholder entries for MarksCull, IconDraw, and BarDraw with real GPU-instanced world-space health bars (shown for damaged or selected units/buildings), veteran/general star icons, and crisp grounded selection decals (replacing giant neon circles).
Complete SfxMixer64 Audio Wiring:
src/bridge/sim_bridge.cpp & src/bridge/hud_audio.cpp: emit and synthesize crisp procedural audio cues for all 6 previously dead SimEventType cases (UnitSpawned, UnitDestroyed, CraterCreated, TownAlarm bell chime, DiplomacyChanged fanfare/horn, SpyAction stealth sting) with spatial stereo panning and polyphony throttling.
VRAM / Binding Delta: VfxAtlas +2.7 MiB (~5.4 / 32 MiB); 0 TEX, 0 IMG (reuses TEX_VFX_ATLAS slot 23).
Acceptance & Playtest Gate:
Automated: Render test verifying VAT clip transitions start at anim_t == 0 and clip 2/3 non-looping frames advance cleanly; Marks_Render / Particles_Render / ron_render_tests.exe 100% PASS; SfxMixer64 unit test verifying non-zero PCM output for all 12 SimEventType cases.
Live Playtest: Units swing weapons cleanly on attack and play full death animations; damaged buildings billow smoke and fire; crisp health bars appear above damaged/selected units; Town Alarm rings a bell and unit births/deaths/craters play distinct stereo SFX.
Sprint 5: Art Overhaul — Hybrid .glb + Procedural Kitbash Pipeline & Era Visual Progression
Goal: Replace boxy prims.py placeholders with crisp, readable 2026-grade RTS models and give buildings/units true visual progression across Ages I–VIII. (Full asset strategy in Section 4.)
Exact Scope & Repo Files:
tools/model_baker/import_glb.py:
Enhance the existing zero-dependency glTF 2.0 importer to support PBR baseColorFactor → vertex color + trim material ID mapping, team-color material naming (mat_team* → OWNER_MASK channel), automatic LOD1/LOD2 simplification, grounding/pivot normalization, and optional .json hardpoint sidecars (muzzles, smoke stacks, banner poles).
assets/custom_glb/ + tools/model_baker/gen_building.py, gen_ground.py, gen_humanoid.py, gen_props.py, gen_naval.py, gen_air.py:
Upgrade all 71 baseline models + add Era tier variants (_ancient, _gunpowder, _modern) for key buildings (Barracks, Market, University, Fort, Farm, House, Dock) and distinct unit silhouettes per era (Hoplite/Pikeman/Musketeer/Rifleman/Assault; Chariot/Knight/Lancer/Tank/MBT; Catapult/Cannon/Howitzer/MLRS).
Upgrade construction visuals: render a wooden/steel scaffolding mesh around buildings with build_progress < 100% that rises with progress.
src/bridge/sim_bridge.cpp:
Map (BuildingType, owner_age) and (archetype_id, owner_age) to the appropriate era model_id so advancing from Ancient → Gunpowder → Modern visibly transforms your cities and armies in real time.
VRAM / Binding Delta: ModelGeometry ~28–38 MiB (cap 128 MiB); VatTextures ~14–18 MiB (cap 32 MiB); 0 TEX, 0 IMG.
Acceptance & Playtest Gate:
Automated: python tools/model_baker/bake_models.py --no-preview 7/7 checks PASS (triangle counts, grounding, bounding boxes, VAT row bounds, VRAM budget); ron_render_tests.exe PASS.
Live Screenshot Gate: Every unit class is immediately distinguishable at default RTS zoom by silhouette alone; advancing Ages visibly upgrades building architecture and unit gear; unfinished buildings display rising scaffolding.
Sprint 6: Deep Rise of Nations Macro — 14 Wonders, 6 Governments + Patriots, Merchants & Ruins
Goal: Deliver the signature strategic depth of Rise of Nations: Extended Edition.
Exact Scope & Repo Files:
14 Distinct National Wonders (src/sim/buildings_tech.hpp/.cpp, src/sim/economy_territory.hpp/.cpp):
Add enum class WonderType : u8 (14 authentic Wonders across Ages II–VIII):
Pyramids (Age II: +20% Food, +1 City Limit, +50 Food/Timber cap)
Colossus (Age II: +50 Pop Cap, +30% Wealth, +50 Commerce Cap)
Hanging Gardens (Age II: +50 Knowledge, -20% tech cost)
Terra Cotta Army (Age III: free Light Infantry every 30 s)
Porcelain Tower (Age III: +200% Rare Resource income, passive rare buffs in borders)
Versailles (Age IV: Supply Wagons heal nearby armies, -50% Library tech cost)
Angkor Wat (Age IV: +50% Metal, -25% military unit cost)
Taj Mahal (Age V: +100% Building HP, +100% Wealth, border push)
Statue of Liberty (Age VI: instant free unit upgrades, zero attrition)
Eiffel Tower (Age VI: +200% Oil, +6 border radius, +50% Fort range)
Kremlin (Age VII: +200% enemy attrition, free Spy)
Pentagon (Age VII: +33% Air/Ground build speed, +20% combat armor)
Space Program (Age VIII: reveals entire map, +50% Air/Missile damage)
Super Collider (Age VIII: instant tech research, -50% Market spread)
Enforce global uniqueness (race to build; losing builder refunded 50% and cancelled), max 1 Wonder per City, and Wonder Points accumulation toward Wonder Victory.
Senate + 6 Governments + Auto-Respawning Patriots (src/sim/buildings_tech.cpp, src/sim/combat_projectiles.cpp):
Implement all 6 authentic RoN governments with stacking bonuses and unique ARCHETYPE_PATRIOT auras:
Despotism (-15% Mil tech & Barracks cost; The Despot: supply + LOS + plunder) vs Republic (+50 Commerce Cap; The Senator: healing + building defense + bribe resist).
Monarchy (-20% Stable/Armor cost & build time; The King: supply + siege + mounted combat) vs Democracy (-20% non-Library techs; The President: production speed + healing).
Socialism (-20% Factory/Airbase/Dock cost & time; The Comrade: supply + combat + fast city assimilation) vs Capitalism (+100 Oil/min + 500 Oil; The CEO: armor + range + healing).
Auto-respawn the player's single Patriot at the Senate 45 s after death.
Rare Resources + Merchants & Scout Ruins (src/sim/economy_territory.cpp, src/sim/sim_world.cpp):
Add ARCHETYPE_MERCHANT (trained at Market; moves to a Rare Resource, unpacks into a trading post, and streams resource trickle + unique empire bonus like Silver -15% Age-up cost, Peacocks +10% Pop Cap, Salt -15% Barracks cost, Citrus ship healing).
Restrict Ancient Ruins pickup to Scouts & Citizens, granting randomized deterministic resource bursts (tick_rng) scaled by Science tech tier, with floating text popup ("+120 FOOD FROM RUINS").
VRAM / Binding Delta: 0 MiB VRAM (uses Sprint 5 Wonder/Merchant models), 0 TEX, 0 IMG.
Acceptance & Playtest Gate:
Automated: Unit tests covering all 14 Wonders (global uniqueness + bonus math + Wonder Points victory), all 6 Governments + Patriot respawn, Merchant unpack/raid interruption, and Scout Ruin Science scaling.
Live Playtest: Build the Senate, choose Republic → Democracy → Capitalism, deploy your Patriot, send a Merchant to unpack on Silver, race the AI to complete the Pyramids, and watch Wonder Points tick up on the HUD.
Sprint 7: Naval Warfare, Amphibious Transports, Air Sorties & Combined-Arms Matrix
Goal: Make sea and air power genuine, decisive strategic theaters alongside ground combined arms.
Exact Scope & Repo Files:
Naval & Amphibious System (src/sim/sim_world.cpp, src/sim/buildings_tech.cpp, src/sim/combat_projectiles.cpp):
Implement Fishing Boat (gathers Food from coastal fish shoals), Naval Transport (load up to 8 ground units near shoreline via Embark, navigate ocean via MovementDomain::Naval flowfield, Disembark onto enemy beaches), Warship line (Galley → Galleon → Ironclad → Destroyer → Carrier), and Submarine (stealth unless near Destroyer/Scout/Radar, high anti-ship torpedo damage).
Air Sortie & Air-Defense Loop (src/sim/combat_projectiles.cpp, src/sim/buildings_tech.cpp):
Implement Airbase capacity (4–6 aircraft per Airbase), sortie-to-target → strike → return-to-rearm cycle, Fighter air-superiority intercept aura, Bomber cratering & building damage, Helo anti-armor hover, and SHORAD/SAM/Radar interception.
Combined-Arms Counter Multipliers (src/sim/combat_projectiles.cpp):
Formalize the full 10×10 UnitClass damage multiplier table (driven from GameDb in Sprint 1) so Heavy Inf vs Cav (1.6x), Cav vs Light Inf/Siege (1.5x), Light Inf vs Heavy Inf (1.45x), Siege vs Buildings (2.5x), AA vs Air (2.2x), and Sub vs Capital Ship (2.0x) reward real combined-arms armies over single-unit blobs.
VRAM / Binding Delta: 0 MiB VRAM, 0 TEX, 0 IMG.
Acceptance & Playtest Gate:
Automated: Unit tests for Fishing Boat gather, Transport embark → cross water → disembark, Submarine stealth/detection, Fighter vs Bomber intercept, and all primary counter-triangle multipliers.
Live Playtest: Build a Dock on the coast, load 6 Hoplites + a General into a Transport, land them behind an enemy city across the bay, and call in Age VII Fighters/Bombers from an Airbase.
Sprint 8: Terrain-Aware Strategic AI, Full Match Loop & 1080p/60FPS Release Polish
Goal: Turn the AI into a fun, credible opponent that plays the entire game, and verify rock-solid 60+ FPS performance and determinism.
Exact Scope & Repo Files:
src/sim/strategic_ai.hpp & src/sim/strategic_ai.cpp:
Terrain- & Resource-Aware Placement: Scan surface_grid and ResourceNodeStore to place Farms around Cities (up to 5 per City, removing the 2–3 cap), Lumber Camps adjacent to Timber stands, Mines on Metal veins, Oil Wells on Oil, Docks on coastal water cells, and Forts on border chokepoints facing enemies.
Full RoN Macro & Micro: Teach AI to train Scouts (sweep Ruins), Merchants (claim Rare Resources), Caravans, Senate Governments + Patriots, race for Wonders, build Naval fleets + amphibious raids on water maps, deploy Airbases/sorties in Age VI+, react to attacks with Town Alarm & counter-composition, and respond to player Diplomacy (F2 tribute/alliance/war).
4 Calibrated Difficulty Tiers: Easy (relaxed APM, no raids), Moderate (balanced macro), Tough (strong counter-building, Wonder racing), Tougher (aggressive multi-front raids + full combined arms).
Performance, VRAM & Determinism Audit (src/app/dominion_main.cpp, tests/):
Add a 4-player 20-minute headless determinism soak test (SimWorld hash equality across two independent runs + < 10 ms LZ4 snapshot save/load).
Profile GPU frame times (gpu_timer.cpp) on a 1,500-unit + 2,200-tree skirmish to verify <= 16.6 ms (60+ FPS @ 1080p on RTX 3050 6 GB) and confirm every VRAM category stays comfortably below its cap.
VRAM / Binding Delta: 0 MiB VRAM, 0 TEX, 0 IMG.
Acceptance & Playtest Gate:
Automated: Full python tools/gate_check.py 100% PASS (Debug + Release + all ron_tests + all ron_render_tests + soak test).
Live Playtest: Play a complete 20-minute match from Ancient Age to Modern/Information Age against Moderate and Tough AI—AI expands to 3–4 cities, builds proper Farms/Mines/Docks, contests Rare Resources, builds a Wonder, and launches combined-arms assaults at 60+ FPS.
4. Art & .glb Asset Strategy (Procedural Kitbash vs. CC0 .glb)
Recommendation: Hybrid Pipeline (Curated CC0 .glb Primary + High-Detail Procedural Kitbash Fallback)
A pure prims.py approach hits an aesthetic ceiling fast (buildings and vehicles still read as primitive blocks), while a pure external-.glb-only pipeline breaks clean offline builds and complicates VAT-rigged humanoids. The Hybrid Pipeline gets the best of both worlds using the engine's already-built tools/model_baker/import_glb.py:
Asset Category
Recommended Pipeline
Rationale
Hero Buildings & 14 Wonders (CityCenter, Barracks, Market, Fort, Senate, Dock, Wonders)
Curated CC0 .glb (Kenney Fantasy Town / Castle / City / Industrial + Quaternius Medieval / Modern CC0 packs) via assets/custom_glb/<model_id>.glb, with upgraded procedural kitbash fallback if .glb absent
Instant architectural silhouettes (pitched roofs, arches, domes, spires, docks, cranes) with zero manual vertex math.
Vehicles, Ships & Aircraft (Tanks, Artillery, Galleon, Destroyer, Carrier, Biplane, Jet, Bomber)
Curated CC0 .glb (Quaternius / Kenney / PolyPizza CC0 low-poly military/naval/air) normalized by import_glb.py
Crisp turrets, wings, hulls, and propellers that read immediately at 1080p RTS zoom.
Foliage, Rocks & Resource Nodes (Oak, Pine, Palm, Ore Vein, Rare Resources)
Upgraded Procedural Kitbash (layered organic canopy clusters, tapered bark trunks, faceted ore veins) or lightweight CC0 .glb
High batching efficiency for 2,200+ instanced trees with controlled polycount (<= 350 tris at LOD0, <= 80 at LOD2).
VAT-Animated Humanoids & Cavalry (Citizen, Infantry, Archer, Knight, General, Patriot, Merchant, Scout)
Upgraded Procedural Rigged Kitbash (gen_humanoid.py + rig.py + vat.py)
Keeps deterministic 4-clip VAT baking (Idle/Move/Attack/Die) 100% aligned with entity_draw.vert without requiring complex glTF skeletal skinning retargeting. Add distinct helmets, shields, capes, spears/rifles, and banners per Era.
Required import_glb.py Upgrades (Sprint 5)
Material & Team-Color Mapping: Read glTF pbrMetallicRoughness.baseColorFactor and material names (*team*, *banner*, *flag*) to write vertex colors + OWNER_MASK so imported .glb assets automatically adopt faction colors in entity_draw.frag.
Automatic LOD Chain: Generate 3 LODs per imported .glb (LOD0 100%, LOD1 45%, LOD2 18% via quadric/grid vertex clustering) so distant armies and cities stay ultra-fast.
Hardpoint Sidecar Support: Optional assets/custom_glb/<model_id>.json specifying muzzle/chimney/smoke/banner anchor offsets.
VRAM & Performance Budget Proof (RTX 3050 6 GB @ 1080p, 60+ FPS)
Model Geometry (ModelGeometry cap = 128 MiB):
Target catalog: ~135 models (71 baseline + ~30 Era building/unit variants + 14 Wonders + 20 props/resources/transports).
Average budget: ~1,400 tris (LOD0) + ~600 (LOD1) + ~250 (LOD2) ≈ 2,250 tris / ~1,800 vertices per model × 28 bytes/vtx + indices ≈ ~64 KB/model.
Total Geometry: 135 × ~64 KB ≈ ~8.6 MiB (even at 4× higher hero detail on Wonders/Cities, < 35 MiB — less than 28% of the 128 MiB cap!).
VAT Textures (VatTextures cap = 32 MiB):
~35 animated humanoid/cavalry/animal models × 44 frames × ~180 verts × RGBA16F ≈ ~16 MiB (50% of cap).
Textures (TerrainTextures <= 64 MiB, TrimTextures <= 64 MiB, VfxAtlas <= 32 MiB):
8 × 1024×1024 BC1/BC5 terrain layers (albedo + normal + RH + mips) ≈ ~16 MiB / 64 MiB.
2048×2048 BC3 vfx_atlas (4 mips) ≈ ~5.3 MiB / 32 MiB.
Draw Calls & Frame Time:
All entities use GPU-driven indirect instancing (SSBO_INSTANCES + SSBO_INDIRECT); even with 1,500 active units + 2,200 trees + 200 buildings, total draw calls remain < 40 per pass, comfortably holding 60–120 FPS @ 1080p on an RTX 3050 6 GB.
5. Summary Sprint Tracker
Sprint
Focus
Primary Player-Facing Outcome
Key Automated Gate
1
Sim Correctness, Flowfield/ORCA, GameDb
Bug-free Age-ups & garrisoning; units path around water/cliffs; data-driven stats
SimWorld determinism + pathing + garrison tests
2
Context Command Card & Interactive Modals
Every unit/building/tech/government/treaty/lobby setting playable via UI
Command card + modal dispatch + Future Tech tests
3
Lush Terrain PBR, 1024px Biomes, Resources, Minimap
Emerald AoE/RoN meadows, rich groves/ore veins, readable minimap
ron_render_tests 93/93 + bake_textures
4
VAT Fix, 2048px VfxAtlas, GPU Bars, Full Audio
Crisp animations, smoke/fire/tracers, world health bars, complete SFX
VAT transition + Marks + SfxMixer64 tests
5
Hybrid .glb/Kitbash Art & Era Visuals
Distinct silhouettes & Ancient→Gunpowder→Modern architecture
bake_models 7/7 + VRAM cap audit
6
14 Wonders, 6 Governments/Patriots, Merchants, Ruins
Full Rise of Nations strategic macro depth
Wonders, Senate, Patriot, Merchant, Ruin tests
7
Naval, Amphibious Transports, Air & Counters
True land/sea/air combined-arms warfare
Transport embark/disembark, Sub, Air, Counter tests
8
Terrain-Aware AI, Match Loop & 60 FPS Polish
Smart, fun 4-tier AI & verified 1080p/60 FPS release candidate
Full gate_check.py + 20-min determinism soak