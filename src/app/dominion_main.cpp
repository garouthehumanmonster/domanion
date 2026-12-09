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

#include "assets/theatre_data.hpp"
#include "assets/texture_data.hpp"

#include "sim/sim_world.hpp"
#include "sim/strategic_ai.hpp"
#include "sim/warfare_fow.hpp"
#include "bridge/sim_bridge.hpp"
#include "bridge/step_accumulator.hpp"
#include "bridge/hud_audio.hpp"
#include "bridge/replay_save.hpp"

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

static bool raycast_terrain(
    const Mat4& inv_vp,
    const Vec3& eye,
    const HeightSampler& sampler,
    float mouse_x, float mouse_y,
    int win_w, int win_h,
    float& out_x, float& out_z)
{
    if (win_w <= 0 || win_h <= 0) return false;
    const float ndc_x = (2.0f * mouse_x / static_cast<float>(win_w)) - 1.0f;
    const float ndc_y = 1.0f - (2.0f * mouse_y / static_cast<float>(win_h));

    auto unproj = [&](float z_ndc) -> Vec3 {
        const float x = inv_vp.m[0] * ndc_x + inv_vp.m[4] * ndc_y + inv_vp.m[8]  * z_ndc + inv_vp.m[12];
        const float y = inv_vp.m[1] * ndc_x + inv_vp.m[5] * ndc_y + inv_vp.m[9]  * z_ndc + inv_vp.m[13];
        const float z = inv_vp.m[2] * ndc_x + inv_vp.m[6] * ndc_y + inv_vp.m[10] * z_ndc + inv_vp.m[14];
        const float w = inv_vp.m[3] * ndc_x + inv_vp.m[7] * ndc_y + inv_vp.m[11] * z_ndc + inv_vp.m[15];
        const float inv_w = (std::fabs(w) > 1e-6f) ? (1.0f / w) : 1.0f;
        return Vec3{ x * inv_w, y * inv_w, z * inv_w };
    };

    const Vec3 p_far = unproj(0.01f);
    Vec3 dir{ p_far.x - eye.x, p_far.y - eye.y, p_far.z - eye.z };
    const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    if (len < 1e-5f) return false;
    dir.x /= len; dir.y /= len; dir.z /= len;

    float t = 10.0f;
    for (int step = 0; step < 250; ++step) {
        const float px = eye.x + dir.x * t;
        const float py = eye.y + dir.y * t;
        const float pz = eye.z + dir.z * t;
        if (px >= 0.0f && px <= 4095.0f && pz >= 0.0f && pz <= 4095.0f) {
            const float h = sampler.height_m(px, pz);
            if (py <= h) {
                out_x = px;
                out_z = pz;
                return true;
            }
        }
        t += 16.0f;
    }
    return false;
}

static bool project_world_to_screen(
    const Mat4& vp, float wx, float wy, float wz,
    int win_w, int win_h, float& out_sx, float& out_sy)
{
    const float cx = vp.m[0] * wx + vp.m[4] * wy + vp.m[8]  * wz + vp.m[12];
    const float cy = vp.m[1] * wx + vp.m[5] * wy + vp.m[9]  * wz + vp.m[13];
    const float cw = vp.m[3] * wx + vp.m[7] * wy + vp.m[11] * wz + vp.m[15];
    if (cw <= 0.05f) return false;
    const float ndc_x = cx / cw;
    const float ndc_y = cy / cw;
    out_sx = (ndc_x * 0.5f + 0.5f) * static_cast<float>(win_w);
    out_sy = (0.5f - ndc_y * 0.5f) * static_cast<float>(win_h);
    return true;
}

static bool pt_in_rect(float px, float py, float x, float y, float w, float h) {
    return px >= x && px <= (x + w) && py >= y && py <= (y + h);
}

static const char* building_short_name(BuildingType bt) {
    switch (bt) {
        case BuildingType::CityCenter:   return "CITY CENTER";
        case BuildingType::Farm:         return "FARM";
        case BuildingType::LumberCamp:   return "LUMBER CAMP";
        case BuildingType::Mine:         return "MINE";
        case BuildingType::OilWell:      return "OIL WELL";
        case BuildingType::Market:       return "MARKET";
        case BuildingType::University:   return "UNIVERSITY";
        case BuildingType::Barracks:     return "BARRACKS";
        case BuildingType::ArmorFactory: return "ARMOR FACTORY";
        case BuildingType::Airbase:      return "AIRBASE";
        case BuildingType::Fort:         return "FORT";
        case BuildingType::MissileSilo:  return "MISSILE SILO";
        case BuildingType::Count:        return "BUILDING";
    }
    return "BUILDING";
}

struct HudToast {
    char  text[128]{};
    float ttl_sec{0.0f};
    Vec4  color{0.95f, 0.96f, 0.98f, 1.0f};

    void show(const char* msg, Vec4 col = Vec4{0.40f, 0.95f, 0.55f, 1.0f}, float dur = 2.6f) {
        std::snprintf(text, sizeof(text), "%s", msg ? msg : "");
        color = col;
        ttl_sec = dur;
    }
};

struct OrderMarker {
    float wx{0.0f};
    float wz{0.0f};
    float ttl_sec{0.0f};
    bool  attack{false};
};

