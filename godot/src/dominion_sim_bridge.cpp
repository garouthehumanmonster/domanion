#include "dominion_sim_bridge.hpp"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

using namespace godot;

namespace {
constexpr ron::usize K_MATCH_ARENA_RESERVE = 256ull * 1024ull * 1024ull;
constexpr ron::usize K_ASSET_ARENA_RESERVE = 64ull * 1024ull * 1024ull;
constexpr const char* K_RES_NAMES[6] = { "Food", "Timber", "Metal", "Oil", "Wealth", "Know" };
}

DominionSimBridge::DominionSimBridge() {
    (void)engine_mem_.init_all(1u);
    (void)asset_arena_.init(K_ASSET_ARENA_RESERVE, 16ull * 1024ull * 1024ull, "gd_assets");
    (void)job_sys_.init(1u, &engine_mem_);
}

DominionSimBridge::~DominionSimBridge() {
    job_sys_.shutdown();
    asset_arena_.shutdown();
    engine_mem_.shutdown_all();
}

void DominionSimBridge::_bind_methods() {
    ClassDB::bind_method(D_METHOD("init_skirmish", "seed", "players", "player_nation", "theatre_path"), &DominionSimBridge::init_skirmish);
    ClassDB::bind_method(D_METHOD("set_ai_difficulty", "diff"), &DominionSimBridge::set_ai_difficulty);
    ClassDB::bind_method(D_METHOD("spawn_skirmish_20v20", "cx", "cz"), &DominionSimBridge::spawn_skirmish_20v20);
    ClassDB::bind_method(D_METHOD("step", "dt"), &DominionSimBridge::step);
    ClassDB::bind_method(D_METHOD("step_ticks", "count"), &DominionSimBridge::step_ticks);

    ClassDB::bind_method(D_METHOD("get_tick"), &DominionSimBridge::get_tick);
    ClassDB::bind_method(D_METHOD("get_state_hash_hex"), &DominionSimBridge::get_state_hash_hex);
    ClassDB::bind_method(D_METHOD("get_entity_count"), &DominionSimBridge::get_entity_count);
    ClassDB::bind_method(D_METHOD("get_building_count"), &DominionSimBridge::get_building_count);
    ClassDB::bind_method(D_METHOD("get_projectile_count"), &DominionSimBridge::get_projectile_count);
    ClassDB::bind_method(D_METHOD("get_start_x", "player_id"), &DominionSimBridge::get_start_x);
    ClassDB::bind_method(D_METHOD("get_start_z", "player_id"), &DominionSimBridge::get_start_z);

    ClassDB::bind_method(D_METHOD("sample_height", "x", "z"), &DominionSimBridge::sample_height);
    ClassDB::bind_method(D_METHOD("get_entities_packed"), &DominionSimBridge::get_entities_packed);
    ClassDB::bind_method(D_METHOD("get_entity_handles"), &DominionSimBridge::get_entity_handles);
    ClassDB::bind_method(D_METHOD("get_buildings_packed"), &DominionSimBridge::get_buildings_packed);
    ClassDB::bind_method(D_METHOD("get_building_handle", "bldg_idx"), &DominionSimBridge::get_building_handle);
    ClassDB::bind_method(D_METHOD("get_building_info", "bldg_idx"), &DominionSimBridge::get_building_info);
    ClassDB::bind_method(D_METHOD("get_entity_stance", "handle"), &DominionSimBridge::get_entity_stance);
    ClassDB::bind_method(D_METHOD("get_diplomacy_packed", "player_id"), &DominionSimBridge::get_diplomacy_packed);
    ClassDB::bind_method(D_METHOD("get_match_stats_packed", "player_id"), &DominionSimBridge::get_match_stats_packed);
    ClassDB::bind_method(D_METHOD("get_projectiles_packed"), &DominionSimBridge::get_projectiles_packed);
    ClassDB::bind_method(D_METHOD("get_player_resources", "player_id"), &DominionSimBridge::get_player_resources);
    ClassDB::bind_method(D_METHOD("get_player_econ_rates", "player_id"), &DominionSimBridge::get_player_econ_rates);
    ClassDB::bind_method(D_METHOD("get_train_queues_packed", "player_id"), &DominionSimBridge::get_train_queues_packed);
    ClassDB::bind_method(D_METHOD("get_resource_nodes_packed"), &DominionSimBridge::get_resource_nodes_packed);
    ClassDB::bind_method(D_METHOD("sample_height_grid", "dim", "origin_x", "origin_z", "span_m"), &DominionSimBridge::sample_height_grid);
    ClassDB::bind_method(D_METHOD("get_territory_grid", "dim"), &DominionSimBridge::get_territory_grid);
    ClassDB::bind_method(D_METHOD("get_fow_grid", "player_id", "dim"), &DominionSimBridge::get_fow_grid);

    ClassDB::bind_method(D_METHOD("get_unit_cost", "player_id", "arch_id"), &DominionSimBridge::get_unit_cost);
    ClassDB::bind_method(D_METHOD("get_building_cost", "type_id"), &DominionSimBridge::get_building_cost);
    ClassDB::bind_method(D_METHOD("get_age_cost", "next_age"), &DominionSimBridge::get_age_cost);
    ClassDB::bind_method(D_METHOD("get_tech_mask", "player_id"), &DominionSimBridge::get_tech_mask);

    ClassDB::bind_method(D_METHOD("issue_move", "handles", "tx", "tz", "attack_move"), &DominionSimBridge::issue_move);
    ClassDB::bind_method(D_METHOD("issue_attack_target", "handles", "target_handle"), &DominionSimBridge::issue_attack_target);
    ClassDB::bind_method(D_METHOD("issue_stop", "handles"), &DominionSimBridge::issue_stop);
    ClassDB::bind_method(D_METHOD("issue_set_stance", "handles", "stance"), &DominionSimBridge::issue_set_stance);
    ClassDB::bind_method(D_METHOD("issue_train", "player_id", "arch_id"), &DominionSimBridge::issue_train);
    ClassDB::bind_method(D_METHOD("issue_build", "player_id", "type_id", "wx", "wz"), &DominionSimBridge::issue_build);
    ClassDB::bind_method(D_METHOD("issue_town_alarm", "player_id"), &DominionSimBridge::issue_town_alarm);
    ClassDB::bind_method(D_METHOD("issue_diplomacy", "player_id", "target_player", "status"), &DominionSimBridge::issue_diplomacy);
    ClassDB::bind_method(D_METHOD("issue_tribute", "player_id", "target_player", "res_type"), &DominionSimBridge::issue_tribute);

    ClassDB::bind_method(D_METHOD("try_issue_train", "player_id", "arch_id"), &DominionSimBridge::try_issue_train);
    ClassDB::bind_method(D_METHOD("try_issue_build", "player_id", "type_id", "wx", "wz"), &DominionSimBridge::try_issue_build);
    ClassDB::bind_method(D_METHOD("try_issue_advance_age", "player_id"), &DominionSimBridge::try_issue_advance_age);
    ClassDB::bind_method(D_METHOD("try_issue_research_tech", "player_id", "tech_bit"), &DominionSimBridge::try_issue_research_tech);

    ClassDB::bind_method(D_METHOD("run_parity_check"), &DominionSimBridge::run_parity_check);
}

