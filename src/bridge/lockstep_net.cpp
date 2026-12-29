#include "bridge/lockstep_net.hpp"
#include <cstring>

namespace ron::bridge {

namespace {

bool cmd_comes_before(const SimCommand& a, const SimCommand& b) noexcept {
    if (a.player_id != b.player_id) return a.player_id < b.player_id;
    if (a.subject.raw != b.subject.raw) return a.subject.raw < b.subject.raw;
    return static_cast<u8>(a.type) < static_cast<u8>(b.type);
}

void sort_commands_canonical(SimCommand* cmds, u32 count) noexcept {
    for (u32 i = 1u; i < count; ++i) {
        const SimCommand key = cmds[i];
        u32 j = i;
        while (j > 0u && cmd_comes_before(key, cmds[j - 1u])) {
            cmds[j] = cmds[j - 1u];
            --j;
        }
        cmds[j] = key;
    }
}

} // namespace

DesyncReport bisect_desync(const SubsystemHashes& local, const SubsystemHashes& remote) noexcept {
    DesyncReport report{};
    report.tick = local.tick;
    if (local.entities_hash    != remote.entities_hash)    report.diverged_mask = static_cast<u8>(report.diverged_mask | SubsystemBit::Entities);
    if (local.buildings_hash   != remote.buildings_hash)   report.diverged_mask = static_cast<u8>(report.diverged_mask | SubsystemBit::Buildings);
    if (local.economy_hash     != remote.economy_hash)     report.diverged_mask = static_cast<u8>(report.diverged_mask | SubsystemBit::Economy);
    if (local.projectiles_hash != remote.projectiles_hash) report.diverged_mask = static_cast<u8>(report.diverged_mask | SubsystemBit::Projectiles);
    if (local.strategic_hash   != remote.strategic_hash)   report.diverged_mask = static_cast<u8>(report.diverged_mask | SubsystemBit::Strategic);
    if (local.territory_hash   != remote.territory_hash)   report.diverged_mask = static_cast<u8>(report.diverged_mask | SubsystemBit::Territory);
    if (local.fow_hash         != remote.fow_hash)         report.diverged_mask = static_cast<u8>(report.diverged_mask | SubsystemBit::FoW);
    if (local.full_state_hash  != remote.full_state_hash)  report.diverged_mask = static_cast<u8>(report.diverged_mask | SubsystemBit::FullState);
    return report;
}

void LockstepInputBuffer::init(u8 active_mask, u32 delay) noexcept {
    for (auto& s : slots) { s = LockstepTickSlot{}; }
    next_consume_tick  = 0u;
    input_delay        = delay;
    active_player_mask = active_mask;
    std::memset(reserved, 0, sizeof(reserved));
}

bool LockstepInputBuffer::submit_player_turn(u32 tick, u8 player_id, const SimCommand* cmds, u32 count) noexcept {
    if (player_id >= MAX_PLAYERS) return false;
    const u8 bit = static_cast<u8>(1u << player_id);
    if ((active_player_mask & bit) == 0u) return false;
    if (tick < next_consume_tick || (tick - next_consume_tick) >= LOCKSTEP_WINDOW_TICKS) return false;
    if (count > 0u && cmds == nullptr) return false;

    LockstepTickSlot& slot = slots[tick % LOCKSTEP_WINDOW_TICKS];
    if (slot.occupied != 0u && slot.tick != tick) return false;

    if (slot.occupied == 0u) {
        slot.tick          = tick;
        slot.cmd_count     = 0u;
        slot.received_mask = 0u;
        slot.occupied      = 1u;
    }

    if ((slot.received_mask & bit) != 0u) return false;
    if (count > (LOCKSTEP_MAX_CMDS_PER_TICK - slot.cmd_count)) return false;

    for (u32 i = 0u; i < count; ++i) {
        SimCommand c = cmds[i];
        c.execute_tick = tick;
        c.player_id    = player_id;
        slot.cmds[slot.cmd_count++] = c;
    }
    slot.received_mask = static_cast<u8>(slot.received_mask | bit);
    return true;
}

bool LockstepInputBuffer::is_tick_ready(u32 tick) const noexcept {
    if (active_player_mask == 0u) return false;
    if (tick < next_consume_tick || (tick - next_consume_tick) >= LOCKSTEP_WINDOW_TICKS) return false;
    const LockstepTickSlot& slot = slots[tick % LOCKSTEP_WINDOW_TICKS];
    return slot.occupied != 0u
        && slot.tick == tick
        && (slot.received_mask & active_player_mask) == active_player_mask;
}

bool LockstepInputBuffer::consume_tick(u32 tick, SimCommand* out_cmds, u32 max_out, u32& out_count) noexcept {
    out_count = 0u;
    // Approver fix: enforce strictly in-order consumption so skipped slots can never go stale
    if (tick != next_consume_tick) return false;
    if (!is_tick_ready(tick)) return false;

    LockstepTickSlot& slot = slots[tick % LOCKSTEP_WINDOW_TICKS];
    if (slot.cmd_count > max_out) return false;
    if (slot.cmd_count > 0u && out_cmds == nullptr) return false;

    if (slot.cmd_count > 0u) {
        std::memcpy(out_cmds, slot.cmds, static_cast<usize>(slot.cmd_count) * sizeof(SimCommand));
        sort_commands_canonical(out_cmds, slot.cmd_count);
    }

    out_count          = slot.cmd_count;
    slot.tick          = 0u;
    slot.cmd_count     = 0u;
    slot.received_mask = 0u;
    slot.occupied      = 0u;
    next_consume_tick  = tick + 1u;
    return true;
}

} // namespace ron::bridge
