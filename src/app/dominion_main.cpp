#include "render/gpu_preference.hpp"
#include "render/gl_context.hpp"
#include "render/gl_state.hpp"
#include "render/vram_ledger.hpp"
#include "render/shader_library.hpp"
#include "render/render_target.hpp"
#include "render/persistent_ring.hpp"
#include "render/frame_uniforms.hpp"
#include "render/frame_fill.hpp"
#include "render/gpu_timer.hpp"
#include "render/gl_bindings.hpp"
#include "render/camera_rts.hpp"
#include "render/height_sampler.hpp"
#include "render/terrain_quadtree.hpp"
#include "render/terrain_source.hpp"
#include "render/terrain_renderer.hpp"
#include "render/world_overlays.hpp"
#include "render/minimap_renderer.hpp"
#include "render/territory_map.hpp"
#include "render/overlay_types.hpp"
#include "render/minimap_cpu.hpp"
#include "render/entity_assets.hpp"
#include "render/entity_renderer.hpp"
#include "render/lighting_system.hpp"
#include "render/particle_system.hpp"
#include "render/postfx_system.hpp"
#include "render/hud_renderer.hpp"
#include "render/ui_source.hpp"
#include "render/ui_atlas.hpp"
#include "render/marks_renderer.hpp"

#include "assets/theatre_data.hpp"
#include "assets/texture_data.hpp"

#include "sim/sim_world.hpp"
#include "sim/strategic_ai.hpp"
#include "sim/warfare_fow.hpp"
#include "bridge/sim_bridge.hpp"
#include "bridge/step_accumulator.hpp"
#include "app/app_state.hpp"
#include "app/ui_modals.hpp"
#include "app/hud_catalog.hpp"
#include "app/command_executor.hpp"
#include "app/match_setup.hpp"
#include "app/ui_modal_input.hpp"
#include "app/sim_session.hpp"
#include "app/ui_modal_draw.hpp"
#include "bridge/hud_audio.hpp"
#include "bridge/replay_save.hpp"
#include "bridge/campaign_ctw.hpp"

#include "core/arena.hpp"
#include "core/job_system.hpp"
#include "core/assert_log.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

RON_EXPORT_GPU_PREFERENCE()

using namespace ron;
using namespace ron::render;
using namespace ron::app;

#ifndef RON_SOURCE_DIR
#define RON_SOURCE_DIR "."
#endif

static const char* find_asset_path(const char* rel_path) {
    static char buf[512];
    const char* prefixes[] = { RON_SOURCE_DIR "/", "", "../", "../../" };
    for (const char* p : prefixes) {
        std::snprintf(buf, sizeof(buf), "%s%s", p, rel_path);
        FILE* f = std::fopen(buf, "rb");
        if (f) { std::fclose(f); return buf; }
    }
    std::snprintf(buf, sizeof(buf), "%s/%s", RON_SOURCE_DIR, rel_path);
    return buf;
}

static bool pt_in_rect(float px, float py, float x, float y, float w, float h) {
    return px >= x && px <= (x + w) && py >= y && py <= (y + h);
}

static void stamp_world_decals(WorldOverlays& overlays, const bridge::RenderSnapshot& snap) {
    // Cobblestone plazas under CityCenters/Markets, golden furrowed wheat fields under Farms,
    // packed-dirt trade/approach roads to mines/camps/resource nodes, and dark oil seep pads
    for (u32 b = 0u; b < snap.building_count; ++b) {
        const auto& rb = snap.buildings[b];
        const auto bt = static_cast<BuildingType>(rb.type_id);
        if (bt == BuildingType::CityCenter) {
            overlays.stamp_city_plaza(rb.x, rb.z, 30.0f, 0.94f);
        } else if (bt == BuildingType::Market) {
            overlays.stamp_city_plaza(rb.x, rb.z, 18.0f, 0.88f);
        } else if (bt == BuildingType::Farm) {
            overlays.stamp_farm_plot(rb.x, rb.z, 18.0f, 0.94f);
        } else if (bt == BuildingType::Barracks || bt == BuildingType::Fort) {
            overlays.stamp_city_plaza(rb.x, rb.z, 14.0f, 0.80f);
        } else if (bt == BuildingType::Mine || bt == BuildingType::LumberCamp || bt == BuildingType::OilWell) {
            overlays.stamp_city_plaza(rb.x, rb.z, 10.5f, 0.52f);
        }
    }
    u32 oil_seq = 9000u;
    for (u32 r = 0u; r < snap.resource_node_count; ++r) {
        const auto& rn = snap.resource_nodes[r];
        if (rn.amount == 0u) continue;
        if (rn.kind == static_cast<u8>(ResourceNodeKind::OilField)) {
            overlays.stamp_city_plaza(rn.x, rn.z, 10.5f, 0.44f);
            (void)overlays.craters().enqueue(CraterSplat{
                rn.x, rn.z, 8.0f, 0.35f, 0.92f, 1.10f, oil_seq++, 0u });
        }
    }
    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        float cx = 0.0f, cz = 0.0f;
        bool has_city = false;
        for (u32 b = 0u; b < snap.building_count; ++b) {
            if (snap.buildings[b].player_id == pid && static_cast<BuildingType>(snap.buildings[b].type_id) == BuildingType::CityCenter) {
                cx = snap.buildings[b].x;
                cz = snap.buildings[b].z;
                has_city = true;
                break;
            }
        }
        if (!has_city) continue;
        for (u32 b = 0u; b < snap.building_count; ++b) {
            if (snap.buildings[b].player_id != pid) continue;
            const auto bt = static_cast<BuildingType>(snap.buildings[b].type_id);
            const float bx = snap.buildings[b].x;
            const float bz = snap.buildings[b].z;
            if (bt == BuildingType::Market || bt == BuildingType::Barracks || bt == BuildingType::University) {
                overlays.stamp_road_segment(cx, cz, bx, bz, 6.5f, 0.84f);
            } else if (bt == BuildingType::Mine || bt == BuildingType::LumberCamp || bt == BuildingType::OilWell) {
                overlays.stamp_road_segment(cx, cz, bx, bz, 5.2f, 0.54f);
            }
        }
        for (u32 r = 0u; r < snap.resource_node_count; ++r) {
            if (snap.resource_nodes[r].amount == 0u) continue;
            const float dx = snap.resource_nodes[r].x - cx;
            const float dz = snap.resource_nodes[r].z - cz;
            if (dx * dx + dz * dz <= 185.0f * 185.0f) {
                overlays.stamp_road_segment(cx, cz, snap.resource_nodes[r].x, snap.resource_nodes[r].z, 4.8f, 0.52f);
            }
        }
    }
}

static void reveal_initial_capital(WorldOverlays& overlays, float cx, float cz) {
    // Generous T=0:00 scouting reveal around Player 0's Capital so minimap is immediately readable on frame 1
    overlays.fog().begin_frame();
    overlays.fog().reveal_circle(cx, cz, 460.0f);
    overlays.fog().commit();
    overlays.fog_gpu().snap();
}

static void map_archetype_to_visual(u32 arch, u8 player_age, u32& out_model, float& out_scale, u8 wonder_variant = 0u) noexcept {
    const bridge::VisualModelMapping m = bridge::map_archetype_era_visual(arch, player_age, wonder_variant);
    out_model = m.model_id;
    out_scale = m.scale;
}

static bool match_slot_scancode(SDL_Scancode sc, bool shift_held, const char* hk) noexcept {
    if (!hk || hk[0] == '\0') return false;
    // Plain WASD is reserved for camera panning; Shift+W/A/S/D triggers WASD context slots cleanly.
    const bool is_wasd = (sc == SDL_SCANCODE_W || sc == SDL_SCANCODE_A || sc == SDL_SCANCODE_S || sc == SDL_SCANCODE_D);
    if (is_wasd && !shift_held) return false;

    if (std::strcmp(hk, "Sh+B") == 0) return shift_held && sc == SDL_SCANCODE_B;
    if (std::strcmp(hk, "Sh+E") == 0) return shift_held && sc == SDL_SCANCODE_E;
    if (std::strcmp(hk, "Sh+G") == 0) return shift_held && sc == SDL_SCANCODE_G;
    if (std::strcmp(hk, "Sh+H") == 0) return shift_held && sc == SDL_SCANCODE_H;
    if (std::strcmp(hk, "Sh+F") == 0) return shift_held && sc == SDL_SCANCODE_F;
    if (std::strcmp(hk, "Sh+R") == 0) return shift_held && sc == SDL_SCANCODE_R;
    if (std::strcmp(hk, "Sh+Z") == 0) return shift_held && sc == SDL_SCANCODE_Z;
    if (std::strcmp(hk, "Sh+V") == 0) return shift_held && sc == SDL_SCANCODE_V;
    if (std::strcmp(hk, "Tab") == 0)  return sc == SDL_SCANCODE_TAB;
    if (std::strcmp(hk, "F2") == 0)   return sc == SDL_SCANCODE_F2;
    if (std::strcmp(hk, "F4") == 0)   return sc == SDL_SCANCODE_F4;
    if (std::strcmp(hk, "F10") == 0)  return sc == SDL_SCANCODE_F10;
    if (std::strcmp(hk, ".") == 0)    return sc == SDL_SCANCODE_PERIOD;
    if (std::strcmp(hk, "Home") == 0) return sc == SDL_SCANCODE_HOME;

    if (hk[1] == '\0') {
        const char ch = hk[0];
        if (ch >= 'A' && ch <= 'Z') {
            const SDL_Scancode target = static_cast<SDL_Scancode>(SDL_SCANCODE_A + (ch - 'A'));
            if (sc != target) return false;
            return is_wasd ? shift_held : !shift_held;
        }
    }
    return false;
}

int main(int argc, char** argv) {
    u32 width = 1280u, height = 720u;
    int num_players = 4;
    int player_nation = 0;
    bool autoplay_flag = false;
    u64 seed = 2026001ull;
    bool fullscreen = false;
    u64 frames_limit = 0u;
    std::string record_replay_path;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--players" && i + 1 < argc) num_players = std::clamp(std::atoi(argv[++i]), 2, 8);
        else if (arg == "--nation" && i + 1 < argc) player_nation = std::clamp(std::atoi(argv[++i]), 0, K_NUM_NATIONS - 1);
        else if (arg == "--autoplay") autoplay_flag = true;
        else if (arg == "--seed" && i + 1 < argc) seed = static_cast<u64>(std::strtoull(argv[++i], nullptr, 10));
        else if (arg == "--fullscreen") fullscreen = true;
        else if (arg == "--frames" && i + 1 < argc) frames_limit = static_cast<u64>(std::strtoull(argv[++i], nullptr, 10));
        else if (arg == "--record-replay" && i + 1 < argc) record_replay_path = argv[++i];
    }

    EngineMemory engine_mem;
    if (!engine_mem.init_all(4).is_ok()) {
        RON_LOG_ERROR("Failed to initialize EngineMemory");
        return 1;
    }
    JobSystem job_sys;
    if (!job_sys.init(4, &engine_mem).is_ok()) {
        RON_LOG_ERROR("Failed to initialize JobSystem");
        engine_mem.shutdown_all();
        return 1;
    }

    GlContextDesc desc{};
    desc.width = static_cast<int>(width);
    desc.height = static_cast<int>(height);
    desc.title = "DOMINION 2026";
    desc.fullscreen_borderless = fullscreen;
    desc.swap_interval = 1;
#if defined(RON_DEBUG) && RON_DEBUG
    desc.debug = true;