String DominionSimBridge::format_missing_cost(const ron::PlayerEconState& pe, const ron::ResourceBundle& cost) {
    std::string msg;
    for (int r = 0; r < 6; ++r) {
        const ron::i64 need = cost.milli[r] / ron::ECON_MILLI_UNIT;
        const ron::i64 have = pe.stockpile.milli[r] / ron::ECON_MILLI_UNIT;
        if (have < need) {
            if (!msg.empty()) msg += ", ";
            msg += std::to_string(need - have) + " " + K_RES_NAMES[r];
        }
    }
    return msg.empty() ? String("Insufficient resources") : String(("Need " + msg).c_str());
}

uint32_t DominionSimBridge::find_producer_building_uid(int player_id, int arch_id, const char** out_needed_name) const {
    ron::BuildingType want = ron::BuildingType::Barracks;
    const char* name = "Barracks";
    if (arch_id == ron::ARCHETYPE_CITIZEN) { want = ron::BuildingType::CityCenter; name = "CityCenter"; }
    else if (arch_id == ron::ARCHETYPE_SCHOLAR) { want = ron::BuildingType::University; name = "University"; }
    else if (arch_id == ron::ARCHETYPE_CARAVAN) { want = ron::BuildingType::Market; name = "Market"; }
    if (out_needed_name) *out_needed_name = name;

    const auto& bs = world_.state().buildings;
    uint32_t best_uid = 0u;
    uint8_t best_q = 255u;
    for (ron::u32 b = 0u; b < bs.active_count; ++b) {
        if (bs.player_id[b] != static_cast<ron::u8>(player_id)) continue;
        if (bs.completed[b] == 0u || bs.assimilation_ticks[b] > 0u) continue;
        if (static_cast<ron::BuildingType>(bs.type_id[b]) != want) continue;
        if (bs.train_queue_count[b] >= ron::BUILDING_QUEUE_CAP) continue;
        if (bs.train_queue_count[b] < best_q) {
            best_q = bs.train_queue_count[b];
            best_uid = bs.uid[b];
        }
    }
    return best_uid;
}

bool DominionSimBridge::init_skirmish(int64_t seed, int players, int player_nation, const String& theatre_path) {
    engine_mem_.match.reset(false);
    asset_arena_.reset(false);
    active_players_ = std::clamp(players, 2, 8);
    (void)player_nation;

    const bool has_theatre = !theatre_path.is_empty() &&
        theatre_.load_file(theatre_path.utf8().get_data(), asset_arena_).is_ok();

    if (!world_.init(engine_mem_.match, static_cast<ron::u64>(seed)).is_ok()) return false;
    if (!sim_bridge_.init(engine_mem_.match).is_ok()) return false;
    if (has_theatre) {
        world_.set_surface_grid(theatre_.surface_grid());
    }

    for (int p = active_players_; p < static_cast<int>(ron::MAX_PLAYERS); ++p) {
        world_.state().players[p].alive = 0u;
    }

    ron::Vec2fx capitals[ron::MAX_PLAYERS]{};
    for (int p = 0; p < active_players_; ++p) {
        float sx = 1600.0f + static_cast<float>(p % 2) * 500.0f;
        float sz = 1600.0f + static_cast<float>(p / 2) * 500.0f;
        if (has_theatre && p < static_cast<int>(theatre_.starts().size())) {
            const auto& st = theatre_.starts()[static_cast<size_t>(p)];
            sx = ron::assets::TheatreData::q_to_fx32(st.x_q).to_render_f32();
            sz = ron::assets::TheatreData::q_to_fx32(st.z_q).to_render_f32();
        }
        start_x_[p] = sx;
        start_z_[p] = sz;
        const ron::Vec2fx cap_xz{
            ron::fx32::from_raw(static_cast<ron::i32>(sx * 65536.0f)),
            ron::fx32::from_raw(static_cast<ron::i32>(sz * 65536.0f))
        };
        capitals[p] = cap_xz;
        (void)ron::building_place(
            world_.state().buildings, world_.entities(),
            world_.state().players, world_.state().techs, world_.state().territory_owner,
            static_cast<ron::u8>(p), ron::BuildingType::CityCenter, cap_xz, true,
            world_.surface_grid(), world_.game_db());
        (void)ron::building_place(
            world_.state().buildings, world_.entities(),
            world_.state().players, world_.state().techs, world_.state().territory_owner,
            static_cast<ron::u8>(p), ron::BuildingType::Barracks,
            { cap_xz.x + ron::fx32::from_int(28), cap_xz.z }, true,
            world_.surface_grid(), world_.game_db());
        for (int c = 0; c < 3; ++c) {
            ron::SpawnParams sp{};
            sp.player_id = static_cast<ron::u8>(p);
            sp.archetype_id = ron::ARCHETYPE_CITIZEN;
            sp.domain = ron::MovementDomain::Land_Infantry;
            sp.pos = ron::Vec3fx::from_xz({ cap_xz.x + ron::fx32::from_int(14 + c * 5), cap_xz.z + ron::fx32::from_int(14) }, ron::fx32::zero());
            sp.move_speed = ron::fx32::from_int(8);
            sp.radius = ron::fx32::one();
            sp.max_hp = 60;
            (void)world_.entities().spawn(sp);
        }
    }

    // Populate deterministic map Resource Nodes (Timber, Metal, Oil, Rare, Ancient Ruins)
    ron::resource_nodes_populate(
        world_.state().resource_nodes,
        static_cast<ron::u64>(seed),
        capitals,
        static_cast<ron::u32>(active_players_));

    // Initial FoW + territory rasterization on tick 0 so frame 1 is accurate
    step_acc_.reset();
    initialized_ = true;
    publish_snapshot();
    return true;
}

