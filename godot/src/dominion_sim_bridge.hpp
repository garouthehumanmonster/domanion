#pragma once

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_int64_array.hpp>
#include <godot_cpp/variant/string.hpp>

#include "assets/theatre_data.hpp"
#include "bridge/sim_bridge.hpp"
#include "core/arena.hpp"
#include "core/job_system.hpp"
#include "sim/game_db.hpp"
#include "sim/sim_world.hpp"

using namespace godot;

class DominionSimBridge : public RefCounted {
    GDCLASS(DominionSimBridge, RefCounted);

protected:
    static void _bind_methods();

public:
    DominionSimBridge();
    ~DominionSimBridge() override;

    bool init_skirmish(int64_t seed, int players, int player_nation, const String& theatre_path);
    void set_ai_difficulty(int diff);
    void spawn_skirmish_20v20(float cx, float cz);
    int step(double dt);
    int step_ticks(int count);

    int64_t get_tick() const;
    String get_state_hash_hex() const;
    int get_entity_count() const;
    int get_building_count() const;
    int get_projectile_count() const;
    float get_start_x(int player_id) const;
    float get_start_z(int player_id) const;

    float sample_height(float x, float z) const;
    // Flat [pos_x, pos_y, pos_z, yaw, hp_ratio, model_id, owner_id, clip, flags, scale] * N
    PackedFloat32Array get_entities_packed() const;
    PackedInt64Array get_entity_handles() const;
    // Flat [x, y, z, type_id, owner, hp_ratio, completed, progress] * N
    PackedFloat32Array get_buildings_packed() const;
    int64_t get_building_handle(int bldg_idx) const;
    PackedFloat32Array get_building_info(int bldg_idx) const;
    int get_entity_stance(int64_t handle) const;
    PackedInt32Array get_diplomacy_packed(int player_id) const;
    PackedInt32Array get_match_stats_packed(int player_id) const;
    // Flat [px, py, pz, cx, cy, cz, kind, owner] * N
    PackedFloat32Array get_projectiles_packed() const;
    // Flat [food, timber, metal, oil, wealth, knowledge, pop_used, pop_cap, age]
    PackedInt32Array get_player_resources(int player_id) const;
    // Flat [inc_0..5, cap_0..5, under_attack_tick, under_attack_x, under_attack_z, score_total, town_alarm_active]
    PackedInt32Array get_player_econ_rates(int player_id) const;
    // Flat [bldg_idx, front_arch_id, queue_count, ticks_left, total_ticks] * K
    PackedInt32Array get_train_queues_packed(int player_id) const;
    // Flat [x, y, z, kind, remaining, claimed] * N
    PackedFloat32Array get_resource_nodes_packed() const;
    // Downsampled height grid floats (stride x stride covering 0..4096m)
    PackedFloat32Array sample_height_grid(int dim, float origin_x, float origin_z, float span_m) const;
    // Read-only territory owner grid (0 = neutral, 1..8 = player_id + 1) across 0..4096m
    PackedByteArray get_territory_grid(int dim) const;
    // Read-only fog of war grid (0 = unexplored, 1 = explored, 2 = visible) across 0..4096m
    PackedByteArray get_fow_grid(int player_id, int dim) const;

    PackedInt32Array get_unit_cost(int player_id, int arch_id) const;
    PackedInt32Array get_building_cost(int type_id) const;
    PackedInt32Array get_age_cost(int next_age) const;
    int64_t get_tech_mask(int player_id) const;

    int issue_move(const PackedInt64Array& handles, float tx, float tz, bool attack_move);
    int issue_attack_target(const PackedInt64Array& handles, int64_t target_handle);
    int issue_stop(const PackedInt64Array& handles);
    int issue_set_stance(const PackedInt64Array& handles, int stance);
    bool issue_train(int player_id, int arch_id);
    bool issue_build(int player_id, int type_id, float wx, float wz);
    bool issue_town_alarm(int player_id);
    bool issue_diplomacy(int player_id, int target_player, int status);
    bool issue_tribute(int player_id, int target_player, int res_type);

    String try_issue_train(int player_id, int arch_id);
    String try_issue_build(int player_id, int type_id, float wx, float wz);
    String try_issue_advance_age(int player_id);
    String try_issue_research_tech(int player_id, int tech_bit);

    bool run_parity_check();

private:
    void publish_snapshot();
    uint32_t find_producer_building_uid(int player_id, int arch_id, const char** out_needed_name) const;
    static String format_missing_cost(const ron::PlayerEconState& pe, const ron::ResourceBundle& cost);

    ron::EngineMemory engine_mem_;
    ron::MemoryArena asset_arena_;
    ron::JobSystem job_sys_;
    ron::SimWorld world_;
    ron::bridge::SimBridge sim_bridge_;
    ron::bridge::StepAccumulator step_acc_;
    ron::assets::TheatreData theatre_;
    bool initialized_{false};
    int active_players_{4};
    float start_x_[8]{};
    float start_z_[8]{};
};
