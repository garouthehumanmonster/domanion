#include "test_framework.hpp"
#include "bridge/lockstep_net.hpp"

namespace ron {

using bridge::DesyncReport;
using bridge::LOCKSTEP_DEFAULT_DELAY;
using bridge::LOCKSTEP_MAX_CMDS_PER_TICK;
using bridge::LOCKSTEP_WINDOW_TICKS;
using bridge::LockstepInputBuffer;
using bridge::SubsystemBit;
using bridge::SubsystemHashes;
using bridge::bisect_desync;

namespace {

SimCommand make_lockstep_cmd(u8 player_id, u32 subject_raw, CommandType type) noexcept {
    SimCommand c{};
    c.player_id = player_id;
    c.subject   = EntityHandle{subject_raw};
    c.type      = type;
    return c;
}

} // namespace

RON_TEST(Lockstep_CanonicalOrderAndWindow) {
    static LockstepInputBuffer buf;
    const u8 mask = static_cast<u8>((1u << 0) | (1u << 1) | (1u << 2));
    buf.init(mask, LOCKSTEP_DEFAULT_DELAY);

    const test::ScopedNoHeapAlloc no_heap;

    const SimCommand p2_cmds[1] = { make_lockstep_cmd(2u, 5u, CommandType::Move) };
    const SimCommand p0_cmds[3] = {
        make_lockstep_cmd(0u, 20u, CommandType::AttackTarget),
        make_lockstep_cmd(0u, 10u, CommandType::Stop),
        make_lockstep_cmd(0u, 10u, CommandType::Move),
    };
    const SimCommand p1_cmds[1] = { make_lockstep_cmd(1u, 1u, CommandType::TrainUnit) };

    RON_CHECK(buf.submit_player_turn(0u, 2u, p2_cmds, 1u));
    RON_CHECK(!buf.is_tick_ready(0u));
    RON_CHECK(buf.submit_player_turn(0u, 0u, p0_cmds, 3u));
    RON_CHECK(!buf.is_tick_ready(0u));
    RON_CHECK(buf.submit_player_turn(0u, 1u, p1_cmds, 1u));
    RON_CHECK(buf.is_tick_ready(0u));

    SimCommand out[LOCKSTEP_MAX_CMDS_PER_TICK]{};
    u32 out_count = 0u;
    RON_CHECK(buf.consume_tick(0u, out, LOCKSTEP_MAX_CMDS_PER_TICK, out_count));
    RON_CHECK_EQ(out_count, 5u);

    RON_CHECK_EQ(out[0].player_id, 0u);
    RON_CHECK_EQ(out[0].subject.raw, 10u);
    RON_CHECK(out[0].type == CommandType::Move);

    RON_CHECK_EQ(out[1].player_id, 0u);
    RON_CHECK_EQ(out[1].subject.raw, 10u);
    RON_CHECK(out[1].type == CommandType::Stop);

    RON_CHECK_EQ(out[2].player_id, 0u);
    RON_CHECK_EQ(out[2].subject.raw, 20u);
    RON_CHECK(out[2].type == CommandType::AttackTarget);

    RON_CHECK_EQ(out[3].player_id, 1u);
    RON_CHECK_EQ(out[3].subject.raw, 1u);
    RON_CHECK(out[3].type == CommandType::TrainUnit);

    RON_CHECK_EQ(out[4].player_id, 2u);
    RON_CHECK_EQ(out[4].subject.raw, 5u);
    RON_CHECK(out[4].type == CommandType::Move);

    for (u32 tick = 1u; tick <= LOCKSTEP_WINDOW_TICKS + 16u; ++tick) {
        const SimCommand c2 = make_lockstep_cmd(2u, tick, CommandType::Stop);
        const SimCommand c0 = make_lockstep_cmd(0u, tick, CommandType::Move);
        RON_CHECK(buf.submit_player_turn(tick, 2u, &c2, 1u));
        RON_CHECK(buf.submit_player_turn(tick, 1u, nullptr, 0u));
        RON_CHECK(!buf.is_tick_ready(tick));
        RON_CHECK(buf.submit_player_turn(tick, 0u, &c0, 1u));
        RON_CHECK(buf.is_tick_ready(tick));
        RON_CHECK(buf.consume_tick(tick, out, LOCKSTEP_MAX_CMDS_PER_TICK, out_count));
        RON_CHECK_EQ(out_count, 2u);
        RON_CHECK_EQ(out[0].player_id, 0u);
        RON_CHECK_EQ(out[1].player_id, 2u);
    }
}

RON_TEST(Lockstep_RejectsDuplicateAndOutOfWindow) {
    static LockstepInputBuffer buf;
    const u8 mask = static_cast<u8>((1u << 0) | (1u << 1));
    buf.init(mask, LOCKSTEP_DEFAULT_DELAY);

    const SimCommand c = make_lockstep_cmd(0u, 1u, CommandType::Move);
    RON_CHECK(buf.submit_player_turn(0u, 0u, &c, 1u));
    RON_CHECK(!buf.submit_player_turn(0u, 0u, &c, 1u));
    RON_CHECK(!buf.submit_player_turn(LOCKSTEP_WINDOW_TICKS, 0u, &c, 1u));
    RON_CHECK(!buf.submit_player_turn(LOCKSTEP_WINDOW_TICKS + 5u, 1u, &c, 1u));

    // Out-of-order consume (tick 1 before tick 0) must be rejected
    RON_CHECK(buf.submit_player_turn(1u, 0u, nullptr, 0u));
    RON_CHECK(buf.submit_player_turn(1u, 1u, nullptr, 0u));
    SimCommand out[LOCKSTEP_MAX_CMDS_PER_TICK]{};
    u32 out_count = 0u;
    RON_CHECK(!buf.consume_tick(1u, out, LOCKSTEP_MAX_CMDS_PER_TICK, out_count));

    RON_CHECK(buf.submit_player_turn(0u, 1u, nullptr, 0u));
    RON_CHECK(buf.consume_tick(0u, out, LOCKSTEP_MAX_CMDS_PER_TICK, out_count));
    RON_CHECK(!buf.submit_player_turn(0u, 0u, &c, 1u));
    RON_CHECK(!buf.is_tick_ready(0u));
    RON_CHECK(buf.consume_tick(1u, out, LOCKSTEP_MAX_CMDS_PER_TICK, out_count));
}

RON_TEST(Lockstep_DesyncBisectorIdentifiesSubsystems) {
    SubsystemHashes local{};
    local.tick             = 100u;
    local.entities_hash    = 0x11ull;
    local.buildings_hash   = 0x22ull;
    local.economy_hash     = 0x33ull;
    local.projectiles_hash = 0x44ull;
    local.strategic_hash   = 0x55ull;
    local.territory_hash   = 0x66ull;
    local.fow_hash         = 0x77ull;
    local.full_state_hash  = 0x88ull;

    SubsystemHashes remote = local;
    const DesyncReport clean = bisect_desync(local, remote);
    RON_CHECK(!clean.desynced());
    RON_CHECK_EQ(clean.diverged_mask, 0u);
    RON_CHECK_EQ(clean.tick, 100u);

    remote.economy_hash = 0x99ull;
    remote.fow_hash     = 0xAAull;
    const DesyncReport diff = bisect_desync(local, remote);
    RON_CHECK(diff.desynced());
    RON_CHECK_EQ(diff.tick, 100u);
    RON_CHECK_EQ(diff.diverged_mask, static_cast<u8>(SubsystemBit::Economy | SubsystemBit::FoW));
}

} // namespace ron