void DominionSimBridge::set_ai_difficulty(int diff) {
    if (!initialized_) return;
    const ron::u8 d = static_cast<ron::u8>(std::clamp(diff, 0, 2));
    for (int p = 1; p < active_players_; ++p) {
        world_.state().players[p].ai_difficulty = d;
    }
}

void DominionSimBridge::spawn_skirmish_20v20(float cx, float cz) {
    if (!initialized_) return;
    static constexpr ron::u16 K_SQUAD[20] = {
        0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
        3u, 3u, 3u, 3u,
        1u, 1u, 1u, 1u,
        2u, 2u,
        ron::ARCHETYPE_GENERAL,
        ron::ARCHETYPE_SUPPLY_WAGON
    };
    const ron::fx32 fx_cx = ron::fx32::from_int(static_cast<ron::i32>(std::clamp(cx, 160.0f, 3930.0f)));
    const ron::fx32 fx_cz = ron::fx32::from_int(static_cast<ron::i32>(std::clamp(cz, 160.0f, 3930.0f)));
    for (ron::u8 pid = 0u; pid < 2u; ++pid) {
        const ron::i32 side = (pid == 0u) ? -1 : 1;
        for (ron::u32 i = 0u; i < 20u; ++i) {
            const ron::u16 arch = K_SQUAD[i];
            const auto& us = ron::get_unit_train_spec(arch);
            ron::i32 depth = 16;   // Infantry / General frontline
            ron::i32 lane = (static_cast<ron::i32>(i % 5u) - 2) * 5;
            if (arch == 1u) {      // Cavalry flanks
                depth = 18;
                lane = (i % 2u == 0u ? -18 : 18) + (static_cast<ron::i32>(i % 4u) - 1) * 3;
            } else if (arch == 3u) { // Archers hold backline volley range
                depth = 34;
                lane = (static_cast<ron::i32>(i - 8u) * 6) - 9;
            } else if (arch == 2u) { // Catapults stay in rear siege battery
                depth = 46;
                lane = (i == 16u) ? -9 : 9;
            } else if (arch == ron::ARCHETYPE_SUPPLY_WAGON) {
                depth = 42; lane = 0;
            } else if (arch == ron::ARCHETYPE_GENERAL) {
                depth = 22; lane = 0;
            } else {
                const ron::i32 idx = static_cast<ron::i32>(i);
                depth = 14 + (idx / 4) * 5;
                lane = (idx % 4 - 1) * 5 - 2;
            }
            const ron::fx32 spawn_x = ron::fx32::from_raw(fx_cx.raw + side * ron::fx32::from_int(depth + 6).raw);
            const ron::fx32 spawn_z = ron::fx32::from_raw(fx_cz.raw + ron::fx32::from_int(lane).raw);
            ron::SpawnParams sp{};
            sp.archetype_id = arch;
            sp.player_id = pid;
            sp.domain = us.domain;
            sp.pos = ron::Vec3fx{ spawn_x, ron::fx32::zero(), spawn_z };
            sp.move_speed = us.move_speed;
            sp.radius = us.radius_m;
            sp.max_hp = us.max_hp;
            sp.max_capacitor = us.max_capacitor;
            const auto res = world_.entities().spawn(sp);
            if (!res.is_ok()) continue;
            ron::SimCommand cmd{};
            cmd.execute_tick = world_.state().current_tick + 1u;
            cmd.player_id = pid;
            // Ranged/siege hold firing line with Move; melee/cav advance into clash!
            if (arch == 2u || arch == 3u) {
                cmd.type = ron::CommandType::Move;
                cmd.target_xz = ron::Vec2fx{
                    ron::fx32::from_raw(fx_cx.raw + side * ron::fx32::from_int(depth - 4).raw),
                    spawn_z
                };
            } else {
                cmd.type = ron::CommandType::AttackMove;
                cmd.target_xz = ron::Vec2fx{ fx_cx, spawn_z };
            }
            cmd.subject = res.value;
            (void)world_.command_bus().enqueue(cmd);
        }
    }
    publish_snapshot();
}

void DominionSimBridge::publish_snapshot() {
    sim_bridge_.extract_and_publish(world_.state(), nullptr, world_.compute_state_hash());
}

int DominionSimBridge::step(double dt) {
    if (!initialized_) return 0;
    const auto res = step_acc_.advance(dt);
    return step_ticks(static_cast<int>(res.steps));
}

int DominionSimBridge::step_ticks(int count) {
    if (!initialized_ || count <= 0) return 0;
    ron::MatchTickConfig cfg{};
    cfg.active_players = static_cast<ron::u8>(active_players_);
    cfg.enable_ai = true;
    for (int i = 0; i < count; ++i) {
        ron::MatchTickOutput out{};
        world_.step_match_tick(job_sys_, cfg, out);
    }
    publish_snapshot();
    return count;
}

int64_t DominionSimBridge::get_tick() const {
    return initialized_ ? static_cast<int64_t>(world_.state().current_tick) : 0;
}

String DominionSimBridge::get_state_hash_hex() const {
    if (!initialized_) return "0x0";
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "0x%016llx", static_cast<unsigned long long>(world_.compute_state_hash()));
    return String(buf);
}

int DominionSimBridge::get_entity_count() const {
    return initialized_ ? static_cast<int>(sim_bridge_.front().entity_count) : 0;
}

