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
#include "app/in_game_hud.hpp"
#include "app/scene_submitter.hpp"
#include "app/input_controller.hpp"
#include "app/dev_tools.hpp"
#include "app/smoke_driver.hpp"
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

int main(int argc, char** argv) {
    u32 width = 1280u, height = 720u;
    int num_players = 4;
    int player_nation = 0;
    bool autoplay_flag = false;
    u64 seed = 2026001ull;
    bool fullscreen = false;
    u64 frames_limit = 0u;
    std::string record_replay_path;
    std::string scenario_name;
    std::string capture_screen, capture_path, smoke_dir;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--players" && i + 1 < argc) num_players = std::clamp(std::atoi(argv[++i]), 2, 8);
        else if (arg == "--nation" && i + 1 < argc) player_nation = std::clamp(std::atoi(argv[++i]), 0, K_NUM_NATIONS - 1);
        else if (arg == "--autoplay") autoplay_flag = true;
        else if (arg == "--seed" && i + 1 < argc) seed = static_cast<u64>(std::strtoull(argv[++i], nullptr, 10));
        else if (arg == "--fullscreen") fullscreen = true;
        else if (arg == "--frames" && i + 1 < argc) frames_limit = static_cast<u64>(std::strtoull(argv[++i], nullptr, 10));
        else if (arg == "--record-replay" && i + 1 < argc) record_replay_path = argv[++i];
        else if (arg == "--scenario" && i + 1 < argc) scenario_name = argv[++i];
        else if (arg == "--capture-screen" && i + 2 < argc) { capture_screen = argv[++i]; capture_path = argv[++i]; }
        else if (arg == "--smoke-playtest" && i + 1 < argc) smoke_dir = argv[++i];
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
    desc.hidden = !capture_path.empty() || !smoke_dir.empty();
    desc.swap_interval = (capture_path.empty() && smoke_dir.empty()) ? 1 : 0;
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

    const u32 ssbo_align = static_cast<u32>(ctx.caps().ssbo_offset_align);
    const u32 ubo_align  = static_cast<u32>(ctx.caps().ubo_offset_align);

    assets::TextureData vfx_tex26;
    const assets::TextureData* vfx_tex26_ptr = nullptr;
    if (vfx_tex26.load_file(tex_path.c_str(), engine_mem.permanent) == assets::TextureError::Ok && vfx_tex26.is_valid()) {
        vfx_tex26_ptr = &vfx_tex26;
    }

    ParticleSystem particles;
    if (!particles.init(ledger, ssbo_align, ubo_align, vfx_tex26_ptr)) return 5;

    PostFxSystem postfx;
    if (!postfx.init(ledger, width, height)) return 5;
    postfx.set_params(1.05f, 0.12f, 1.35f, 0.5f, 1.0f,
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
    overlays.set_territory_owner(sim_bridge.front().territory_owner);
    reveal_initial_capital(overlays, p0_x, p0_z);
    overlays.set_flags(true, true, true);
    overlays.fog().commit();
    overlays.update(10.0f, 0.0f);

    CameraRts cam;
    camera_init(cam, p0_x, p0_z - 14.0f, 0.42f, 92.0f); // Balanced 3/4 golden-hour hero opening vista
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
        toast.show(welcome, ui_theme::ACCENT, 2.5f);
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
    const bool scenario_20v20 = (scenario_name == "skirmish_20v20");
    bool debug_overlay_enabled = false;
    app::ShaderHotReloader shader_reloader; app::SmokeDriverState smoke_st{};
    shader_reloader.init(shaders_dir); app::smoke_driver_init(smoke_st, smoke_dir, p0_x, p0_z);
    if (scenario_20v20) {
        app::spawn_skirmish_20v20_scenario(world, sim_bridge, hud, p0_x + 125.0f, p0_z + 30.0f);
        camera_init(cam, p0_x + 125.0f, p0_z + 30.0f, 0.42f, 112.0f);
        camera_snap(cam, &sampler);
    }
    ui_state.screen = (!autoplay_flag && !scenario_20v20 && frames_limit == 0u && smoke_dir.empty()) ? app::ScreenState::MainMenu : app::ScreenState::InMatch;
    if (!capture_screen.empty()) {
        if (capture_screen == "main") ui_state.open_screen(app::ScreenState::MainMenu);
        else if (capture_screen == "ctw") ui_state.open_screen(app::ScreenState::CtwMap);
        else if (capture_screen == "pause") ui_state.open_modal(app::OverlayModal::Pause);
        else if (capture_screen == "lobby") ui_state.open_modal(app::OverlayModal::Lobby);
        else if (capture_screen == "settings") ui_state.open_modal(app::OverlayModal::Settings);
        else if (capture_screen == "wonders") ui_state.open_modal(app::OverlayModal::Wonders);
        else if (capture_screen == "tech") ui_state.open_modal(app::OverlayModal::Tech);
        else if (capture_screen == "diplomacy") ui_state.open_modal(app::OverlayModal::Diplomacy);
        else if (capture_screen == "senate") ui_state.open_modal(app::OverlayModal::Senate);
        else if (capture_screen == "saveload") ui_state.open_modal(app::OverlayModal::SaveLoad);
        else ui_state.open_screen(app::ScreenState::InMatch);
        if (frames_limit == 0u) frames_limit = 16u;
    }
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

        const app::TopBarLayout top_lay = app::compute_top_bar_layout(win_w, win_h);
        const PxRect minimap_rect{ top_lay.minimap.x, top_lay.minimap.y, top_lay.minimap.w, top_lay.minimap.h };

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

        app::InputFrameContext in_ctx{
            ui_state, world, sim_bridge, hud, sfx_mixer, lobby_cfg, ctw_state, engine_mem.match,
            toast, order_marker, alert_feed, cam, sampler, last_inv_vp, minimap_rect,
            current_formation, exec_ctx, cmd_slots, active_players, win_w, win_h, p0_x, p0_z,
            now, perf_freq, fog_enabled, territory_enabled, idle_cit_cursor, market_commodity,
            last_group_tap_t, last_group_tap_idx, mouse_x, mouse_y,
            lmb_down, mmb_panning, dragging_minimap, rmb_drag_active,
            drag_start_x, drag_start_y, rmb_drag_wx, rmb_drag_wz,
            setting_master_vol, setting_music_vol, setting_sfx_vol,
            setting_edge_scroll, setting_cam_speed,
            top_lay, tech_lay, diplo_lay, senate_lay, lobby_lay, post_lay,
            main_lay, ctw_lay, wonders_lay, pause_lay, settings_lay, saveload_lay
        };
        const app::InputFrameResult in_res = app::process_input_frame(in_ctx);
        if (in_res.quit) quit = true;
        if (in_res.restart_match) restart_match();
        if (in_res.restart_to_lobby) { restart_match(); ui_state.open_modal(app::OverlayModal::Lobby); }
        if (in_res.launch_configured) launch_configured_match(false);
        if (in_res.launch_ctw_invasion) {
            launch_configured_match(false);
            if (ui_state.ctw_selected_terr < bridge::CTW_NUM_TERRITORIES) {
                char inv_msg[80]{};
                std::snprintf(inv_msg, sizeof(inv_msg), "INVADING %s!",
                              bridge::ctw_territory_spec(ui_state.ctw_selected_terr).name);
                toast.show(inv_msg, ui_theme::ACCENT, 3.2f);
            }
        }
        if (in_res.toggle_debug_overlay) {
            debug_overlay_enabled = !debug_overlay_enabled;
        }
        if (in_res.reset_scenario) {
            launch_configured_match(false);
            app::spawn_skirmish_20v20_scenario(world, sim_bridge, hud, p0_x + 125.0f, p0_z + 30.0f);
            camera_init(cam, p0_x + 125.0f, p0_z + 30.0f, 0.42f, 112.0f);
            camera_snap(cam, &sampler);
            toast.show("20v20 SCENARIO RESET [CTRL+F5]", ui_theme::ACCENT, 2.0f);
        }
        if (shader_reloader.poll_and_reload(static_cast<float>(frame_dt), shader_lib, in_res.force_shader_reload, shader_log)) {
            toast.show(shader_reloader.last_ok ? "SHADERS HOT-RELOADED" : "SHADER RELOAD FAILED (KEPT OLD)",
                       shader_reloader.last_ok ? ui_theme::EMERALD : ui_theme::CRIMSON, 2.4f);
        }
        const bool any_modal_open = ui_state.has_blocking_ui();
        const CameraInput& cam_in = in_res.cam_in;

        camera_update(cam, cam_in, static_cast<float>(frame_dt), &sampler);

        // 5. Fixed 20 Hz Simulation Tick Loop (deterministic 1-tick/frame when capturing multi-frame shots)
        const double sim_dt = (!capture_path.empty() && frames_limit > 1u) ? 0.05 : frame_dt;
        const bridge::StepResult step_res = step_acc.advance(sim_dt);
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
            if (sim_out.pending_shake == 3u) camera_add_trauma(cam, ShakeEvent::Nuke);
            else if (sim_out.pending_shake == 1u) camera_add_trauma(cam, ShakeEvent::ArtilleryImpact);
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
            if (snap.building_count < last_decal_bldg_count) camera_add_trauma(cam, ShakeEvent::BuildingCollapse);
            stamp_world_decals(overlays, snap);
            last_decal_bldg_count = snap.building_count;
        }
        {
            const auto wt = static_cast<WeatherType>(snap.weather_type);
            const bool is_night = (snap.day_phase >= 200u || snap.day_phase < 32u);
            Vec3 sun_col{1.78f, 1.54f, 1.18f};
            if (wt == WeatherType::Rainstorm)     { sun_col = {1.42f, 1.32f, 1.16f}; }
            else if (wt == WeatherType::Blizzard) { sun_col = {1.36f, 1.40f, 1.48f}; }
            else if (wt == WeatherType::Fog)      { sun_col = {1.42f, 1.30f, 1.10f}; }
            if (is_night)                         { sun_col = {0.84f, 0.90f, 1.12f}; }
            fill_frame_uniforms(*uniforms, view, proj, eye, width, height,
                                time_sec, static_cast<float>(snap.tick), alpha,
                                Vec3{0.0f, 1.0f, 0.0f}, 1.02f, sun_col);
            set_sun(*uniforms, is_night ? 26.0f : 36.0f, 128.0f);
            uniforms->sun_dir[3] = is_night ? 0.55f : 1.02f;
        }
        frame_ring.bind_uniform_range(BIND_UBO_FRAME, sizeof(FrameUniforms));

        entity_renderer.begin_frame(static_cast<int>(frame_count));
        app::populate_scene_feed(
            entity_renderer.feed(), blips, snap, sim_bridge, sampler,
            world_props, time_sec, fog_enabled);

        entity_renderer.upload();
        entity_renderer.cull(*uniforms, alpha, time_sec, false);
        if (marks_ready) {
            marks_renderer.update_ubo(*uniforms, 1.0f);
            marks_renderer.cull(entity_renderer, shader_lib);
        }

        lighting.update(*uniforms, cam, LIGHT_FLAG_CSM | LIGHT_FLAG_TERRAIN_SHADOW);
        if (snap.day_phase >= 200u || snap.day_phase < 32u) {
            const float s[3]{0.14f, 0.22f, 0.42f}, g[3]{0.05f, 0.06f, 0.09f};
            lighting.set_ambient(s, 0.28f, g);
        } else {
            const float s[3]{0.34f, 0.45f, 0.66f}, g[3]{0.20f, 0.18f, 0.14f};
            lighting.set_ambient(s, 0.46f, g);
        }
        lighting.render_shadows(entity_renderer, shader_lib);

        begin_reverse_z_depth_pass();
        const float fog_color[4] = { 0.58f, 0.66f, 0.78f, 1.0f };
        hdr_target.clear(fog_color);
        hdr_target.bind();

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
            if (snap.projectile_count > 0u) {
                ParticleSpawn tr_buf[512]{};
                const u32 tr_n = bridge::SimBridge::emit_projectile_tracers(snap, tr_buf, 512u);
                for (u32 i = 0u; i < tr_n; ++i) {
                    tr_buf[i].pos[1] += sampler.height_m(tr_buf[i].pos[0], tr_buf[i].pos[2]) + 1.5f;
                    vfx_spawns.push_back(tr_buf[i]);
                }
            }
            last_vfx_tick = snap.tick;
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
        if (!ui_state.is_main_menu() && !ui_state.is_ctw_map() && !any_modal_open) minimap.blit(minimap_rect, win_w, win_h);

        // 7. In-Viewport 2D World Markers, In-Game HUD Chrome & Modals (VS-07)
        hud_gfx.begin(win_w, win_h);
        const app::InGameHudContext hud_ctx{
            snap, hud, cmd_slots, sampler, last_vp, last_inv_vp, eye, top_lay, minimap_rect,
            ui_state, order_marker, toast, alert_feed, current_formation, player_nation,
            win_w, win_h, mouse_x, mouse_y, time_sec, fog_enabled, marks_ready, any_modal_open,
            lmb_down, drag_start_x, drag_start_y, rmb_drag_active, rmb_drag_wx, rmb_drag_wz
        };
        app::draw_world_hud_markers(hud_gfx, hud_ctx);
        app::draw_in_game_hud_chrome(hud_gfx, hud_ctx);
        app::draw_rmb_formation_preview(hud_gfx, hud_ctx);

        if (ui_state.is_modal(app::OverlayModal::Tech) && snap.match_over == 0u)
            draw_tech_modal(hud_gfx, snap, tech_lay, win_w, win_h, mouse_x, mouse_y);
        if (snap.match_over != 0u)
            draw_post_match_modal(hud_gfx, snap, ui_state, post_lay, active_players, win_w, win_h, mouse_x, mouse_y);
        if (ui_state.is_modal(app::OverlayModal::Diplomacy) && snap.match_over == 0u)
            draw_diplo_modal(hud_gfx, snap, diplo_lay, active_players, win_w, win_h, mouse_x, mouse_y);
        if (ui_state.is_modal(app::OverlayModal::Senate) && snap.match_over == 0u)
            draw_senate_modal(hud_gfx, snap, senate_lay, win_w, win_h, mouse_x, mouse_y);
        if (ui_state.is_modal(app::OverlayModal::Lobby) && snap.match_over == 0u)
            draw_lobby_modal(hud_gfx, lobby_cfg, lobby_lay, win_w, win_h, mouse_x, mouse_y);
        if (ui_state.is_main_menu())
            draw_main_menu_screen(hud_gfx, main_lay, win_w, win_h, mouse_x, mouse_y);
        if (ui_state.is_modal(app::OverlayModal::Wonders) && snap.match_over == 0u)
            draw_wonders_modal(hud_gfx, snap, wonders_lay, win_w, win_h, mouse_x, mouse_y);
        if (ui_state.is_ctw_map())
            draw_ctw_map_screen(hud_gfx, ctw_state, ui_state, ctw_lay, win_w, win_h, mouse_x, mouse_y);
        if (ui_state.is_modal(app::OverlayModal::Pause))
            draw_pause_modal(hud_gfx, snap, pause_lay, player_nation, win_w, win_h, mouse_x, mouse_y);
        if (ui_state.is_modal(app::OverlayModal::Settings))
            draw_settings_modal(hud_gfx, settings_lay, setting_master_vol, setting_music_vol, setting_sfx_vol,
                                setting_edge_scroll, setting_cam_speed, win_w, win_h, mouse_x, mouse_y);
        if (ui_state.is_modal(app::OverlayModal::SaveLoad))
            draw_saveload_modal(hud_gfx, saveload_lay, win_w, win_h, mouse_x, mouse_y);
        if (debug_overlay_enabled) {
            app::draw_debug_overlay(hud_gfx, app::DebugOverlayContext{
                snap, hud, sampler, last_vp, win_w, win_h, static_cast<float>(frame_dt),
                shader_reloader.reload_count, shader_reloader.last_ok, scenario_20v20
            });
        }
        hud_gfx.flush(shader_lib);
        if (!capture_path.empty() && frame_count + 1u >= frames_limit) (void)ctx.capture_backbuffer_ppm(capture_path.c_str());
        if (smoke_st.enabled) { app::SmokeDriverContext sc{ world, job_sys, sim_bridge, hud, ui_state, cam, sampler, ctx, debug_overlay_enabled, static_cast<u8>(active_players), p0_x, p0_z }; if (app::smoke_driver_tick(smoke_st, sc)) quit = true; }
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
    return (smoke_st.enabled && !smoke_st.all_passed) ? 7 : 0;
}