static bool setup_skirmish_match(
    SimWorld& world,
    bridge::SimBridge& sim_bridge,
    bridge::RtsHudController& hud,
    JobSystem& job_sys,
    MemoryArena& match_arena,
    const HeightSampler& sampler,
    int num_players,
    u64 seed,
    int& out_active_players,
    float& out_p0_x,
    float& out_p0_z)
{
    match_arena.reset(false);
    hud.selection().clear();
    hud.cancel_all_modes();

    if (!world.init(match_arena, seed).is_ok()) return false;
    if (!sim_bridge.init(match_arena).is_ok()) return false;

    Site sites[8]{};
    const int site_count = pick_land_sites(sampler, num_players, 500.0f, sites);
    out_active_players = (site_count >= 2) ? site_count : 2;
    for (int p = out_active_players; p < static_cast<int>(MAX_PLAYERS); ++p) {
        world.state().players[p].alive = 0u;
    }

    Vec2fx capitals[8]{};
    for (int p = 0; p < out_active_players; ++p) {
        const float sx = (site_count >= 2) ? sites[p].x : (1400.0f + static_cast<float>(p) * 800.0f);
        const float sz = (site_count >= 2) ? sites[p].z : 2048.0f;
        const Vec2fx cap_xz{ fx32::from_raw(static_cast<i32>(sx * 65536.0f)),
                             fx32::from_raw(static_cast<i32>(sz * 65536.0f)) };
        capitals[p] = cap_xz;

        (void)building_place(
            world.state().buildings, world.entities(),
            world.state().players, world.state().techs, world.state().territory_owner,
            static_cast<u8>(p), BuildingType::CityCenter, cap_xz, true);
        (void)building_place(
            world.state().buildings, world.entities(),
            world.state().players, world.state().techs, world.state().territory_owner,
            static_cast<u8>(p), BuildingType::Barracks,
            { cap_xz.x + fx32::from_int(32), cap_xz.z }, true);

        // Phase C: 2 starting Citizen gatherers near capital
        for (int c = 0; c < 2; ++c) {
            SpawnParams sp{};
            sp.player_id    = static_cast<u8>(p);
            sp.archetype_id = ARCHETYPE_CITIZEN;
            sp.domain       = MovementDomain::Land_Infantry;
            sp.pos          = Vec3fx::from_xz({ cap_xz.x + fx32::from_int(18 + c * 8), cap_xz.z + fx32::from_int(18) }, fx32::zero());
            sp.move_speed   = fx32::from_int(8);
            sp.radius       = fx32::one();
            sp.max_hp       = 60;
            (void)world.entities().spawn(sp);
        }

        // Starting expeditionary squad: 4 Infantry + 1 MBT
        for (int u = 0; u < 5; ++u) {
            SpawnParams sp{};
            sp.player_id       = static_cast<u8>(p);
            sp.archetype_id    = (u == 4) ? 2u : 0u;
            sp.domain          = (u == 4) ? MovementDomain::Land_Heavy : MovementDomain::Land_Infantry;
            sp.pos             = Vec3fx::from_xz({ cap_xz.x - fx32::from_int(25 + u * 8), cap_xz.z + fx32::from_int(20) }, fx32::zero());
            sp.move_speed      = (u == 4) ? fx32::from_int(10) : fx32::from_int(8);
            sp.radius          = (u == 4) ? fx32::from_int(2) : fx32::one();
            sp.max_hp          = (u == 4) ? 450 : 100;
            sp.aps_max_charges = (u == 4) ? 4u : 0u;
            (void)world.entities().spawn(sp);
        }
    }

    // Phase C: Populate deterministic map Resource Nodes (Timber, Metal, Oil, Ancient Ruins)
    resource_nodes_populate(world.state().resource_nodes, seed, capitals, static_cast<u32>(out_active_players));

    world.step_tick(job_sys);
    fow_update_tick(world.state().fow, world.entities(), world.state().buildings);

    out_p0_x = (site_count >= 2) ? sites[0].x : 1400.0f;
    out_p0_z = (site_count >= 2) ? sites[0].z : 2048.0f;
    sim_bridge.extract_and_publish(world.state(), &hud.selection(), world.compute_state_hash());
    return true;
}

static void execute_command_action(
    bridge::CommandCardAction act,
    bridge::RtsHudController& hud,
    SimWorld& world,
    u8 local_pid,
    HudToast& toast)
{
    switch (act) {
        case bridge::CommandCardAction::BuildFarm:       hud.start_build_mode(BuildingType::Farm); break;
        case bridge::CommandCardAction::BuildLumber:     hud.start_build_mode(BuildingType::LumberCamp); break;
        case bridge::CommandCardAction::BuildMine:       hud.start_build_mode(BuildingType::Mine); break;
        case bridge::CommandCardAction::BuildCity:       hud.start_build_mode(BuildingType::CityCenter); break;
        case bridge::CommandCardAction::BuildBarracks:   hud.start_build_mode(BuildingType::Barracks); break;
        case bridge::CommandCardAction::BuildUniversity: hud.start_build_mode(BuildingType::University); break;
        case bridge::CommandCardAction::BuildSilo:       hud.start_build_mode(BuildingType::MissileSilo); break;
        case bridge::CommandCardAction::AdvanceAge:
            if (hud.issue_advance_age(world, local_pid).is_ok()) {
                toast.show("ADVANCING TO NEXT AGE!", Vec4{0.98f, 0.85f, 0.30f, 1.0f});
            }
            break;
        case bridge::CommandCardAction::TrainInfantry:   (void)hud.issue_train(world, local_pid, 0u); break;
        case bridge::CommandCardAction::TrainMbt:        (void)hud.issue_train(world, local_pid, 2u); break;
        case bridge::CommandCardAction::TrainCitizen:    (void)hud.issue_train(world, local_pid, ARCHETYPE_CITIZEN); break;
        case bridge::CommandCardAction::LaunchNuke:      hud.start_nuke_mode(); break;
        case bridge::CommandCardAction::StopUnits:       (void)hud.issue_stop_order(world, local_pid); break;
        case bridge::CommandCardAction::None:            break;
    }
}