int DominionSimBridge::get_building_count() const {
    return initialized_ ? static_cast<int>(sim_bridge_.front().building_count) : 0;
}

int DominionSimBridge::get_projectile_count() const {
    return initialized_ ? static_cast<int>(sim_bridge_.front().projectile_count) : 0;
}

float DominionSimBridge::get_start_x(int player_id) const {
    return (player_id >= 0 && player_id < 8) ? start_x_[player_id] : 2048.0f;
}

float DominionSimBridge::get_start_z(int player_id) const {
    return (player_id >= 0 && player_id < 8) ? start_z_[player_id] : 2048.0f;
}

float DominionSimBridge::sample_height(float x, float z) const {
    if (!theatre_.is_valid()) return 0.0f;
    const float cx = std::clamp(x, 0.0f, 4095.9f);
    const float cz = std::clamp(z, 0.0f, 4095.9f);
    return theatre_.sample_height_fx32(
        ron::fx32::from_raw(static_cast<ron::i32>(cx * 65536.0f)),
        ron::fx32::from_raw(static_cast<ron::i32>(cz * 65536.0f))).to_render_f32();
}

PackedFloat32Array DominionSimBridge::get_entities_packed() const {
    PackedFloat32Array arr;
    if (!initialized_) return arr;
    const auto& snap = sim_bridge_.front();
    arr.resize(static_cast<int64_t>(snap.entity_count) * 10);
    float* dst = arr.ptrw();
    for (ron::u32 i = 0u; i < snap.entity_count; ++i) {
        const auto& e = snap.entities[i];
        const float px = e.pos_curr[0];
        const float pz = e.pos_curr[2];
        const float py = sample_height(px, pz) + e.pos_curr[1];
        const ron::u32 off = i * 10u;
        dst[off + 0] = px;
        dst[off + 1] = py;
        dst[off + 2] = pz;
        dst[off + 3] = e.yaw_curr;
        dst[off + 4] = e.hp;
        dst[off + 5] = static_cast<float>(e.model());
        dst[off + 6] = static_cast<float>(e.owner());
        dst[off + 7] = static_cast<float>(e.clip);
        dst[off + 8] = static_cast<float>(e.flags());
        dst[off + 9] = e.scale;
    }
    return arr;
}

PackedInt64Array DominionSimBridge::get_entity_handles() const {
    PackedInt64Array arr;
    if (!initialized_) return arr;
    const auto& snap = sim_bridge_.front();
    arr.resize(static_cast<int64_t>(snap.entity_count));
    int64_t* dst = arr.ptrw();
    for (ron::u32 i = 0u; i < snap.entity_count; ++i) {
        dst[i] = static_cast<int64_t>(snap.entity_handles[i].raw);
    }
    return arr;
}

PackedFloat32Array DominionSimBridge::get_buildings_packed() const {
    PackedFloat32Array arr;
    if (!initialized_) return arr;
    const auto& snap = sim_bridge_.front();
    arr.resize(static_cast<int64_t>(snap.building_count) * 8);
    float* dst = arr.ptrw();
    for (ron::u32 i = 0u; i < snap.building_count; ++i) {
        const auto& b = snap.buildings[i];
        const ron::u32 off = i * 8u;
        dst[off + 0] = b.x;
        dst[off + 1] = sample_height(b.x, b.z);
        dst[off + 2] = b.z;
        dst[off + 3] = static_cast<float>(b.type_id);
        dst[off + 4] = static_cast<float>(b.player_id);
        dst[off + 5] = (b.max_hp > 0u) ? (static_cast<float>(b.hp) / static_cast<float>(b.max_hp)) : 1.0f;
        dst[off + 6] = static_cast<float>(b.completed);
        dst[off + 7] = b.progress;
    }
    return arr;
}

int64_t DominionSimBridge::get_building_handle(int bldg_idx) const {
    if (!initialized_ || bldg_idx < 0) return 0;
    const auto& bs = world_.state().buildings;
    if (static_cast<ron::u32>(bldg_idx) >= bs.active_count) return 0;
    return static_cast<int64_t>(bs.mirror_entity[bldg_idx].raw);
}

PackedFloat32Array DominionSimBridge::get_projectiles_packed() const {
    PackedFloat32Array arr;
    if (!initialized_) return arr;
    const auto& snap = sim_bridge_.front();
    arr.resize(static_cast<int64_t>(snap.projectile_count) * 8);
    float* dst = arr.ptrw();
    for (ron::u32 i = 0u; i < snap.projectile_count; ++i) {
        const auto& p = snap.projectiles[i];
        const ron::u32 off = i * 8u;
        dst[off + 0] = p.pos_prev[0];
        dst[off + 1] = sample_height(p.pos_prev[0], p.pos_prev[2]) + p.pos_prev[1] + 1.2f;
        dst[off + 2] = p.pos_prev[2];
        dst[off + 3] = p.pos_curr[0];
        dst[off + 4] = sample_height(p.pos_curr[0], p.pos_curr[2]) + p.pos_curr[1] + 1.2f;
        dst[off + 5] = p.pos_curr[2];
        dst[off + 6] = static_cast<float>(p.kind);
        dst[off + 7] = static_cast<float>(p.player_id);
    }
    return arr;
}

PackedInt32Array DominionSimBridge::get_player_resources(int player_id) const {
    PackedInt32Array arr;
    arr.resize(9);
    if (!initialized_ || player_id < 0 || player_id >= static_cast<int>(ron::MAX_PLAYERS)) return arr;
    const auto& snap = sim_bridge_.front();
    for (int r = 0; r < 6; ++r) arr.set(r, snap.player_resources[player_id][r]);
    arr.set(6, static_cast<int>(snap.player_pop_used[player_id]));
    arr.set(7, static_cast<int>(snap.player_pop_cap[player_id]));
    arr.set(8, static_cast<int>(snap.player_age[player_id]));
    return arr;
}

