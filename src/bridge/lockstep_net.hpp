#pragma once

#include "bridge/replay_save.hpp"
#include "sim/command_bus.hpp"

namespace ron::bridge {

inline constexpr u32 LOCKSTEP_WINDOW_TICKS      = 64u;
inline constexpr u32 LOCKSTEP_MAX_CMDS_PER_TICK = 128u;
inline constexpr u32 LOCKSTEP_DEFAULT_DELAY     = 2u;

enum SubsystemBit : u8 {
    Entities    = 1u << 0,
    Buildings   = 1u << 1,
    Economy     = 1u << 2,
    Projectiles = 1u << 3,
    Strategic   = 1u << 4,
    Territory   = 1u << 5,
    FoW         = 1u << 6,
    FullState   = 1u << 7,
};

struct DesyncReport {
    u32 tick{0u};
    u8  diverged_mask{0u};

    bool desynced() const noexcept { return diverged_mask != 0u; }
};

DesyncReport bisect_desync(const SubsystemHashes& local, const SubsystemHashes& remote) noexcept;

struct LockstepTickSlot {
    u32        tick{0u};
    u32        cmd_count{0u};
    u8         received_mask{0u};
    u8         occupied{0u};
    u16        reserved{0u};
    SimCommand cmds[LOCKSTEP_MAX_CMDS_PER_TICK]{};
};

struct LockstepInputBuffer {
    LockstepTickSlot slots[LOCKSTEP_WINDOW_TICKS]{};
    u32              next_consume_tick{0u};
    u32              input_delay{LOCKSTEP_DEFAULT_DELAY};
    u8               active_player_mask{0u};
    u8               reserved[3]{};

    void init(u8 active_mask, u32 delay = LOCKSTEP_DEFAULT_DELAY) noexcept;
    bool submit_player_turn(u32 tick, u8 player_id, const SimCommand* cmds, u32 count) noexcept;
    bool is_tick_ready(u32 tick) const noexcept;
    bool consume_tick(u32 tick, SimCommand* out_cmds, u32 max_out, u32& out_count) noexcept;
};

} // namespace ron::bridge
