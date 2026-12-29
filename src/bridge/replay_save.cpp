#include "bridge/replay_save.hpp"
#include "sim/strategic_ai.hpp"
#include "sim/warfare_fow.hpp"
#include "core/hash.hpp"
#include "core/assert_log.hpp"
#include <cstdio>
#include <cstring>

namespace ron::bridge {

SubsystemHashes compute_subsystem_hashes(const SimState& state) noexcept {
    SubsystemHashes h{};
    h.tick             = state.current_tick;
    h.entities_hash    = xxh64({ reinterpret_cast<const u8*>(&state.entities), sizeof(state.entities) }, state.match_seed);
    h.buildings_hash   = xxh64({ reinterpret_cast<const u8*>(&state.buildings), sizeof(state.buildings) }, state.match_seed);
    h.economy_hash     = xxh64({ reinterpret_cast<const u8*>(state.players), sizeof(state.players) }, state.match_seed);
    h.projectiles_hash = xxh64({ reinterpret_cast<const u8*>(&state.projectiles), sizeof(state.projectiles) }, state.match_seed);
    h.strategic_hash   = xxh64({ reinterpret_cast<const u8*>(&state.strategic), sizeof(state.strategic) }, state.match_seed);
    h.territory_hash   = xxh64({ state.territory_owner, sizeof(state.territory_owner) }, state.match_seed);
    h.fow_hash         = xxh64({ reinterpret_cast<const u8*>(&state.fow), sizeof(state.fow) }, state.match_seed);
    h.full_state_hash  = xxh64({ reinterpret_cast<const u8*>(&state), sizeof(state) }, state.match_seed);
    return h;
}

const char* bisect_subsystem_divergence(const SubsystemHashes& a, const SubsystemHashes& b) noexcept {
    if (a.entities_hash    != b.entities_hash)    return "entities";
    if (a.buildings_hash   != b.buildings_hash)   return "buildings";
    if (a.economy_hash     != b.economy_hash)     return "economy";
    if (a.projectiles_hash != b.projectiles_hash) return "projectiles";
    if (a.strategic_hash   != b.strategic_hash)   return "strategic";
    if (a.territory_hash   != b.territory_hash)   return "territory";
    if (a.fow_hash         != b.fow_hash)         return "fow";
    if (a.full_state_hash  != b.full_state_hash)  return "full";
    return nullptr;
}

void ReplayLog::init(u64 seed) noexcept {
    magic               = REPLAY_MAGIC_RP26;
    version             = 1u;
    match_seed          = seed;
    total_ticks         = 0u;
    command_count       = 0u;
    checkpoint_count    = 0u;
    pad                 = 0u;
    dropped_commands    = 0u;
    dropped_checkpoints = 0u;
    commands_truncated  = 0u;
    hashes_truncated    = 0u;
    std::memset(pad_trunc, 0, sizeof(pad_trunc));
}

bool ReplayLog::record_command(const SimCommand& cmd) noexcept {
    if (command_count >= REPLAY_MAX_COMMANDS) {
        if (commands_truncated == 0u) {
            commands_truncated = 1u;
            RON_LOG_WARN("ReplayLog: REPLAY_MAX_COMMANDS (%u) exceeded; dropping further commands", REPLAY_MAX_COMMANDS);
        }
        ++dropped_commands;
        return false;
    }
    commands[command_count++] = cmd;
    return true;
}

bool ReplayLog::record_checkpoint(const SimState& state) noexcept {
    if (checkpoint_count >= REPLAY_MAX_HASHES) {
        if (hashes_truncated == 0u) {
            hashes_truncated = 1u;
            RON_LOG_WARN("ReplayLog: REPLAY_MAX_HASHES (%u) exceeded; dropping further checkpoints", REPLAY_MAX_HASHES);
        }
        ++dropped_checkpoints;
        return false;
    }
    checkpoints[checkpoint_count++] = compute_subsystem_hashes(state);
    return true;
}

namespace {

struct SaveFileHeader {
    u32 magic{SAVE_MAGIC_DN26};
    u32 version{1u};
    u64 payload_bytes{0ull};
    u64 payload_xxh64{0ull};
};

} // namespace

Result<void> save_match_atomic(const SimWorld& world, const char* filepath, MemoryArena& scratch) noexcept {
    if (!filepath || filepath[0] == '\0') return Result<void>::err(ErrorCode::InvalidArgument);

    ArenaTempScope scope(scratch);
    auto snap = world.save_snapshot_lz4(scratch);
    if (!snap.is_ok()) return Result<void>::err(snap.error);

    SaveFileHeader hdr{};
    hdr.magic         = SAVE_MAGIC_DN26;
    hdr.version       = 1u;
    hdr.payload_bytes = static_cast<u64>(snap.value.size());
    hdr.payload_xxh64 = xxh64(snap.value, 0xD0112026ull);

    char tmp_path[512]{};
    std::snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", filepath);

    FILE* fp = std::fopen(tmp_path, "wb");
    if (!fp) return Result<void>::err(ErrorCode::IoError);

    const bool ok_hdr = (std::fwrite(&hdr, sizeof(hdr), 1, fp) == 1);
    const bool ok_pay = ok_hdr && (std::fwrite(snap.value.data(), 1, snap.value.size(), fp) == snap.value.size());
    const bool ok_fl  = ok_pay && (std::fflush(fp) == 0);
    std::fclose(fp);

    if (!ok_fl) {
        std::remove(tmp_path);
        return Result<void>::err(ErrorCode::IoError);
    }

    // Atomic replacement (remove destination first on Windows where rename fails if target exists)
    std::remove(filepath);
    if (std::rename(tmp_path, filepath) != 0) {
        std::remove(tmp_path);
        return Result<void>::err(ErrorCode::IoError);
    }
    return Result<void>::ok();
}

Result<void> load_match_atomic(SimWorld& world, const char* filepath, MemoryArena& scratch) noexcept {
    if (!filepath || filepath[0] == '\0') return Result<void>::err(ErrorCode::InvalidArgument);

    FILE* fp = std::fopen(filepath, "rb");
    if (!fp) return Result<void>::err(ErrorCode::IoError);

    SaveFileHeader hdr{};
    if (std::fread(&hdr, sizeof(hdr), 1, fp) != 1) {
        std::fclose(fp);
        return Result<void>::err(ErrorCode::CorruptData);
    }
    if (hdr.magic != SAVE_MAGIC_DN26 || hdr.version != 1u || hdr.payload_bytes == 0u || hdr.payload_bytes > MiB(64)) {
        std::fclose(fp);
        return Result<void>::err(ErrorCode::InvalidMagic);
    }

    ArenaTempScope scope(scratch);
    u8* buf = scratch.alloc<u8>(static_cast<usize>(hdr.payload_bytes));
    if (!buf) {
        std::fclose(fp);
        return Result<void>::err(ErrorCode::OutOfMemory);
    }

    const usize got = std::fread(buf, 1, static_cast<usize>(hdr.payload_bytes), fp);
    std::fclose(fp);
    if (got != static_cast<usize>(hdr.payload_bytes)) {
        return Result<void>::err(ErrorCode::CorruptData);
    }

    const std::span<const u8> payload{ buf, got };
    if (xxh64(payload, 0xD0112026ull) != hdr.payload_xxh64) {
        return Result<void>::err(ErrorCode::CorruptData);
    }

    return world.load_snapshot_lz4(payload, scratch);
}

Result<SkirmishSoakResult> run_headless_skirmish_soak(
    MemoryArena& match_arena,
    JobSystem& js,
    u64 match_seed,
    u8 num_players,
    u32 num_ticks,
    ReplayLog* optional_replay) noexcept
{
    if (num_players < 2u || num_players > MAX_PLAYERS) {
        return Result<SkirmishSoakResult>::err(ErrorCode::InvalidArgument);
    }

    SimWorld world;
    auto init_res = world.init(match_arena, match_seed);
    if (!init_res.is_ok()) return Result<SkirmishSoakResult>::err(init_res.error);

    // Disable unused players and place starting capitals + guards in a symmetric ring
    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        if (pid >= num_players) {
            world.state().players[pid].alive = 0u;
            continue;
        }
        const i32 angle_bam = static_cast<i32>((pid * 65536u) / num_players);
        const Vec2fx offset = Vec2fx::from_angle(Angle16{ static_cast<u16>(angle_bam) }, fx32::from_int(700));
        const Vec2fx cap_pos{ fx32::from_int(2048) + offset.x, fx32::from_int(2048) + offset.z };

        (void)building_place(
            world.state().buildings, world.entities(),
            world.state().players, world.state().techs, world.state().territory_owner,
            static_cast<u8>(pid), BuildingType::CityCenter, cap_pos, true);
        (void)building_place(
            world.state().buildings, world.entities(),
            world.state().players, world.state().techs, world.state().territory_owner,
            static_cast<u8>(pid), BuildingType::Barracks,
            { cap_pos.x + fx32::from_int(30), cap_pos.z }, true);
    }