PackedInt32Array DominionSimBridge::get_player_econ_rates(int player_id) const {
    PackedInt32Array arr;
    arr.resize(17);
    if (!initialized_ || player_id < 0 || player_id >= static_cast<int>(ron::MAX_PLAYERS)) return arr;
    const auto& p = world_.state().players[player_id];
    for (int r = 0; r < 6; ++r) {
        arr.set(r, static_cast<int>(p.income_per_min.milli[r] / ron::ECON_MILLI_UNIT));
        arr.set(6 + r, static_cast<int>(p.commerce_cap_per_min.milli[r] / ron::ECON_MILLI_UNIT));
    }
    arr.set(12, static_cast<int>(p.under_attack_tick));
    arr.set(13, static_cast<int>(p.under_attack_x));
    arr.set(14, static_cast<int>(p.under_attack_z));
    arr.set(15, static_cast<int>(p.score_total));
    arr.set(16, static_cast<int>(p.town_alarm_active));
    return arr;
}

PackedInt32Array DominionSimBridge::get_train_queues_packed(int player_id) const {
    PackedInt32Array arr;
    if (!initialized_ || player_id < 0 || player_id >= static_cast<int>(ron::MAX_PLAYERS)) return arr;
    const auto& bs = world_.state().buildings;
    for (ron::u32 b = 0u; b < bs.active_count; ++b) {
        if (bs.player_id[b] != static_cast<ron::u8>(player_id) || bs.train_queue_count[b] == 0u) continue;
        const ron::u16 arch = bs.train_queue[b][0];
        const auto us = ron::resolve_unit_train_spec(arch, world_.game_db());
        const int total_t = (us.train_ticks > 0u) ? static_cast<int>(us.train_ticks) : 60;
        arr.push_back(static_cast<int>(b));
        arr.push_back(static_cast<int>(arch));
        arr.push_back(static_cast<int>(bs.train_queue_count[b]));
        arr.push_back(static_cast<int>(bs.train_ticks_left[b]));
        arr.push_back(total_t);
    }
    return arr;
}

PackedFloat32Array DominionSimBridge::get_resource_nodes_packed() const {
    PackedFloat32Array arr;
    if (!initialized_) return arr;
    const auto& ns = world_.state().resource_nodes;
    arr.resize(static_cast<int64_t>(ns.active_count) * 6);
    float* dst = arr.ptrw();
    for (ron::u32 i = 0u; i < ns.active_count; ++i) {
        const float wx = ns.pos_xz[i].x.to_render_f32();
        const float wz = ns.pos_xz[i].z.to_render_f32();
        const ron::u32 off = i * 6u;
        dst[off + 0] = wx;
        dst[off + 1] = sample_height(wx, wz);
        dst[off + 2] = wz;
        dst[off + 3] = static_cast<float>(ns.kind[i]);
        dst[off + 4] = static_cast<float>(ns.amount_remaining[i]);
        dst[off + 5] = static_cast<float>(ns.claimed[i]);
    }
    return arr;
}

PackedFloat32Array DominionSimBridge::sample_height_grid(int dim, float origin_x, float origin_z, float span_m) const {
    PackedFloat32Array arr;
    if (dim < 2) return arr;
    arr.resize(static_cast<int64_t>(dim) * dim);
    float* dst = arr.ptrw();
    const float inv = span_m / static_cast<float>(dim - 1);
    for (int gz = 0; gz < dim; ++gz) {
        const float wz = origin_z + static_cast<float>(gz) * inv;
        for (int gx = 0; gx < dim; ++gx) {
            const float wx = origin_x + static_cast<float>(gx) * inv;
            dst[gz * dim + gx] = sample_height(wx, wz);
        }
    }
    return arr;
}

PackedByteArray DominionSimBridge::get_territory_grid(int dim) const {
    PackedByteArray arr;
    if (!initialized_ || dim < 2) return arr;
    const int d = std::clamp(dim, 2, static_cast<int>(ron::TERRITORY_DIM));
    arr.resize(static_cast<int64_t>(d) * d);
    uint8_t* dst = arr.ptrw();
    const auto& src = world_.state().territory_owner;
    if (d == static_cast<int>(ron::TERRITORY_DIM)) {
        std::copy(src, src + ron::TERRITORY_CELLS, dst);
        return arr;
    }
    for (int gz = 0; gz < d; ++gz) {
        const int sz = (gz * static_cast<int>(ron::TERRITORY_DIM)) / d;
        for (int gx = 0; gx < d; ++gx) {
            const int sx = (gx * static_cast<int>(ron::TERRITORY_DIM)) / d;
            dst[gz * d + gx] = src[sz * static_cast<int>(ron::TERRITORY_DIM) + sx];
        }
    }
    return arr;
}

PackedByteArray DominionSimBridge::get_fow_grid(int player_id, int dim) const {
    PackedByteArray arr;
    if (!initialized_ || dim < 2 || player_id < 0 || player_id >= static_cast<int>(ron::MAX_PLAYERS)) return arr;
    const int d = std::clamp(dim, 2, static_cast<int>(ron::TERRITORY_DIM));
    const ron::u8 bit = static_cast<ron::u8>(1u << static_cast<ron::u32>(player_id));
    arr.resize(static_cast<int64_t>(d) * d);
    uint8_t* dst = arr.ptrw();
    const auto& fow = world_.state().fow;
    for (int gz = 0; gz < d; ++gz) {
        const int sz = (gz * static_cast<int>(ron::TERRITORY_DIM)) / d;
        for (int gx = 0; gx < d; ++gx) {
            const int sx = (gx * static_cast<int>(ron::TERRITORY_DIM)) / d;
            const int si = sz * static_cast<int>(ron::TERRITORY_DIM) + sx;
            if ((fow.visible_mask[si] & bit) != 0u) dst[gz * d + gx] = 2u;
            else if ((fow.explored_mask[si] & bit) != 0u) dst[gz * d + gx] = 1u;
            else dst[gz * d + gx] = 0u;
        }
    }
    return arr;
}

PackedInt32Array DominionSimBridge::get_unit_cost(int player_id, int arch_id) const {
    PackedInt32Array arr;
    arr.resize(6);
    if (!initialized_ || player_id < 0 || player_id >= static_cast<int>(ron::MAX_PLAYERS)) return arr;
    const auto us = ron::resolve_unit_train_spec(static_cast<ron::u16>(arch_id), world_.game_db());
    const auto c = ron::compute_ramping_unit_cost(world_.entities(), static_cast<ron::u8>(player_id), static_cast<ron::u16>(arch_id), us.cost);
    for (int r = 0; r < 6; ++r) arr.set(r, static_cast<int>(c.milli[r] / ron::ECON_MILLI_UNIT));
    return arr;
}