int main(int argc, char** argv) {
    u32 width = 1280u, height = 720u;
    int num_players = 4;
    u64 seed = 2026001ull;
    bool fullscreen = false;
    u64 frames_limit = 0u;
    std::string record_replay_path;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--players" && i + 1 < argc) num_players = std::clamp(std::atoi(argv[++i]), 2, 8);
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

    ParticleSystem particles;
    if (!particles.init(ledger, static_cast<u32>(ssbo_align), static_cast<u32>(ubo_align))) return 5;

    PostFxSystem postfx;
    if (!postfx.init(ledger, width, height)) return 5;
    postfx.set_params(1.15f, 0.25f, 1.0f, 0.5f, 1.0f,
                      TONEMAP_FLAG_BLOOM | TONEMAP_FLAG_ACES | TONEMAP_FLAG_DITHER, 1.0f);

    HudRenderer hud_gfx;
    if (!hud_gfx.init(ledger)) return 5;

    PersistentRing frame_ring;
    if (!frame_ring.create(ledger, VramCat::Staging, "frame_uniforms_ring",
                           sizeof(FrameUniforms), ssbo_align, ubo_align)) return 5;
    ledger.freeze();

    SimWorld world;
    bridge::SimBridge sim_bridge;
    bridge::StepAccumulator step_acc;
    bridge::RtsHudController hud;
    bridge::SfxMixer64 sfx_mixer;
    int active_players = 2;
    float p0_x = 1400.0f, p0_z = 2048.0f;

    if (!setup_skirmish_match(world, sim_bridge, hud, job_sys, engine_mem.match,
                              sampler, num_players, seed, active_players, p0_x, p0_z)) {
        return 6;
    }

    CameraRts cam;
    camera_init(cam, p0_x, p0_z, 0.0f, 320.0f);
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
    std::printf("Hotkeys:  F=Farm L=Lumber M=Mine C=City B=Barracks U=Univ X=Silo | K=Citizen T=Inf Y=MBT | Z=Garrison | G=AgeUp | N=Nuke | F5/F9=Save/Load\n");

    HudToast toast{};
    toast.show("SKIRMISH STARTED - SEND CITIZENS TO TIMBER/METAL/RUINS!", Vec4{0.45f, 0.92f, 1.0f, 1.0f}, 3.5f);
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
    float mouse_x = 0.0f, mouse_y = 0.0f;
    bool lmb_down = false;
    bool dragging_minimap = false;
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

        constexpr float TOP_BAR_H = 36.0f;
        const PxRect minimap_rect{ 8.0f, static_cast<float>(win_h) - 8.0f - 256.0f, 256.0f, 256.0f };
        constexpr float CARD_W = 340.0f;
        constexpr float CARD_H = 192.0f;
        const float card_x = static_cast<float>(win_w) - CARD_W - 8.0f;
        const float card_y = static_cast<float>(win_h) - CARD_H - 8.0f;
        const float age_btn_x = static_cast<float>(win_w) - 315.0f;
        const float age_btn_y = 5.0f;
        const float age_btn_w = 135.0f;
        const float age_btn_h = 26.0f;

        // Victory/Defeat modal button rects
        const float modal_w = 460.0f, modal_h = 290.0f;
        const float modal_x = (static_cast<float>(win_w) - modal_w) * 0.5f;
        const float modal_y = (static_cast<float>(win_h) - modal_h) * 0.5f;
        const float play_btn_x = modal_x + 36.0f,  play_btn_y = modal_y + modal_h - 56.0f, play_btn_w = 180.0f, play_btn_h = 38.0f;
        const float quit_btn_x = modal_x + modal_w - 216.0f, quit_btn_y = modal_y + modal_h - 56.0f, quit_btn_w = 180.0f, quit_btn_h = 38.0f;

        bridge::CommandCardSlot cmd_slots[bridge::HUD_COMMAND_CARD_SLOTS]{};
        hud.build_command_card(sim_bridge.front(), 0u, cmd_slots);

        auto restart_match = [&]() {
            seed++;
            if (setup_skirmish_match(world, sim_bridge, hud, job_sys, engine_mem.match,
                                     sampler, num_players, seed, active_players, p0_x, p0_z)) {
                camera_init(cam, p0_x, p0_z, 0.0f, 320.0f);
                camera_snap(cam, &sampler);
                last_vfx_tick = ~0ull;
                toast.show("NEW SKIRMISH STARTED!", Vec4{0.40f, 0.95f, 0.55f, 1.0f}, 2.5f);
            }
        };

        CameraInput cam_in{};
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) {
                quit = true;
            } else if (ev.type == SDL_EVENT_MOUSE_MOTION) {
                mouse_x = ev.motion.x;
                mouse_y = ev.motion.y;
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

                // Phase E: Modal overlay click handling when match is over
                if (sim_bridge.front().match_over != 0u) {
                    if (ev.button.button == SDL_BUTTON_LEFT) {
                        if (pt_in_rect(mx, my, play_btn_x, play_btn_y, play_btn_w, play_btn_h)) {
                            restart_match();
                        } else if (pt_in_rect(mx, my, quit_btn_x, quit_btn_y, quit_btn_w, quit_btn_h)) {
                            quit = true;
                        }
                    }
                    continue;
                }

                const SDL_Keymod mods = SDL_GetModState();
                const bool shift_held = (mods & SDL_KMOD_SHIFT) != 0;

                if (my <= TOP_BAR_H) {
                    if (ev.button.button == SDL_BUTTON_LEFT &&
                        pt_in_rect(mx, my, age_btn_x, age_btn_y, age_btn_w, age_btn_h)) {
                        execute_command_action(bridge::CommandCardAction::AdvanceAge, hud, world, 0u, toast);
                    }
                    continue;
                }

                if (pt_in_rect(mx, my, card_x, card_y, CARD_W, CARD_H)) {
                    if (ev.button.button == SDL_BUTTON_LEFT) {
                        const float pad = 6.0f;
                        const float cell_w = (CARD_W - pad * 5.0f) / 4.0f;
                        const float cell_h = (CARD_H - pad * 4.0f) / 3.0f;
                        for (u32 idx = 0u; idx < bridge::HUD_COMMAND_CARD_SLOTS; ++idx) {
                            const u32 col = idx % 4u;
                            const u32 row = idx / 4u;
                            const float bx = card_x + pad + static_cast<float>(col) * (cell_w + pad);
                            const float by = card_y + pad + static_cast<float>(row) * (cell_h + pad);
                            if (pt_in_rect(mx, my, bx, by, cell_w, cell_h)) {
                                execute_command_action(cmd_slots[idx].action, hud, world, 0u, toast);
                                break;
                            }
                        }
                    }
                    continue;
                }

                float mm_wx = 0.0f, mm_wz = 0.0f;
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
                                (void)hud.issue_build(world, 0u, hud.pending_build(), wx, wz);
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
                    } else {
                        lmb_down = true;
                        drag_start_x = mx;
                        drag_start_y = my;
                    }
                } else if (ev.button.button == SDL_BUTTON_RIGHT) {
                    if (hud.has_pending_build() || hud.is_nuke_mode()) {
                        hud.cancel_all_modes();
                    } else {
                        float wx = cam.x, wz = cam.z;
                        const Vec3 eye_now = camera_eye(cam, &sampler);
                        if (raycast_terrain(last_inv_vp, eye_now, sampler, mx, my, win_w, win_h, wx, wz)) {
                            if (hud.issue_right_click_order(world, sim_bridge.front(), wx, wz, 0u, shift_held) > 0u) {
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
                    }
                }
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
                            hud.select_at_world(sim_bridge.front(), wx, wz, 16.0f, 0u, shift_held);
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
                const bool ctrl_held = (mods & SDL_KMOD_CTRL) != 0;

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

                switch (ev.key.scancode) {
                    case SDL_SCANCODE_ESCAPE:
                        if (hud.has_pending_build() || hud.is_nuke_mode()) hud.cancel_all_modes();
                        else quit = true;
                        break;
                    case SDL_SCANCODE_SPACE: camera_init(cam, p0_x, p0_z, cam.yaw, cam.dist); break;
                    case SDL_SCANCODE_H:     fog_enabled = !fog_enabled; break;
                    case SDL_SCANCODE_V:     territory_enabled = !territory_enabled; break;
                    case SDL_SCANCODE_B:     hud.start_build_mode(BuildingType::Barracks); break;
                    case SDL_SCANCODE_F:     hud.start_build_mode(BuildingType::Farm); break;
                    case SDL_SCANCODE_L:     hud.start_build_mode(BuildingType::LumberCamp); break;
                    case SDL_SCANCODE_M:     hud.start_build_mode(BuildingType::Mine); break;
                    case SDL_SCANCODE_U:     hud.start_build_mode(BuildingType::University); break;
                    case SDL_SCANCODE_C:     hud.start_build_mode(BuildingType::CityCenter); break;
                    case SDL_SCANCODE_X:     hud.start_build_mode(BuildingType::MissileSilo); break;
                    case SDL_SCANCODE_K:     (void)hud.issue_train(world, 0u, ARCHETYPE_CITIZEN); break;
                    case SDL_SCANCODE_T:     (void)hud.issue_train(world, 0u, 0u); break;
                    case SDL_SCANCODE_Y:     (void)hud.issue_train(world, 0u, 2u); break;
                    case SDL_SCANCODE_G:     execute_command_action(bridge::CommandCardAction::AdvanceAge, hud, world, 0u, toast); break;
                    case SDL_SCANCODE_N:     hud.start_nuke_mode(); break;
                    case SDL_SCANCODE_Z: {
                        const u32 moved = hud.issue_toggle_garrison(world, 0u);
                        if (moved > 0u) {
                            toast.show("GARRISON UPDATED!", Vec4{0.40f, 0.90f, 1.0f, 1.0f}, 2.0f);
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

        const bool* keys = SDL_GetKeyboardState(nullptr);
        if (keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_UP])    cam_in.pan_z += 1.0f;
        if (keys[SDL_SCANCODE_S] || keys[SDL_SCANCODE_DOWN])  cam_in.pan_z -= 1.0f;
        if (keys[SDL_SCANCODE_D] || keys[SDL_SCANCODE_RIGHT]) cam_in.pan_x += 1.0f;
        if (keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_LEFT])  cam_in.pan_x -= 1.0f;
        if (keys[SDL_SCANCODE_Q]) cam_in.rotate -= 1.0f;
        if (keys[SDL_SCANCODE_E]) cam_in.rotate += 1.0f;

        camera_update(cam, cam_in, static_cast<float>(frame_dt), &sampler);

        // 5. Fixed 20 Hz Simulation Tick Loop
        const bridge::StepResult step_res = step_acc.advance(frame_dt);
        const u32 sim_steps = step_res.steps;
        if (sim_steps > 0u && sim_bridge.front().match_over == 0u) {
            CombatTickStats cstats{};
            WarfareTickStats wstats{};
            u32 ruins_claimed_batch = 0u;
            for (u32 st = 0u; st < sim_steps; ++st) {
                for (int pid = 1; pid < active_players; ++pid) {
                    (void)ai_step_3tier_readonly(
                        world.state(), static_cast<u8>(pid),
                        world.state().current_tick, world.command_bus());
                }
                step_unit_weapons_tick(world.state().projectiles, world.entities(), world.spatial_grid(), cstats);
                step_modern_warfare_tick(world.entities(), world.state().projectiles, world.spatial_grid(), world.state().current_tick, wstats);
                world.step_tick(job_sys);

                if ((world.state().current_tick % 20u) == 0u) {
                    (void)apply_hostile_territory_attrition(world.entities(), world.state().territory_owner, world.state().players);
                    ruins_claimed_batch += step_resource_nodes_tick(world.state().resource_nodes, world.entities(), world.state().players);
                    fow_update_tick(world.state().fow, world.entities(), world.state().buildings);
                    strategic_evaluate_victory(world.state().strategic, world.entities(), world.state().buildings, world.state().players);
                }
                if (!record_replay_path.empty() && (world.state().current_tick % 100u) == 0u) {
                    replay_checkpoints.emplace_back(world.state().current_tick, world.compute_state_hash());
                }
            }

            if (ruins_claimed_batch > 0u) {
                toast.show("ANCIENT RUINS CLAIMED! +150 KNOW +150 WLTH", Vec4{0.98f, 0.85f, 0.25f, 1.0f}, 3.2f);
            }

            for (u32 ei = 0u; ei < cstats.event_count; ++ei) {
                const CombatEventRecord& ce = cstats.events[ei];
                const float ex = bridge::fx32_to_f32(ce.pos.x);
                const float ey = bridge::fx32_to_f32(ce.pos.y);
                const float ez = bridge::fx32_to_f32(ce.pos.z);
                const float ground_y = sampler.height_m(ex, ez);

                bridge::SimEvent sev{};
                sev.tick = world.state().current_tick;
                sev.pos[0] = ex;
                sev.pos[1] = ground_y + ey + 1.0f;
                sev.pos[2] = ez;
                sev.magnitude = std::clamp(static_cast<float>(ce.magnitude_m) * 0.25f, 0.75f, 6.0f);
                sev.player_id = ce.player_id;
                if (ce.kind == 0u) {
                    sev.type = bridge::SimEventType::WeaponFired;
                } else if (ce.kind == 2u) {
                    sev.type = bridge::SimEventType::Explosion;
                    const float radius = std::clamp(static_cast<float>(ce.magnitude_m), 4.0f, 45.0f);
                    const float depth  = std::clamp(radius * 0.12f, 0.4f, 4.5f);
                    (void)overlays.craters().enqueue(CraterSplat{
                        ex, ez, radius, depth, 0.85f, 1.35f, crater_seq++, 0u });
                } else {
                    sev.type = bridge::SimEventType::HitImpact;
                }
                sim_bridge.emit_event(sev);
            }

            sim_bridge.extract_and_publish(world.state(), &hud.selection(), world.compute_state_hash());
            overlays.set_territory_owner(sim_bridge.front().territory_owner);
            sfx_mixer.consume_events(sim_bridge.front().events, cam.x, cam.z);
        }

        if (audio_stream && SDL_GetAudioStreamQueued(audio_stream) < 4096 * 2 * static_cast<int>(sizeof(float))) {
            float pcm[1024 * 2]{};
            sfx_mixer.mix_stereo_f32(pcm, 1024u, 48000u);
            SDL_PutAudioStreamData(audio_stream, pcm, sizeof(pcm));
        }

        const bridge::RenderSnapshot& snap = sim_bridge.front();
        const float alpha = step_res.alpha;

        if (fog_enabled) {
            overlays.fog().begin_frame();
            for (u32 i = 0u; i < snap.entity_count; ++i) {
                const u32 owner = (snap.entities[i].ids >> 8) & 0x0Fu;
                if (owner == 0u) {
                    overlays.fog().reveal_circle(snap.entities[i].pos_curr[0], snap.entities[i].pos_curr[2], 140.0f);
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

        fill_frame_uniforms(*uniforms, view, proj, eye, width, height,
                            time_sec, static_cast<float>(snap.tick), alpha,
                            Vec3{0.30f, 0.70f, 0.65f}, 1.0f,
                            Vec3{3.0f, 2.85f, 2.55f});
        set_sun(*uniforms, 38.0f, 135.0f);
        uniforms->sun_dir[3] = 1.0f;
        glBindBufferRange(GL_UNIFORM_BUFFER, BIND_UBO_FRAME, frame_ring.buffer(),
                          static_cast<GLintptr>(frame_ring.slot_offset()), sizeof(FrameUniforms));

        entity_renderer.begin_frame(static_cast<int>(frame_count));
        entity_renderer.feed().clear();
        blips.clear();
        for (u32 i = 0u; i < snap.entity_count; ++i) {
            EntityInstance inst = snap.entities[i];
            const u32 arch = inst.ids & 0xFFu;
            if (inst.scale < 4.0f) {
                if (arch == ARCHETYPE_CITIZEN)      inst.scale = 0.85f;
                else if (arch == 0u)                inst.scale = 1.15f;
                else if (arch == 2u)                inst.scale = 2.40f;
            }
            inst.pos_prev[1] = sampler.height_m(inst.pos_prev[0], inst.pos_prev[2]);
            inst.pos_curr[1] = sampler.height_m(inst.pos_curr[0], inst.pos_curr[2]);
            entity_renderer.feed().add(inst);

            if (blips.size() < 1024u) {
                const u8 owner = static_cast<u8>((inst.ids >> 8) & 0x0Fu);
                const Vec4 c = overlay_palette(static_cast<u8>(owner + 1u));
                const u32 rgba = (static_cast<u32>(std::clamp(c.w * 255.0f, 0.0f, 255.0f)) << 24)
                               | (static_cast<u32>(std::clamp(c.z * 255.0f, 0.0f, 255.0f)) << 16)
                               | (static_cast<u32>(std::clamp(c.y * 255.0f, 0.0f, 255.0f)) << 8)
                               |  static_cast<u32>(std::clamp(c.x * 255.0f, 0.0f, 255.0f));
                blips.push_back(Blip{ inst.pos_curr[0], inst.pos_curr[2], rgba, (inst.scale > 4.0f) ? 4.0f : 2.0f });
            }
        }
        // Phase C+D: Add Resource Node blips on minimap
        for (u32 r = 0u; r < snap.resource_node_count && blips.size() < 1180u; ++r) {
            const auto& rn = snap.resource_nodes[r];
            if (rn.amount == 0u) continue;
            u32 rgba = 0xFF40D050u; // Timber green
            if (rn.kind == 1u) rgba = 0xFFD8D8E8u;      // Metal silver
            else if (rn.kind == 2u) rgba = 0xFFE88830u; // Oil blue-amber
            else if (rn.kind == 3u) rgba = 0xFF30E0FFu; // Ruins gold
            blips.push_back(Blip{ rn.x, rn.z, rgba, 2.5f });
        }

        entity_renderer.upload();
        entity_renderer.cull(*uniforms, alpha, time_sec, false);

        lighting.update(*uniforms, cam, LIGHT_FLAG_CSM | LIGHT_FLAG_TERRAIN_SHADOW);
        lighting.render_shadows(entity_renderer, shader_lib);

        glDepthMask(GL_TRUE);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_GREATER);
        const float fog_color[4] = { 0.50f, 0.62f, 0.80f, 1.0f };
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

        // 7a. Phase C+D: World Resource Node markers (Timber / Metal / Oil / Ancient Ruins)
        for (u32 r = 0u; r < snap.resource_node_count; ++r) {
            const auto& rn = snap.resource_nodes[r];
            if (rn.amount == 0u) continue;
            const float wy = sampler.height_m(rn.x, rn.z) + 2.0f;
            float sx = 0.0f, sy = 0.0f;
            if (!project_world_to_screen(last_vp, rn.x, wy, rn.z, win_w, win_h, sx, sy)) continue;
            if (sx < -40.0f || sx > win_w + 40.0f || sy < TOP_BAR_H || sy > win_h - 40.0f) continue;

            const char* lbl = "TIMBER";
            Vec4 col{0.45f, 0.90f, 0.35f, 0.92f};
            if (rn.kind == 1u) { lbl = "METAL"; col = Vec4{0.80f, 0.85f, 0.95f, 0.92f}; }
            else if (rn.kind == 2u) { lbl = "OIL"; col = Vec4{0.35f, 0.65f, 1.0f, 0.92f}; }
            else if (rn.kind == 3u) { lbl = "RUINS"; col = Vec4{1.0f, 0.86f, 0.25f, 0.98f}; }
            hud_gfx.rect(sx - 5.0f, sy - 5.0f, 10.0f, 10.0f, col);
            hud_gfx.rect_outline(sx - 6.0f, sy - 6.0f, 12.0f, 12.0f, 1.5f, Vec4{0.05f, 0.06f, 0.08f, 0.90f});
            hud_gfx.text(sx - 18.0f, sy - 18.0f, 1.15f, col, lbl);
        }

        // 7b. Phase D: Selection rings & Overhead Health Bars for selected or damaged entities
        for (u32 i = 0u; i < snap.entity_count; ++i) {
            const bool is_sel = hud.selection().contains(snap.entity_handles[i]);
            const auto& inst = snap.entities[i];
            const bool is_dmg = (inst.hp > 0.0f && inst.hp < 0.99f);
            if (!is_sel && !is_dmg) continue;

            const float wy = sampler.height_m(inst.pos_curr[0], inst.pos_curr[2]) + 1.8f;
            float sx = 0.0f, sy = 0.0f;
            if (!project_world_to_screen(last_vp, inst.pos_curr[0], wy, inst.pos_curr[2], win_w, win_h, sx, sy)) continue;
            if (sx < -40.0f || sx > win_w + 40.0f || sy < TOP_BAR_H || sy > win_h) continue;

            const float r = (inst.scale > 4.0f) ? 24.0f : (inst.scale > 1.8f ? 15.0f : 10.0f);
            if (is_sel) {
                hud_gfx.rect_outline(sx - r, sy - r * 0.7f, r * 2.0f, r * 1.4f, 1.5f, Vec4{0.22f, 0.98f, 0.38f, 0.92f});
            }
            // Overhead HP bar
            const float bw = r * 2.0f;
            const float bh = 4.0f;
            const float bx = sx - r;
            const float by = sy - r - 8.0f;
            hud_gfx.rect(bx, by, bw, bh, Vec4{0.08f, 0.08f, 0.10f, 0.85f});
            Vec4 hcol = (inst.hp > 0.55f) ? Vec4{0.20f, 0.92f, 0.35f, 0.95f}
                      : (inst.hp > 0.25f ? Vec4{0.96f, 0.82f, 0.20f, 0.95f}
                                         : Vec4{0.96f, 0.22f, 0.20f, 0.95f});
            hud_gfx.rect(bx + 1.0f, by + 1.0f, std::max(0.0f, (bw - 2.0f) * inst.hp), bh - 2.0f, hcol);
        }

        // 7c. Phase D: Under-Construction Progress Bars & Garrison Badges
        for (u32 b = 0u; b < snap.building_count; ++b) {
            const auto& bi = snap.buildings[b];
            if (bi.completed != 0u && bi.garrison_count == 0u) continue;
            const float wy = sampler.height_m(bi.x, bi.z) + 5.0f;
            float sx = 0.0f, sy = 0.0f;
            if (!project_world_to_screen(last_vp, bi.x, wy, bi.z, win_w, win_h, sx, sy)) continue;
            if (sx < -50.0f || sx > win_w + 50.0f || sy < TOP_BAR_H || sy > win_h) continue;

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
                const float s = 8.0f + (0.9f - order_marker.ttl_sec) * 18.0f;
                const float a = std::clamp(order_marker.ttl_sec / 0.9f, 0.0f, 1.0f);
                const Vec4 col = order_marker.attack ? Vec4{1.0f, 0.28f, 0.22f, a} : Vec4{0.30f, 1.0f, 0.45f, a};
                hud_gfx.rect_outline(sx - s, sy - s * 0.6f, s * 2.0f, s * 1.2f, 2.0f, col);
            }
        }

        // 7e. Build / Nuke placement ghost under cursor
        if (hud.has_pending_build() || hud.is_nuke_mode()) {
            float gx = 0.0f, gz = 0.0f;
            if (raycast_terrain(last_inv_vp, eye, sampler, mouse_x, mouse_y, win_w, win_h, gx, gz)) {
                const float gy = sampler.height_m(gx, gz);
                float sx = 0.0f, sy = 0.0f;
                if (project_world_to_screen(last_vp, gx, gy + 0.5f, gz, win_w, win_h, sx, sy)) {
                    if (hud.has_pending_build()) {
                        const bool valid = (gy >= 0.5f);
                        const Vec4 fill = valid ? Vec4{0.15f, 0.85f, 0.30f, 0.28f} : Vec4{0.92f, 0.18f, 0.18f, 0.32f};
                        const Vec4 edge = valid ? Vec4{0.30f, 1.00f, 0.45f, 0.95f} : Vec4{1.00f, 0.30f, 0.30f, 0.95f};
                        hud_gfx.rect(sx - 28.0f, sy - 20.0f, 56.0f, 40.0f, fill);
                        hud_gfx.rect_outline(sx - 28.0f, sy - 20.0f, 56.0f, 40.0f, 2.0f, edge);
                        hud_gfx.text(sx - 28.0f, sy - 34.0f, 1.5f, edge, building_short_name(hud.pending_build()));
                    } else {
                        const Vec4 red{1.00f, 0.22f, 0.18f, 0.95f};
                        hud_gfx.rect(sx - 36.0f, sy - 36.0f, 72.0f, 72.0f, Vec4{0.95f, 0.15f, 0.10f, 0.22f});
                        hud_gfx.rect_outline(sx - 36.0f, sy - 36.0f, 72.0f, 72.0f, 2.0f, red);
                        hud_gfx.text(sx - 36.0f, sy - 50.0f, 1.5f, red, "NUKE TARGET");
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

        // 7g. Top Bar: 6 Resources + Pop + Age-Up Button + Armageddon Clock + Time
        hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), TOP_BAR_H, Vec4{0.07f, 0.09f, 0.13f, 0.88f});
        hud_gfx.rect(0.0f, TOP_BAR_H - 2.0f, static_cast<float>(win_w), 2.0f, Vec4{0.30f, 0.40f, 0.52f, 0.85f});

        static const char* K_RES_LABELS[6] = { "FD", "TM", "MT", "OL", "WL", "KN" };
        static const Vec4  K_RES_COLORS[6] = {
            Vec4{0.95f, 0.62f, 0.30f, 1.0f},
            Vec4{0.58f, 0.82f, 0.40f, 1.0f},
            Vec4{0.72f, 0.78f, 0.86f, 1.0f},
            Vec4{0.45f, 0.65f, 0.95f, 1.0f},
            Vec4{0.98f, 0.84f, 0.25f, 1.0f},
            Vec4{0.68f, 0.56f, 0.98f, 1.0f},
        };
        float rx = 12.0f;
        for (u32 r = 0u; r < 6u; ++r) {
            char rbuf[48]{};
            std::snprintf(rbuf, sizeof(rbuf), "%s:%lld(+%lld)",
                          K_RES_LABELS[r],
                          static_cast<long long>(snap.player_resources[0][r]),
                          static_cast<long long>(snap.player_income_pm[0][r]));
            hud_gfx.text(rx, 11.0f, 1.5f, K_RES_COLORS[r], rbuf);
            rx += 120.0f;
        }
        {
            char pop_buf[32]{};
            std::snprintf(pop_buf, sizeof(pop_buf), "POP:%u/%u", snap.player_pop_used[0], snap.player_pop_cap[0]);
            hud_gfx.text(rx, 11.0f, 1.5f, Vec4{0.92f, 0.94f, 0.96f, 1.0f}, pop_buf);
        }

        const bool age_ready = cmd_slots[7].enabled;
        const bool age_hover = pt_in_rect(mouse_x, mouse_y, age_btn_x, age_btn_y, age_btn_w, age_btn_h);
        const Vec4 age_bg = age_ready
            ? (age_hover ? Vec4{0.20f, 0.55f, 0.28f, 0.95f} : Vec4{0.14f, 0.42f, 0.22f, 0.92f})
            : Vec4{0.14f, 0.17f, 0.22f, 0.90f};
        hud_gfx.rect(age_btn_x, age_btn_y, age_btn_w, age_btn_h, age_bg);
        hud_gfx.rect_outline(age_btn_x, age_btn_y, age_btn_w, age_btn_h, 1.5f,
                             age_ready ? Vec4{0.40f, 0.95f, 0.50f, 0.95f} : Vec4{0.35f, 0.40f, 0.48f, 0.80f});
        {
            char abuf[32]{};
            std::snprintf(abuf, sizeof(abuf), "AGE %u [G]", static_cast<unsigned>(snap.player_age[0]) + 1u);
            hud_gfx.text(age_btn_x + 12.0f, age_btn_y + 8.0f, 1.5f,
                         age_ready ? Vec4{0.95f, 1.0f, 0.95f, 1.0f} : Vec4{0.75f, 0.78f, 0.82f, 1.0f}, abuf);
        }

        {
            const Vec4 arm_col = (snap.armageddon_clock <= 3u)
                ? Vec4{1.0f, 0.28f, 0.22f, 1.0f}
                : Vec4{0.95f, 0.78f, 0.30f, 1.0f};
            char cbuf[48]{};
            const u32 total_sec = snap.tick / 20u;
            std::snprintf(cbuf, sizeof(cbuf), "ARM:%u  %02u:%02u",
                          static_cast<unsigned>(snap.armageddon_clock),
                          total_sec / 60u, total_sec % 60u);
            hud_gfx.text(static_cast<float>(win_w) - 168.0f, 11.0f, 1.5f, arm_col, cbuf);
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

        // 7i. Bottom-Center Selection / Placement Bar
        {
            const float sel_w = 400.0f;
            const float sel_h = 54.0f;
            const float sel_x = (static_cast<float>(win_w) - sel_w) * 0.5f;
            const float sel_y = static_cast<float>(win_h) - sel_h - 8.0f;
            hud_gfx.rect(sel_x, sel_y, sel_w, sel_h, Vec4{0.07f, 0.09f, 0.13f, 0.86f});
            hud_gfx.rect_outline(sel_x, sel_y, sel_w, sel_h, 1.5f, Vec4{0.30f, 0.40f, 0.52f, 0.85f});
            char sbuf[96]{};
            if (hud.has_pending_build()) {
                std::snprintf(sbuf, sizeof(sbuf), "PLACE %s: LMB=BUILD  RMB=CANCEL",
                              building_short_name(hud.pending_build()));
                hud_gfx.text(sel_x + 12.0f, sel_y + 12.0f, 1.5f, Vec4{0.40f, 1.0f, 0.50f, 1.0f}, sbuf);
            } else if (hud.is_nuke_mode()) {
                hud_gfx.text(sel_x + 12.0f, sel_y + 12.0f, 1.5f, Vec4{1.0f, 0.35f, 0.25f, 1.0f},
                             "NUKE STRIKE: LMB=TARGET  RMB=CANCEL");
            } else {
                const char* age_name = get_age_spec(snap.player_age[0]).name;
                std::snprintf(sbuf, sizeof(sbuf), "%s | SELECTED: %u", age_name, hud.selection().count);
                hud_gfx.text(sel_x + 12.0f, sel_y + 10.0f, 1.5f, Vec4{0.92f, 0.94f, 0.98f, 1.0f}, sbuf);
                hud_gfx.text(sel_x + 12.0f, sel_y + 30.0f, 1.25f, Vec4{0.65f, 0.72f, 0.82f, 1.0f},
                             "K CITIZEN | Z GARRISON | CTRL+1..9 GRP | F5 SAVE");
            }
        }

        // 7j. Bottom-Right 3x4 Context Command Card
        hud_gfx.rect(card_x, card_y, CARD_W, CARD_H, Vec4{0.07f, 0.09f, 0.13f, 0.88f});
        hud_gfx.rect_outline(card_x, card_y, CARD_W, CARD_H, 1.5f, Vec4{0.30f, 0.40f, 0.52f, 0.88f});
        {
            const float pad = 6.0f;
            const float cell_w = (CARD_W - pad * 5.0f) / 4.0f;
            const float cell_h = (CARD_H - pad * 4.0f) / 3.0f;
            for (u32 idx = 0u; idx < bridge::HUD_COMMAND_CARD_SLOTS; ++idx) {
                const u32 col = idx % 4u;
                const u32 row = idx / 4u;
                const float bx = card_x + pad + static_cast<float>(col) * (cell_w + pad);
                const float by = card_y + pad + static_cast<float>(row) * (cell_h + pad);
                const auto& slot = cmd_slots[idx];
                const bool hover = pt_in_rect(mouse_x, mouse_y, bx, by, cell_w, cell_h);

                Vec4 bg = slot.active
                    ? Vec4{0.22f, 0.52f, 0.28f, 0.95f}
                    : (slot.enabled
                        ? (hover ? Vec4{0.22f, 0.30f, 0.42f, 0.95f} : Vec4{0.13f, 0.17f, 0.24f, 0.92f})
                        : Vec4{0.10f, 0.11f, 0.14f, 0.82f});
                Vec4 border = slot.active
                    ? Vec4{0.40f, 1.0f, 0.50f, 1.0f}
                    : (slot.enabled ? Vec4{0.42f, 0.56f, 0.72f, 0.90f} : Vec4{0.22f, 0.25f, 0.30f, 0.75f});
                Vec4 fg = slot.enabled ? Vec4{0.94f, 0.96f, 1.0f, 1.0f} : Vec4{0.48f, 0.52f, 0.58f, 1.0f};

                hud_gfx.rect(bx, by, cell_w, cell_h, bg);
                hud_gfx.rect_outline(bx, by, cell_w, cell_h, 1.5f, border);
                hud_gfx.text(bx + 5.0f, by + 6.0f, 1.25f, Vec4{0.98f, 0.82f, 0.30f, 1.0f}, slot.hotkey);
                hud_gfx.text(bx + 5.0f, by + 26.0f, 1.25f, fg, slot.label);
            }
        }

        // 7k. Phase E: Victory / Defeat / Armageddon Modal Overlay
        if (snap.match_over != 0u) {
            hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), Vec4{0.02f, 0.03f, 0.05f, 0.68f});
            hud_gfx.rect(modal_x, modal_y, modal_w, modal_h, Vec4{0.08f, 0.10f, 0.15f, 0.96f});
            const bool is_win = (snap.winner_player_id == 0u);
            const bool is_arm = (snap.winner_player_id == 0xFEu);
            const Vec4 title_col = is_win ? Vec4{0.35f, 1.0f, 0.45f, 1.0f}
                                 : (is_arm ? Vec4{1.0f, 0.60f, 0.20f, 1.0f} : Vec4{1.0f, 0.30f, 0.25f, 1.0f});
            const char* title = is_win ? "VICTORY!" : (is_arm ? "ARMAGEDDON DRAW" : "DEFEAT");
            hud_gfx.rect_outline(modal_x, modal_y, modal_w, modal_h, 2.5f, title_col);
            const float tw = HudRenderer::text_width(title, 3.0f);
            hud_gfx.text(modal_x + (modal_w - tw) * 0.5f, modal_y + 24.0f, 3.0f, title_col, title);

            char line[96]{};
            const u32 total_sec = snap.tick / 20u;
            std::snprintf(line, sizeof(line), "MATCH TIME:   %02u:%02u", total_sec / 60u, total_sec % 60u);
            hud_gfx.text(modal_x + 42.0f, modal_y + 82.0f, 1.75f, Vec4{0.92f, 0.94f, 0.98f, 1.0f}, line);

            std::snprintf(line, sizeof(line), "FINAL AGE:    %s", get_age_spec(snap.player_age[0]).name);
            hud_gfx.text(modal_x + 42.0f, modal_y + 112.0f, 1.75f, Vec4{0.92f, 0.94f, 0.98f, 1.0f}, line);

            const float terr_pct = (static_cast<float>(snap.player_territory_cells[0]) / static_cast<float>(bridge::BRIDGE_OVERLAY_CELLS)) * 100.0f;
            std::snprintf(line, sizeof(line), "TERRITORY:    %.1f%%", terr_pct);
            hud_gfx.text(modal_x + 42.0f, modal_y + 142.0f, 1.75f, Vec4{0.92f, 0.94f, 0.98f, 1.0f}, line);

            std::snprintf(line, sizeof(line), "ARMAGEDDON:   %u REMAINING", static_cast<unsigned>(snap.armageddon_clock));
            hud_gfx.text(modal_x + 42.0f, modal_y + 172.0f, 1.75f, Vec4{0.95f, 0.80f, 0.35f, 1.0f}, line);

            const bool hp = pt_in_rect(mouse_x, mouse_y, play_btn_x, play_btn_y, play_btn_w, play_btn_h);
            const bool hq = pt_in_rect(mouse_x, mouse_y, quit_btn_x, quit_btn_y, quit_btn_w, quit_btn_h);
            hud_gfx.rect(play_btn_x, play_btn_y, play_btn_w, play_btn_h, hp ? Vec4{0.20f, 0.56f, 0.30f, 0.98f} : Vec4{0.14f, 0.42f, 0.22f, 0.95f});
            hud_gfx.rect_outline(play_btn_x, play_btn_y, play_btn_w, play_btn_h, 2.0f, Vec4{0.40f, 1.0f, 0.50f, 0.95f});
            hud_gfx.text(play_btn_x + 18.0f, play_btn_y + 12.0f, 1.6f, Vec4{0.95f, 1.0f, 0.95f, 1.0f}, "[R] PLAY AGAIN");

            hud_gfx.rect(quit_btn_x, quit_btn_y, quit_btn_w, quit_btn_h, hq ? Vec4{0.52f, 0.18f, 0.18f, 0.98f} : Vec4{0.36f, 0.14f, 0.14f, 0.95f});
            hud_gfx.rect_outline(quit_btn_x, quit_btn_y, quit_btn_w, quit_btn_h, 2.0f, Vec4{1.0f, 0.35f, 0.30f, 0.95f});
            hud_gfx.text(quit_btn_x + 34.0f, quit_btn_y + 12.0f, 1.6f, Vec4{1.0f, 0.92f, 0.92f, 1.0f}, "[ESC] QUIT");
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