    if (optional_replay) optional_replay->init(match_seed);

    SkirmishSoakResult out{};
    CombatTickStats cstats{};
    WarfareTickStats wstats{};

    for (u32 t = 0u; t < num_ticks; ++t) {
        for (u8 pid = 0u; pid < num_players; ++pid) {
            out.total_ai_commands += ai_step_3tier_readonly(
                world.state(), pid, world.state().current_tick, world.command_bus());
        }
        step_unit_weapons_tick(world.state().projectiles, world.entities(), world.spatial_grid(), cstats);
        step_modern_warfare_tick(world.entities(), world.state().projectiles, world.spatial_grid(), world.state().current_tick, wstats);
        world.step_tick(js);
        if ((world.state().current_tick % 20u) == 0u) {
            (void)apply_hostile_territory_attrition(world.entities(), world.state().territory_owner, world.state().players);
            fow_update_tick(world.state().fow, world.entities(), world.state().buildings);
            strategic_evaluate_victory(world.state().strategic, world.entities(), world.state().buildings, world.state().players);
        }
        if (optional_replay && (world.state().current_tick % 100u == 0u)) {
            optional_replay->record_checkpoint(world.state());
        }
        out.ticks_simulated++;
        if (world.state().strategic.match_over != 0u) break;
    }

    out.final_entities  = world.entities().active_count;
    out.final_buildings = world.state().buildings.active_count;
    out.final_hashes    = compute_subsystem_hashes(world.state());
    if (optional_replay) optional_replay->total_ticks = out.ticks_simulated;

    return Result<SkirmishSoakResult>::ok(out);
}

} // namespace ron::bridge