PackedInt32Array DominionSimBridge::get_building_cost(int type_id) const {
    PackedInt32Array arr;
    arr.resize(6);
    const auto& bs = ron::get_building_spec(static_cast<ron::BuildingType>(std::clamp(type_id, 0, 19)));
    for (int r = 0; r < 6; ++r) arr.set(r, static_cast<int>(bs.cost.milli[r] / ron::ECON_MILLI_UNIT));
    return arr;
}

PackedInt32Array DominionSimBridge::get_age_cost(int next_age) const {
    PackedInt32Array arr;
    arr.resize(6);
    const auto& as = ron::get_age_spec(static_cast<ron::u8>(std::clamp(next_age, 0, 7)));
    for (int r = 0; r < 6; ++r) arr.set(r, static_cast<int>(as.advance_cost.milli[r] / ron::ECON_MILLI_UNIT));
    return arr;
}

int64_t DominionSimBridge::get_tech_mask(int player_id) const {
    if (!initialized_ || player_id < 0 || player_id >= static_cast<int>(ron::MAX_PLAYERS)) return 0;
    return static_cast<int64_t>(world_.state().techs[player_id].unlocked_mask);
}

int DominionSimBridge::issue_move(const PackedInt64Array& handles, float tx, float tz, bool attack_move) {
    if (!initialized_) return 0;
    const ron::Vec2fx target{
        ron::fx32::from_raw(static_cast<ron::i32>(std::clamp(tx, 0.0f, 4095.9f) * 65536.0f)),
        ron::fx32::from_raw(static_cast<ron::i32>(std::clamp(tz, 0.0f, 4095.9f) * 65536.0f))
    };
    int issued = 0;
    const int64_t n = handles.size();
    for (int64_t i = 0; i < n; ++i) {
        ron::EntityHandle h{};
        h.raw = static_cast<ron::u32>(handles[i]);
        const ron::u32 d = world_.entities().resolve_dense(h);
        if (d == ron::INVALID_DENSE_IDX) continue;
        ron::SimCommand cmd{};
        cmd.execute_tick = world_.state().current_tick + 1u;
        cmd.player_id = world_.entities().player_id[d];
        cmd.type = attack_move ? ron::CommandType::AttackMove : ron::CommandType::Move;
        cmd.subject = h;
        cmd.target_xz = target;
        if (world_.command_bus().enqueue(cmd).is_ok()) ++issued;
    }
    return issued;
}

int DominionSimBridge::issue_attack_target(const PackedInt64Array& handles, int64_t target_handle) {
    if (!initialized_ || target_handle == 0) return 0;
    ron::EntityHandle th{};
    th.raw = static_cast<ron::u32>(target_handle);
    if (!world_.entities().is_alive(th)) return 0;
    int issued = 0;
    const int64_t n = handles.size();
    for (int64_t i = 0; i < n; ++i) {
        ron::EntityHandle h{};
        h.raw = static_cast<ron::u32>(handles[i]);
        const ron::u32 d = world_.entities().resolve_dense(h);
        if (d == ron::INVALID_DENSE_IDX) continue;
        ron::SimCommand cmd{};
        cmd.execute_tick = world_.state().current_tick + 1u;
        cmd.player_id = world_.entities().player_id[d];
        cmd.type = ron::CommandType::AttackTarget;
        cmd.subject = h;
        cmd.target = th;
        if (world_.command_bus().enqueue(cmd).is_ok()) ++issued;
    }
    return issued;
}

int DominionSimBridge::issue_stop(const PackedInt64Array& handles) {
    if (!initialized_) return 0;
    int issued = 0;
    const int64_t n = handles.size();
    for (int64_t i = 0; i < n; ++i) {
        ron::EntityHandle h{};
        h.raw = static_cast<ron::u32>(handles[i]);
        const ron::u32 d = world_.entities().resolve_dense(h);
        if (d == ron::INVALID_DENSE_IDX) continue;
        ron::SimCommand cmd{};
        cmd.execute_tick = world_.state().current_tick + 1u;
        cmd.player_id = world_.entities().player_id[d];
        cmd.type = ron::CommandType::Stop;
        cmd.subject = h;
        if (world_.command_bus().enqueue(cmd).is_ok()) ++issued;
    }
    return issued;
}

int DominionSimBridge::issue_set_stance(const PackedInt64Array& handles, int stance) {
    if (!initialized_) return 0;
    int issued = 0;
    const int64_t n = handles.size();
    for (int64_t i = 0; i < n; ++i) {
        ron::EntityHandle h{};
        h.raw = static_cast<ron::u32>(handles[i]);
        const ron::u32 d = world_.entities().resolve_dense(h);
        if (d == ron::INVALID_DENSE_IDX) continue;
        ron::SimCommand cmd{};
        cmd.execute_tick = world_.state().current_tick + 1u;
        cmd.player_id = world_.entities().player_id[d];
        cmd.type = ron::CommandType::SetStance;
        cmd.subject = h;
        cmd.sub_param = static_cast<ron::u8>(std::clamp(stance, 0, 3));
        if (world_.command_bus().enqueue(cmd).is_ok()) ++issued;
    }
    return issued;
}

bool DominionSimBridge::issue_train(int player_id, int arch_id) {
    return try_issue_train(player_id, arch_id) == String("OK");
}