#endif
    GlContext ctx;
    if (!ctx.create(desc)) {
        RON_LOG_ERROR("Failed to initialize GlContext");
        job_sys.shutdown();
        engine_mem.shutdown_all();
        return 2;
    }
    gl_state_init();

    VramLedger ledger;
    ShaderLibrary shader_lib;
    std::string shader_log;
    const std::string shaders_dir = find_asset_path("assets/shaders");
    if (!shader_lib.init(disk_file_reader, const_cast<char*>(shaders_dir.c_str()), shader_log)) {
        RON_LOG_ERROR("ShaderLibrary init failed:\n%s", shader_log.c_str());
        return 3;
    }

    MemoryArena arena_thtr, arena_tex;
    if (!arena_thtr.init(MiB(32), MiB(1), "game_thtr").is_ok() ||
        !arena_tex.init(MiB(96), MiB(1), "game_tex").is_ok()) {
        RON_LOG_ERROR("Failed to init asset arenas");
        return 4;
    }

    assets::TheatreData theatre;
    const std::string thtr_path = find_asset_path("assets/compiled/theatres/continent_2026.thtr");
    if (!theatre.load_file(thtr_path.c_str(), arena_thtr).is_ok() || !theatre.is_valid()) {
        RON_LOG_ERROR("Failed to load theatre: %s", thtr_path.c_str());
        return 4;
    }
    assets::TextureData tex26;
    const std::string tex_path = find_asset_path("assets/compiled/textures/textures_2026.tex26");
    if (tex26.load_file(tex_path.c_str(), arena_tex) != assets::TextureError::Ok || !tex26.is_valid()) {
        RON_LOG_ERROR("Failed to load textures: %s", tex_path.c_str());
        return 4;
    }
    const std::string mod_path = find_asset_path("assets/compiled/models/models_2026.mdbin");

    TerrainSource tsource;
    if (!terrain_source_from(theatre, tsource)) return 5;
    HeightSampler sampler;
    sampler.init(tsource.height, tsource.height_n);
    TerrainQuadtree quadtree;
    if (!quadtree.build(sampler)) return 5;

    TerrainRenderer terrain_renderer;
    if (!terrain_renderer.init(ledger, tsource, tex26, sampler, quadtree)) return 5;
    terrain_renderer.set_shaders(&shader_lib);

    WorldOverlays overlays;
    if (!overlays.init(ledger, {}, &shader_lib)) return 5;
    overlays.ubo().fog_unexplored = 1.0f; // Live atmospheric unexplored fog (tests leave 0.0)
    terrain_renderer.set_overlays(&overlays);

    MinimapRenderer minimap;
    if (!minimap.init(ledger, overlays, &shader_lib)) return 5;
    minimap.bake_base(sampler);

    EntityAssets entity_assets;
    EntityRenderer entity_renderer;
    if (!entity_assets.init(ledger, mod_path.c_str(), tex_path.c_str())) return 5;
    if (!entity_renderer.init(ledger, entity_assets, &shader_lib)) return 5;
    entity_renderer.set_overlays(&overlays);
    entity_renderer.set_frustum_margin(ENTITY_FRUSTUM_MARGIN);

    LightingSystem lighting;
    if (!lighting.init(ledger, shader_lib)) return 5;
    terrain_renderer.set_lighting(&lighting);
    entity_renderer.set_lighting(&lighting);

    RenderTarget hdr_target;
    if (!hdr_target.create(ledger, VramCat::HdrTargets, VramCat::DepthTargets,
                           "scene_hdr", width, height, TexFmt::RGBA16F, true)) return 5;

    GLint ssbo_align = 0, ubo_align = 0;
    glGetIntegerv(GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT, &ssbo_align);
    glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &ubo_align);

    assets::TextureData vfx_tex26;
    const assets::TextureData* vfx_tex26_ptr = nullptr;
    if (vfx_tex26.load_file(tex_path.c_str(), engine_mem.permanent) == assets::TextureError::Ok && vfx_tex26.is_valid()) {
        vfx_tex26_ptr = &vfx_tex26;
    }

    ParticleSystem particles;
    if (!particles.init(ledger, static_cast<u32>(ssbo_align), static_cast<u32>(ubo_align), vfx_tex26_ptr)) return 5;

    PostFxSystem postfx;
    if (!postfx.init(ledger, width, height)) return 5;
    postfx.set_params(1.06f, 0.18f, 1.0f, 0.5f, 1.0f,
                      TONEMAP_FLAG_BLOOM | TONEMAP_FLAG_ACES | TONEMAP_FLAG_DITHER | TONEMAP_FLAG_FXAA, 1.0f);

    UiSource ui_source;
    UiAtlas ui_atlas;
    MarksRenderer marks_renderer;
    bool marks_ready = false;
    HudRenderer hud_gfx;
    if (!hud_gfx.init(ledger)) return 5;
    if (ui_source.init(tex_path.c_str()) && ui_atlas.init(ledger, ui_source)) {
        hud_gfx.set_msdf_atlas(ui_atlas.texture_id());
        const std::string ui_icons_ppm = find_asset_path("assets/source/ui_icons_2026.ppm");
        const std::string title_art_ppm = find_asset_path("assets/source/title_art_2026.ppm");
        (void)hud_gfx.load_art_textures(ledger, ui_icons_ppm.c_str(), title_art_ppm.c_str());
        marks_ready = marks_renderer.init(ledger, shader_lib, ui_source, entity_assets.source());
    }

    PersistentRing frame_ring;
    if (!frame_ring.create(ledger, VramCat::Staging, "frame_uniforms_ring",
                           sizeof(FrameUniforms), ssbo_align, ubo_align)) return 5;
    ledger.freeze();

    std::vector<u8> surface_grid;
    rasterize_surface_grid(sampler, surface_grid);

    db::GameDb game_db;
    const std::string db_path = find_asset_path("assets/compiled/game.dbbin");
    const db::GameDb* game_db_ptr = nullptr;
    if (game_db.load_file(db_path.c_str(), engine_mem.permanent).is_ok() && game_db.is_valid()) {
        game_db_ptr = &game_db;
    }

    SimWorld world;
    bridge::SimBridge sim_bridge;
    bridge::StepAccumulator step_acc;
    bridge::RtsHudController hud;
    bridge::SfxMixer64 sfx_mixer;
    float setting_master_vol = 0.85f;
    float setting_sfx_vol    = 0.90f;
    float setting_music_vol  = 0.55f;
    float setting_cam_speed  = 1.00f;
    bool  setting_edge_scroll = true;
    sfx_mixer.set_volumes(setting_master_vol, setting_sfx_vol, setting_music_vol);
    sfx_mixer.set_music_enabled(true);
    int active_players = 2;
    float p0_x = 1400.0f, p0_z = 2048.0f;
    std::vector<WorldProp> world_props;

    Site init_sites[8]{};
    const int init_site_count = pick_land_sites(sampler, num_players, 500.0f, init_sites);
    if (!setup_skirmish_match(world, sim_bridge, hud, job_sys, engine_mem.match,
                              sampler, std::span<const Site>(init_sites, static_cast<size_t>(std::max(0, init_site_count))),
                              surface_grid, game_db_ptr, seed, player_nation, world_props,
                              active_players, p0_x, p0_z)) {
        return 6;
    }

    stamp_world_decals(overlays, sim_bridge.front());
    reveal_initial_capital(overlays, p0_x, p0_z);

    CameraRts cam;
    camera_init(cam, p0_x, p0_z, 0.42f, 68.0f); // Tight 3/4 golden-hour hero opening vista
    camera_snap(cam, &sampler);

    std::vector<Blip> blips;
    blips.reserve(1200);
    std::vector<ParticleSpawn> vfx_spawns;
    vfx_spawns.reserve(1024);

    // Optional Replay checkpoint recording (--record-replay <path>)
    std::vector<std::pair<u32, u64>> replay_checkpoints;
    if (!record_replay_path.empty()) replay_checkpoints.reserve(256);

    SDL_AudioStream* audio_stream = nullptr;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        SDL_AudioSpec aspec{ SDL_AUDIO_F32, 2, 48000 };
        audio_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &aspec, nullptr, nullptr);
        if (audio_stream) SDL_ResumeAudioStreamDevice(audio_stream);
    }

    std::printf("DOMINION 2026 Live Skirmish Started (%d players, seed=%llu)\n",
                active_players, static_cast<unsigned long long>(seed));
    std::printf("Controls: WASD/Scroll=Camera | LMB/Drag=Select | RMB=Move/Attack | Ctrl+1..9=Groups | Minimap LMB/RMB\n");
    std::printf("Hotkeys:  F=Farm L=Lumber M=Mine P=Market C=City B=Barracks O=Fort U=Univ X=Silo | K=Cit T=Inf I=Cav J=Supply Y=Siege/MBT | SPACE=Pause .=IdleCit ,=AllMil | TAB=Tech G=AgeUp N=Nuke\n");
    std::printf("Nation:   %s (%s)  [override with --nation 0..11]\n", K_NATIONS[player_nation].name, K_NATIONS[player_nation].bonus_desc);

    HudToast toast{};
    {
        char welcome[128]{};
        std::snprintf(welcome, sizeof(welcome), "%s (%s) - PRESS [TAB] FOR TECH TREE!",
                      K_NATIONS[player_nation].name, K_NATIONS[player_nation].bonus_desc);
        toast.show(welcome, Vec4{0.45f, 0.92f, 1.0f, 1.0f}, 4.0f);
    }
    OrderMarker order_marker{};

    Mat4 last_vp{};
    Mat4 last_inv_vp{};
    Uint64 perf_freq = SDL_GetPerformanceFrequency();
    Uint64 last_time = SDL_GetPerformanceCounter();
    Uint64 start_time = last_time;
    Uint64 last_title_t = last_time;
    Uint64 last_group_tap_t = 0u;
    u32    last_group_tap_idx = 0u;
    u64 frame_count = 0u;
    u64 last_vfx_tick = ~0ull;
    u32 crater_seq = 1u;
    bool quit = false;
    bool fog_enabled = true;
    bool territory_enabled = true;
    u32  market_commodity = 0u; // 0=Food, 1=Timber, 2=Metal, 3=Oil
    u32  last_decal_bldg_count = world.state().buildings.active_count;
    app::AppUiState ui_state{};
    ui_state.screen = (!autoplay_flag && frames_limit == 0u) ? app::ScreenState::MainMenu : app::ScreenState::InMatch;
    bridge::CtwCampaignState ctw_state{};
    bridge::ctw_init(ctw_state, static_cast<u8>(player_nation));
    TacticalAlertFeed alert_feed{};
    FormationType current_formation = FormationType::Line;
    bool rmb_drag_active = false;
    float rmb_drag_wx = 0.0f, rmb_drag_wz = 0.0f;
    bridge::SkirmishLobbyConfig lobby_cfg{};
    lobby_cfg.map_seed = seed;
    lobby_cfg.player_count = static_cast<u8>(std::clamp(num_players, 2, 4));
    lobby_cfg.player_nation = static_cast<u8>(std::clamp(player_nation, 0, K_NUM_NATIONS - 1));
    lobby_cfg.ai_difficulty = 1u;
    lobby_cfg.starting_age = 0u;
    lobby_cfg.victory_rules = 0u;
    lobby_cfg.map_type = 0u;
    u8 last_p0_age = 0u;
    u8 last_p0_wonders = 0u;
    u32 last_p0_attack_tick = 0u;
    u8   last_player0_age = 0u;
    u32  idle_cit_cursor = 0u;
    float mouse_x = 0.0f, mouse_y = 0.0f;
    bool lmb_down = false;
    bool dragging_minimap = false;
    bool mmb_panning = false;
    float drag_start_x = 0.0f, drag_start_y = 0.0f;

    while (!quit) {
        const Uint64 now = SDL_GetPerformanceCounter();
        const double frame_dt = std::clamp(static_cast<double>(now - last_time) / static_cast<double>(perf_freq), 0.001, 0.1);
        last_time = now;
        const float time_sec = static_cast<float>(now - start_time) / static_cast<float>(perf_freq);

        if (toast.ttl_sec > 0.0f) toast.ttl_sec = std::max(0.0f, toast.ttl_sec - static_cast<float>(frame_dt));
        if (order_marker.ttl_sec > 0.0f) order_marker.ttl_sec = std::max(0.0f, order_marker.ttl_sec - static_cast<float>(frame_dt));

        int win_w = static_cast<int>(width), win_h = static_cast<int>(height);
        SDL_GetWindowSizeInPixels(ctx.window(), &win_w, &win_h);

        constexpr float TOP_BAR_H = app::TOP_BAR_HEIGHT;
        const app::TopBarLayout top_lay = app::compute_top_bar_layout(win_w, win_h);
        const PxRect minimap_rect{ top_lay.minimap.x, top_lay.minimap.y, top_lay.minimap.w, top_lay.minimap.h };
        const float CARD_W = top_lay.command_card.w;
        const float CARD_H = top_lay.command_card.h;
        const float card_x = top_lay.command_card.x;
        const float card_y = top_lay.command_card.y;

        const app::TechModalLayout     tech_lay     = app::compute_tech_modal_layout(win_w, win_h);
        const app::DiploModalLayout    diplo_lay    = app::compute_diplo_modal_layout(win_w, win_h);
        const app::SenateModalLayout   senate_lay   = app::compute_senate_modal_layout(win_w, win_h);
        const app::LobbyModalLayout    lobby_lay    = app::compute_lobby_modal_layout(win_w, win_h);
        const app::PostMatchLayout     post_lay     = app::compute_post_match_layout(win_w, win_h);
        const app::MainMenuLayout      main_lay     = app::compute_main_menu_layout(win_w, win_h);
        const app::CtwModalLayout      ctw_lay      = app::compute_ctw_modal_layout(win_w, win_h);
        const app::WondersModalLayout  wonders_lay  = app::compute_wonders_modal_layout(win_w, win_h);
        const app::PauseMenuLayout     pause_lay    = app::compute_pause_menu_layout(win_w, win_h);
        const app::SettingsModalLayout settings_lay = app::compute_settings_modal_layout(win_w, win_h);
        const app::SaveLoadModalLayout saveload_lay = app::compute_saveload_modal_layout(win_w, win_h);

        bridge::CommandCardSlot cmd_slots[bridge::HUD_COMMAND_CARD_SLOTS]{};
        hud.build_command_card(sim_bridge.front(), 0u, cmd_slots);

        CommandExecContext exec_ctx{
            hud, world, sim_bridge, 0u, toast, current_formation, cam, idle_cit_cursor, ui_state
        };

        auto launch_configured_match = [&](bool bump_seed) {
            if (bump_seed) lobby_cfg.map_seed++;
            seed = lobby_cfg.map_seed;
            num_players = static_cast<int>(std::clamp<u8>(lobby_cfg.player_count, 2u, 4u));
            player_nation = static_cast<int>(lobby_cfg.player_nation % K_NUM_NATIONS);
            ui_state.close_all_overlays();
            ui_state.ctw_battle_resolved = false;
            overlays.craters().clear();
            overlays.fog().reset();
            rasterize_surface_grid(sampler, surface_grid);
            Site match_sites[8]{};
            const int match_site_count = pick_land_sites(sampler, num_players, 500.0f, match_sites);
            if (setup_skirmish_match(world, sim_bridge, hud, job_sys, engine_mem.match,
                                     sampler, std::span<const Site>(match_sites, static_cast<size_t>(std::max(0, match_site_count))),
                                     surface_grid, game_db_ptr, seed, player_nation, world_props,
                                     active_players, p0_x, p0_z)) {
                bridge::apply_skirmish_lobby_config(world, lobby_cfg, static_cast<u32>(num_players));
                if (ui_state.in_ctw_battle && ctw_state.active_target_territory < bridge::CTW_NUM_TERRITORIES) {
                    bridge::ctw_apply_battle_bonuses(ctw_state, ctw_state.active_target_territory, world);
                }
                overlays.set_territory_owner(world.state().territory_owner);
                stamp_world_decals(overlays, sim_bridge.front());
                reveal_initial_capital(overlays, p0_x, p0_z);
                sim_bridge.extract_and_publish(world.state(), &hud.selection(), world.compute_state_hash());
                camera_init(cam, p0_x, p0_z, 0.42f, 68.0f);
                camera_snap(cam, &sampler);
                last_vfx_tick = ~0ull;
                last_decal_bldg_count = world.state().buildings.active_count;
                crater_seq = 1u;
                last_p0_age = world.state().players[0].current_age;
                last_player0_age = last_p0_age;
                toast.show("NEW SKIRMISH LAUNCHED!", Vec4{0.40f, 0.95f, 0.55f, 1.0f}, 2.6f);
            }
        };
        auto restart_match = [&]() { launch_configured_match(true); };

        CameraInput cam_in{};
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) {
                quit = true;
            } else if (ev.type == SDL_EVENT_MOUSE_MOTION) {
                mouse_x = ev.motion.x;
                mouse_y = ev.motion.y;
                if (mmb_panning) {
                    const float pan_scale = std::max(0.25f, cam.dist * 0.0022f);
                    const float sy = std::sin(cam.yaw), cy = std::cos(cam.yaw);
                    cam.target_x = std::clamp(cam.target_x - (ev.motion.xrel * cy - ev.motion.yrel * sy) * pan_scale, 0.0f, 4095.99f);
                    cam.target_z = std::clamp(cam.target_z - (ev.motion.xrel * sy + ev.motion.yrel * cy) * pan_scale, 0.0f, 4095.99f);
                }
                if (dragging_minimap) {
                    float mm_wx = 0.0f, mm_wz = 0.0f;
                    if (minimap_pick(mouse_x, mouse_y, minimap_rect, &mm_wx, &mm_wz)) {
                        cam.target_x = mm_wx;
                        cam.target_z = mm_wz;
                    }
                }
            } else if (ev.type == SDL_EVENT_MOUSE_WHEEL) {
                cam_in.zoom_steps += ev.wheel.y;
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                const float mx = ev.button.x;
                const float my = ev.button.y;

                // Phase E + VS-05: Modal, Screen, TopBar, Tactical Bar & Command Card Click Router
                {
                    const UiMouseDownContext ui_click_ctx{
                        ui_state, world, sim_bridge, hud, sfx_mixer, lobby_cfg, ctw_state,
                        engine_mem.match, toast, cam, current_formation, exec_ctx, cmd_slots,
                        active_players, win_w, win_h, mmb_panning,
                        setting_master_vol, setting_music_vol, setting_sfx_vol,
                        setting_edge_scroll, setting_cam_speed,
                        top_lay, tech_lay, diplo_lay, senate_lay, lobby_lay, post_lay,
                        main_lay, ctw_lay, wonders_lay, pause_lay, settings_lay, saveload_lay
                    };
                    const UiClickOutcome click_out = handle_ui_mouse_down(
                        ui_click_ctx, mx, my,
                        ev.button.button == SDL_BUTTON_LEFT,
                        ev.button.button == SDL_BUTTON_RIGHT,
                        ev.button.button == SDL_BUTTON_MIDDLE);
                    if (click_out == UiClickOutcome::QuitRequested) {
                        quit = true;
                        continue;
                    } else if (click_out == UiClickOutcome::RestartMatch) {
                        restart_match();
                        continue;
                    } else if (click_out == UiClickOutcome::RestartMatchToLobby) {
                        restart_match();
                        ui_state.open_modal(app::OverlayModal::Lobby);
                        continue;
                    } else if (click_out == UiClickOutcome::LaunchConfiguredMatch) {
                        launch_configured_match(false);
                        continue;
                    } else if (click_out == UiClickOutcome::LaunchCtwInvasion) {
                        launch_configured_match(false);
                        if (ui_state.ctw_selected_terr < bridge::CTW_NUM_TERRITORIES) {
                            char inv_msg[80]{};
                            std::snprintf(inv_msg, sizeof(inv_msg), "INVADING %s!",
                                          bridge::ctw_territory_spec(ui_state.ctw_selected_terr).name);
                            toast.show(inv_msg, ui_theme::ACCENT, 3.2f);
                        }
                        continue;
                    } else if (click_out == UiClickOutcome::Consumed) {
                        continue;
                    }
                }

                const SDL_Keymod mods = SDL_GetModState();
                const bool shift_held = (mods & SDL_KMOD_SHIFT) != 0;

                float mm_wx = 0.0f, mm_wz = 0.0f;
                // Click-to-Jump Tactical Alert Feed (above minimap)
                if (ev.button.button == SDL_BUTTON_LEFT && alert_feed.count > 0u) {
                    bool alert_hit = false;
                    for (u32 ai = 0u; ai < alert_feed.count; ++ai) {
                        const float ax = 8.0f;
                        const float ay = minimap_rect.y - 34.0f - static_cast<float>(ai) * 28.0f;
                        if (HudRenderer::hit_test(mx, my, ax, ay, 256.0f, 24.0f)) {
                            camera_init(cam, alert_feed.items[ai].world_x, alert_feed.items[ai].world_z, cam.yaw, cam.dist);
                            alert_hit = true;
                            break;
                        }
                    }
                    if (alert_hit) continue;
                }

                if (minimap_pick(mx, my, minimap_rect, &mm_wx, &mm_wz)) {
                    if (ev.button.button == SDL_BUTTON_LEFT) {
                        dragging_minimap = true;
                        cam.target_x = mm_wx;
                        cam.target_z = mm_wz;
                    } else if (ev.button.button == SDL_BUTTON_RIGHT) {
                        if (hud.has_pending_build() || hud.is_nuke_mode()) {
                            hud.cancel_all_modes();
                        } else if (hud.issue_right_click_order(world, sim_bridge.front(), mm_wx, mm_wz, 0u, shift_held) > 0u) {
                            order_marker = OrderMarker{ mm_wx, mm_wz, 0.9f, shift_held };
                            bridge::SimEvent ack{};
                            ack.tick = world.state().current_tick;
                            ack.pos[0] = mm_wx;
                            ack.pos[1] = sampler.height_m(mm_wx, mm_wz) + 1.0f;
                            ack.pos[2] = mm_wz;
                            ack.type = bridge::SimEventType::OrderAck;
                            sim_bridge.emit_event(ack);
                        }
                    }
                    continue;
                }

                if (ev.button.button == SDL_BUTTON_LEFT) {
                    if (hud.has_pending_build()) {
                        float wx = cam.x, wz = cam.z;
                        if (raycast_terrain(last_inv_vp, camera_eye(cam, &sampler), sampler, mx, my, win_w, win_h, wx, wz)) {
                            if (sampler.height_m(wx, wz) >= 0.5f) {
                                (void)hud.issue_build(world, 0u, hud.pending_build(), wx, wz, hud.pending_wonder());
                                if (!shift_held) hud.cancel_build_mode();
                            }
                        }
                    } else if (hud.is_nuke_mode()) {
                        float wx = cam.x, wz = cam.z;
                        if (raycast_terrain(last_inv_vp, camera_eye(cam, &sampler), sampler, mx, my, win_w, win_h, wx, wz)) {
                            if (hud.issue_launch_nuke(world, 0u, wx, wz).is_ok()) {
                                toast.show("NUCLEAR LAUNCH DETECTED!", Vec4{1.0f, 0.30f, 0.22f, 1.0f}, 3.5f);
                            }
                            hud.cancel_nuke_mode();
                        }
                    } else if (hud.is_rally_mode()) {
                        float wx = cam.x, wz = cam.z;
                        if (raycast_terrain(last_inv_vp, camera_eye(cam, &sampler), sampler, mx, my, win_w, win_h, wx, wz)) {
                            if (hud.issue_set_rally_point(world, 0u, wx, wz).is_ok()) {
                                order_marker = OrderMarker{ wx, wz, 1.1f, false };
                                toast.show("RALLY POINT UPDATED!", Vec4{0.35f, 0.92f, 1.0f, 1.0f}, 1.8f);
                            }
                            hud.cancel_rally_mode();
                        }
                    } else if (hud.is_attack_move_mode()) {
                        float wx = cam.x, wz = cam.z;
                        if (raycast_terrain(last_inv_vp, camera_eye(cam, &sampler), sampler, mx, my, win_w, win_h, wx, wz)) {
                            if (hud.issue_right_click_order(world, sim_bridge.front(), wx, wz, 0u, true) > 0u) {
                                order_marker = OrderMarker{ wx, wz, 1.0f, true };
                                toast.show("ATTACK-MOVE ORDERED!", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 1.6f);
                            }
                            hud.cancel_attack_move_mode();
                        }
                    } else {
                        lmb_down = true;
                        drag_start_x = mx;
                        drag_start_y = my;
                    }
                } else if (ev.button.button == SDL_BUTTON_RIGHT) {
                    if (hud.has_pending_build() || hud.is_nuke_mode() || hud.is_rally_mode() || hud.is_attack_move_mode()) {
                        hud.cancel_all_modes();
                    } else if (ui_state.is_modal(app::OverlayModal::Diplomacy) ||
                               ui_state.is_modal(app::OverlayModal::Senate) ||
                               ui_state.is_modal(app::OverlayModal::Lobby)) {
                        ui_state.close_modal();
                    } else {
                        float wx = cam.x, wz = cam.z;
                        const Vec3 eye_now = camera_eye(cam, &sampler);
                        if (raycast_terrain(last_inv_vp, eye_now, sampler, mx, my, win_w, win_h, wx, wz)) {
                            rmb_drag_active = true;
                            rmb_drag_wx = wx;
                            rmb_drag_wz = wz;
                        }
                    }
                }
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_RIGHT) {
                if (rmb_drag_active) {
                    rmb_drag_active = false;
                    const SDL_Keymod mods = SDL_GetModState();
                    const bool shift_held = (mods & SDL_KMOD_SHIFT) != 0;
                    float wx = rmb_drag_wx, wz = rmb_drag_wz;
                    const Vec3 eye_now = camera_eye(cam, &sampler);
                    (void)raycast_terrain(last_inv_vp, eye_now, sampler, ev.button.x, ev.button.y, win_w, win_h, wx, wz);
                    const float ddx = wx - rmb_drag_wx;
                    const float ddz = wz - rmb_drag_wz;
                    u32 issued = 0u;
                    if (ddx * ddx + ddz * ddz >= 36.0f && hud.selection().count > 1u) {
                        issued = hud.issue_formation_move(world, rmb_drag_wx, rmb_drag_wz, wx, wz, current_formation, 0u, shift_held);
                    } else {
                        issued = hud.issue_right_click_order(world, sim_bridge.front(), wx, wz, 0u, shift_held);
                    }
                    if (issued > 0u) {
                        order_marker = OrderMarker{ wx, wz, 0.9f, shift_held };
                        bridge::SimEvent ack{};
                        ack.tick = world.state().current_tick;
                        ack.pos[0] = wx;
                        ack.pos[1] = sampler.height_m(wx, wz) + 1.0f;
                        ack.pos[2] = wz;
                        ack.type = bridge::SimEventType::OrderAck;
                        sim_bridge.emit_event(ack);
                    }
                }
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_MIDDLE) {
                mmb_panning = false;
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_LEFT) {
                if (dragging_minimap) {
                    dragging_minimap = false;
                } else if (lmb_down) {
                    lmb_down = false;
                    const SDL_Keymod mods = SDL_GetModState();
                    const bool shift_held = (mods & SDL_KMOD_SHIFT) != 0;
                    const float dx = ev.button.x - drag_start_x;
                    const float dy = ev.button.y - drag_start_y;
                    const Vec3 eye_now = camera_eye(cam, &sampler);
                    if (dx * dx + dy * dy >= 64.0f) {
                        float wx0 = 0.0f, wz0 = 0.0f, wx1 = 0.0f, wz1 = 0.0f;
                        if (raycast_terrain(last_inv_vp, eye_now, sampler, drag_start_x, drag_start_y, win_w, win_h, wx0, wz0) &&
                            raycast_terrain(last_inv_vp, eye_now, sampler, ev.button.x, ev.button.y, win_w, win_h, wx1, wz1)) {
                            (void)hud.box_select(sim_bridge.front(),
                                                 std::min(wx0, wx1), std::min(wz0, wz1),
                                                 std::max(wx0, wx1), std::max(wz0, wz1), 0u);
                        }
                    } else {
                        float wx = cam.x, wz = cam.z;
                        if (raycast_terrain(last_inv_vp, eye_now, sampler, ev.button.x, ev.button.y, win_w, win_h, wx, wz)) {
                            if (hud.select_at_world(sim_bridge.front(), wx, wz, 16.0f, 0u, shift_held) &&
                                ev.button.clicks >= 2 && hud.selection().count > 0u) {
                                const EntityHandle h0 = hud.selection().handles[0];
                                const u32 d0 = world.entities().resolve_dense(h0);
                                if (d0 != INVALID_DENSE_IDX) {
                                    const u16 a0 = world.entities().archetype_id[d0];
                                    const u32 cnt = hud.select_same_type_in_radius(sim_bridge.front(), wx, wz, 140.0f, 0u, a0);
                                    if (cnt > 1u) {
                                        char dbuf[48]{};
                                        std::snprintf(dbuf, sizeof(dbuf), "SELECTED %u MATCHING UNITS", cnt);
                                        toast.show(dbuf, Vec4{0.42f, 0.92f, 1.0f, 1.0f}, 1.5f);
                                    }
                                }
                            }
                        }
                    }
                }
            } else if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat) {
                if (sim_bridge.front().match_over != 0u) {
                    if (ev.key.scancode == SDL_SCANCODE_R) restart_match();
                    else if (ev.key.scancode == SDL_SCANCODE_ESCAPE) quit = true;
                    continue;
                }

                const SDL_Keymod mods = SDL_GetModState();
                const bool ctrl_held  = (mods & SDL_KMOD_CTRL) != 0;
                const bool shift_held = (mods & SDL_KMOD_SHIFT) != 0;

                if (ui_state.is_modal(app::OverlayModal::Senate) && ev.key.scancode >= SDL_SCANCODE_1 && ev.key.scancode <= SDL_SCANCODE_6) {
                    const u8 gov_id = static_cast<u8>((ev.key.scancode - SDL_SCANCODE_1) + 1);
                    if (hud.issue_choose_government(world, 0u, static_cast<GovernmentType>(gov_id)).is_ok()) {
                        toast.show("SENATE GOVERNMENT ENACTED!", Vec4{0.98f, 0.86f, 0.34f, 1.0f}, 2.4f);
                    }
                    continue;
                }

                if (ev.key.scancode >= SDL_SCANCODE_1 && ev.key.scancode <= SDL_SCANCODE_9) {
                    const u32 grp = static_cast<u32>(ev.key.scancode - SDL_SCANCODE_1) + 1u;
                    if (ctrl_held) {
                        hud.assign_control_group(grp);
                    } else {
                        (void)hud.recall_control_group(grp, sim_bridge.front());
                        const double tap_dt = static_cast<double>(now - last_group_tap_t) / static_cast<double>(perf_freq);
                        if (last_group_tap_idx == grp && tap_dt < 0.35) {
                            float gx = 0.0f, gz = 0.0f;
                            if (hud.control_group_centroid(grp, sim_bridge.front(), gx, gz)) {
                                cam.target_x = gx;
                                cam.target_z = gz;
                            }
                        }
                        last_group_tap_t = now;
                        last_group_tap_idx = grp;
                    }
                    continue;
                }

                // Context-sensitive Command Card hotkey dispatch (never steals plain WASD camera pan or modals)
                if (!ui_state.has_blocking_ui() && !ctrl_held &&
                    ev.key.scancode != SDL_SCANCODE_TAB && ev.key.scancode != SDL_SCANCODE_F2 &&
                    ev.key.scancode != SDL_SCANCODE_F4 && ev.key.scancode != SDL_SCANCODE_F10) {
                    bool handled_ctx = false;
                    for (u32 idx = 0u; idx < bridge::HUD_COMMAND_CARD_SLOTS; ++idx) {
                        if (cmd_slots[idx].action != bridge::CommandCardAction::None &&
                            match_slot_scancode(ev.key.scancode, shift_held, cmd_slots[idx].hotkey)) {
                            execute_command_action(cmd_slots[idx].action, exec_ctx);
                            handled_ctx = true;
                            break;
                        }
                    }
                    if (handled_ctx) continue;
                }

                switch (ev.key.scancode) {
                    case SDL_SCANCODE_TAB:
                        if (!ui_state.is_modal(app::OverlayModal::Tech) &&
                            hud.primary_selection_context(sim_bridge.front(), 0u) == bridge::SelectionContext::Citizen) {
                            hud.toggle_citizen_build_page();
                            toast.show(hud.citizen_build_page() == 0u ? "CITIZEN PAGE 1: ECONOMY / CIVIC" : "CITIZEN PAGE 2: MILITARY",
                                       Vec4{0.45f, 0.92f, 1.0f, 1.0f}, 1.4f);
                        } else if (hud.selection().count > 1u && !ui_state.is_modal(app::OverlayModal::Tech)) {
                            const u16 sub = hud.cycle_subgroup(sim_bridge.front());
                            char sbuf[48]{};
                            std::snprintf(sbuf, sizeof(sbuf), "SUBGROUP FOCUS: TYPE #%u [TAB]", static_cast<unsigned>(sub));
                            toast.show(sbuf, Vec4{0.45f, 0.92f, 1.0f, 1.0f}, 1.4f);
                        } else {
                            ui_state.toggle_modal(app::OverlayModal::Tech);
                        }
                        break;
                    case SDL_SCANCODE_F2:
                        ui_state.toggle_modal(app::OverlayModal::Diplomacy);
                        break;
                    case SDL_SCANCODE_F3:
                        ui_state.toggle_modal(app::OverlayModal::Tech);
                        break;
                    case SDL_SCANCODE_F4:
                        if (shift_held) {
                            hud.start_build_mode(BuildingType::Senate);
                            toast.show("BUILD SENATE [SHIFT+F4] - UNLOCKS 6 GOVERNMENTS + PATRIOT", Vec4{0.96f, 0.84f, 0.36f, 1.0f}, 2.2f);
                        } else {
                            ui_state.toggle_modal(app::OverlayModal::Senate);
                        }
                        break;
                    case SDL_SCANCODE_F11:
                        hud.start_build_mode(BuildingType::Wonder);
                        toast.show("BUILD NATIONAL WONDER [F11] - WONDER VICTORY", Vec4{1.0f, 0.88f, 0.30f, 1.0f}, 2.4f);
                        break;
                    case SDL_SCANCODE_F6:
                        hud.start_build_mode(BuildingType::Dock);
                        toast.show("BUILD DOCK [F6] - NAVAL WARSHIPS & SUBMARINES", Vec4{0.40f, 0.85f, 1.0f, 1.0f}, 2.2f);
                        break;
                    case SDL_SCANCODE_F7:
                        if (hud.issue_general_ability(world, 0u, 1u).is_ok())
                            toast.show("GENERAL ENTRENCH! (-30% DMG TAKEN)", Vec4{0.95f, 0.85f, 0.35f, 1.0f}, 2.2f);
                        break;
                    case SDL_SCANCODE_F8:
                        if (hud.issue_general_ability(world, 0u, 2u).is_ok())
                            toast.show("GENERAL AMBUSH! (CLOAK ACTIVATED)", Vec4{0.68f, 0.56f, 1.0f, 1.0f}, 2.2f);
                        break;
                    case SDL_SCANCODE_F10:
                        ui_state.toggle_modal(app::OverlayModal::Lobby);
                        break;
                    case SDL_SCANCODE_F12:
                        ui_state.toggle_modal(app::OverlayModal::Wonders);
                        break;
                    case SDL_SCANCODE_BACKSPACE: {
                        const auto& sn = sim_bridge.front();
                        if (sn.player_under_attack_tick[0] > 0u) {
                            cam.x = static_cast<float>(sn.player_under_attack_x[0]);
                            cam.z = static_cast<float>(sn.player_under_attack_z[0]);
                            toast.show("JUMPED TO UNDER-ATTACK ALERT", Vec4{1.0f, 0.35f, 0.25f, 1.0f}, 1.6f);
                        }
                        break;
                    }
                    case SDL_SCANCODE_ESCAPE:
                        if (ui_state.modal != app::OverlayModal::None || ui_state.is_ctw_map()) {
                            ui_state.close_all_overlays();
                        } else if (hud.has_pending_build() || hud.is_nuke_mode() || hud.is_rally_mode() || hud.is_attack_move_mode()) {
                            hud.cancel_all_modes();
                        } else if (!ui_state.is_main_menu()) {
                            ui_state.open_modal(app::OverlayModal::Pause);
                        } else {
                            quit = true;
                        }
                        break;
                    case SDL_SCANCODE_HOME:  camera_init(cam, p0_x, p0_z, cam.yaw, cam.dist); break;
                    case SDL_SCANCODE_H:
                        if (shift_held) {
                            if (hud.issue_set_stance(world, 0u, StanceType::HoldGround) > 0u)
                                toast.show("STANCE: HOLD GROUND [SHIFT+H]", Vec4{0.96f, 0.84f, 0.32f, 1.0f}, 1.8f);
                        } else {
                            fog_enabled = !fog_enabled;
                        }
                        break;
                    case SDL_SCANCODE_V:
                        if (shift_held) {
                            current_formation = static_cast<FormationType>((static_cast<u8>(current_formation) + 1u) % 4u);
                            static const char* K_FMT_NAMES[4] = { "LINE", "WEDGE", "BOX", "COLUMN" };
                            char fbuf[48]{};
                            std::snprintf(fbuf, sizeof(fbuf), "FORMATION: %s [HOLD RMB DRAG]", K_FMT_NAMES[static_cast<u8>(current_formation)]);
                            toast.show(fbuf, Vec4{0.95f, 0.85f, 0.36f, 1.0f}, 1.8f);
                        } else {
                            territory_enabled = !territory_enabled;
                        }
                        break;
                    case SDL_SCANCODE_B:
                        if (shift_held) {
                            if (hud.issue_town_alarm(world, 0u, 2u).is_ok()) {
                                const bool ringing = (sim_bridge.front().player_town_alarm[0] == 0u);
                                bridge::SimEvent aev{};
                                aev.tick = world.state().current_tick;
                                aev.pos[0] = cam.x; aev.pos[1] = 10.0f; aev.pos[2] = cam.z;
                                aev.type = bridge::SimEventType::TownAlarm;
                                aev.player_id = 0u;
                                aev.magnitude = ringing ? 1.5f : 0.8f;
                                sim_bridge.emit_event(aev);
                                toast.show(ringing ? "TOWN ALARM BELL! CITIZENS GARRISONING" : "ALL CLEAR! CITIZENS RETURNING TO WORK",
                                           ringing ? Vec4{1.0f, 0.40f, 0.25f, 1.0f} : Vec4{0.42f, 0.95f, 0.50f, 1.0f}, 2.4f);
                            }
                        } else {
                            hud.start_build_mode(BuildingType::Barracks);
                        }
                        break;
                    case SDL_SCANCODE_F:
                        if (shift_held) {
                            if (hud.issue_set_stance(world, 0u, StanceType::HoldFire) > 0u)
                                toast.show("STANCE: HOLD FIRE [SHIFT+F]", Vec4{0.70f, 0.85f, 1.0f, 1.0f}, 1.8f);
                        } else {
                            hud.start_build_mode(BuildingType::Farm);
                        }
                        break;
                    case SDL_SCANCODE_L:     hud.start_build_mode(BuildingType::LumberCamp); break;
                    case SDL_SCANCODE_M:     hud.start_build_mode(BuildingType::Mine); break;
                    case SDL_SCANCODE_U:     hud.start_build_mode(BuildingType::University); break;
                    case SDL_SCANCODE_C:     hud.start_build_mode(BuildingType::CityCenter); break;
                    case SDL_SCANCODE_X:     hud.start_build_mode(BuildingType::MissileSilo); break;
                    case SDL_SCANCODE_K:     (void)hud.issue_train(world, 0u, ARCHETYPE_CITIZEN); break;
                    case SDL_SCANCODE_T:     (void)hud.issue_train(world, 0u, 0u); break;
                    case SDL_SCANCODE_Y:     (void)hud.issue_train(world, 0u, 2u); break;
                    case SDL_SCANCODE_J:
                        if (hud.issue_train(world, 0u, ARCHETYPE_SUPPLY_WAGON).is_ok()) {
                            toast.show("TRAINING SUPPLY WAGON (48M ANTI-ATTRITION + HEAL)", Vec4{0.35f, 0.92f, 1.0f, 1.0f}, 2.4f);
                        } else {
                            toast.show("NEED 20 FD 60 TM 20 MT + BARRACKS/CITY FOR SUPPLY WAGON", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 2.4f);
                        }
                        break;
                    case SDL_SCANCODE_O:     hud.start_build_mode(BuildingType::Fort); break;
                    case SDL_SCANCODE_P:     hud.start_build_mode(BuildingType::Market); break;
                    case SDL_SCANCODE_I:
                        if (hud.issue_train(world, 0u, 1u).is_ok()) {
                            toast.show("TRAINING CAVALRY / ARMOR", Vec4{0.96f, 0.84f, 0.35f, 1.0f}, 2.0f);
                        } else {
                            toast.show("NEED 50 FD 20 TM 20 MT + BARRACKS FOR CAVALRY", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 2.2f);
                        }
                        break;
                    case SDL_SCANCODE_SPACE:
                        ui_state.paused = !ui_state.paused;
                        toast.show(ui_state.paused ? "GAME PAUSED [SPACE TO RESUME]" : "GAME RESUMED",
                                   Vec4{0.96f, 0.86f, 0.36f, 1.0f}, 1.8f);
                        break;
                    case SDL_SCANCODE_PERIOD: {
                        // Select next idle friendly Citizen and snap camera to them
                        const auto& es = world.entities();
                        const u32 n_e = es.active_count;
                        for (u32 step = 0u; step < n_e; ++step) {
                            const u32 d = (idle_cit_cursor + step) % n_e;
                            if ((es.flags[d] & EntityFlags::Alive) == 0u) continue;
                            if (es.player_id[d] != 0u || es.archetype_id[d] != ARCHETYPE_CITIZEN) continue;
                            idle_cit_cursor = (d + 1u) % n_e;
                            hud.selection().clear();
                            hud.selection().add(es.handle[d]);
                            cam.x = bridge::fx32_to_f32(es.curr_pos[d].x);
                            cam.z = bridge::fx32_to_f32(es.curr_pos[d].z);
                            toast.show("CITIZEN SELECTED", Vec4{0.45f, 0.95f, 0.55f, 1.0f}, 1.4f);
                            break;
                        }
                        break;
                    }
                    case SDL_SCANCODE_COMMA: {
                        // Select all friendly mobile military units
                        hud.selection().clear();
                        const auto& es = world.entities();
                        u32 sel_n = 0u;
                        for (u32 d = 0u; d < es.active_count; ++d) {
                            if ((es.flags[d] & EntityFlags::Alive) == 0u) continue;
                            if (es.player_id[d] != 0u) continue;
                            const u16 a = es.archetype_id[d];
                            if (a >= 100u || a == ARCHETYPE_CITIZEN || a == ARCHETYPE_CARAVAN) continue;
                            if (hud.selection().add(es.handle[d])) sel_n++;
                        }
                        char mbuf[64]{};
                        std::snprintf(mbuf, sizeof(mbuf), "SELECTED ALL MILITARY (%u UNITS)", sel_n);
                        toast.show(mbuf, Vec4{0.40f, 0.92f, 1.0f, 1.0f}, 1.8f);
                        break;
                    }
                    case SDL_SCANCODE_G:
                        if (shift_held) {
                            if (hud.issue_set_stance(world, 0u, StanceType::Defensive) > 0u)
                                toast.show("STANCE: DEFENSIVE [SHIFT+G]", Vec4{0.45f, 0.90f, 1.0f, 1.0f}, 1.8f);
                        } else {
                            execute_command_action(bridge::CommandCardAction::AdvanceAge, exec_ctx);
                        }
                        break;
                    case SDL_SCANCODE_N:     hud.start_nuke_mode(); break;
                    case SDL_SCANCODE_Z: {
                        if (shift_held) {
                            if (hud.issue_set_stance(world, 0u, StanceType::Raze) > 0u)
                                toast.show("STANCE: RAZE BUILDINGS [SHIFT+Z]", Vec4{1.0f, 0.42f, 0.24f, 1.0f}, 1.8f);
                        } else {
                            const u32 moved = hud.issue_toggle_garrison(world, 0u);
                            if (moved > 0u) {
                                toast.show("GARRISON UPDATED!", Vec4{0.40f, 0.90f, 1.0f, 1.0f}, 2.0f);
                            }
                        }
                        break;
                    }
                    case SDL_SCANCODE_Q:
                        if (hud.issue_train(world, 0u, ARCHETYPE_GENERAL).is_ok()) {
                            toast.show("TRAINING GENERAL [Q] (38M AURA + FORCED MARCH)", Vec4{1.0f, 0.86f, 0.28f, 1.0f}, 2.4f);
                        } else {
                            toast.show("NEED 60 FD 80 WL + FORT/BARRACKS/CITY FOR GENERAL", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 2.4f);
                        }
                        break;
                    case SDL_SCANCODE_E:
                        if (shift_held) {
                            if (hud.issue_set_stance(world, 0u, StanceType::Aggressive) > 0u)
                                toast.show("STANCE: AGGRESSIVE [SHIFT+E]", Vec4{1.0f, 0.35f, 0.28f, 1.0f}, 1.8f);
                        } else {
                            if (hud.issue_forced_march(world, 0u).is_ok()) {
                                toast.show("FORCED MARCH ACTIVATED (+35% SPEED, 8S)", Vec4{1.0f, 0.86f, 0.30f, 1.0f}, 2.2f);
                            } else {
                                toast.show("NEED LIVING GENERAL WITH 40 CRAFT FOR FORCED MARCH", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 2.2f);
                            }
                        }
                        break;
                    case SDL_SCANCODE_R:
                        if (shift_held) {
                            if (hud.issue_set_stance(world, 0u, StanceType::Raid) > 0u)
                                toast.show("STANCE: RAID ECONOMY [SHIFT+R]", Vec4{1.0f, 0.72f, 0.25f, 1.0f}, 1.8f);
                        } else {
                            const u32 guarded = hud.issue_guard_vip(world, 0u);
                            if (guarded > 0u) {
                                toast.show("ESCORTING VIP (GENERAL/CARAVAN/SUPPLY) [R]", Vec4{0.42f, 0.96f, 0.65f, 1.0f}, 2.0f);
                            } else {
                                toast.show("SELECT UNITS TO GUARD FRIENDLY VIP [R]", Vec4{0.92f, 0.78f, 0.35f, 1.0f}, 2.0f);
                            }
                        }
                        break;
                    case SDL_SCANCODE_LEFTBRACKET:
                    case SDL_SCANCODE_RIGHTBRACKET: {
                        static const char* K_COMM[4] = { "FOOD", "TIMBER", "METAL", "OIL" };
                        if (shift_held) {
                            market_commodity = (market_commodity + 1u) & 3u;
                            char mb[64]{};
                            std::snprintf(mb, sizeof(mb), "MARKET COMMODITY: %s (PRICE %d WL)",
                                          K_COMM[market_commodity], world.state().players[0].market_price[market_commodity]);
                            toast.show(mb, Vec4{0.98f, 0.84f, 0.30f, 1.0f}, 1.8f);
                        } else {
                            const bool is_buy = (ev.key.scancode == SDL_SCANCODE_RIGHTBRACKET);
                            const i32 price_before = world.state().players[0].market_price[market_commodity];
                            (void)hud.issue_market_trade(world, 0u, static_cast<ResourceType>(market_commodity), is_buy);
                            char mb[80]{};
                            std::snprintf(mb, sizeof(mb), "MARKET %s 100 %s @ %d WL  [SHIFT+[/] CYCLE]",
                                          is_buy ? "BUY" : "SELL", K_COMM[market_commodity],
                                          is_buy ? price_before : (price_before * 80) / 100);
                            toast.show(mb, is_buy ? Vec4{0.45f, 0.95f, 0.55f, 1.0f} : Vec4{1.0f, 0.84f, 0.30f, 1.0f}, 2.0f);
                        }
                        break;
                    }
                    case SDL_SCANCODE_F5:
                        if (bridge::save_match_atomic(world, "quicksave.dn26", engine_mem.match).is_ok()) {
                            RON_LOG_INFO("Saved match to quicksave.dn26");
                            toast.show("SAVED TO QUICKSAVE.DN26", Vec4{0.40f, 0.95f, 0.55f, 1.0f});
                        }
                        break;
                    case SDL_SCANCODE_F9:
                        if (bridge::load_match_atomic(world, "quicksave.dn26", engine_mem.match).is_ok()) {
                            RON_LOG_INFO("Loaded match from quicksave.dn26");
                            toast.show("LOADED QUICKSAVE.DN26", Vec4{0.45f, 0.85f, 1.0f, 1.0f});
                        }
                        break;
                    default: break;
                }
            }
        }

        const bool any_modal_open = ui_state.has_blocking_ui();
        const bool* keys = SDL_GetKeyboardState(nullptr);
        if (!any_modal_open) {
            if (keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_UP])    cam_in.pan_z += 1.0f;
            if (keys[SDL_SCANCODE_S] || keys[SDL_SCANCODE_DOWN])  cam_in.pan_z -= 1.0f;
            if (keys[SDL_SCANCODE_D] || keys[SDL_SCANCODE_RIGHT]) cam_in.pan_x += 1.0f;
            if (keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_LEFT])  cam_in.pan_x -= 1.0f;
        }
        if (keys[SDL_SCANCODE_LALT] || keys[SDL_SCANCODE_RALT]) {
            if (keys[SDL_SCANCODE_Q]) cam_in.rotate -= 1.0f;
            if (keys[SDL_SCANCODE_E]) cam_in.rotate += 1.0f;
        }
        if (!lmb_down && !dragging_minimap && !mmb_panning) {
            constexpr float EDGE_PX = 10.0f;
            if (mouse_x > 0.0f && mouse_x < EDGE_PX) cam_in.pan_x -= 0.85f;
            else if (mouse_x > static_cast<float>(win_w) - EDGE_PX && mouse_x < static_cast<float>(win_w)) cam_in.pan_x += 0.85f;
            if (mouse_y > 0.0f && mouse_y < EDGE_PX) cam_in.pan_z += 0.85f;
            else if (mouse_y > static_cast<float>(win_h) - EDGE_PX && mouse_y < static_cast<float>(win_h)) cam_in.pan_z -= 0.85f;
        }

        camera_update(cam, cam_in, static_cast<float>(frame_dt), &sampler);

        // 5. Fixed 20 Hz Simulation Tick Loop
        const bridge::StepResult step_res = step_acc.advance(frame_dt);
        const u32 sim_steps = step_res.steps;
        if (ui_state.is_main_menu()) {
            cam.yaw += static_cast<float>(frame_dt) * 0.085f;
        }
        sfx_mixer.set_music_age(sim_bridge.front().player_age[0]);
        if (!ui_state.sim_paused_by_ui() && sim_steps > 0u && sim_bridge.front().match_over == 0u) {
            const SimFrameOutput sim_out = step_simulation_frame(
                world, job_sys, sim_bridge, hud, sfx_mixer, sampler, toast,
                sim_steps, static_cast<u8>(active_players), cam.x, cam.z,
                !record_replay_path.empty(), replay_checkpoints);
            for (u32 ci = 0u; ci < sim_out.crater_count; ++ci) {
                const PendingCrater& pc = sim_out.craters[ci];
                (void)overlays.craters().enqueue(CraterSplat{
                    pc.x, pc.z, pc.radius, pc.depth, 0.85f, 1.35f, crater_seq++, 0u });
            }
            if (sim_out.published) {
                overlays.set_territory_owner(sim_bridge.front().territory_owner);
            }
        }

        if (audio_stream && SDL_GetAudioStreamQueued(audio_stream) < 4096 * 2 * static_cast<int>(sizeof(float))) {
            float pcm[1024 * 2]{};
            sfx_mixer.mix_stereo_f32(pcm, 1024u, 48000u);
            SDL_PutAudioStreamData(audio_stream, pcm, sizeof(pcm));
        }

        const bridge::RenderSnapshot& snap = sim_bridge.front();
        if (snap.player_age[0] > last_player0_age) {
            last_player0_age = snap.player_age[0];
            char age_msg[96]{};
            std::snprintf(age_msg, sizeof(age_msg), "AGE ADVANCED: %s!", get_age_spec(last_player0_age).name);
            toast.show(age_msg, Vec4{1.0f, 0.88f, 0.30f, 1.0f}, 4.0f);
        }
        const float alpha = step_res.alpha;

        if (fog_enabled) {
            overlays.fog().begin_frame();
            for (u32 i = 0u; i < snap.entity_count; ++i) {
                const u32 owner = snap.entities[i].owner();
                if (owner == 0u) {
                    const u32 arch = snap.entities[i].model();
                    const float vis_r = (arch == 100u) ? 260.0f : ((arch >= 100u) ? 180.0f : 145.0f);
                    overlays.fog().reveal_circle(snap.entities[i].pos_curr[0], snap.entities[i].pos_curr[2], vis_r);
                }
            }
            overlays.fog().commit();
        }
        overlays.set_flags(territory_enabled, fog_enabled, true);
        overlays.update(static_cast<float>(frame_dt), time_sec);

        // 6. Render Frame (Gate 13 Lighting/Shadows + Gate 14 Particles/Bloom/ACES)
        u8* ring_ptr = frame_ring.begin_frame();
        auto* uniforms = reinterpret_cast<FrameUniforms*>(ring_ptr);
        const float aspect = static_cast<float>(width) / static_cast<float>(height);
        const Mat4 view = camera_view(cam, &sampler);
        const Mat4 proj = camera_proj(aspect);
        const Mat4 view_proj = mat4_mul(proj, view);
        last_vp = view_proj;
        mat4_inverse(view_proj, last_inv_vp);
        const Vec3 eye = camera_eye(cam, &sampler);

        if (snap.building_count != last_decal_bldg_count) {
            stamp_world_decals(overlays, snap);
            last_decal_bldg_count = snap.building_count;
        }
        {
            const auto wt = static_cast<WeatherType>(snap.weather_type);
            const bool is_night = (snap.day_phase >= 2u);
            Vec3 sky_amb{0.26f, 0.44f, 0.72f};
            float amb_str = 0.44f;
            Vec3 sun_col{1.62f, 1.38f, 1.00f};
            if (wt == WeatherType::Rainstorm) {
                // Soften rain overcast so Day + Rain keeps crisp unit/building readability
                sky_amb = Vec3{0.34f, 0.46f, 0.62f};
                amb_str = 0.50f;
                sun_col = Vec3{1.38f, 1.28f, 1.12f};
            } else if (wt == WeatherType::Blizzard) {
                sky_amb = Vec3{0.44f, 0.54f, 0.68f};
                amb_str = 0.52f;
                sun_col = Vec3{1.32f, 1.36f, 1.44f};
            } else if (wt == WeatherType::Fog) {
                sky_amb = Vec3{0.38f, 0.44f, 0.50f};
                amb_str = 0.48f;
                sun_col = Vec3{1.36f, 1.26f, 1.06f};
            }
            if (is_night) {
                sky_amb = Vec3{0.18f, 0.26f, 0.46f};
                amb_str = 0.36f;
                sun_col = Vec3{0.82f, 0.88f, 1.08f};
            }
            fill_frame_uniforms(*uniforms, view, proj, eye, width, height,
                                time_sec, static_cast<float>(snap.tick), alpha,
                                sky_amb, amb_str, sun_col);
            set_sun(*uniforms, is_night ? 28.0f : 38.0f, 132.0f);
        }
        uniforms->sun_dir[3] = 1.0f;
        glBindBufferRange(GL_UNIFORM_BUFFER, BIND_UBO_FRAME, frame_ring.buffer(),
                          static_cast<GLintptr>(frame_ring.slot_offset()), sizeof(FrameUniforms));

        entity_renderer.begin_frame(static_cast<int>(frame_count));
        entity_renderer.feed().clear();
        blips.clear();
        for (u32 i = 0u; i < snap.entity_count; ++i) {
            EntityInstance inst = snap.entities[i];
            const u32 arch  = inst.model();
            const u32 owner = inst.owner();
            const u32 flg   = inst.flags();
            u32 vis_model = 4u;
            float vis_scale = 1.0f;
            const u8 owner_age = (owner < MAX_PLAYERS) ? snap.player_age[owner] : 0u;
            u8 wonder_var = 0u;
            if (arch == 113u) {
                for (u32 bi = 0u; bi < snap.building_count; ++bi) {
                    if (snap.buildings[bi].mirror_handle == snap.entity_handles[i]) {
                        const u8 wt = snap.buildings[bi].wonder_type;
                        if (wt > 0u && wt < static_cast<u8>(WonderType::Count)) {
                            wonder_var = get_wonder_spec(static_cast<WonderType>(wt)).visual_variant;
                        }
                        break;
                    }
                }
            }
            map_archetype_to_visual(arch, owner_age, vis_model, vis_scale, wonder_var);
            inst.ids   = entity_pack_ids(vis_model, owner, flg);
            inst.scale = vis_scale;
            if (arch >= 100u) {
                const float r_fp = (arch == 100u) ? 11.0f : 8.0f;
                float gy = sample_building_ground_y(sampler, inst.pos_curr[0], inst.pos_curr[2], r_fp, 1.4f);
                // Rising construction silhouette when building is still under construction
                for (u32 bi = 0u; bi < snap.building_count; ++bi) {
                    if (snap.buildings[bi].mirror_handle == snap.entity_handles[i]) {
                        if (snap.buildings[bi].completed == 0u) {
                            const float prog = std::clamp(snap.buildings[bi].progress, 0.10f, 1.0f);
                            gy -= (1.0f - prog) * 3.6f;
                            inst.scale = vis_scale * (0.72f + 0.28f * prog);
                        }
                        break;
                    }
                }
                inst.pos_prev[1] = gy;
                inst.pos_curr[1] = gy;
            } else if (arch == ARCHETYPE_FIGHTER || arch == ARCHETYPE_BOMBER || arch == ARCHETYPE_UCAV || arch == ARCHETYPE_FPV) {
                // True 3D flight altitude above terrain/ocean with smooth aerodynamic bob
                const float g_prev = std::max(0.0f, sampler.height_m(inst.pos_prev[0], inst.pos_prev[2]));
                const float g_curr = std::max(0.0f, sampler.height_m(inst.pos_curr[0], inst.pos_curr[2]));
                const float cruise = (arch == ARCHETYPE_FPV) ? 14.0f : ((arch == ARCHETYPE_BOMBER) ? 26.0f : 21.0f);
                const float bob = std::sin(time_sec * 2.1f + static_cast<float>(i) * 0.73f) * 0.65f;
                inst.pos_prev[1] = g_prev + cruise + bob;
                inst.pos_curr[1] = g_curr + cruise + bob;
            } else if (arch == ARCHETYPE_WARSHIP || arch == ARCHETYPE_SUBMARINE || arch == ARCHETYPE_FISHING_BOAT || arch == ARCHETYPE_NAVAL_TRANSPORT) {
                // Naval buoyancy on ocean surface (submarines ride partially submerged)
                const float w_prev = std::max(0.0f, sampler.height_m(inst.pos_prev[0], inst.pos_prev[2]));
                const float w_curr = std::max(0.0f, sampler.height_m(inst.pos_curr[0], inst.pos_curr[2]));
                const float sub_off = (arch == ARCHETYPE_SUBMARINE) ? -0.35f : 0.18f;
                const float wave = std::sin(time_sec * 1.7f + static_cast<float>(i) * 1.11f) * 0.14f;
                inst.pos_prev[1] = w_prev + sub_off + wave;
                inst.pos_curr[1] = w_curr + sub_off + wave;
            } else {
                inst.pos_prev[1] = sampler.height_m(inst.pos_prev[0], inst.pos_prev[2]);
                inst.pos_curr[1] = sampler.height_m(inst.pos_curr[0], inst.pos_curr[2]);
            }
            entity_renderer.feed().add(inst);

            if (blips.size() < 1024u) {
                bool show_blip = (owner == 0u || !fog_enabled);
                if (!show_blip) {
                    const u32 fx_c = static_cast<u32>(std::clamp(static_cast<int>(inst.pos_curr[0] * (512.0f / 4096.0f)), 0, 511));
                    const u32 fz_c = static_cast<u32>(std::clamp(static_cast<int>(inst.pos_curr[2] * (512.0f / 4096.0f)), 0, 511));
                    const u8 fv = snap.fog_vis[fz_c * 512u + fx_c];
                    show_blip = (arch >= 100u) ? (fv >= 128u) : (fv >= 255u);
                }
                if (show_blip) {
                    const Vec4 c = overlay_palette(static_cast<u8>(owner + 1u));
                    const u32 shape_a = (arch == 100u) ? 254u : 255u; // 254 = City star icon, 255 = standard circle
                    const u32 rgba = (shape_a << 24)
                                   | (static_cast<u32>(std::clamp(c.z * 255.0f, 0.0f, 255.0f)) << 16)
                                   | (static_cast<u32>(std::clamp(c.y * 255.0f, 0.0f, 255.0f)) << 8)
                                   |  static_cast<u32>(std::clamp(c.x * 255.0f, 0.0f, 255.0f));
                    const float rad = (arch == 100u) ? 6.5f : ((arch >= 100u) ? 4.0f : 2.2f);
                    blips.push_back(Blip{ inst.pos_curr[0], inst.pos_curr[2], rgba, rad });
                }
            }
        }
        // Sprint 4: Submit dying unit corpses playing full 12-frame Die fall animation
        if (sim_bridge.dying_corpse_count() > 0u) {
            bridge::DyingCorpse corpse_buf[64]{};
            const u32 cn = sim_bridge.copy_dying_corpses(corpse_buf, 64u);
            for (u32 ci = 0u; ci < cn; ++ci) {
                EntityInstance inst = corpse_buf[ci].instance;
                u32 vis_model = 4u;
                float vis_scale = 1.0f;
                const u8 owner_age = (corpse_buf[ci].player_id < MAX_PLAYERS)
                                   ? snap.player_age[corpse_buf[ci].player_id] : 0u;
                map_archetype_to_visual(corpse_buf[ci].archetype_id, owner_age, vis_model, vis_scale);
                inst.ids   = entity_pack_ids(vis_model, corpse_buf[ci].player_id & 0x0Fu, 0u);
                inst.scale = vis_scale;
                const float gy = sampler.height_m(inst.pos_curr[0], inst.pos_curr[2]);
                const float sink = std::max(0.0f, inst.anim_t - 0.75f) * 1.4f;
                inst.pos_prev[1] = gy - sink;
                inst.pos_curr[1] = gy - sink;
                entity_renderer.feed().add(inst);
            }
        }

        // Sprint 5: Render rising construction scaffolding around incomplete buildings
        {
            EntityInstance scaff_buf[64]{};
            const u32 sn = bridge::SimBridge::emit_construction_scaffolding(snap, scaff_buf, 64u);
            for (u32 si = 0u; si < sn; ++si) {
                const float gy = sample_building_ground_y(sampler, scaff_buf[si].pos_curr[0], scaff_buf[si].pos_curr[2], 8.0f, 0.8f);
                scaff_buf[si].pos_prev[1] = gy;
                scaff_buf[si].pos_curr[1] = gy;
                entity_renderer.feed().add(scaff_buf[si]);
            }
        }

        // Sprint 3: Rich 3D Resource Clusters & Cartographic Minimap Markers
        auto near_city_plaza = [&](float px, float pz) -> bool {
            for (u32 b = 0u; b < snap.building_count; ++b) {
                if (snap.buildings[b].type_id == 0u) {
                    const float dx = px - snap.buildings[b].x;
                    const float dz = pz - snap.buildings[b].z;
                    if (dx * dx + dz * dz < 28.0f * 28.0f) return true;
                }
            }
            return false;
        };
        for (u32 r = 0u; r < snap.resource_node_count; ++r) {
            const auto& rn = snap.resource_nodes[r];
            if (rn.amount == 0u) continue;
            const float wy = sampler.height_m(rn.x, rn.z);
            const u32 h0 = (r + 1u) * 2654435761u;

            auto push_prop = [&](u32 model_id, float px, float pz, float sc, float yaw) {
                EntityInstance pi{};
                const float py = sampler.height_m(px, pz);
                pi.pos_prev[0] = pi.pos_curr[0] = px;
                pi.pos_prev[1] = pi.pos_curr[1] = py;
                pi.pos_prev[2] = pi.pos_curr[2] = pz;
                pi.yaw_prev = pi.yaw_curr = yaw;
                pi.scale = sc;
                pi.hp = 1.0f;
                pi.ids = entity_pack_ids(model_id, 0u, 0u);
                entity_renderer.feed().add(pi);
            };
            if (rn.kind == 0u) {
                // TIMBER: Dense 12-16 tree harvestable grove with forest-floor undergrowth & stumps
                const u32 tree_count = 12u + (r % 5u);
                for (u32 t = 0u; t < tree_count; ++t) {
                    const u32 ht = h0 ^ (t * 2246822519u);
                    const float ang = static_cast<float>(t) * (6.28318f / static_cast<float>(tree_count))
                                    + static_cast<float>(ht & 255u) * (0.45f / 255.0f);
                    const float ring = (t < 4u) ? (3.5f + static_cast<float>((ht >> 8) & 255u) * (4.5f / 255.0f))
                                                : (9.0f + static_cast<float>((ht >> 8) & 255u) * (9.5f / 255.0f));
                    const float tx = rn.x + std::cos(ang) * ring;
                    const float tz = rn.z + std::sin(ang) * ring;
                    if (near_city_plaza(tx, tz)) continue;
                    const u32 tree_mid = ((ht >> 16) & 1u) ? 55u : 54u; // pine / oak mix
                    const float tsc = 0.78f + static_cast<float>((ht >> 20) & 255u) * (0.44f / 255.0f);
                    const float tyaw = static_cast<float>((ht >> 12) & 255u) * (6.28318f / 255.0f);
                    push_prop(tree_mid, tx, tz, tsc, tyaw);
                }
                // Forest-floor undergrowth bushes & cut-timber stumps
                for (u32 u = 0u; u < 4u; ++u) {
                    const float ang = static_cast<float>(u) * 1.5708f + 0.52f;
                    const float bx = rn.x + std::cos(ang) * (5.5f + static_cast<float>(u) * 1.6f);
                    const float bz = rn.z + std::sin(ang) * (5.5f + static_cast<float>(u) * 1.6f);
                    if (!near_city_plaza(bx, bz)) {
                        push_prop((u < 3u) ? 58u : 57u, bx, bz, (u < 3u) ? 1.05f : 0.60f, ang);
                    }
                }
            } else if (rn.kind == 1u) {
                // METAL: Multi-boulder rocky outcrop with exposed iron & copper/gold ore veins
                push_prop(61u, rn.x,         rn.z,         2.05f, 0.30f);
                push_prop(61u, rn.x - 4.2f,  rn.z + 2.8f,  1.45f, 2.15f);
                push_prop(61u, rn.x + 3.6f,  rn.z - 3.4f,  1.25f, 4.40f);
                push_prop(57u, rn.x + 5.2f,  rn.z + 2.4f,  1.65f, 1.90f);
                push_prop(57u, rn.x - 5.0f,  rn.z - 3.8f,  1.35f, 3.55f);
                push_prop(57u, rn.x + 1.0f,  rn.z + 5.4f,  1.05f, 0.85f);
                push_prop(60u, rn.x + 2.4f,  rn.z + 1.2f,  0.82f, 1.10f);
                push_prop(60u, rn.x - 2.6f,  rn.z - 1.5f,  0.68f, 3.80f);
            } else if (rn.kind == 2u) {
                // OIL: Industrial wellhead derrick + dark bubbling seep containment rocks
                push_prop(62u, rn.x,        rn.z,        1.55f, 0.0f);
                push_prop(57u, rn.x + 5.2f, rn.z + 3.4f, 0.72f, 0.6f);
                push_prop(57u, rn.x - 5.0f, rn.z + 3.8f, 0.68f, 2.2f);
                push_prop(57u, rn.x + 4.4f, rn.z - 4.5f, 0.64f, 3.9f);
                push_prop(57u, rn.x - 4.6f, rn.z - 4.2f, 0.70f, 5.1f);
            } else if (rn.kind == 3u) {
                // ANCIENT RUINS: Weathered temple relic & colonnade stone monolith pillars
                push_prop(64u, rn.x,        rn.z,        2.35f, 0.5f);
                push_prop(64u, rn.x + 5.8f, rn.z - 2.6f, 1.15f, 1.4f);
                push_prop(64u, rn.x - 5.4f, rn.z + 3.2f, 1.08f, 2.8f);
                push_prop(57u, rn.x + 3.6f, rn.z + 5.2f, 1.05f, 0.7f);
                push_prop(57u, rn.x - 4.2f, rn.z - 4.8f, 0.96f, 4.1f);
            } else if (rn.kind == 4u) {
                // RARE SILK: Mulberry grove & golden silk bales
                push_prop(56u, rn.x - 3.5f, rn.z - 2.5f, 0.92f, 0.4f);
                push_prop(58u, rn.x + 3.2f, rn.z + 2.0f, 1.35f, 1.6f);
                push_prop(58u, rn.x - 2.8f, rn.z + 3.4f, 1.20f, 3.1f);
                push_prop(60u, rn.x + 1.2f, rn.z - 1.8f, 1.15f, 0.8f);
            } else if (rn.kind == 5u) {
                // RARE SPICE: Lush aromatic spice bushes & saffron trade chests
                push_prop(58u, rn.x,        rn.z,        1.50f, 0.2f);
                push_prop(58u, rn.x + 4.0f, rn.z - 2.5f, 1.30f, 1.8f);
                push_prop(58u, rn.x - 3.8f, rn.z + 2.8f, 1.25f, 3.4f);
                push_prop(60u, rn.x + 2.2f, rn.z + 3.2f, 1.10f, 2.4f);
                push_prop(60u, rn.x - 2.5f, rn.z - 3.0f, 0.95f, 4.7f);
            } else if (rn.kind == 6u) {
                // RARE URANIUM: Crystalline mineral outcrop & fractured granite
                push_prop(63u, rn.x,        rn.z,        1.85f, 0.5f);
                push_prop(63u, rn.x + 3.6f, rn.z - 2.4f, 1.30f, 2.1f);
                push_prop(63u, rn.x - 3.2f, rn.z + 2.8f, 1.20f, 4.0f);
                push_prop(57u, rn.x + 4.8f, rn.z + 3.0f, 1.15f, 1.1f);
                push_prop(61u, rn.x - 4.4f, rn.z - 2.8f, 1.10f, 3.3f);
            } else {
                // RARE GEMS / DIAMONDS: Sparkling crystal & precious vein cluster
                push_prop(63u, rn.x,        rn.z,        1.90f, 0.9f);
                push_prop(63u, rn.x - 3.4f, rn.z - 2.2f, 1.35f, 2.6f);
                push_prop(60u, rn.x + 3.5f, rn.z + 1.8f, 1.25f, 1.4f);
                push_prop(60u, rn.x - 1.5f, rn.z + 3.6f, 1.05f, 4.2f);
                push_prop(57u, rn.x + 4.2f, rn.z - 3.2f, 1.00f, 5.0f);
            }
            (void)wy;

            if (blips.size() < 1180u) {
                bool show_rn = !fog_enabled;
                if (!show_rn) {
                    const u32 fx_c = static_cast<u32>(std::clamp(static_cast<int>(rn.x * (512.0f / 4096.0f)), 0, 511));
                    const u32 fz_c = static_cast<u32>(std::clamp(static_cast<int>(rn.z * (512.0f / 4096.0f)), 0, 511));
                    show_rn = (snap.fog_vis[fz_c * 512u + fx_c] >= 128u);
                }
                if (show_rn) {
                    u32 rgba = 0xFF40D050u;
                    float rad = 2.6f;
                    if (rn.kind == 1u) { rgba = 0xFFD8D8E8u; rad = 2.8f; }
                    else if (rn.kind == 2u) { rgba = 0xFFE88830u; rad = 2.8f; }
                    else if (rn.kind == 3u) { rgba = 0xFD30E0FFu; rad = 4.2f; } // Diamond marker
                    else if (rn.kind == 4u) { rgba = 0xFDEB8FF5u; rad = 4.6f; } // Rare Silk diamond
                    else if (rn.kind == 5u) { rgba = 0xFD38A4FFu; rad = 4.6f; } // Rare Spice diamond
                    else if (rn.kind == 6u) { rgba = 0xFD52FF7Au; rad = 4.6f; } // Rare Uranium diamond
                    else if (rn.kind >= 7u) { rgba = 0xFDFFF06Bu; rad = 4.6f; } // Rare Diamonds diamond
                    blips.push_back(Blip{ rn.x, rn.z, rgba, rad });
                }
            }
        }

        // Step 3a: Decorative continent forests & highland boulders
        for (const WorldProp& wp : world_props) {
            EntityInstance pi{};
            pi.pos_prev[0] = pi.pos_curr[0] = wp.x;
            pi.pos_prev[1] = pi.pos_curr[1] = wp.y;
            pi.pos_prev[2] = pi.pos_curr[2] = wp.z;
            pi.yaw_prev = pi.yaw_curr = wp.yaw;
            pi.scale = wp.scale;
            pi.hp = 1.0f;
            pi.ids = entity_pack_ids(wp.model_id, 0u, 0u);
            entity_renderer.feed().add(pi);
        }

        // Step 3b: Living City Center suburb houses (grow with player Age)
        for (u32 b = 0u; b < snap.building_count; ++b) {
            const auto& bi = snap.buildings[b];
            if (bi.type_id != 0u || bi.completed == 0u) continue;
            const u32 p_age = (bi.player_id < MAX_PLAYERS) ? static_cast<u32>(snap.player_age[bi.player_id]) : 0u;
            const u32 houses = 2u + std::min(4u, p_age);
            for (u32 h = 0u; h < houses; ++h) {
                const float ang = static_cast<float>(h) * (6.28318f / static_cast<float>(houses)) + 0.45f;
                const float dist = 19.0f + static_cast<float>(h & 1u) * 5.0f;
                const float hx = std::clamp(bi.x + std::cos(ang) * dist, 16.0f, 4080.0f);
                const float hz = std::clamp(bi.z + std::sin(ang) * dist, 16.0f, 4080.0f);
                const float hy = sample_building_ground_y(sampler, hx, hz, 3.5f, 0.9f);
                if (hy < 0.5f) continue;
                EntityInstance hi{};
                hi.pos_prev[0] = hi.pos_curr[0] = hx;
                hi.pos_prev[1] = hi.pos_curr[1] = hy;
                hi.pos_prev[2] = hi.pos_curr[2] = hz;
                hi.yaw_prev = hi.yaw_curr = ang + 1.57f;
                hi.scale = 0.72f;
                hi.hp = 1.0f;
                const u8 h_age = (bi.player_id < MAX_PLAYERS) ? snap.player_age[bi.player_id] : 0u;
                const u32 house_model = (h_age >= 5u) ? 82u : ((h_age >= 3u) ? 81u : 39u);
                hi.ids = entity_pack_ids(house_model, bi.player_id, 0u); // Ancient -> Gunpowder -> Modern house
                entity_renderer.feed().add(hi);
            }
        }

        // Step 3c: 3D visible projectile meshes (arrows/shells/missiles)
        for (u32 pr = 0u; pr < snap.projectile_count; ++pr) {
            const auto& rp = snap.projectiles[pr];
            const float dx = rp.pos_curr[0] - rp.pos_prev[0];
            const float dz = rp.pos_curr[2] - rp.pos_prev[2];
            const float yaw = (dx * dx + dz * dz > 1e-6f) ? std::atan2(dx, dz) : 0.0f;
            u32 pmodel = 65u; float pscale = 2.0f;
            if (rp.kind == 1u || rp.kind == 3u) { pmodel = 66u; pscale = 2.4f; }
            else if (rp.kind == 2u || rp.kind == 4u || rp.kind == 5u) { pmodel = 68u; pscale = 2.6f; }
            const float g0 = sampler.height_m(rp.pos_prev[0], rp.pos_prev[2]);
            const float g1 = sampler.height_m(rp.pos_curr[0], rp.pos_curr[2]);
            EntityInstance pi{};
            pi.pos_prev[0] = rp.pos_prev[0]; pi.pos_prev[1] = g0 + rp.pos_prev[1] + 1.5f; pi.pos_prev[2] = rp.pos_prev[2];
            pi.pos_curr[0] = rp.pos_curr[0]; pi.pos_curr[1] = g1 + rp.pos_curr[1] + 1.5f; pi.pos_curr[2] = rp.pos_curr[2];
            pi.yaw_prev = pi.yaw_curr = yaw;
            pi.scale = pscale;
            pi.hp = 1.0f;
            pi.ids = entity_pack_ids(pmodel, rp.player_id, 0u);
            entity_renderer.feed().add(pi);
        }

        entity_renderer.upload();
        entity_renderer.cull(*uniforms, alpha, time_sec, false);
        if (marks_ready) {
            marks_renderer.update_ubo(*uniforms, 1.0f);
            marks_renderer.cull(entity_renderer, shader_lib);
        }

        lighting.update(*uniforms, cam, LIGHT_FLAG_CSM | LIGHT_FLAG_TERRAIN_SHADOW);
        lighting.render_shadows(entity_renderer, shader_lib);

        glDepthMask(GL_TRUE);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_GREATER);
        const float fog_color[4] = { 0.58f, 0.66f, 0.78f, 1.0f };
        hdr_target.clear(fog_color);
        glBindFramebuffer(GL_FRAMEBUFFER, hdr_target.fbo());
        glViewport(0, 0, width, height);

        terrain_renderer.frame_begin(eye, frustum_from_view_proj(view_proj));
        terrain_renderer.draw_terrain(shader_lib.program(ProgramId::TerrainOvl));
        entity_renderer.draw(*uniforms);
        terrain_renderer.draw_ocean(shader_lib.program(ProgramId::OceanOvl));
        terrain_renderer.frame_end();

        // Gate 14: GPU Particles
        particles.begin_frame();
        vfx_spawns.clear();
        if (snap.tick != last_vfx_tick) {
            ParticleSpawn ev_buf[256]{};
            const u32 ev_n = bridge::SimBridge::translate_events_to_vfx(snap.events, ev_buf, 256u);
            for (u32 i = 0u; i < ev_n; ++i) vfx_spawns.push_back(ev_buf[i]);
            last_vfx_tick = snap.tick;
        }
        if (snap.projectile_count > 0u) {
            ParticleSpawn tr_buf[512]{};
            const u32 tr_n = bridge::SimBridge::emit_projectile_tracers(snap, tr_buf, 512u);
            for (u32 i = 0u; i < tr_n; ++i) {
                tr_buf[i].pos[1] += sampler.height_m(tr_buf[i].pos[0], tr_buf[i].pos[2]) + 1.2f;
                vfx_spawns.push_back(tr_buf[i]);
            }
        }
        // Sprint 4: Living world VFX (construction dust/sparks, damaged building smoke/fire, ship wakes)
        if ((frame_count % 6u) == 0u) {
            ParticleSpawn wl_buf[384]{};
            const u32 wl_n = bridge::SimBridge::emit_world_life_vfx(snap, time_sec, wl_buf, 384u);
            for (u32 i = 0u; i < wl_n && vfx_spawns.size() < 640u; ++i) {
                const u8 pflags = static_cast<u8>((wl_buf[i].packed_meta >> 16u) & 0xFFu);
                if ((pflags & VFX_FLAG_OCEAN_FADE) == 0u) {
                    wl_buf[i].pos[1] += sampler.height_m(wl_buf[i].pos[0], wl_buf[i].pos[2]);
                }
                vfx_spawns.push_back(wl_buf[i]);
            }
        }
        // Audio cues & Click-to-Jump Tactical Event Feed on Age-Up, Wonder Built, Under-Attack, and CTW Resolve
        alert_feed.update(static_cast<float>(frame_dt));
        if (snap.match_over != 0u && ui_state.in_ctw_battle && !ui_state.ctw_battle_resolved) {
            ui_state.ctw_battle_resolved = true;
            if (ctw_state.active_target_territory < bridge::CTW_NUM_TERRITORIES) {
                bridge::ctw_resolve_battle_mode(ctw_state, ctw_state.active_target_territory, snap.winner_player_id == 0u, ui_state.ctw_raze_mode);
            }
        }
        if (snap.player_age[0] > last_p0_age) {
            last_p0_age = snap.player_age[0];
            bridge::SimEvent sfx_ev{}; sfx_ev.tick = snap.tick; sfx_ev.pos[0] = cam.x; sfx_ev.pos[2] = cam.z;
            sfx_ev.type = bridge::SimEventType::AgeAdvanced; sim_bridge.emit_event(sfx_ev);
            char abuf[56]{};
            std::snprintf(abuf, sizeof(abuf), "AGE ADVANCED: %s", get_age_spec(snap.player_age[0]).name);
            alert_feed.push(abuf, p0_x, p0_z, ui_theme::ACCENT, 14.0f);
        }
        if (snap.player_wonders[0] > last_p0_wonders) {
            last_p0_wonders = snap.player_wonders[0];
            bridge::SimEvent sfx_ev{}; sfx_ev.tick = snap.tick; sfx_ev.pos[0] = cam.x; sfx_ev.pos[2] = cam.z;
            sfx_ev.type = bridge::SimEventType::WonderBuilt; sim_bridge.emit_event(sfx_ev);
            toast.show("NATIONAL WONDER COMPLETED! WONDER VICTORY COUNTDOWN STARTED!", Vec4{1.0f, 0.88f, 0.30f, 1.0f}, 4.0f);
            alert_feed.push("NATIONAL WONDER COMPLETED!", p0_x, p0_z, ui_theme::ACCENT, 16.0f);
        }
        if (snap.player_under_attack_tick[0] > last_p0_attack_tick + 60u) {
            last_p0_attack_tick = snap.player_under_attack_tick[0];
            const float ux = static_cast<float>(snap.player_under_attack_x[0]);
            const float uz = static_cast<float>(snap.player_under_attack_z[0]);
            bridge::SimEvent sfx_ev{}; sfx_ev.tick = snap.tick; sfx_ev.pos[0] = ux; sfx_ev.pos[2] = uz;
            sfx_ev.type = bridge::SimEventType::AlertUnderAttack; sim_bridge.emit_event(sfx_ev);
            alert_feed.push("FORCES UNDER ATTACK! [CLICK]", ux, uz, ui_theme::CRIMSON, 12.0f);
        }
        if (!vfx_spawns.empty()) {
            (void)particles.emit_batch(vfx_spawns.data(), static_cast<u32>(vfx_spawns.size()));
        }
        particles.simulate(static_cast<float>(frame_dt), CAM_NEAR, CAM_FAR, 1.5f, shader_lib,
                           VFX_FLAG_SOFT_DEPTH | VFX_FLAG_OCEAN_FADE, 0.35f, 0.0f, time_sec);
        particles.draw(hdr_target.fbo(), width, height, hdr_target.depth_tex(), shader_lib);
        particles.end_frame();

        postfx.run_bloom(hdr_target.color_tex(), shader_lib);
        postfx.present_aces(hdr_target.color_tex(), 0u,
                            static_cast<u32>(win_w), static_cast<u32>(win_h), shader_lib);
        if (marks_ready) {
            marks_renderer.draw(shader_lib, 0u, static_cast<u32>(win_w), static_cast<u32>(win_h));
        }

        float quad_xz[8]{};
        float cam_pos[3] = { eye.x, eye.y, eye.z };
        camera_ground_quad(last_inv_vp.m, cam_pos, sampler, quad_xz);
        MinimapRenderer::Scene msc{};
        for (int q = 0; q < 8; ++q) msc.quad_xz[q] = quad_xz[q];
        msc.blips = blips.data();
        msc.blip_count = static_cast<int>(blips.size());
        msc.fog_on = fog_enabled;
        minimap.render(msc, time_sec);
        minimap.blit(minimap_rect, win_w, win_h);

        // 7. Phase B+C+D+E: In-Viewport 2D HUD & World Markers
        hud_gfx.begin(win_w, win_h);

        // 7a. Phase C+D: World Resource Node markers — strictly FoW-gated + crisp dark translucent pills
        for (u32 r = 0u; r < snap.resource_node_count; ++r) {
            const auto& rn = snap.resource_nodes[r];
            if (rn.amount == 0u) continue;
            if (fog_enabled && !snap.is_fog_explored(rn.x, rn.z)) continue;
            const float wy = sampler.height_m(rn.x, rn.z) + 2.5f;
            float sx = 0.0f, sy = 0.0f;
            if (!project_world_to_screen(last_vp, rn.x, wy, rn.z, win_w, win_h, sx, sy)) continue;
            if (sx < -60.0f || sx > win_w + 60.0f || sy < TOP_BAR_H + 14.0f || sy > win_h - 40.0f) continue;

            const char* lbl = "TIMBER";
            Vec4 col{0.58f, 0.96f, 0.48f, 1.00f};
            u32 rcell = render::HudArtCell::ResTimber;
            if (rn.kind == 1u)      { lbl = "METAL";    col = Vec4{0.88f, 0.92f, 1.00f, 1.00f}; rcell = render::HudArtCell::ResMetal; }
            else if (rn.kind == 2u) { lbl = "OIL";      col = Vec4{0.58f, 0.88f, 1.00f, 1.00f}; rcell = render::HudArtCell::ResOil; }
            else if (rn.kind == 3u) { lbl = "RUINS";    col = Vec4{1.00f, 0.88f, 0.34f, 1.00f}; rcell = render::HudArtCell::WonderPyramids; }
            else if (rn.kind == 4u) { lbl = "SILK";     col = Vec4{0.98f, 0.68f, 0.94f, 1.00f}; rcell = render::HudArtCell::ResWealth; }
            else if (rn.kind == 5u) { lbl = "SPICE";    col = Vec4{1.00f, 0.74f, 0.34f, 1.00f}; rcell = render::HudArtCell::ResWealth; }
            else if (rn.kind == 6u) { lbl = "URANIUM";  col = Vec4{0.56f, 1.00f, 0.44f, 1.00f}; rcell = render::HudArtCell::ResKnowledge; }
            else if (rn.kind == 7u) { lbl = "DIAMONDS"; col = Vec4{0.54f, 0.96f, 1.00f, 1.00f}; rcell = render::HudArtCell::ResWealth; }

            const bool use_art = hud_gfx.has_art_icons();
            const float lbl_scale = 1.08f;
            const float tw = HudRenderer::text_width(lbl, lbl_scale);
            const float icon_pad = use_art ? 18.0f : 12.0f;
            const float pill_w = icon_pad + tw + 10.0f;
            const float pill_h = 18.0f;
            const float pill_x = sx - pill_w * 0.5f;
            const float pill_y = sy - 24.0f;
            hud_gfx.rect(pill_x, pill_y, pill_w, pill_h, Vec4{0.031f, 0.035f, 0.055f, 0.88f});
            hud_gfx.rect_outline(pill_x, pill_y, pill_w, pill_h, 1.0f, Vec4{col.x, col.y, col.z, 0.72f});
            if (use_art) {
                hud_gfx.art_icon(pill_x + 3.0f, pill_y + 2.0f, 14.0f, rcell);
            } else {
                hud_gfx.rect(pill_x + 4.0f, pill_y + 5.0f, 7.0f, 7.0f, col);
            }
            draw_text_shadow(hud_gfx, pill_x + icon_pad + 2.0f, pill_y + 5.0f, lbl_scale, col, lbl);
        }

        // 7b-00. Step 3: Visual Trade Route Road Dots (between friendly Cities/Markets) & Caravan Badges
        {
            float hx[16]{}, hz[16]{};
            u32 hcnt = 0u;
            bool has_mkt = false;
            float mx0 = 0.0f, mz0 = 0.0f;
            for (u32 b = 0u; b < snap.building_count; ++b) {
                const auto& bi = snap.buildings[b];
                if (bi.player_id != 0u || bi.completed == 0u) continue;
                const auto bt = static_cast<BuildingType>(bi.type_id);
                if (bt == BuildingType::CityCenter && hcnt < 16u) {
                    hx[hcnt] = bi.x; hz[hcnt] = bi.z; hcnt++;
                } else if (bt == BuildingType::Market) {
                    if (!has_mkt) { mx0 = bi.x; mz0 = bi.z; }
                    has_mkt = true;
                }
            }
            if (has_mkt && hcnt > 0u) {
                if (hcnt == 1u) { hx[hcnt] = mx0; hz[hcnt] = mz0; hcnt++; }
                for (u32 h = 0u; h + 1u < hcnt; ++h) {
                    constexpr int DOTS = 12;
                    for (int k = 1; k < DOTS; ++k) {
                        const float t = static_cast<float>(k) / static_cast<float>(DOTS);
                        const float rx = hx[h] + (hx[h + 1u] - hx[h]) * t;
                        const float rz = hz[h] + (hz[h + 1u] - hz[h]) * t;
                        const float ry = sampler.height_m(rx, rz) + 0.35f;
                        float sx = 0.0f, sy = 0.0f;
                        if (project_world_to_screen(last_vp, rx, ry, rz, win_w, win_h, sx, sy) &&
                            sx >= 0.0f && sx <= win_w && sy >= TOP_BAR_H && sy <= win_h) {
                            hud_gfx.ring(sx, sy, 4.5f, 2.6f, 1.5f, 0.45f, Vec4{0.96f, 0.80f, 0.32f, 0.55f});
                        }
                    }
                }
            }
            for (u32 i = 0u; i < snap.entity_count; ++i) {
                const auto& inst = snap.entities[i];
                if (inst.owner() != 0u || inst.model() != ARCHETYPE_CARAVAN) continue;
                const float gy = sampler.height_m(inst.pos_curr[0], inst.pos_curr[2]) + 3.0f;
                float sx = 0.0f, sy = 0.0f;
                if (project_world_to_screen(last_vp, inst.pos_curr[0], gy, inst.pos_curr[2], win_w, win_h, sx, sy) &&
                    sx >= 0.0f && sx <= win_w && sy >= TOP_BAR_H && sy <= win_h) {
                    draw_text_shadow(hud_gfx, sx - 16.0f, sy - 22.0f, 0.95f, Vec4{0.98f, 0.84f, 0.28f, 0.92f}, "TRADE");
                }
            }
        }

                // 7b-0. Step 2: Supply Wagon 48 m Logistics Aura Rings & Hostile Border Attrition Badges
        for (u32 i = 0u; i < snap.entity_count; ++i) {
            const auto& inst = snap.entities[i];
            if (inst.owner() != 0u) continue;
            const u32 arch_u = inst.model();
            if (arch_u == ARCHETYPE_GENERAL) {
                const float gx = inst.pos_curr[0];
                const float gz = inst.pos_curr[2];
                const float gy = sampler.height_m(gx, gz) + 0.38f;
                float cx = 0.0f, cy = 0.0f, ex = 0.0f, ey = 0.0f;
                if (project_world_to_screen(last_vp, gx, gy, gz, win_w, win_h, cx, cy)) {
                    const bool is_sel = hud.selection().contains(snap.entity_handles[i]);
                    if (is_sel && project_world_to_screen(last_vp, gx + static_cast<float>(GENERAL_AURA_M), gy, gz, win_w, win_h, ex, ey)) {
                        const float rx = std::clamp(std::fabs(ex - cx), 28.0f, 185.0f);
                        hud_gfx.ring(cx, cy, rx, rx * 0.54f, 1.6f, 0.03f, Vec4{0.98f, 0.84f, 0.28f, 0.44f});
                    } else {
                        hud_gfx.ring(cx, cy, 17.0f, 9.5f, 1.6f, 0.05f, Vec4{0.96f, 0.80f, 0.26f, 0.42f});
                    }
                    draw_text_shadow(hud_gfx, cx - 12.0f, cy - 26.0f, 1.0f, Vec4{1.0f, 0.88f, 0.32f, 0.94f}, "GEN");
                }
            } else if (arch_u == ARCHETYPE_SUPPLY_WAGON) {
                const float gx = inst.pos_curr[0];
                const float gz = inst.pos_curr[2];
                const float gy = sampler.height_m(gx, gz) + 0.35f;
                float cx = 0.0f, cy = 0.0f, ex = 0.0f, ey = 0.0f;
                if (project_world_to_screen(last_vp, gx, gy, gz, win_w, win_h, cx, cy)) {
                    const bool is_sel = hud.selection().contains(snap.entity_handles[i]);
                    if (is_sel && project_world_to_screen(last_vp, gx + static_cast<float>(SUPPLY_WAGON_AURA_M), gy, gz, win_w, win_h, ex, ey)) {
                        const float rx = std::clamp(std::fabs(ex - cx), 30.0f, 195.0f);
                        hud_gfx.ring(cx, cy, rx, rx * 0.54f, 1.5f, 0.025f, Vec4{0.34f, 0.88f, 0.96f, 0.38f});
                    } else {
                        hud_gfx.ring(cx, cy, 16.0f, 9.0f, 1.5f, 0.04f, Vec4{0.32f, 0.84f, 0.94f, 0.36f});
                    }
                }
            } else if (arch_u < 100u && arch_u != 4u && arch_u != 5u && arch_u != 7u) {
                const int gx_cell = std::clamp(static_cast<int>(inst.pos_curr[0] / 8.0f), 0, 511);
                const int gz_cell = std::clamp(static_cast<int>(inst.pos_curr[2] / 8.0f), 0, 511);
                const u8 cell_owner = snap.territory_owner[gz_cell * 512 + gx_cell];
                if (cell_owner != 0u && cell_owner != 1u) {
                    bool supplied = false;
                    constexpr float AURA_SQ = static_cast<float>(SUPPLY_WAGON_AURA_M * SUPPLY_WAGON_AURA_M);
                    for (u32 w = 0u; w < snap.entity_count; ++w) {
                        if (snap.entities[w].owner() != 0u || snap.entities[w].model() != ARCHETYPE_SUPPLY_WAGON) continue;
                        const float dx = inst.pos_curr[0] - snap.entities[w].pos_curr[0];
                        const float dz = inst.pos_curr[2] - snap.entities[w].pos_curr[2];
                        if (dx * dx + dz * dz <= AURA_SQ) { supplied = true; break; }
                    }
                    const float gy = sampler.height_m(inst.pos_curr[0], inst.pos_curr[2]) + 3.2f;
                    float sx = 0.0f, sy = 0.0f;
                    if (project_world_to_screen(last_vp, inst.pos_curr[0], gy, inst.pos_curr[2], win_w, win_h, sx, sy) &&
                        sx >= 0.0f && sx <= win_w && sy >= TOP_BAR_H && sy <= win_h) {
                        if (supplied) {
                            draw_text_shadow(hud_gfx, sx - 12.0f, sy - 26.0f, 1.0f, Vec4{0.35f, 0.95f, 1.0f, 0.92f}, "SUP");
                        } else {
                            const float pulse = 0.55f + 0.45f * std::sin(time_sec * 8.0f);
                            draw_text_shadow(hud_gfx, sx - 16.0f, sy - 26.0f, 1.05f, Vec4{1.0f, 0.24f, 0.18f, pulse}, "ATTR!");
                        }
                    }
                }
            }
        }

        // 7b. Sprint 4: Crisp grounded selection decals (GPU BarDraw handles world-space HP bars)
        for (u32 i = 0u; i < snap.entity_count; ++i) {
            const bool is_sel = hud.selection().contains(snap.entity_handles[i]);
            const auto& inst = snap.entities[i];
            if (!is_sel && marks_ready) continue;
            const bool is_dmg = (inst.hp > 0.0f && inst.hp < 0.99f);
            if (!is_sel && !is_dmg) continue;

            const float gy_sel = sampler.height_m(inst.pos_curr[0], inst.pos_curr[2]);
            float sx = 0.0f, sy = 0.0f;
            if (!project_world_to_screen(last_vp, inst.pos_curr[0], gy_sel + 0.18f, inst.pos_curr[2], win_w, win_h, sx, sy)) continue;
            if (sx < -60.0f || sx > win_w + 60.0f || sy < TOP_BAR_H || sy > win_h + 40.0f) continue;

            const u32 arch_ui = inst.model();
            const float world_r = (arch_ui == 100u) ? 7.5f
                                : (arch_ui >= 100u) ? 5.2f
                                : (arch_ui == 1u || arch_ui == 2u || arch_ui == ARCHETYPE_SUPPLY_WAGON || arch_ui == ARCHETYPE_GENERAL) ? 2.6f
                                : 1.7f;
            float ex = sx + 14.0f, ey = sy;
            float r = 14.0f;
            if (project_world_to_screen(last_vp, inst.pos_curr[0] + world_r, gy_sel + 0.18f, inst.pos_curr[2], win_w, win_h, ex, ey)) {
                r = std::clamp(std::fabs(ex - sx), 8.0f, 34.0f);
            }
            if (is_sel) {
                const bool friendly = (inst.owner() == 0u);
                const Vec4 shadow_col{0.04f, 0.05f, 0.06f, 0.55f};
                const Vec4 decal_col = friendly ? Vec4{0.92f, 0.80f, 0.36f, 0.82f}
                                                : Vec4{0.92f, 0.30f, 0.22f, 0.82f};
                // Grounded tactical footprint decal with dark contact shadow
                hud_gfx.ring(sx, sy + 1.5f, r + 1.2f, (r + 1.2f) * 0.52f, 2.2f, 0.0f, shadow_col);
                hud_gfx.ring(sx, sy + 0.5f, r, r * 0.52f, 1.5f, 0.08f, decal_col);
            }
            if (!marks_ready) {
                // Fallback CPU HP bar only when GPU MarksRenderer is unavailable
                const float bw = std::clamp(r * 2.0f, 14.0f, 64.0f);
                const float bh = 4.0f;
                const float bx = sx - bw * 0.5f;
                const float by = sy - r - 8.0f;
                hud_gfx.rect(bx, by, bw, bh, Vec4{0.08f, 0.08f, 0.10f, 0.85f});
                Vec4 hcol = (inst.hp > 0.55f) ? Vec4{0.20f, 0.92f, 0.35f, 0.95f}
                          : (inst.hp > 0.25f ? Vec4{0.96f, 0.82f, 0.20f, 0.95f}
                                             : Vec4{0.96f, 0.22f, 0.20f, 0.95f});
                hud_gfx.rect(bx + 1.0f, by + 1.0f, std::max(0.0f, (bw - 2.0f) * inst.hp), bh - 2.0f, hcol);
            }
        }

        // 7c. Phase D: City Nameplate Banners, Under-Construction Progress & Garrison Badges
        static const char* K_CITY_NAMES[K_NUM_NATIONS] = { "ROME", "BERLIN", "WASHINGTON", "KYOTO", "ATHENS", "THEBES", "BEIJING", "LONDON", "PARIS", "MOSCOW", "ISTANBUL", "DELHI" };
        for (u32 b = 0u; b < snap.building_count; ++b) {
            const auto& bi = snap.buildings[b];
            const bool is_city = (bi.type_id == static_cast<u8>(BuildingType::CityCenter));
            if (bi.completed != 0u && bi.garrison_count == 0u && !is_city) continue;
            const float wy = sampler.height_m(bi.x, bi.z) + (is_city ? 16.0f : 5.0f);
            float sx = 0.0f, sy = 0.0f;
            if (!project_world_to_screen(last_vp, bi.x, wy, bi.z, win_w, win_h, sx, sy)) continue;
            if (sx < -60.0f || sx > win_w + 60.0f || sy < TOP_BAR_H + 14.0f || sy > win_h - 20.0f) continue;

            if (is_city && bi.completed != 0u) {
                const u32 pid = bi.player_id;
                const char* cname = (pid == 0u) ? K_CITY_NAMES[player_nation % K_NUM_NATIONS]
                                                : K_CITY_NAMES[(player_nation + pid) % K_NUM_NATIONS];
                const float tw = HudRenderer::text_width(cname, 1.25f);
                const float bw = tw + 24.0f;
                const float bx = sx - bw * 0.5f;
                const float by = sy - 18.0f;
                const Vec4 pc = overlay_palette(static_cast<u8>(pid + 1u));
                hud_gfx.rect(bx, by, bw, 16.0f, Vec4{0.05f, 0.07f, 0.12f, 0.84f});
                hud_gfx.rect(bx, by, 5.0f, 16.0f, Vec4{pc.x, pc.y, pc.z, 0.98f});
                hud_gfx.rect_outline(bx, by, bw, 16.0f, 1.0f, Vec4{0.78f, 0.65f, 0.34f, 0.85f});
                draw_text_shadow(hud_gfx, bx + 10.0f, by + 4.0f, 1.25f, Vec4{0.96f, 0.94f, 0.86f, 1.0f}, cname);
            }

            if (bi.completed == 0u) {
                const float bw = 56.0f;
                hud_gfx.rect(sx - bw * 0.5f, sy - 16.0f, bw, 7.0f, Vec4{0.08f, 0.09f, 0.12f, 0.88f});
                hud_gfx.rect(sx - bw * 0.5f + 1.0f, sy - 15.0f, (bw - 2.0f) * bi.progress, 5.0f, Vec4{0.98f, 0.82f, 0.20f, 0.95f});
                char pbuf[24]{};
                std::snprintf(pbuf, sizeof(pbuf), "BLD %u%%", static_cast<unsigned>(bi.progress * 100.0f));
                hud_gfx.text(sx - 24.0f, sy - 28.0f, 1.15f, Vec4{0.98f, 0.88f, 0.35f, 1.0f}, pbuf);
            } else if (bi.garrison_count > 0u) {
                char gbuf[24]{};
                std::snprintf(gbuf, sizeof(gbuf), "GAR:%u", static_cast<unsigned>(bi.garrison_count));
                hud_gfx.rect(sx - 24.0f, sy - 22.0f, 48.0f, 15.0f, Vec4{0.08f, 0.22f, 0.32f, 0.88f});
                hud_gfx.text(sx - 20.0f, sy - 18.0f, 1.15f, Vec4{0.45f, 0.95f, 1.0f, 1.0f}, gbuf);
            }
        }

        // 7d. Order destination marker
        if (order_marker.ttl_sec > 0.0f) {
            const float wy = sampler.height_m(order_marker.wx, order_marker.wz) + 0.5f;
            float sx = 0.0f, sy = 0.0f;
            if (project_world_to_screen(last_vp, order_marker.wx, wy, order_marker.wz, win_w, win_h, sx, sy)) {
                const float s = 10.0f + (0.9f - order_marker.ttl_sec) * 24.0f;
                const float a = std::clamp(order_marker.ttl_sec / 0.9f, 0.0f, 1.0f);
                const Vec4 col = order_marker.attack ? Vec4{1.0f, 0.30f, 0.22f, a} : Vec4{0.32f, 1.0f, 0.48f, a};
                hud_gfx.ring(sx, sy, s, s * 0.56f, 2.5f, 0.12f, col);
                hud_gfx.ring(sx, sy, s * 0.45f, s * 0.25f, 1.8f, 0.25f, col);
            }
        }

        // 7e. Build / Nuke placement ghost under cursor (+ Rise of Nations City Economic Radius Ring)
        if (hud.has_pending_build()) {
            for (u32 b = 0u; b < snap.building_count; ++b) {
                const auto& ci = snap.buildings[b];
                if (ci.player_id != 0u || ci.completed == 0u) continue;
                if (static_cast<BuildingType>(ci.type_id) != BuildingType::CityCenter) continue;
                const float cy = sampler.height_m(ci.x, ci.z) + 0.5f;
                const float er_m = static_cast<float>(compute_city_economic_radius_m(ci.city_tier, snap.player_nation[0]));
                float csx = 0.0f, csy = 0.0f, esx = 0.0f, esy = 0.0f;
                if (project_world_to_screen(last_vp, ci.x, cy, ci.z, win_w, win_h, csx, csy) &&
                    project_world_to_screen(last_vp, ci.x + er_m, cy, ci.z, win_w, win_h, esx, esy)) {
                    const float rx_px = std::clamp(std::fabs(esx - csx), 28.0f, 460.0f);
                    hud_gfx.ring(csx, csy, rx_px, rx_px * 0.55f, 2.0f, 0.06f, Vec4{0.96f, 0.84f, 0.36f, 0.55f});
                }
            }
        }
        if (hud.has_pending_build() || hud.is_nuke_mode()) {
            float gx = 0.0f, gz = 0.0f;
            if (raycast_terrain(last_inv_vp, eye, sampler, mouse_x, mouse_y, win_w, win_h, gx, gz)) {
                const float gy = sampler.height_m(gx, gz);
                float sx = 0.0f, sy = 0.0f;
                if (project_world_to_screen(last_vp, gx, gy + 0.5f, gz, win_w, win_h, sx, sy)) {
                    if (hud.has_pending_build()) {
                        const bool valid = (gy >= 0.5f);
                        const Vec4 edge = valid ? Vec4{0.30f, 1.00f, 0.48f, 0.95f} : Vec4{1.00f, 0.30f, 0.30f, 0.95f};
                        hud_gfx.ring(sx, sy, 36.0f, 20.0f, 2.6f, 0.24f, edge);
                        const BuildingType pb = hud.pending_build();
                        if (pb == BuildingType::CityCenter || pb == BuildingType::Fort) {
                            const float border_m = (pb == BuildingType::CityCenter) ? 220.0f : 150.0f;
                            float bx = 0.0f, by = 0.0f;
                            if (project_world_to_screen(last_vp, gx + border_m, gy + 0.5f, gz, win_w, win_h, bx, by)) {
                                const float brx = std::clamp(std::fabs(bx - sx), 48.0f, 640.0f);
                                hud_gfx.ring(sx, sy, brx, brx * 0.56f, 2.2f, 0.04f, Vec4{0.40f, 0.86f, 1.0f, 0.72f});
                            }
                            float fx = 0.0f, fy = 0.0f;
                            if (project_world_to_screen(last_vp, gx + 65.0f, gy + 0.5f, gz, win_w, win_h, fx, fy)) {
                                const float frx = std::clamp(std::fabs(fx - sx), 30.0f, 360.0f);
                                hud_gfx.ring(sx, sy, frx, frx * 0.56f, 1.8f, 0.05f, Vec4{1.0f, 0.78f, 0.25f, 0.68f});
                            }
                        }
                        draw_text_shadow(hud_gfx, sx - 28.0f, sy - 34.0f, 1.45f, edge, building_short_name(pb));
                    } else {
                        const Vec4 red{1.00f, 0.24f, 0.18f, 0.95f};
                        hud_gfx.ring(sx, sy, 52.0f, 29.0f, 3.0f, 0.20f, red);
                        hud_gfx.ring(sx, sy, 22.0f, 12.0f, 2.0f, 0.15f, Vec4{1.00f, 0.72f, 0.20f, 0.92f});
                        draw_text_shadow(hud_gfx, sx - 36.0f, sy - 46.0f, 1.45f, red, "NUKE TARGET");
                    }
                }
            }
        }

        // 7f. LMB Drag-Box Selection Marquee
        if (lmb_down) {
            const float dx = mouse_x - drag_start_x;
            const float dy = mouse_y - drag_start_y;
            if (dx * dx + dy * dy >= 64.0f) {
                const float rx = std::min(drag_start_x, mouse_x);
                const float ry = std::min(drag_start_y, mouse_y);
                hud_gfx.rect(rx, ry, std::fabs(dx), std::fabs(dy), Vec4{0.18f, 0.85f, 0.35f, 0.16f});
                hud_gfx.rect_outline(rx, ry, std::fabs(dx), std::fabs(dy), 1.5f, Vec4{0.30f, 1.00f, 0.45f, 0.92f});
            }
        }

        // 7g-0. Atmospheric Elevation Minimap Frame (1px structural hairline + subtle top brass accent)
        hud_gfx.rect_outline(minimap_rect.x - 1.0f, minimap_rect.y - 1.0f,
                             minimap_rect.w + 2.0f, minimap_rect.h + 2.0f, 1.0f, ui_theme::BORDER_HI);
        hud_gfx.rect(minimap_rect.x, minimap_rect.y - 1.0f, minimap_rect.w, 1.0f, ui_theme::ACCENT_DIM);

        // 7g. Atmospheric Elevation Top Bar (#08090e obsidian canvas, 1px hairline border, responsive 98px resource pitch)
        hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), TOP_BAR_H, ui_theme::CANVAS);
        hud_gfx.rect(0.0f, TOP_BAR_H - 1.0f, static_cast<float>(win_w), 1.0f, ui_theme::BORDER);

        static const Vec4  K_RES_COLORS[6] = {
            Vec4{0.98f, 0.75f, 0.38f, 1.0f},
            Vec4{0.58f, 0.88f, 0.48f, 1.0f},
            Vec4{0.82f, 0.88f, 0.96f, 1.0f},
            Vec4{0.50f, 0.78f, 1.00f, 1.0f},
            Vec4{0.98f, 0.86f, 0.34f, 1.0f},
            Vec4{0.78f, 0.68f, 1.00f, 1.0f},
        };
        // Nation Crest Badge
        hud_gfx.rect(6.0f, 7.0f, 42.0f, 26.0f, ui_theme::ELEVATED);
        hud_gfx.rect_outline(6.0f, 7.0f, 42.0f, 26.0f, 1.0f, ui_theme::ACCENT_DIM);
        draw_text_shadow(hud_gfx, 12.0f, 14.0f, 1.28f, ui_theme::ACCENT, K_NATIONS[player_nation % K_NUM_NATIONS].tag);

        // Responsive resource pitch: guaranteed zero overlap with Pop/CIT & WND at both 1280x720 and 1920x1080
        const float pop_block_w = 96.0f;
        const float res_start_x = 54.0f;
        const float res_pitch = std::clamp((top_lay.wonders_btn.x - res_start_x - pop_block_w - 8.0f) / 6.0f, 84.0f, 118.0f);
        float rx = res_start_x;
        for (u32 r = 0u; r < 6u; ++r) {
            draw_resource_icon(hud_gfx, r, rx, 10.0f);
            const long long stock = static_cast<long long>(snap.player_resources[0][r]);
            const long long inc   = static_cast<long long>(snap.player_income_pm[0][r]);
            const long long cap   = static_cast<long long>(snap.player_commerce_cap_pm[0][r]);
            const bool capped     = (r != 5u && cap > 0 && inc >= cap);
            char rbuf[48]{};
            std::snprintf(rbuf, sizeof(rbuf), "%lld", stock);
            draw_text_shadow(hud_gfx, rx + 20.0f, 6.0f, 1.22f, K_RES_COLORS[r], rbuf);
            char rate_buf[48]{};
            if (r != 5u && cap > 0) {
                if (res_pitch >= 104.0f) {
                    std::snprintf(rate_buf, sizeof(rate_buf), "+%lld/%lld[%u]", inc, cap, static_cast<unsigned>(snap.player_gatherers[0][r]));
                } else {
                    std::snprintf(rate_buf, sizeof(rate_buf), "+%lld/%lld", inc, cap);
                }
            } else {
                std::snprintf(rate_buf, sizeof(rate_buf), "+%lld[%u]", inc, static_cast<unsigned>(snap.player_gatherers[0][r]));
            }
            const Vec4 rate_col = capped ? ui_theme::AMBER : ui_theme::TEXT_SEC;
            draw_text_shadow(hud_gfx, rx + 20.0f, 23.0f, 0.96f, rate_col, rate_buf);
            rx += res_pitch;
        }
        {
            const float pop_x = rx + 6.0f;
            hud_gfx.icon(pop_x, 7.0f, 14.0f, 4u, ui_theme::TEXT_SEC);
            char pop_buf[32]{};
            std::snprintf(pop_buf, sizeof(pop_buf), "%u/%u", snap.player_pop_used[0], snap.player_pop_cap[0]);
            draw_text_shadow(hud_gfx, pop_x + 18.0f, 6.0f, 1.18f, ui_theme::TEXT_PRI, pop_buf);
            char city_buf[32]{};
            std::snprintf(city_buf, sizeof(city_buf), "CIT %u/%u", snap.player_cities_owned[0], snap.player_city_limit[0]);
            draw_text_shadow(hud_gfx, pop_x + 18.0f, 23.0f, 0.96f, ui_theme::ACCENT, city_buf);
        }

        auto draw_top_pill = [&](float bx, float by, float bw, float bh, const char* lbl, bool active, bool accent, Vec4 acc_col, u32 art_cell = 0xFFFFFFFFu) {
            HudButtonDesc tb{};
            tb.x = bx; tb.y = by; tb.w = bw; tb.h = bh;
            tb.label = lbl; tb.enabled = true; tb.active = active; tb.accent = accent;
            tb.accent_color = acc_col;
            tb.art_cell = art_cell;
            tb.hovered = pt_in_rect(mouse_x, mouse_y, bx, by, bw, bh);
            hud_gfx.draw_button(tb);
        };
        draw_top_pill(top_lay.wonders_btn.x, top_lay.wonders_btn.y, top_lay.wonders_btn.w, top_lay.wonders_btn.h, "WND", ui_state.is_modal(app::OverlayModal::Wonders), false, ui_theme::ACCENT);
        draw_top_pill(top_lay.senate_btn.x,  top_lay.senate_btn.y,  top_lay.senate_btn.w,  top_lay.senate_btn.h,  "F4",  ui_state.is_modal(app::OverlayModal::Senate),  false, ui_theme::ACCENT);
        draw_top_pill(top_lay.diplo_btn.x,   top_lay.diplo_btn.y,   top_lay.diplo_btn.w,   top_lay.diplo_btn.h,   "F2",  ui_state.is_modal(app::OverlayModal::Diplomacy), false, ui_theme::ACCENT);
        draw_top_pill(top_lay.tech_btn.x,    top_lay.tech_btn.y,    top_lay.tech_btn.w,    top_lay.tech_btn.h,    "TECH [TAB]", ui_state.is_modal(app::OverlayModal::Tech), false, ui_theme::ACCENT);
        const bool age_ready = cmd_slots[7].enabled;
        {
            char abuf[32]{};
            std::snprintf(abuf, sizeof(abuf), "AGE %u [G]", static_cast<unsigned>(snap.player_age[0]) + 1u);
            draw_top_pill(top_lay.age_btn.x, top_lay.age_btn.y, top_lay.age_btn.w, top_lay.age_btn.h, abuf, age_ready, age_ready,
                          era_accent_color(snap.player_age[0]),
                          render::HudArtCell::AgeAncient + (snap.player_age[0] & 7u));
        }
        draw_top_pill(top_lay.menu_btn.x, top_lay.menu_btn.y, top_lay.menu_btn.w, top_lay.menu_btn.h, "MENU", ui_state.is_modal(app::OverlayModal::Pause), false, ui_theme::ACCENT);

        {
            const float info_x = static_cast<float>(win_w) - 160.0f;
            const Vec4 arm_col = (snap.armageddon_clock <= 3u) ? ui_theme::CRIMSON : ui_theme::TEXT_PRI;
            char cbuf[48]{};
            const u32 total_sec = snap.tick / 20u;
            std::snprintf(cbuf, sizeof(cbuf), "ARM:%u  %02u:%02u",
                          static_cast<unsigned>(snap.armageddon_clock),
                          total_sec / 60u, total_sec % 60u);
            hud_gfx.text(info_x, 6.0f, 1.22f, arm_col, cbuf);
            const auto wtype = static_cast<WeatherType>(snap.weather_type);
            const Vec4 wcol = (wtype == WeatherType::Blizzard)  ? Vec4{0.62f, 0.86f, 1.00f, 1.0f}
                            : (wtype == WeatherType::Rainstorm) ? ui_theme::CYAN
                            : (wtype == WeatherType::Fog)       ? ui_theme::AMBER
                            : ui_theme::TEXT_SEC;
            const u32 wcell = (wtype == WeatherType::Blizzard)  ? render::HudArtCell::WeatherBlizzard
                            : (wtype == WeatherType::Rainstorm) ? render::HudArtCell::WeatherRain
                            : (wtype == WeatherType::Fog)       ? render::HudArtCell::WeatherFog
                            : render::HudArtCell::WeatherClear;
            float wtext_x = info_x;
            if (hud_gfx.has_art_icons()) {
                hud_gfx.art_icon(info_x, 20.0f, 16.0f, wcell);
                wtext_x = info_x + 20.0f;
            }
            char wbuf[48]{};
            std::snprintf(wbuf, sizeof(wbuf), "%s | %s",
                          bridge::weather_display_name(snap.weather_type),
                          bridge::day_phase_label(snap.day_phase));
            draw_text_shadow(hud_gfx, wtext_x, 23.0f, 0.96f, wcol, wbuf);
        }

        // 7h. Phase E: HUD Toast Notification Banner
        if (toast.ttl_sec > 0.0f && toast.text[0] != '\0') {
            const float tw = HudRenderer::text_width(toast.text, 1.5f) + 28.0f;
            const float tx = (static_cast<float>(win_w) - tw) * 0.5f;
            const float ty = TOP_BAR_H + 10.0f;
            const float ta = std::clamp(toast.ttl_sec, 0.0f, 1.0f);
            hud_gfx.rect(tx, ty, tw, 28.0f, Vec4{0.06f, 0.08f, 0.12f, 0.88f * ta});
            hud_gfx.rect_outline(tx, ty, tw, 28.0f, 1.5f, Vec4{toast.color.x, toast.color.y, toast.color.z, 0.90f * ta});
            hud_gfx.text(tx + 14.0f, ty + 8.0f, 1.5f, Vec4{toast.color.x, toast.color.y, toast.color.z, ta}, toast.text);
        }

        // 7i. Bottom-Center Rise of Nations Selection / Placement Card with MSDF Portrait Emblem
        {
            const float sel_w = 436.0f;
            const float sel_h = 62.0f;
            const float sel_x = (static_cast<float>(win_w) - sel_w) * 0.5f;
            const float sel_y = static_cast<float>(win_h) - sel_h - 8.0f;
            draw_aoe_panel(hud_gfx, sel_x, sel_y, sel_w, sel_h);

            // Left portrait emblem medallion
            const float emb_x = sel_x + 10.0f;
            const float emb_y = sel_y + 10.0f;
            const float emb_sz = 42.0f;
            hud_gfx.rect(emb_x, emb_y, emb_sz, emb_sz, Vec4{0.09f, 0.11f, 0.15f, 0.96f});
            hud_gfx.rect_outline(emb_x, emb_y, emb_sz, emb_sz, 1.5f, Vec4{0.74f, 0.60f, 0.30f, 0.90f});
            const float tx0 = emb_x + emb_sz + 12.0f;

            char sbuf[96]{};
            if (hud.has_pending_build()) {
                hud_gfx.icon(emb_x + 7.0f, emb_y + 7.0f, 28.0f, 25u, Vec4{0.44f, 0.98f, 0.54f, 1.0f});
                std::snprintf(sbuf, sizeof(sbuf), "PLACE %s", building_short_name(hud.pending_build()));
                draw_text_shadow(hud_gfx, tx0, sel_y + 12.0f, 1.40f, Vec4{0.46f, 0.98f, 0.56f, 1.0f}, sbuf);
                draw_text_shadow(hud_gfx, tx0, sel_y + 34.0f, 1.15f, Vec4{0.82f, 0.86f, 0.90f, 1.0f}, "LMB: BUILD   RMB: CANCEL");
            } else if (hud.is_nuke_mode()) {
                hud_gfx.icon(emb_x + 7.0f, emb_y + 7.0f, 28.0f, 10u, Vec4{1.0f, 0.36f, 0.24f, 1.0f});
                draw_text_shadow(hud_gfx, tx0, sel_y + 12.0f, 1.40f, Vec4{1.0f, 0.38f, 0.26f, 1.0f}, "NUCLEAR STRIKE MODE");
                draw_text_shadow(hud_gfx, tx0, sel_y + 34.0f, 1.15f, Vec4{0.92f, 0.80f, 0.76f, 1.0f}, "LMB: DESIGNATE TARGET   RMB: CANCEL");
            } else {
                const bridge::RenderBuildingInfo* sel_b = nullptr;
                if (hud.selection().count == 1u) {
                    for (u32 b = 0u; b < snap.building_count; ++b) {
                        if (snap.buildings[b].mirror_handle == hud.selection().handles[0]) {
                            sel_b = &snap.buildings[b];
                            break;
                        }
                    }
                }
                if (sel_b != nullptr) {
                    const float ry = sampler.height_m(sel_b->rally_x, sel_b->rally_z) + 2.0f;
                    float rsx = 0.0f, rsy = 0.0f;
                    if (project_world_to_screen(last_vp, sel_b->rally_x, ry, sel_b->rally_z, win_w, win_h, rsx, rsy)) {
                        hud_gfx.rect_outline(rsx - 7.0f, rsy - 7.0f, 14.0f, 14.0f, 2.0f, Vec4{0.30f, 0.90f, 1.0f, 0.95f});
                        draw_text_shadow(hud_gfx, rsx - 16.0f, rsy - 20.0f, 1.1f, Vec4{0.30f, 0.90f, 1.0f, 1.0f}, "RALLY");
                    }
                    const auto btype = static_cast<BuildingType>(sel_b->type_id);
                    const u32 bicon = (btype == BuildingType::Farm) ? 14u
                                    : (btype == BuildingType::LumberCamp) ? 15u
                                    : (btype == BuildingType::Mine) ? 16u
                                    : (btype == BuildingType::Market) ? 17u
                                    : (btype == BuildingType::University) ? 18u
                                    : (btype == BuildingType::Barracks) ? 4u
                                    : (btype == BuildingType::MissileSilo) ? 10u : 29u;
                    hud_gfx.icon(emb_x + 7.0f, emb_y + 7.0f, 28.0f, bicon, Vec4{0.96f, 0.84f, 0.44f, 1.0f});
                    if (btype == BuildingType::CityCenter) {
                        const char* tier_str = (sel_b->city_tier >= 2u) ? "MAJOR" : (sel_b->city_tier == 1u ? "LARGE" : "SMALL");
                        if (sel_b->assimilation_ticks > 0u) {
                            std::snprintf(sbuf, sizeof(sbuf), "%s [%s] ASSIM %us",
                                          bridge::era_building_name(btype, snap.player_age[0]), tier_str,
                                          static_cast<unsigned>((sel_b->assimilation_ticks + 19u) / 20u));
                        } else {
                            std::snprintf(sbuf, sizeof(sbuf), "%s [%s%s] HP %u/%u GAR %u/6",
                                          bridge::era_building_name(btype, snap.player_age[0]), tier_str, sel_b->is_capital ? " CAP" : "",
                                          static_cast<unsigned>(sel_b->hp), static_cast<unsigned>(sel_b->max_hp),
                                          static_cast<unsigned>(sel_b->garrison_count));
                        }
                    } else if (btype == BuildingType::University) {
                        std::snprintf(sbuf, sizeof(sbuf), "%s  HP %u/%u  SCHOLARS %u/7",
                                      bridge::era_building_name(btype, snap.player_age[0]),
                                      static_cast<unsigned>(sel_b->hp), static_cast<unsigned>(sel_b->max_hp),
                                      static_cast<unsigned>(sel_b->scholar_count));
                    } else {
                        std::snprintf(sbuf, sizeof(sbuf), "%s  HP %u/%u  GAR %u/6",
                                      bridge::era_building_name(btype, snap.player_age[0]),
                                      static_cast<unsigned>(sel_b->hp), static_cast<unsigned>(sel_b->max_hp),
                                      static_cast<unsigned>(sel_b->garrison_count));
                    }
                    draw_text_shadow(hud_gfx, tx0, sel_y + 9.0f, 1.30f, Vec4{0.96f, 0.95f, 0.90f, 1.0f}, sbuf);
                    const float hp_frac = (sel_b->max_hp > 0u) ? std::clamp(static_cast<float>(sel_b->hp) / static_cast<float>(sel_b->max_hp), 0.0f, 1.0f) : 1.0f;
                    const float bar_w = sel_w - (tx0 - sel_x) - 14.0f;
                    hud_gfx.rect(tx0, sel_y + 26.0f, bar_w, 5.0f, Vec4{0.10f, 0.12f, 0.16f, 0.92f});
                    hud_gfx.rect(tx0 + 1.0f, sel_y + 27.0f, std::max(0.0f, (bar_w - 2.0f) * hp_frac), 3.0f, Vec4{0.28f, 0.90f, 0.42f, 0.96f});
                    const bool is_prod_bldg = (btype == BuildingType::CityCenter || btype == BuildingType::Barracks ||
                                               btype == BuildingType::ArmorFactory || btype == BuildingType::Dock ||
                                               btype == BuildingType::Airbase || btype == BuildingType::University);
                    if (is_prod_bldg) {
                        HudQueueItem qitems[5]{};
                        const u32 qcnt = std::min<u32>(sel_b->train_queue_count, 5u);
                        for (u32 qi = 0u; qi < qcnt; ++qi) {
                            qitems[qi].label    = bridge::era_unit_name(sel_b->train_arch, snap.player_age[0]);
                            qitems[qi].icon_idx = unit_archetype_icon(sel_b->train_arch);
                            qitems[qi].progress = (qi == 0u) ? sel_b->train_progress : 0.0f;
                            qitems[qi].count    = 1u;
                        }
                        hud_gfx.draw_production_queue(sel_x, sel_y - 72.0f, sel_w, 68.0f,
                                                      bridge::era_building_name(btype, snap.player_age[0]), qitems, qcnt,
                                                      sel_b->train_progress, sel_b->train_queue_count);
                    }
                    if (sel_b->train_queue_count > 0u) {
                        char qbuf[80]{};
                        std::snprintf(qbuf, sizeof(qbuf), "TRAIN %s (%u%%) [Q:%u]",
                                      bridge::era_unit_name(sel_b->train_arch, snap.player_age[0]),
                                      static_cast<unsigned>(sel_b->train_progress * 100.0f),
                                      static_cast<unsigned>(sel_b->train_queue_count));
                        draw_text_shadow(hud_gfx, tx0, sel_y + 35.0f, 1.12f, Vec4{0.52f, 0.96f, 0.60f, 1.0f}, qbuf);
                        hud_gfx.rect(tx0, sel_y + 50.0f, bar_w, 5.0f, Vec4{0.10f, 0.12f, 0.16f, 0.92f});
                        hud_gfx.rect(tx0 + 1.0f, sel_y + 51.0f, std::max(0.0f, (bar_w - 2.0f) * sel_b->train_progress), 3.0f, Vec4{0.96f, 0.82f, 0.30f, 0.96f});
                    } else {
                        draw_text_shadow(hud_gfx, tx0, sel_y + 38.0f, 1.12f, Vec4{0.68f, 0.82f, 0.94f, 1.0f},
                                         "RMB: RALLY  USE CONTEXT COMMAND CARD");
                    }
                } else if (hud.selection().count > 0u) {
                    // Authentic RoN Selection Unit Card Grid (icon + count + avg HP bar per unit archetype)
                    u32 arch_counts[ARCHETYPE_COUNT]{};
                    float arch_hp_sum[ARCHETYPE_COUNT]{};
                    u16 first_arch = 0u;
                    u32 first_rflags = 0u;
                    bool has_first = false;
                    for (u32 i = 0u; i < snap.entity_count; ++i) {
                        if (!hud.selection().contains(snap.entity_handles[i])) continue;
                        const u32 a = snap.entities[i].model();
                        if (a < ARCHETYPE_COUNT) {
                            if (!has_first) { first_arch = static_cast<u16>(a); first_rflags = snap.entities[i].flags(); has_first = true; }
                            arch_counts[a]++;
                            arch_hp_sum[a] += std::clamp(snap.entities[i].hp, 0.0f, 1.0f);
                        }
                    }
                    const u32 sq_icon = unit_archetype_icon(first_arch);
                    hud_gfx.icon(emb_x + 7.0f, emb_y + 7.0f, 28.0f, sq_icon, Vec4{0.48f, 0.96f, 0.56f, 1.0f});
                    if (hud.selection().count == 1u) {
                        const UnitTrainSpec& us = get_unit_train_spec(first_arch);
                        const float hp_pct = (arch_counts[first_arch] > 0u) ? arch_hp_sum[first_arch] : 1.0f;
                        std::snprintf(sbuf, sizeof(sbuf), "%s   HP %d/%d   SPD %d",
                                      bridge::nation_unit_name(first_arch, snap.player_age[0], snap.player_nation[0]),
                                      static_cast<int>(static_cast<float>(us.max_hp) * hp_pct), us.max_hp,
                                      static_cast<int>(us.move_speed.raw >> 16));
                        draw_text_shadow(hud_gfx, tx0, sel_y + 10.0f, 1.24f, Vec4{0.96f, 0.95f, 0.88f, 1.0f}, sbuf);
                        const float bar_w = sel_w - (tx0 - sel_x) - 14.0f;
                        hud_gfx.rect(tx0, sel_y + 28.0f, bar_w, 5.0f, Vec4{0.10f, 0.12f, 0.16f, 0.92f});
                        hud_gfx.rect(tx0 + 1.0f, sel_y + 29.0f, std::max(0.0f, (bar_w - 2.0f) * hp_pct), 3.0f, Vec4{0.28f, 0.92f, 0.42f, 0.96f});
                        // Sprint 18: Live Tactical Status Pips (High Ground / Crater Cover / Entrenched / Militia / Cloaked / Carrier)
                        const char* tac_pip = nullptr;
                        u32 pip_cell = 0xFFFFFFFFu;
                        Vec4 pip_col = ui_theme::TEXT_SEC;
                        if ((first_rflags & render::FLAG_HIGH_GROUND) != 0u)        { tac_pip = "HIGH GND +20% DMG +15% RNG"; pip_col = ui_theme::EMERALD; pip_cell = render::HudArtCell::TacHighGround; }
                        else if ((first_rflags & render::FLAG_CRATER_COVER) != 0u) { tac_pip = "CRATER COVER -25% DMG";      pip_col = ui_theme::CYAN;    pip_cell = render::HudArtCell::TacCraterCover; }
                        else if ((first_rflags & render::FLAG_ENTRENCHED) != 0u)   { tac_pip = "ENTRENCHED -30% DMG";        pip_col = ui_theme::ACCENT;  pip_cell = render::HudArtCell::TacEntrenched; }
                        else if ((first_rflags & render::FLAG_ARMED_MILITIA) != 0u){ tac_pip = "ARMED MILITIA +25 HP";       pip_col = ui_theme::AMBER;   pip_cell = render::HudArtCell::CmdArmedMilitia; }
                        else if ((first_rflags & render::FLAG_CLOAKED) != 0u)      { tac_pip = "CLOAKED STEALTH";            pip_col = ui_theme::CYAN;    pip_cell = render::HudArtCell::TacSpyEspionage; }
                        else if (first_arch == ARCHETYPE_WARSHIP && snap.player_age[0] >= 7u) { tac_pip = "CARRIER AIR GROUP: 2 FIGHTERS"; pip_col = ui_theme::CYAN; pip_cell = render::HudArtCell::TacCarrierAir; }
                        float pip_tx = tx0;
                        if (pip_cell != 0xFFFFFFFFu && hud_gfx.has_art_icons()) {
                            hud_gfx.art_icon(tx0, sel_y + 36.0f, 16.0f, pip_cell);
                            pip_tx += 20.0f;
                        }
                        draw_text_shadow(hud_gfx, pip_tx, sel_y + 39.0f, 0.94f, pip_col,
                                         tac_pip ? tac_pip : unit_counter_hint(first_arch));
                    } else {
                        float cx = tx0;
                        const float card_w = 58.0f, card_h = 44.0f;
                        u32 drawn = 0u;
                        for (u16 a = 0u; a < ARCHETYPE_COUNT && drawn < 6u; ++a) {
                            if (arch_counts[a] == 0u) continue;
                            hud_gfx.rect(cx, sel_y + 9.0f, card_w, card_h, Vec4{0.08f, 0.11f, 0.16f, 0.94f});
                            hud_gfx.rect_outline(cx, sel_y + 9.0f, card_w, card_h, 1.2f, Vec4{0.72f, 0.60f, 0.32f, 0.88f});
                            hud_gfx.icon(cx + 5.0f, sel_y + 13.0f, 20.0f, unit_archetype_icon(a), Vec4{0.92f, 0.94f, 0.98f, 1.0f});
                            char cbuf[16]{};
                            std::snprintf(cbuf, sizeof(cbuf), "x%u", arch_counts[a]);
                            draw_text_shadow(hud_gfx, cx + 28.0f, sel_y + 16.0f, 1.15f, Vec4{0.98f, 0.88f, 0.42f, 1.0f}, cbuf);
                            const float avg_hp = arch_hp_sum[a] / static_cast<float>(arch_counts[a]);
                            hud_gfx.rect(cx + 4.0f, sel_y + 45.0f, card_w - 8.0f, 4.0f, Vec4{0.06f, 0.08f, 0.10f, 0.92f});
                            hud_gfx.rect(cx + 4.0f, sel_y + 45.0f, (card_w - 8.0f) * avg_hp, 4.0f, Vec4{0.26f, 0.90f, 0.40f, 0.96f});
                            cx += card_w + 5.0f;
                            drawn++;
                        }
                    }
                } else {
                    if (hud_gfx.has_art_icons()) {
                        hud_gfx.art_icon(emb_x + 5.0f, emb_y + 5.0f, 32.0f, render::HudArtCell::AgeAncient + (snap.player_age[0] & 7u));
                    } else {
                        hud_gfx.icon(emb_x + 7.0f, emb_y + 7.0f, 28.0f, 29u, Vec4{0.94f, 0.80f, 0.40f, 1.0f});
                    }
                    const char* age_name = get_age_spec(snap.player_age[0]).name;
                    std::snprintf(sbuf, sizeof(sbuf), "%s  |  %s", K_NATIONS[player_nation % K_NUM_NATIONS].name, age_name);
                    draw_text_shadow(hud_gfx, tx0, sel_y + 11.0f, 1.30f, ui_theme::TEXT_PRI, sbuf);
                    draw_text_shadow(hud_gfx, tx0, sel_y + 34.0f, 0.98f, ui_theme::ACCENT,
                                     K_NATIONS[player_nation % K_NUM_NATIONS].bonus_desc);
                }
            }
        }

        // 7i-2. Atmospheric Elevation Tactical Bar (Control Group Pills [1..9] + Formation Selector)
        if (snap.match_over == 0u) {
            const float tbar_w = 436.0f;
            const float tbar_x = (static_cast<float>(win_w) - tbar_w) * 0.5f;
            const float tbar_y = static_cast<float>(win_h) - 62.0f - 8.0f - 28.0f;
            float gx_pill = tbar_x;
            for (u32 grp = 1u; grp <= 9u; ++grp) {
                const u32 gsz = hud.control_group_size(grp);
                if (gsz == 0u) continue;
                char glbl[16]{};
                std::snprintf(glbl, sizeof(glbl), "%u:%u", grp, gsz);
                HudButtonDesc gb{};
                gb.x = gx_pill; gb.y = tbar_y; gb.w = 44.0f; gb.h = 22.0f;
                gb.label = glbl; gb.enabled = true;
                gb.hovered = !any_modal_open && HudRenderer::hit_test(mouse_x, mouse_y, gb.x, gb.y, gb.w, gb.h);
                hud_gfx.draw_button(gb);
                gx_pill += 48.0f;
            }
            if (hud.selection().count > 1u) {
                static constexpr const char* K_FORM_LBLS[4] = { "LINE", "WEDG", "BOX", "COL" };
                static constexpr FormationType K_FORMS[4] = {
                    FormationType::Line, FormationType::Wedge, FormationType::Box, FormationType::Column
                };
                const float fstart_x = tbar_x + tbar_w - 4.0f * 46.0f;
                for (u32 fi = 0u; fi < 4u; ++fi) {
                    HudButtonDesc fb{};
                    fb.x = fstart_x + static_cast<float>(fi) * 46.0f;
                    fb.y = tbar_y; fb.w = 42.0f; fb.h = 22.0f;
                    fb.label = K_FORM_LBLS[fi];
                    fb.enabled = true;
                    fb.active = (current_formation == K_FORMS[fi]);
                    fb.hovered = !any_modal_open && HudRenderer::hit_test(mouse_x, mouse_y, fb.x, fb.y, fb.w, fb.h);
                    hud_gfx.draw_button(fb);
                }
            }
        }

        // 7j. Bottom-Right 3x4 Context-Sensitive Command Card + Anchored Hover Tooltip
        draw_aoe_panel(hud_gfx, card_x, card_y, CARD_W, CARD_H);
        {
            const bridge::SelectionContext sel_ctx = hud.primary_selection_context(snap, 0u);
            draw_text_shadow(hud_gfx, card_x + 8.0f, card_y + 5.0f, 1.08f, Vec4{0.95f, 0.86f, 0.52f, 1.0f},
                             selection_context_header(sel_ctx, hud.citizen_build_page()));
            const float pad = 6.0f;
            const float hdr_h = 18.0f;
            const float cell_w = (CARD_W - pad * 5.0f) / 4.0f;
            const float cell_h = (CARD_H - hdr_h - pad * 4.0f) / 3.0f;
            i32 hovered_slot = -1;
            float hovered_ax = card_x + CARD_W * 0.5f;
            for (u32 idx = 0u; idx < bridge::HUD_COMMAND_CARD_SLOTS; ++idx) {
                const u32 col = idx % 4u;
                const u32 row = idx / 4u;
                const float bx = card_x + pad + static_cast<float>(col) * (cell_w + pad);
                const float by = card_y + hdr_h + pad + static_cast<float>(row) * (cell_h + pad);
                const auto& slot = cmd_slots[idx];
                const bool hover = !any_modal_open && HudRenderer::hit_test(mouse_x, mouse_y, bx, by, cell_w, cell_h);

                HudButtonDesc btn{};
                btn.x        = bx;
                btn.y        = by;
                btn.w        = cell_w;
                btn.h        = cell_h;
                btn.label    = slot.label;
                btn.hotkey   = slot.hotkey;
                btn.icon_idx = (slot.action != bridge::CommandCardAction::None)
                                   ? bridge::RtsHudController::action_icon_index(slot.action)
                                   : 0xFFFFFFFFu;
                btn.art_cell = (slot.action != bridge::CommandCardAction::None)
                                   ? command_action_art_cell(slot.action)
                                   : 0xFFFFFFFFu;
                btn.enabled  = slot.enabled && (slot.action != bridge::CommandCardAction::None);
                btn.active   = slot.active;
                btn.hovered  = hover;
                btn.accent   = (slot.action == bridge::CommandCardAction::AdvanceAge ||
                                slot.action == bridge::CommandCardAction::LaunchNuke);
                hud_gfx.draw_button(btn);

                if (hover && slot.action != bridge::CommandCardAction::None) {
                    hovered_slot = static_cast<i32>(idx);
                    hovered_ax = bx + cell_w * 0.5f;
                }
            }
            if (hovered_slot >= 0) {
                const auto& hslot = cmd_slots[static_cast<u32>(hovered_slot)];
                bridge::CommandCardTooltip ctip{};
                hud.build_command_tooltip(snap, 0u, hslot.action, ctip);
                HudTooltipDesc tip{};
                tip.title           = ctip.title;
                tip.hotkey          = (ctip.hotkey[0] != '\0') ? ctip.hotkey : hslot.hotkey;
                tip.role_hint       = ctip.hint;
                tip.disabled_reason = ctip.disabled_reason;
                tip.cost_food       = static_cast<i32>(ctip.cost[0]);
                tip.cost_timber     = static_cast<i32>(ctip.cost[1]);
                tip.cost_metal      = static_cast<i32>(ctip.cost[2]);
                tip.cost_oil        = static_cast<i32>(ctip.cost[3]);
                tip.cost_wealth     = static_cast<i32>(ctip.cost[4]);
                tip.cost_knowledge  = static_cast<i32>(ctip.cost[5]);
                tip.min_age         = ctip.min_age;
                tip.enabled         = ctip.enabled;
                tip.affordable      = ctip.enabled;
                hud_gfx.draw_tooltip_card(hovered_ax, card_y, tip);
            }
        }

        // 7j-2. Library Tech Tree Modal ([TAB])
        if (ui_state.is_modal(app::OverlayModal::Tech) && snap.match_over == 0u) {
            draw_tech_modal(hud_gfx, snap, tech_lay, win_w, win_h, mouse_x, mouse_y);
        }

        // 7j-9. Capital Countdown Alert Banner (Rise of Nations Capital Victory Timer)
        if (snap.match_over == 0u) {
            for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
                if (snap.player_capital_countdown[pid] > 0u) {
                    const u32 sec = (snap.player_capital_countdown[pid] + 19u) / 20u;
                    char cap_msg[96]{};
                    std::snprintf(cap_msg, sizeof(cap_msg), "%s CAPITAL FALLS IN %02u:%02u!",
                                  (pid == 0u) ? "YOUR" : "ENEMY", sec / 60u, sec % 60u);
                    const float cw = 360.0f, ch = 34.0f;
                    const float cx = (static_cast<float>(win_w) - cw) * 0.5f;
                    const float cy = TOP_BAR_H + 44.0f;
                    draw_aoe_panel(hud_gfx, cx, cy, cw, ch, Vec4{1.0f, 0.30f, 0.24f, 0.96f}, Vec4{0.20f, 0.04f, 0.04f, 0.92f});
                    draw_text_shadow(hud_gfx, cx + 28.0f, cy + 10.0f, 1.42f, Vec4{1.0f, 0.86f, 0.36f, 1.0f}, cap_msg);
                    break;
                }
            }
        }

        // 7k-0. Pause Banner ([SPACE])
        if (ui_state.paused && snap.match_over == 0u) {
            const float pw = 360.0f, ph = 42.0f;
            const float px = (static_cast<float>(win_w) - pw) * 0.5f;
            const float py = TOP_BAR_H + 18.0f;
            draw_aoe_panel(hud_gfx, px, py, pw, ph, Vec4{0.96f, 0.82f, 0.32f, 0.96f}, Vec4{0.06f, 0.08f, 0.14f, 0.92f});
            draw_text_shadow(hud_gfx, px + 34.0f, py + 13.0f, 1.6f, Vec4{1.0f, 0.90f, 0.38f, 1.0f}, "PAUSED  -  PRESS [SPACE]");
        }

        // 7k. Post-Match Empire Scoreboard Modal (Victory / Defeat / Armageddon)
        if (snap.match_over != 0u) {
            draw_post_match_modal(hud_gfx, snap, ui_state, post_lay, active_players, win_w, win_h, mouse_x, mouse_y);
        }

        // 7l. RoN 2026 v5: Live Hold-RMB Formation Drag Preview Rings
        if (rmb_drag_active && hud.selection().count > 1u) {
            float cur_wx = rmb_drag_wx, cur_wz = rmb_drag_wz;
            if (raycast_terrain(last_inv_vp, eye, sampler, mouse_x, mouse_y, win_w, win_h, cur_wx, cur_wz)) {
                const float ddx = cur_wx - rmb_drag_wx;
                const float ddz = cur_wz - rmb_drag_wz;
                const float dlen = std::sqrt(ddx * ddx + ddz * ddz);
                if (dlen >= 4.0f) {
                    float dir_x = ddx / dlen, dir_z = ddz / dlen;
                    if (current_formation == FormationType::Line) {
                        const float px = -dir_z; const float pz = dir_x;
                        dir_x = px; dir_z = pz;
                    }
                    const float sp = std::clamp(dlen / static_cast<float>(std::min<u32>(hud.selection().count, 10u)), 4.5f, 14.0f);
                    const float cx = 0.5f * (rmb_drag_wx + cur_wx);
                    const float cz = 0.5f * (rmb_drag_wz + cur_wz);
                    const u32 preview_n = std::min<u32>(hud.selection().count, 32u);
                    for (u32 si = 0u; si < preview_n; ++si) {
                        float fx = cx, fz = cz;
                        bridge::RtsHudController::compute_formation_slot(si, preview_n, cx, cz, dir_x, dir_z, sp, current_formation, fx, fz);
                        float psx = 0.0f, psy = 0.0f;
                        if (project_world_to_screen(last_vp, fx, sampler.height_m(fx, fz) + 0.6f, fz, win_w, win_h, psx, psy)) {
                            hud_gfx.ring(psx, psy, 8.0f, 5.5f, 1.8f, 0.25f, Vec4{1.0f, 0.88f, 0.34f, 0.88f});
                        }
                    }
                }
            }
        }

        // 7m. Global Production Queue Strip (top-left below top bar)
        if (snap.match_over == 0u) {
            float qy = TOP_BAR_H + 10.0f;
            u32 qshown = 0u;
            for (u32 bi = 0u; bi < snap.building_count && qshown < 4u; ++bi) {
                const auto& b = snap.buildings[bi];
                if (b.player_id != 0u || b.train_queue_count == 0u) continue;
                const float qx = 12.0f, qw = 205.0f, qh = 26.0f;
                hud_gfx.rect(qx, qy, qw, qh, Vec4{0.05f, 0.08f, 0.13f, 0.86f});
                hud_gfx.rect(qx + 2.0f, qy + qh - 5.0f, (qw - 4.0f) * std::clamp(b.train_progress, 0.0f, 1.0f), 3.0f, Vec4{0.35f, 0.90f, 0.48f, 0.95f});
                hud_gfx.rect_outline(qx, qy, qw, qh, 1.0f, Vec4{0.78f, 0.66f, 0.32f, 0.85f});
                hud_gfx.icon(qx + 5.0f, qy + 4.0f, 14.0f, unit_archetype_icon(b.train_arch), Vec4{0.96f, 0.88f, 0.50f, 1.0f});
                char qbuf[64]{};
                std::snprintf(qbuf, sizeof(qbuf), "%s (%u) %u%%",
                              bridge::era_unit_name(b.train_arch, snap.player_age[0]),
                              static_cast<unsigned>(b.train_queue_count),
                              static_cast<unsigned>(b.train_progress * 100.0f));
                draw_text_shadow(hud_gfx, qx + 22.0f, qy + 5.0f, 1.02f, Vec4{0.92f, 0.96f, 1.0f, 1.0f}, qbuf);
                qy += qh + 5.0f;
                qshown++;
            }

            // Idle Citizen & Under-Attack Alert Pills (top-right below top bar)
            float ay = TOP_BAR_H + 10.0f;
            const float ax = static_cast<float>(win_w) - 218.0f;
            if (snap.player_idle_citizens[0] > 0u) {
                hud_gfx.rect(ax, ay, 206.0f, 24.0f, Vec4{0.18f, 0.14f, 0.05f, 0.90f});
                hud_gfx.rect_outline(ax, ay, 206.0f, 24.0f, 1.2f, Vec4{0.98f, 0.82f, 0.28f, 0.92f});
                char ibuf[48]{};
                std::snprintf(ibuf, sizeof(ibuf), "IDLE CITIZENS: %u [.]", snap.player_idle_citizens[0]);
                draw_text_shadow(hud_gfx, ax + 8.0f, ay + 5.0f, 1.05f, Vec4{1.0f, 0.90f, 0.42f, 1.0f}, ibuf);
                ay += 28.0f;
            }
            if (snap.player_under_attack_tick[0] > 0u && snap.tick <= snap.player_under_attack_tick[0] + 160u) {
                hud_gfx.rect(ax, ay, 206.0f, 24.0f, Vec4{0.42f, 0.08f, 0.08f, 0.92f});
                hud_gfx.rect_outline(ax, ay, 206.0f, 24.0f, 1.5f, Vec4{1.0f, 0.35f, 0.25f, 0.98f});
                draw_text_shadow(hud_gfx, ax + 8.0f, ay + 5.0f, 1.05f, Vec4{1.0f, 0.88f, 0.84f, 1.0f}, "UNDER ATTACK! [BKSP]");
                ay += 28.0f;
            }
            // Wonder / 70% Territory Victory Countdown Banner
            // Wonder Points & Patriot Respawn HUD telemetry pill (Atmospheric Elevation)
            if (snap.player_wonder_points[0] > 0u || snap.player_patriot_respawn[0] > 0u) {
                char s6_buf[96]{};
                if (snap.player_patriot_respawn[0] > 0u) {
                    std::snprintf(s6_buf, sizeof(s6_buf), "WP %u/8  |  PATRIOT %us",
                                  static_cast<unsigned>(snap.player_wonder_points[0]),
                                  static_cast<unsigned>((snap.player_patriot_respawn[0] + 19u) / 20u));
                } else {
                    std::snprintf(s6_buf, sizeof(s6_buf), "WONDER PTS: %u/8",
                                  static_cast<unsigned>(snap.player_wonder_points[0]));
                }
                hud_gfx.rect(ax, ay, 206.0f, 24.0f, ui_theme::SURFACE);
                hud_gfx.rect_outline(ax, ay, 206.0f, 24.0f, 1.0f, ui_theme::ACCENT_DIM);
                draw_text_shadow(hud_gfx, ax + 8.0f, ay + 6.0f, 1.00f, ui_theme::ACCENT, s6_buf);
                ay += 28.0f;
            }
            if (snap.wonder_victory_player < MAX_PLAYERS && snap.wonder_countdown_ticks > 0u) {
                char wbuf[64]{};
                std::snprintf(wbuf, sizeof(wbuf), "WONDER VICTORY P%u: %us",
                              static_cast<unsigned>(snap.wonder_victory_player + 1u),
                              static_cast<unsigned>(snap.wonder_countdown_ticks / 20u));
                const float bw = 290.0f, bx = (static_cast<float>(win_w) - bw) * 0.5f;
                draw_aoe_panel(hud_gfx, bx, TOP_BAR_H + 10.0f, bw, 28.0f, Vec4{1.0f, 0.86f, 0.30f, 0.96f}, Vec4{0.10f, 0.08f, 0.04f, 0.92f});
                draw_text_shadow(hud_gfx, bx + 18.0f, TOP_BAR_H + 16.0f, 1.2f, Vec4{1.0f, 0.92f, 0.40f, 1.0f}, wbuf);
            } else if (snap.territory_leader < MAX_PLAYERS && snap.territory_countdown_ticks > 0u) {
                char tbuf[64]{};
                std::snprintf(tbuf, sizeof(tbuf), "70%% TERRITORY P%u: %us",
                              static_cast<unsigned>(snap.territory_leader + 1u),
                              static_cast<unsigned>(snap.territory_countdown_ticks / 20u));
                const float bw = 290.0f, bx = (static_cast<float>(win_w) - bw) * 0.5f;
                draw_aoe_panel(hud_gfx, bx, TOP_BAR_H + 10.0f, bw, 28.0f, Vec4{0.42f, 0.88f, 1.0f, 0.96f}, Vec4{0.05f, 0.09f, 0.15f, 0.92f});
                draw_text_shadow(hud_gfx, bx + 18.0f, TOP_BAR_H + 16.0f, 1.2f, Vec4{0.65f, 0.95f, 1.0f, 1.0f}, tbuf);
            }
        }

        // 7n. F2 Interactive Diplomacy & Empire Scoreboard Modal
        if (ui_state.is_modal(app::OverlayModal::Diplomacy) && snap.match_over == 0u) {
            draw_diplo_modal(hud_gfx, snap, diplo_lay, active_players, win_w, win_h, mouse_x, mouse_y);
        }

        // 7n-2. F4 Interactive Senate Government Modal
        if (ui_state.is_modal(app::OverlayModal::Senate) && snap.match_over == 0u) {
            draw_senate_modal(hud_gfx, snap, senate_lay, win_w, win_h, mouse_x, mouse_y);
        }

        // 7n-3. F10 Skirmish Setup Lobby Modal (12 Nations 2x6 Grid + Live Nation Power Preview)
        if (ui_state.is_modal(app::OverlayModal::Lobby) && snap.match_over == 0u) {
            draw_lobby_modal(hud_gfx, lobby_cfg, lobby_lay, win_w, win_h, mouse_x, mouse_y);
        }

        if (ui_state.is_main_menu()) {
            draw_main_menu_screen(hud_gfx, main_lay, win_w, win_h, mouse_x, mouse_y);
        }
        // Click-to-Jump Tactical Alert Feed (left HUD edge above minimap)
        if (!any_modal_open && snap.match_over == 0u && alert_feed.count > 0u) {
            for (u32 ai = 0u; ai < alert_feed.count; ++ai) {
                const auto& al = alert_feed.items[ai];
                const float ax = 8.0f;
                const float ay = minimap_rect.y - 34.0f - static_cast<float>(ai) * 28.0f;
                const bool hov = HudRenderer::hit_test(mouse_x, mouse_y, ax, ay, 256.0f, 24.0f);
                hud_gfx.panel(ax, ay, 256.0f, 24.0f, hov ? ui_theme::HOVER : ui_theme::SURFACE,
                              hov ? al.color : ui_theme::BORDER, 1.0f);
                hud_gfx.rect(ax, ay, 3.0f, 24.0f, al.color);
                draw_text_shadow(hud_gfx, ax + 10.0f, ay + 6.0f, 0.92f, ui_theme::TEXT_PRI, al.text);
            }
        }
        if (ui_state.is_modal(app::OverlayModal::Wonders) && snap.match_over == 0u) {
            draw_wonders_modal(hud_gfx, snap, wonders_lay, win_w, win_h, mouse_x, mouse_y);
        }
        if (ui_state.is_ctw_map()) {
            draw_ctw_map_screen(hud_gfx, ctw_state, ui_state, ctw_lay, win_w, win_h, mouse_x, mouse_y);
        }
        if (ui_state.is_modal(app::OverlayModal::Pause)) {
            draw_pause_modal(hud_gfx, snap, pause_lay, player_nation, win_w, win_h, mouse_x, mouse_y);
        }
        if (ui_state.is_modal(app::OverlayModal::Settings)) {
            draw_settings_modal(hud_gfx, settings_lay, setting_master_vol, setting_music_vol, setting_sfx_vol,
                                setting_edge_scroll, setting_cam_speed, win_w, win_h, mouse_x, mouse_y);
        }
        if (ui_state.is_modal(app::OverlayModal::SaveLoad)) {
            draw_saveload_modal(hud_gfx, saveload_lay, win_w, win_h, mouse_x, mouse_y);
        }
        hud_gfx.flush(shader_lib);

        frame_ring.end_frame();
        ctx.swap();
        frame_count++;

        if (now - last_title_t >= perf_freq / 4) {
            char title_buf[256]{};
            hud.format_hud_status(snap, 0u, title_buf, sizeof(title_buf));
            SDL_SetWindowTitle(ctx.window(), title_buf);
            last_title_t = now;
        }
        if (frames_limit > 0u && frame_count >= frames_limit) quit = true;
    }

    if (!record_replay_path.empty()) {
        FILE* rf = std::fopen(record_replay_path.c_str(), "wb");
        if (rf) {
            std::fprintf(rf, "DN26_REPLAY seed=%llu players=%d ticks=%u checkpoints=%llu\n",
                         static_cast<unsigned long long>(seed), active_players,
                         world.state().current_tick, static_cast<unsigned long long>(replay_checkpoints.size()));
            for (const auto& cp : replay_checkpoints) {
                std::fprintf(rf, "tick=%u hash=0x%016llx\n", cp.first, static_cast<unsigned long long>(cp.second));
            }
            std::fclose(rf);
            RON_LOG_INFO("Wrote replay log to %s (%llu checkpoints)", record_replay_path.c_str(), static_cast<unsigned long long>(replay_checkpoints.size()));
        }
    }

    if (audio_stream) SDL_DestroyAudioStream(audio_stream);
    job_sys.shutdown();
    engine_mem.shutdown_all();
    return 0;
}