String DominionSimBridge::try_issue_train(int player_id, int arch_id) {
    if (!initialized_ || player_id < 0 || player_id >= static_cast<int>(ron::MAX_PLAYERS)) return "Not ready";
    const auto& pe = world_.state().players[player_id];
    const auto& ts = world_.state().techs[player_id];
    const auto us = ron::resolve_unit_train_spec(static_cast<ron::u16>(arch_id), world_.game_db());

    if (ts.current_age < us.min_age) {
        return String("Requires Age ") + String::num_int64(us.min_age + 1);
    }
    if ((ts.unlocked_mask & us.required_tech_mask) != us.required_tech_mask) {
        return "Required tech not researched";
    }
    if (pe.population_used >= pe.population_cap) {
        return "Pop cap reached";
    }
    const char* needed = "Barracks";
    const uint32_t b_uid = find_producer_building_uid(player_id, arch_id, &needed);
    if (b_uid == 0u) {
        return String("Build ") + String(needed) + " first (or queue full)";
    }
    if (!ron::econ_can_afford(pe, us.cost)) {
        return format_missing_cost(pe, us.cost);
    }

    ron::SimCommand cmd{};
    cmd.execute_tick = world_.state().current_tick + 1u;
    cmd.player_id = static_cast<ron::u8>(player_id);
    cmd.type = ron::CommandType::TrainUnit;
    cmd.subject.raw = b_uid;
    cmd.param_id = static_cast<ron::u16>(arch_id);
    return world_.command_bus().enqueue(cmd).is_ok() ? String("OK") : String("Command queue full");
}

bool DominionSimBridge::issue_build(int player_id, int type_id, float wx, float wz) {
    return try_issue_build(player_id, type_id, wx, wz) == String("OK");
}

String DominionSimBridge::try_issue_build(int player_id, int type_id, float wx, float wz) {
    if (!initialized_ || player_id < 0 || player_id >= static_cast<int>(ron::MAX_PLAYERS)) return "Not ready";
    if (type_id < 0 || type_id >= 20) return "Invalid building";
    const auto& pe = world_.state().players[player_id];
    const auto& ts = world_.state().techs[player_id];
    const auto& bs = ron::get_building_spec(static_cast<ron::BuildingType>(type_id));
    if (ts.current_age < bs.min_age) {
        return String("Requires Age ") + String::num_int64(bs.min_age + 1);
    }
    if (!ron::econ_can_afford(pe, bs.cost)) {
        return format_missing_cost(pe, bs.cost);
    }
    ron::SimCommand cmd{};
    cmd.execute_tick = world_.state().current_tick + 1u;
    cmd.player_id = static_cast<ron::u8>(player_id);
    cmd.type = ron::CommandType::ConstructBuilding;
    cmd.param_id = static_cast<ron::u16>(type_id);
    cmd.target_xz = ron::Vec2fx{
        ron::fx32::from_raw(static_cast<ron::i32>(std::clamp(wx, 0.0f, 4095.9f) * 65536.0f)),
        ron::fx32::from_raw(static_cast<ron::i32>(std::clamp(wz, 0.0f, 4095.9f) * 65536.0f))
    };
    return world_.command_bus().enqueue(cmd).is_ok() ? String("OK") : String("Command queue full");
}

String DominionSimBridge::try_issue_advance_age(int player_id) {
    if (!initialized_ || player_id < 0 || player_id >= static_cast<int>(ron::MAX_PLAYERS)) return "Not ready";
    const auto& pe = world_.state().players[player_id];
    const auto& ts = world_.state().techs[player_id];
    if (ts.current_age >= 7u) return "Max Age reached";
    const auto& next_spec = ron::get_age_spec(static_cast<ron::u8>(ts.current_age + 1u));
    if (!ron::econ_can_afford(pe, next_spec.advance_cost)) {
        return format_missing_cost(pe, next_spec.advance_cost);
    }
    ron::SimCommand cmd{};
    cmd.execute_tick = world_.state().current_tick + 1u;
    cmd.player_id = static_cast<ron::u8>(player_id);
    cmd.type = ron::CommandType::AdvanceAge;
    return world_.command_bus().enqueue(cmd).is_ok() ? String("OK") : String("Command queue full");
}

String DominionSimBridge::try_issue_research_tech(int player_id, int tech_bit) {
    if (!initialized_ || player_id < 0 || player_id >= static_cast<int>(ron::MAX_PLAYERS)) return "Not ready";
    if (tech_bit < 0 || tech_bit >= 24) return "Invalid tech";
    const auto& pe = world_.state().players[player_id];
    const auto& ts = world_.state().techs[player_id];
    if (ts.has_tech(static_cast<ron::u8>(tech_bit))) return "Already researched";
    const auto& spec = ron::get_tech_spec(static_cast<ron::u8>(tech_bit));
    if (ts.current_age < spec.min_age) {
        return String("Requires Age ") + String::num_int64(spec.min_age + 1);
    }
    if ((ts.unlocked_mask & spec.prereq_mask) != spec.prereq_mask) {
        return "Research prerequisite first";
    }
    if (!ron::econ_can_afford(pe, spec.cost)) {
        return format_missing_cost(pe, spec.cost);
    }
    ron::SimCommand cmd{};
    cmd.execute_tick = world_.state().current_tick + 1u;
    cmd.player_id = static_cast<ron::u8>(player_id);
    cmd.type = ron::CommandType::ResearchTech;
    cmd.param_id = static_cast<ron::u16>(tech_bit);
    return world_.command_bus().enqueue(cmd).is_ok() ? String("OK") : String("Command queue full");
}

bool DominionSimBridge::issue_town_alarm(int player_id) {
    if (!initialized_ || player_id < 0 || player_id >= static_cast<int>(ron::MAX_PLAYERS)) return false;
    ron::SimCommand cmd{};
    cmd.execute_tick = world_.state().current_tick + 1u;
    cmd.player_id = static_cast<ron::u8>(player_id);
    cmd.type = ron::CommandType::TownAlarm;
    cmd.sub_param = 2u; // toggle
    return world_.command_bus().enqueue(cmd).is_ok();
}

PackedFloat32Array DominionSimBridge::get_building_info(int bldg_idx) const {
    PackedFloat32Array arr;
    if (!initialized_) return arr;
    const auto& bs = world_.state().buildings;
    const auto& snap = sim_bridge_.front();
    if (bldg_idx < 0 || static_cast<ron::u32>(bldg_idx) >= bs.active_count ||
        static_cast<ron::u32>(bldg_idx) >= snap.building_count) return arr;
    const ron::u32 b = static_cast<ron::u32>(bldg_idx);
    const auto& sb = snap.buildings[b];
    const float wy = sample_height(sb.x, sb.z);
    const float hp_r = (sb.max_hp > 0u) ? std::clamp(static_cast<float>(sb.hp) / static_cast<float>(sb.max_hp), 0.0f, 1.0f) : 1.0f;
    const ron::u16 q_cnt = bs.train_queue_count[b];
    const ron::u16 front_arch = (q_cnt > 0u) ? bs.train_queue[b][0] : 0u;
    const auto us = ron::resolve_unit_train_spec(front_arch, world_.game_db());
    const float tot_t = (us.train_ticks > 0u) ? static_cast<float>(us.train_ticks) : 60.0f;
    arr.resize(15);
    arr.set(0, sb.x); arr.set(1, wy); arr.set(2, sb.z);
    arr.set(3, static_cast<float>(sb.type_id));
    arr.set(4, static_cast<float>(sb.player_id));
    arr.set(5, hp_r);
    arr.set(6, static_cast<float>(sb.completed));
    arr.set(7, sb.progress);
    arr.set(8, bs.rally_point_xz[b].x.to_render_f32());
    arr.set(9, bs.rally_point_xz[b].z.to_render_f32());
    arr.set(10, static_cast<float>(q_cnt));
    arr.set(11, static_cast<float>(front_arch));
    arr.set(12, static_cast<float>(bs.train_ticks_left[b]));
    arr.set(13, tot_t);
    arr.set(14, static_cast<float>(bs.mirror_entity[b].raw));
    return arr;
}

int DominionSimBridge::get_entity_stance(int64_t handle) const {
    if (!initialized_ || handle == 0) return 0;
    ron::EntityHandle h{}; h.raw = static_cast<ron::u32>(handle);
    const ron::u32 d = world_.entities().resolve_dense(h);
    if (d == ron::INVALID_DENSE_IDX) return 0;
    return static_cast<int>(world_.entities().stance[d]);
}

PackedInt32Array DominionSimBridge::get_diplomacy_packed(int player_id) const {
    PackedInt32Array arr;
    arr.resize(8);
    if (!initialized_ || player_id < 0 || player_id >= static_cast<int>(ron::MAX_PLAYERS)) return arr;
    for (int other = 0; other < 8; ++other) {
        arr.set(other, static_cast<int>(world_.state().strategic.get_diplomacy(
            static_cast<ron::u8>(player_id), static_cast<ron::u8>(other))));
    }
    return arr;
}

PackedInt32Array DominionSimBridge::get_match_stats_packed(int player_id) const {
    PackedInt32Array arr;
    arr.resize(8);
    if (!initialized_ || player_id < 0 || player_id >= static_cast<int>(ron::MAX_PLAYERS)) return arr;
    const auto& p = world_.state().players[player_id];
    const auto& ts = world_.state().techs[player_id];
    const auto& bs = world_.state().buildings;
    int cities = 0, bldgs = 0;
    for (ron::u32 b = 0u; b < bs.active_count; ++b) {
        if (bs.player_id[b] != static_cast<ron::u8>(player_id)) continue;
        ++bldgs;
        if (bs.type_id[b] == static_cast<ron::u16>(ron::BuildingType::CityCenter)) ++cities;
    }
    int units = 0;
    const auto& es = world_.entities();
    for (ron::u32 d = 0u; d < es.active_count; ++d) {
        if (es.player_id[d] == static_cast<ron::u8>(player_id) && es.archetype_id[d] < 100u) ++units;
    }
    int inc_sum = 0;
    for (int r = 0; r < 6; ++r) inc_sum += static_cast<int>(p.income_per_min.milli[r] / ron::ECON_MILLI_UNIT);
    arr.set(0, static_cast<int>(p.score_total));
    arr.set(1, static_cast<int>(ts.current_age));
    arr.set(2, cities);
    arr.set(3, bldgs);
    arr.set(4, units);
    arr.set(5, static_cast<int>(p.population_used));
    arr.set(6, static_cast<int>(p.population_cap));
    arr.set(7, inc_sum);
    return arr;
}

bool DominionSimBridge::issue_diplomacy(int player_id, int target_player, int status) {
    if (!initialized_ || player_id < 0 || player_id >= static_cast<int>(ron::MAX_PLAYERS)) return false;
    if (target_player < 0 || target_player >= active_players_ || target_player == player_id) return false;
    ron::SimCommand cmd{};
    cmd.execute_tick = world_.state().current_tick + 1u;
    cmd.player_id = static_cast<ron::u8>(player_id);
    cmd.type = ron::CommandType::DiplomacySet;
    cmd.param_id = static_cast<ron::u16>(target_player);
    cmd.sub_param = static_cast<ron::u8>(std::clamp(status, 0, 2));
    return world_.command_bus().enqueue(cmd).is_ok();
}

bool DominionSimBridge::issue_tribute(int player_id, int target_player, int res_type) {
    if (!initialized_ || player_id < 0 || player_id >= static_cast<int>(ron::MAX_PLAYERS)) return false;
    if (target_player < 0 || target_player >= active_players_ || target_player == player_id) return false;
    ron::SimCommand cmd{};
    cmd.execute_tick = world_.state().current_tick + 1u;
    cmd.player_id = static_cast<ron::u8>(player_id);
    cmd.type = ron::CommandType::SendTribute;
    cmd.param_id = static_cast<ron::u16>(target_player);
    cmd.sub_param = static_cast<ron::u8>(std::clamp(res_type, 0, 5));
    return world_.command_bus().enqueue(cmd).is_ok();
}

bool DominionSimBridge::run_parity_check() {
    ron::MemoryArena tmp;
    if (!tmp.init(128ull * 1024ull * 1024ull, 32ull * 1024ull * 1024ull, "gd_parity").is_ok()) return false;
    ron::SimWorld w;
    if (!w.init(tmp, 0xCAFEBABE12345678ull).is_ok()) return false;
    for (int i = 0; i < 100; ++i) {
        w.step_tick(job_sys_);
    }
    const ron::u64 h = w.compute_state_hash();
    UtilityFunctions::print(String("DominionSimBridge parity check hash: ") + String::num_uint64(h, 16));
    return h != 0u;
}
