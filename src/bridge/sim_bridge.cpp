#include "bridge/sim_bridge.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace ron::bridge {

namespace {
constexpr float K_TWO_PI_OVER_65536 = 6.28318530717958647692f / 65536.0f;
} // namespace

float angle16_to_rad(Angle16 a) noexcept {
    return static_cast<float>(a.raw) * K_TWO_PI_OVER_65536;
}

namespace {
struct ArchVisualRow {
    VisualModelMapping by_age[8];
};

constexpr ArchVisualRow kUnitArchetypeToModel[22] = {
    /* 0  Infantry      */ {{{0u,3.35f},{MODEL_ID_PIKEMAN,3.25f},{MODEL_ID_PIKEMAN,3.25f},{3u,3.35f},{3u,3.35f},{4u,3.35f},{5u,3.38f},{6u,3.40f}}},
    /* 1  Cavalry/Armor */ {{{MODEL_ID_CHARIOT,2.25f},{9u,2.35f},{10u,2.35f},{10u,2.35f},{13u,1.38f},{14u,1.38f},{14u,1.38f},{22u,1.45f}}},
    /* 2  Siege/Arty    */ {{{11u,1.15f},{11u,1.15f},{11u,1.15f},{12u,1.15f},{MODEL_ID_HOWITZER,1.15f},{MODEL_ID_HOWITZER,1.15f},{16u,1.12f},{18u,1.18f}}},
    /* 3  SHORAD/Bow    */ {{{1u,3.15f},{1u,3.15f},{1u,3.15f},{1u,3.15f},{17u,1.12f},{17u,1.12f},{19u,1.12f},{19u,1.12f}}},
    /* 4  UCAV/Helo     */ {{{23u,1.08f},{23u,1.08f},{23u,1.08f},{23u,1.08f},{23u,1.08f},{24u,1.08f},{25u,1.08f},{28u,1.08f}}},
    /* 5  FPV Swarm     */ {{{29u,2.60f},{29u,2.60f},{29u,2.60f},{29u,2.60f},{29u,2.60f},{29u,2.60f},{29u,2.60f},{29u,2.60f}}},
    /* 6  Supply        */ {{{9u,2.15f},{9u,2.15f},{9u,2.15f},{9u,2.15f},{21u,1.35f},{21u,1.35f},{21u,1.35f},{21u,1.35f}}},
    /* 7  Fighter       */ {{{23u,1.10f},{23u,1.10f},{23u,1.10f},{23u,1.10f},{23u,1.10f},{24u,1.10f},{25u,1.10f},{26u,1.10f}}},
    /* 8  Citizen       */ {{{7u,3.15f},{7u,3.15f},{7u,3.15f},{7u,3.15f},{7u,3.15f},{7u,3.15f},{7u,3.15f},{7u,3.15f}}},
    /* 9  Caravan       */ {{{9u,2.15f},{9u,2.15f},{9u,2.15f},{9u,2.15f},{21u,1.35f},{21u,1.35f},{21u,1.35f},{21u,1.35f}}},
    /* 10 General       */ {{{MODEL_ID_GENERAL,3.55f},{MODEL_ID_GENERAL,3.55f},{MODEL_ID_GENERAL,3.55f},{MODEL_ID_GENERAL,3.55f},{MODEL_ID_GENERAL,3.55f},{MODEL_ID_GENERAL,3.55f},{MODEL_ID_GENERAL,3.55f},{MODEL_ID_GENERAL,3.55f}}},
    /* 11 Patriot       */ {{{MODEL_ID_PATRIOT,3.65f},{MODEL_ID_PATRIOT,3.65f},{MODEL_ID_PATRIOT,3.65f},{MODEL_ID_PATRIOT,3.65f},{MODEL_ID_PATRIOT,3.65f},{MODEL_ID_PATRIOT,3.65f},{MODEL_ID_PATRIOT,3.65f},{MODEL_ID_PATRIOT,3.65f}}},
    /* 12 Spy           */ {{{6u,3.05f},{6u,3.05f},{6u,3.05f},{6u,3.05f},{6u,3.05f},{6u,3.05f},{6u,3.05f},{6u,3.05f}}},
    /* 13 Scout         */ {{{1u,3.10f},{1u,3.10f},{1u,3.10f},{9u,2.20f},{9u,2.20f},{17u,1.20f},{17u,1.20f},{8u,3.20f}}},
    /* 14 Warship       */ {{{30u,1.25f},{30u,1.25f},{31u,1.05f},{31u,1.05f},{32u,0.92f},{33u,0.72f},{33u,0.72f},{34u,0.50f}}},
    /* 15 Submarine     */ {{{35u,0.88f},{35u,0.88f},{35u,0.88f},{35u,0.88f},{35u,0.88f},{35u,0.88f},{35u,0.88f},{35u,0.88f}}},
    /* 16 Bomber        */ {{{24u,1.18f},{24u,1.18f},{24u,1.18f},{24u,1.18f},{24u,1.18f},{24u,1.18f},{27u,1.18f},{27u,1.18f}}},
    /* 17 Unique Unit   */ {{{2u,3.55f},{2u,3.55f},{2u,3.55f},{3u,3.45f},{3u,3.45f},{15u,1.35f},{15u,1.35f},{6u,3.50f}}},
    /* 18 Merchant      */ {{{MODEL_ID_MERCHANT,3.15f},{MODEL_ID_MERCHANT,3.15f},{MODEL_ID_MERCHANT,3.15f},{MODEL_ID_MERCHANT,3.15f},{MODEL_ID_MERCHANT,3.15f},{MODEL_ID_MERCHANT,3.15f},{MODEL_ID_MERCHANT,3.15f},{MODEL_ID_MERCHANT,3.15f}}},
    /* 19 Fishing Boat  */ {{{MODEL_ID_FISHING_BOAT,1.25f},{MODEL_ID_FISHING_BOAT,1.25f},{MODEL_ID_FISHING_BOAT,1.25f},{MODEL_ID_FISHING_BOAT,1.25f},{MODEL_ID_FISHING_BOAT,1.25f},{MODEL_ID_FISHING_BOAT,1.25f},{MODEL_ID_FISHING_BOAT,1.25f},{MODEL_ID_FISHING_BOAT,1.25f}}},
    /* 20 Transport     */ {{{MODEL_ID_NAVAL_TRANSPORT,1.08f},{MODEL_ID_NAVAL_TRANSPORT,1.08f},{MODEL_ID_NAVAL_TRANSPORT,1.08f},{MODEL_ID_NAVAL_TRANSPORT,1.08f},{MODEL_ID_NAVAL_TRANSPORT,1.08f},{MODEL_ID_NAVAL_TRANSPORT,1.08f},{MODEL_ID_NAVAL_TRANSPORT,1.08f},{MODEL_ID_NAVAL_TRANSPORT,1.08f}}},
    /* 21 Scholar       */ {{{MODEL_ID_MERCHANT,3.05f},{MODEL_ID_MERCHANT,3.05f},{MODEL_ID_MERCHANT,3.05f},{MODEL_ID_MERCHANT,3.05f},{MODEL_ID_MERCHANT,3.05f},{MODEL_ID_MERCHANT,3.05f},{MODEL_ID_MERCHANT,3.05f},{MODEL_ID_MERCHANT,3.05f}}},
};

constexpr ArchVisualRow kBuildingArchetypeToModel[20] = {
    /* 100 CityCenter   */ {{{36u,1.00f},{36u,1.00f},{36u,1.00f},{37u,1.00f},{37u,1.00f},{38u,1.00f},{38u,1.00f},{38u,1.00f}}},
    /* 101 Farm         */ {{{40u,1.00f},{40u,1.00f},{40u,1.00f},{79u,1.00f},{79u,1.00f},{80u,1.00f},{80u,1.00f},{80u,1.00f}}},
    /* 102 LumberCamp   */ {{{41u,1.00f},{41u,1.00f},{41u,1.00f},{41u,1.00f},{41u,1.00f},{41u,1.00f},{41u,1.00f},{41u,1.00f}}},
    /* 103 Mine         */ {{{42u,1.00f},{42u,1.00f},{42u,1.00f},{42u,1.00f},{42u,1.00f},{42u,1.00f},{42u,1.00f},{42u,1.00f}}},
    /* 104 OilWell      */ {{{53u,1.00f},{53u,1.00f},{53u,1.00f},{53u,1.00f},{53u,1.00f},{53u,1.00f},{53u,1.00f},{53u,1.00f}}},
    /* 105 Market       */ {{{43u,1.00f},{43u,1.00f},{43u,1.00f},{73u,1.00f},{73u,1.00f},{74u,1.00f},{74u,1.00f},{74u,1.00f}}},
    /* 106 University   */ {{{48u,1.00f},{48u,1.00f},{48u,1.00f},{75u,1.00f},{75u,1.00f},{76u,1.00f},{76u,1.00f},{76u,1.00f}}},
    /* 107 Barracks     */ {{{44u,1.00f},{44u,1.00f},{44u,1.00f},{71u,1.00f},{71u,1.00f},{72u,1.00f},{72u,1.00f},{72u,1.00f}}},
    /* 108 ArmorFactory */ {{{45u,1.00f},{45u,1.00f},{45u,1.00f},{45u,1.00f},{45u,1.00f},{45u,1.00f},{45u,1.00f},{45u,1.00f}}},
    /* 109 Airbase      */ {{{46u,1.00f},{46u,1.00f},{46u,1.00f},{46u,1.00f},{46u,1.00f},{46u,1.00f},{46u,1.00f},{46u,1.00f}}},
    /* 110 Fort/Tower   */ {{{49u,1.00f},{49u,1.00f},{49u,1.00f},{77u,1.00f},{77u,1.00f},{78u,1.00f},{78u,1.00f},{78u,1.00f}}},
    /* 111 MissileSilo  */ {{{52u,1.00f},{52u,1.00f},{52u,1.00f},{52u,1.00f},{52u,1.00f},{52u,1.00f},{52u,1.00f},{52u,1.00f}}},
    /* 112 Senate       */ {{{MODEL_ID_SENATE,1.05f},{MODEL_ID_SENATE,1.05f},{MODEL_ID_SENATE,1.05f},{MODEL_ID_SENATE,1.05f},{MODEL_ID_SENATE,1.05f},{MODEL_ID_SENATE,1.05f},{MODEL_ID_SENATE,1.05f},{MODEL_ID_SENATE,1.05f}}},
    /* 113 Wonder (dyn) */ {{{MODEL_ID_WONDER_BASE,1.05f},{MODEL_ID_WONDER_BASE,1.05f},{MODEL_ID_WONDER_BASE,1.05f},{MODEL_ID_WONDER_BASE,1.05f},{MODEL_ID_WONDER_BASE,1.05f},{MODEL_ID_WONDER_BASE,1.05f},{MODEL_ID_WONDER_BASE,1.05f},{MODEL_ID_WONDER_BASE,1.05f}}},
    /* 114 Dock         */ {{{47u,1.05f},{47u,1.05f},{47u,1.05f},{83u,1.05f},{83u,1.05f},{84u,1.05f},{84u,1.05f},{84u,1.05f}}},
    /* 115 Granary      */ {{{40u,1.15f},{40u,1.15f},{40u,1.15f},{40u,1.15f},{40u,1.15f},{80u,1.15f},{80u,1.15f},{80u,1.15f}}},
    /* 116 LumberMill   */ {{{41u,1.20f},{41u,1.20f},{41u,1.20f},{41u,1.20f},{41u,1.20f},{41u,1.20f},{41u,1.20f},{41u,1.20f}}},
    /* 117 Smelter      */ {{{42u,1.20f},{42u,1.20f},{42u,1.20f},{42u,1.20f},{42u,1.20f},{42u,1.20f},{42u,1.20f},{42u,1.20f}}},
    /* 118 Temple       */ {{{MODEL_ID_SENATE,0.90f},{MODEL_ID_SENATE,0.90f},{MODEL_ID_SENATE,0.90f},{MODEL_ID_SENATE,0.90f},{MODEL_ID_SENATE,0.90f},{MODEL_ID_SENATE,0.90f},{MODEL_ID_SENATE,0.90f},{MODEL_ID_SENATE,0.90f}}},
    /* 119 Refinery     */ {{{53u,1.25f},{53u,1.25f},{53u,1.25f},{53u,1.25f},{53u,1.25f},{53u,1.25f},{53u,1.25f},{53u,1.25f}}},
};
} // namespace

VisualModelMapping map_archetype_era_visual(u32 arch, u8 owner_age, u8 wonder_variant) noexcept {
    const u8 a = (owner_age < 8u) ? owner_age : 7u;
    if (arch < 22u) return kUnitArchetypeToModel[arch].by_age[a];
    if (arch == 113u) return { MODEL_ID_WONDER_BASE + (static_cast<u32>(wonder_variant) % 7u), 1.05f };
    if (arch >= 100u && arch < 120u) return kBuildingArchetypeToModel[arch - 100u].by_age[a];
    return { (arch < CATALOG_MODEL_COUNT) ? arch : 4u, 1.00f };
}

const char* era_unit_name(u16 archetype_id, u8 age) noexcept {
    const u8 a = (age < 8u) ? age : 7u;
    switch (archetype_id) {
        case ARCHETYPE_INFANTRY: {
            static constexpr const char* N[8] = {
                "HOPLITE", "PHALANX", "PIKEMAN", "MUSKETEER",
                "FUSILIER", "RIFLEMAN", "ASSAULT INF", "EXO-INFANTRY"
            };
            return N[a];
        }
        case ARCHETYPE_CAVALRY: {
            static constexpr const char* N[8] = {
                "CHARIOT", "HORSEMAN", "KNIGHT", "CUIRASSIER",
                "LIGHT TANK", "BATTLE TANK", "MAIN BATTLE TANK", "FUTURE UGV"
            };
            return N[a];
        }
        case ARCHETYPE_MBT: {
            static constexpr const char* N[8] = {
                "CATAPULT", "TREBUCHET", "BOMBARD", "CANNON",
                "FIELD ARTY", "HOWITZER", "SP ARTILLERY", "HIMARS ROCKET"
            };
            return N[a];
        }
        case ARCHETYPE_SHORAD:        return (a >= 6u) ? "SAM BATTERY" : "FLAK HALFTRACK";
        case ARCHETYPE_UCAV:          return (a >= 7u) ? "ATTACK HELO" : ((a >= 6u) ? "LOYAL UCAV" : "BIPLANE");
        case ARCHETYPE_FPV:           return "FPV DRONE SWARM";
        case ARCHETYPE_SUPPLY_WAGON:  return (a >= 5u) ? "SUPPLY TRUCK" : "SUPPLY WAGON";
        case ARCHETYPE_FIGHTER: {
            static constexpr const char* N[8] = {
                "BIPLANE", "BIPLANE", "BIPLANE", "BIPLANE",
                "BIPLANE", "FIGHTER PROP", "JET FIGHTER", "STEALTH 6G"
            };
            return N[a];
        }
        case ARCHETYPE_CITIZEN:       return "CITIZEN";
        case ARCHETYPE_CARAVAN:       return (a >= 4u) ? "SUPPLY CONVOY" : "TRADE CARAVAN";
        case ARCHETYPE_GENERAL:       return "GENERAL";
        case ARCHETYPE_PATRIOT:       return "PATRIOT";
        case ARCHETYPE_SPY:           return "SPY";
        case ARCHETYPE_SCOUT:         return (a >= 7u) ? "DRONE SCOUT" : ((a >= 5u) ? "RECON APC" : ((a >= 3u) ? "OUTRIDER" : "SCOUT"));
        case ARCHETYPE_WARSHIP: {
            static constexpr const char* N[8] = {
                "GALLEY", "TRIREME", "CARAVEL", "GALLEON",
                "IRONCLAD", "DREADNOUGHT", "DESTROYER", "SUPERCARRIER"
            };
            return N[a];
        }
        case ARCHETYPE_SUBMARINE:     return (a >= 7u) ? "NUCLEAR SUB" : "SUBMARINE";
        case ARCHETYPE_BOMBER:        return (a >= 6u) ? "STEALTH BOMBER" : "HEAVY BOMBER";
        case ARCHETYPE_UNIQUE:        return (a >= 7u) ? "CYBER GUARD" : ((a >= 5u) ? "ELITE IFV" : ((a >= 3u) ? "ROYAL GUARD" : "ELITE LEGION"));
        case ARCHETYPE_MERCHANT:      return "MERCHANT";
        case ARCHETYPE_FISHING_BOAT:  return (a >= 5u) ? "TRAWLER" : "FISHING BOAT";
        case ARCHETYPE_NAVAL_TRANSPORT: return (a >= 5u) ? "LANDING CRAFT" : "TRANSPORT SHIP";
        case ARCHETYPE_SCHOLAR:       return "SCHOLAR";
        default:                      return "UNIT";
    }
}

const char* nation_unit_name(u16 archetype_id, u8 age, u8 nation_id) noexcept {
    if (archetype_id == ARCHETYPE_UNIQUE) {
        return get_nation_unique_unit_spec(nation_id).name;
    }
    return era_unit_name(archetype_id, age);
}

const char* weather_display_name(u8 weather_type) noexcept {
    switch (static_cast<WeatherType>(weather_type)) {
        case WeatherType::Rainstorm: return "RAIN";
        case WeatherType::Blizzard:  return "BLIZZARD";
        case WeatherType::Fog:       return "FOG";
        case WeatherType::Clear:
        default:                     return "CLEAR";
    }
}

const char* day_phase_label(u8 day_phase) noexcept {
    if (day_phase >= 200u || day_phase < 32u) return "NIGHT";
    if (day_phase < 64u)  return "DAWN";
    if (day_phase < 168u) return "DAY";
    return "DUSK";
}

const char* era_building_name(BuildingType type, u8 age) noexcept {
    const u8 a = (age < 8u) ? age : 7u;
    switch (type) {
        case BuildingType::CityCenter:   return (a >= 6u) ? "METROPOLIS" : ((a >= 3u) ? "CITY CENTER" : "SETTLEMENT");
        case BuildingType::Farm:         return (a >= 5u) ? "AGRI-FARM" : "FARM";
        case BuildingType::LumberCamp:   return "WOODCUTTER CAMP";
        case BuildingType::Mine:         return (a >= 5u) ? "INDUSTRIAL MINE" : "MINE";
        case BuildingType::OilWell:      return "OIL WELL";
        case BuildingType::Market:       return (a >= 6u) ? "TRADE EXCHANGE" : "MARKET";
        case BuildingType::University:   return (a >= 3u) ? "UNIVERSITY" : "LIBRARY";
        case BuildingType::Barracks:     return (a >= 5u) ? "MILITARY BASE" : "BARRACKS";
        case BuildingType::ArmorFactory: return (a >= 5u) ? "AUTO PLANT" : ((a >= 3u) ? "SIEGE FACTORY" : "STABLE");
        case BuildingType::Airbase:      return "AIRBASE";
        case BuildingType::Fort:         return (a >= 6u) ? "FORTRESS" : ((a >= 3u) ? "KEEP" : "FORT");
        case BuildingType::MissileSilo:  return "MISSILE SILO";
        case BuildingType::Senate:       return "SENATE";
        case BuildingType::Wonder:       return "NATIONAL WONDER";
        case BuildingType::Dock:         return (a >= 5u) ? "NAVAL YARD" : "DOCK";
        case BuildingType::Granary:      return "GRANARY";
        case BuildingType::LumberMill:   return "LUMBER MILL";
        case BuildingType::Smelter:      return "SMELTER";
        case BuildingType::Temple:       return "TEMPLE";
        case BuildingType::Refinery:     return "REFINERY";
        default:                         return "BUILDING";
    }
}

u32 SimBridge::emit_construction_scaffolding(
    const RenderSnapshot& snap,
    render::EntityInstance* out_scaffolds,
    u32 max_out) noexcept
{
    if (!out_scaffolds || max_out == 0u) return 0u;
    u32 written = 0u;
    for (u32 bi = 0u; bi < snap.building_count && written < max_out; ++bi) {
        const RenderBuildingInfo& b = snap.buildings[bi];
        if (b.completed != 0u || b.progress >= 0.999f) continue;
        const float prog = std::clamp(b.progress, 0.05f, 0.99f);
        render::EntityInstance inst{};
        inst.pos_prev[0] = inst.pos_curr[0] = b.x;
        inst.pos_prev[1] = inst.pos_curr[1] = 0.0f;
        inst.pos_prev[2] = inst.pos_curr[2] = b.z;
        inst.yaw_prev    = inst.yaw_curr    = 0.0f;
        const float base_s = (b.type_id == 0u || b.type_id == 13u) ? 1.35f : 0.95f;
        inst.scale       = base_s * (0.45f + 0.55f * prog);
        inst.ids         = render::entity_pack_ids(MODEL_ID_SCAFFOLD, static_cast<u32>(b.player_id) & 0x0Fu, 0u);
        inst.clip        = 0u;
        inst.anim_t      = 0.0f;
        inst.hp          = prog;
        out_scaffolds[written++] = inst;
    }
    return written;
}

Result<void> SimBridge::init(MemoryArena& bridge_arena) noexcept {
    buffers_[0]    = bridge_arena.alloc<RenderSnapshot>(1u);
    buffers_[1]    = bridge_arena.alloc<RenderSnapshot>(1u);
    anim_tracks_   = bridge_arena.alloc<EntityAnimTrack>(MAX_ENTITIES);
    prev_slots_[0] = bridge_arena.alloc<u32>(MAX_ENTITIES);
    prev_slots_[1] = bridge_arena.alloc<u32>(MAX_ENTITIES);
    corpses_       = bridge_arena.alloc<DyingCorpse>(BRIDGE_MAX_DYING_CORPSES);
    if (!buffers_[0] || !buffers_[1] || !anim_tracks_ || !prev_slots_[0] || !prev_slots_[1] || !corpses_) {
        buffers_[0]    = nullptr;
        buffers_[1]    = nullptr;
        anim_tracks_   = nullptr;
        prev_slots_[0] = nullptr;
        prev_slots_[1] = nullptr;
        corpses_       = nullptr;
        return Result<void>::err(ErrorCode::OutOfMemory);
    }

    std::memset(static_cast<void*>(buffers_[0]), 0, sizeof(RenderSnapshot));
    std::memset(static_cast<void*>(buffers_[1]), 0, sizeof(RenderSnapshot));
    std::memset(static_cast<void*>(anim_tracks_), 0, sizeof(EntityAnimTrack) * MAX_ENTITIES);
    std::memset(static_cast<void*>(prev_slots_[0]), 0, sizeof(u32) * MAX_ENTITIES);
    std::memset(static_cast<void*>(prev_slots_[1]), 0, sizeof(u32) * MAX_ENTITIES);
    std::memset(static_cast<void*>(corpses_), 0, sizeof(DyingCorpse) * BRIDGE_MAX_DYING_CORPSES);
    prev_slot_count_     = 0u;
    prev_slot_buf_       = 0u;
    extract_epoch_       = 0u;
    corpse_cursor_       = 0u;
    active_corpse_count_ = 0u;
    pending_events_.clear();
    front_idx_.store(0u, std::memory_order_release);
    publish_count_.store(0u, std::memory_order_release);
    return Result<void>::ok();
}

bool SimBridge::emit_event(const SimEvent& ev) noexcept {
    return pending_events_.push(ev);
}

u32 SimBridge::copy_dying_corpses(DyingCorpse* out, u32 max_out) const noexcept {
    if (!out || max_out == 0u || !corpses_) return 0u;
    u32 n = 0u;
    for (u32 i = 0u; i < BRIDGE_MAX_DYING_CORPSES && n < max_out; ++i) {
        if (corpses_[i].active != 0u) {
            out[n++] = corpses_[i];
        }
    }
    return n;
}

void SimBridge::extract_and_publish(
    const SimState& sim,
    const SelectionSet* selection,
    u64 state_hash) noexcept
{
    if (!is_initialized()) return;

    const u32 cur_front = front_idx_.load(std::memory_order_acquire);
    const u32 back_idx  = cur_front ^ 1u;
    RenderSnapshot& dst = *buffers_[back_idx];

    const EntityStore& es = sim.entities;
    const u32 count = (es.active_count <= MAX_ENTITIES) ? es.active_count : MAX_ENTITIES;

    ++extract_epoch_;
    const u64 epoch = extract_epoch_;

    dst.tick            = sim.current_tick;
    dst.entity_count    = count;
    dst.total_spawned   = sim.total_spawned;
    dst.total_destroyed = sim.total_destroyed;
    dst.state_hash      = state_hash;

    std::memset(dst.player_gatherers, 0, sizeof(dst.player_gatherers));
    std::memset(dst.player_idle_citizens, 0, sizeof(dst.player_idle_citizens));

    u64 selected_bits[MAX_ENTITIES / 64u]{};
    const bool has_selection = (selection != nullptr && selection->count > 0u);
    if (has_selection) {
        const u32 sc = (selection->count <= BRIDGE_MAX_SELECTION) ? selection->count : BRIDGE_MAX_SELECTION;
        for (u32 si = 0u; si < sc; ++si) {
            const EntityHandle sh = selection->handles[si];
            if (!sh.is_null() && sh.slot() < MAX_ENTITIES) {
                selected_bits[sh.slot() >> 6u] |= (1ull << (sh.slot() & 63u));
            }
        }
    }

    u32* const prev_handles = prev_slots_[prev_slot_buf_];
    u32* const curr_handles = prev_slots_[prev_slot_buf_ ^ 1u];

    u32 selected_count    = 0u;
    u32 spawned_ev_count  = 0u;
    u32 destroyed_ev_cnt  = 0u;

    auto emit_death = [&](EntityAnimTrack& track) noexcept {
        track.active = 0u;
        if (track.archetype_id < 100u && corpses_) {
            DyingCorpse& dc = corpses_[corpse_cursor_ % BRIDGE_MAX_DYING_CORPSES];
            corpse_cursor_  = (corpse_cursor_ + 1u) % BRIDGE_MAX_DYING_CORPSES;
            dc.active       = 1u;
            dc.death_tick   = sim.current_tick;
            dc.archetype_id = track.archetype_id;
            dc.player_id    = track.player_id;
            dc.instance     = render::EntityInstance{};
            dc.instance.pos_prev[0] = dc.instance.pos_curr[0] = track.last_pos[0];
            dc.instance.pos_prev[1] = dc.instance.pos_curr[1] = track.last_pos[1];
            dc.instance.pos_prev[2] = dc.instance.pos_curr[2] = track.last_pos[2];
            dc.instance.yaw_prev = dc.instance.yaw_curr = track.last_yaw;
            dc.instance.scale = track.last_scale; dc.instance.ids = track.last_ids;
            dc.instance.clip = 3u; dc.instance.anim_t = 0.0f; dc.instance.hp = 0.0f;
        }
        if (destroyed_ev_cnt < 6u) {
            SimEvent dev{};
            dev.tick = sim.current_tick; dev.type = SimEventType::UnitDestroyed; dev.player_id = track.player_id;
            dev.pos[0] = track.last_pos[0]; dev.pos[1] = track.last_pos[1]; dev.pos[2] = track.last_pos[2];
            dev.magnitude = (track.archetype_id >= 100u) ? 2.5f : 1.0f;
            (void)pending_events_.push(dev); ++destroyed_ev_cnt;
        }
    };

    for (u32 d = 0u; d < count; ++d) {
        render::EntityInstance& out = dst.entities[d];
        const EntityHandle h = es.handle[d];
        dst.entity_handles[d] = h;

        // Positions (Q16.16 -> float meters, bridge-exclusive)
        out.pos_prev[0] = fx32_to_f32(es.prev_pos[d].x);
        out.pos_prev[1] = fx32_to_f32(es.prev_pos[d].y);
        out.pos_prev[2] = fx32_to_f32(es.prev_pos[d].z);
        out.yaw_prev    = angle16_to_rad(es.prev_heading[d]);

        out.pos_curr[0] = fx32_to_f32(es.curr_pos[d].x);
        out.pos_curr[1] = fx32_to_f32(es.curr_pos[d].y);
        out.pos_curr[2] = fx32_to_f32(es.curr_pos[d].z);
        out.yaw_curr    = angle16_to_rad(es.curr_heading[d]);

        const u32 eflags = es.flags[d];
        u32 render_flags = 0u;
        const u32 slot = h.slot();
        const u16 gen  = h.generation();
        if (has_selection && slot < MAX_ENTITIES &&
            ((selected_bits[slot >> 6u] & (1ull << (slot & 63u))) != 0u) &&
            selection->contains(h)) {
            render_flags |= render::FLAG_SELECTED;
            ++selected_count;
        }
        if ((eflags & EntityFlags::HitFlash) != 0u) {
            render_flags |= render::FLAG_HIT_FLASH;
        }
        if ((eflags & EntityFlags::HighGround) != 0u) {
            render_flags |= render::FLAG_HIGH_GROUND;
        }
        if ((eflags & EntityFlags::CraterCover) != 0u) {
            render_flags |= render::FLAG_CRATER_COVER;
        }
        if ((eflags & EntityFlags::Entrenched) != 0u) {
            render_flags |= render::FLAG_ENTRENCHED;
        }
        if ((eflags & EntityFlags::ArmedMilitia) != 0u) {
            render_flags |= render::FLAG_ARMED_MILITIA;
        }
        if ((eflags & EntityFlags::StealthActive) != 0u) {
            render_flags |= render::FLAG_CLOAKED;
        }

        const u32 model_id = static_cast<u32>(es.archetype_id[d]) % render::MAX_MODELS;
        const u32 owner_id = static_cast<u32>(es.player_id[d]) & 0x0Fu;
        out.ids = render::entity_pack_ids(model_id, owner_id, render_flags);

        // Map simulation flags to VAT clip index (0=Idle, 1=Move, 2=Attack/Gather, 3=Die)
        u32 clip = 0u;
        if ((eflags & EntityFlags::PendingDestroy) != 0u) {
            clip = 3u;
        } else if ((eflags & (EntityFlags::Attacking | EntityFlags::Gathering)) != 0u) {
            clip = 2u;
        } else if ((eflags & EntityFlags::Moving) != 0u) {
            clip = 1u;
        }
        out.clip = clip;

        const float r_m = fx32_to_f32(es.radius[d]);
        out.scale = (r_m > 0.1f) ? r_m : 1.0f;

        if (es.max_hp[d] > 0) {
            const float ratio = static_cast<float>(es.hp[d]) / static_cast<float>(es.max_hp[d]);
            out.hp = std::clamp(ratio, 0.0f, 1.0f);
        } else {
            out.hp = 0.0f;
        }

        // Sprint 4: Bridge-side per-entity VAT clip transition tracking with generational identity.
        // Resets anim_t cleanly to 0.0f on every Idle -> Move -> Attack -> Die transition.
        if (curr_handles) curr_handles[d] = h.raw;
        if (anim_tracks_ && slot < MAX_ENTITIES) {
            EntityAnimTrack& tr = anim_tracks_[slot];
            if (tr.active == 0u || tr.generation != gen) {
                if (tr.active != 0u) emit_death(tr);
                tr.active          = 1u;
                tr.generation      = gen;
                tr.prev_clip       = static_cast<u8>(clip);
                tr.clip_start_tick = sim.current_tick;
                // Emit throttled UnitSpawned cue for newly trained/spawned units after initial frame
                if (epoch > 1u && spawned_ev_count < 4u && es.archetype_id[d] < 100u) {
                    SimEvent sev{};
                    sev.tick      = sim.current_tick;
                    sev.pos[0]    = out.pos_curr[0];
                    sev.pos[1]    = out.pos_curr[1];
                    sev.pos[2]    = out.pos_curr[2];
                    sev.type      = SimEventType::UnitSpawned;
                    sev.player_id = es.player_id[d];
                    sev.magnitude = 1.0f;
                    (void)pending_events_.push(sev);
                    ++spawned_ev_count;
                }
            } else if (tr.prev_clip != static_cast<u8>(clip)) {
                tr.prev_clip       = static_cast<u8>(clip);
                tr.clip_start_tick = sim.current_tick;
            }
            const u64 elapsed = (sim.current_tick >= tr.clip_start_tick)
                              ? (sim.current_tick - tr.clip_start_tick) : 0u;
            const float phase_off = (clip <= 1u) ? (static_cast<float>((slot * 37u) % 23u) * 0.047f) : 0.0f;
            out.anim_t = static_cast<float>(elapsed) * static_cast<float>(BRIDGE_SIM_TICK_DT_S) + phase_off;

            tr.last_seen_epoch = epoch;
            tr.last_pos[0]     = out.pos_curr[0];
            tr.last_pos[1]     = out.pos_curr[1];
            tr.last_pos[2]     = out.pos_curr[2];
            tr.last_yaw        = out.yaw_curr;
            tr.last_scale      = out.scale;
            tr.last_ids        = render::entity_pack_ids(model_id, owner_id, 0u);
            tr.archetype_id    = es.archetype_id[d];
            tr.player_id       = es.player_id[d];
        } else {
            out.anim_t = static_cast<float>(es.anim_state_ticks[d]) * static_cast<float>(BRIDGE_SIM_TICK_DT_S);
        }

        out.tint = 0u;
        out.r0   = 0u;
        out.r1   = 0u;

        if ((eflags & EntityFlags::Alive) != 0u && es.player_id[d] < MAX_PLAYERS) {
            const u8 epid = es.player_id[d];
            if (es.archetype_id[d] == ARCHETYPE_CARAVAN || es.archetype_id[d] == ARCHETYPE_MERCHANT) {
                dst.player_gatherers[epid][4]++;
            } else if (es.archetype_id[d] == ARCHETYPE_FISHING_BOAT) {
                dst.player_gatherers[epid][0]++;
            } else if (es.archetype_id[d] == ARCHETYPE_CITIZEN) {
                if (es.current_order[d] == static_cast<u8>(OrderType::Idle) &&
                    (eflags & (EntityFlags::Garrisoned | EntityFlags::Gathering)) == 0u) {
                    dst.player_idle_citizens[epid]++;
                } else if ((eflags & EntityFlags::Gathering) != 0u) {
                    dst.player_gatherers[epid][1]++;
                }
            }
        }
    }

    // Detect entities that vanished since the previous extract (swept after PendingDestroy)
    // and spawn a dying corpse playing the full 12-frame Die fall animation + UnitDestroyed SFX.
    if (anim_tracks_ && prev_handles && curr_handles && corpses_) {
        for (u32 i = 0u; i < prev_slot_count_; ++i) {
            const EntityHandle prev_h{ prev_handles[i] };
            const u32 slot = prev_h.slot();
            if (slot >= MAX_ENTITIES) continue;
            EntityAnimTrack& tr = anim_tracks_[slot];
            if (tr.active != 0u && tr.generation == prev_h.generation() && tr.last_seen_epoch != epoch) {
                emit_death(tr);
            }
        }

        // Swap prev_slots_ double buffer to current frame's packed handles
        prev_slot_count_ = count;
        prev_slot_buf_  ^= 1u;

        // Advance active dying corpses and expire after BRIDGE_CORPSE_DURATION_TICKS
        u32 alive_corpses = 0u;
        for (u32 i = 0u; i < BRIDGE_MAX_DYING_CORPSES; ++i) {
            DyingCorpse& c = corpses_[i];
            if (c.active == 0u) continue;
            const u64 age = (sim.current_tick >= c.death_tick) ? (sim.current_tick - c.death_tick) : 0u;
            if (age >= BRIDGE_CORPSE_DURATION_TICKS) {
                c.active = 0u;
                continue;
            }
            c.instance.clip   = 3u;
            c.instance.anim_t = static_cast<float>(age) * static_cast<float>(BRIDGE_SIM_TICK_DT_S);
            ++alive_corpses;
        }
        active_corpse_count_ = alive_corpses;
    }

    dst.selected_count = selected_count;

    // Gate 19: Mirror 512x512 territory_owner grid & 8-player economy HUD stats
    std::memcpy(dst.territory_owner, sim.territory_owner, BRIDGE_OVERLAY_CELLS);
    // Gate 23: Unpack observer player 0 Fog-of-War bitmask into 0/128/255 overlay
    for (u32 c = 0u; c < BRIDGE_OVERLAY_CELLS; ++c) {
        if ((sim.fow.visible_mask[c] & 1u) != 0u) {
            dst.fog_vis[c] = 255u;
        } else if ((sim.fow.explored_mask[c] & 1u) != 0u) {
            dst.fog_vis[c] = 128u;
        } else {
            dst.fog_vis[c] = 0u;
        }
    }
    dst.armageddon_clock = sim.strategic.armageddon_clock;
    dst.match_over       = sim.strategic.match_over;
    dst.winner_player_id = sim.strategic.winner_player_id;

    // Phase A: Mirror active projectiles into RenderSnapshot
    const u32 pcount = (sim.projectiles.active_count <= BRIDGE_MAX_PROJECTILES)
                     ? sim.projectiles.active_count : BRIDGE_MAX_PROJECTILES;
    dst.projectile_count = pcount;
    for (u32 i = 0u; i < pcount; ++i) {
        RenderProjectile& rp = dst.projectiles[i];
        const float cx = fx32_to_f32(sim.projectiles.pos[i].x);
        const float cy = fx32_to_f32(sim.projectiles.pos[i].y);
        const float cz = fx32_to_f32(sim.projectiles.pos[i].z);
        const float vx = fx32_to_f32(sim.projectiles.vel[i].x);
        const float vy = fx32_to_f32(sim.projectiles.vel[i].y);
        const float vz = fx32_to_f32(sim.projectiles.vel[i].z);
        rp.pos_curr[0] = cx; rp.pos_curr[1] = cy; rp.pos_curr[2] = cz;
        rp.pos_prev[0] = cx - vx * 0.05f;
        rp.pos_prev[1] = cy - vy * 0.05f;
        rp.pos_prev[2] = cz - vz * 0.05f;
        rp.kind        = sim.projectiles.kind[i];
        rp.player_id   = sim.projectiles.player_id[i];
        rp.pad         = 0u;
    }

    // Phase C+D: Mirror resource nodes & building status
    const u32 rnc = (sim.resource_nodes.active_count <= BRIDGE_MAX_RESOURCE_NODES)
                  ? sim.resource_nodes.active_count : BRIDGE_MAX_RESOURCE_NODES;
    dst.resource_node_count = rnc;
    for (u32 i = 0u; i < rnc; ++i) {
        RenderResourceNode& rn = dst.resource_nodes[i];
        rn.x       = fx32_to_f32(sim.resource_nodes.pos_xz[i].x);
        rn.z       = fx32_to_f32(sim.resource_nodes.pos_xz[i].z);
        rn.kind    = sim.resource_nodes.kind[i];
        rn.claimed = sim.resource_nodes.claimed[i];
        rn.amount  = sim.resource_nodes.amount_remaining[i];
    }

    const u32 bc = (sim.buildings.active_count <= BRIDGE_MAX_BUILDINGS)
                 ? sim.buildings.active_count : BRIDGE_MAX_BUILDINGS;
    dst.building_count = bc;
    for (u32 i = 0u; i < bc; ++i) {
        RenderBuildingInfo& bi = dst.buildings[i];
        bi.mirror_handle  = sim.buildings.mirror_entity[i];
        bi.x              = fx32_to_f32(sim.buildings.pos[i].x);
        bi.z              = fx32_to_f32(sim.buildings.pos[i].z);
        bi.rally_x        = fx32_to_f32(sim.buildings.rally_point_xz[i].x);
        bi.rally_z        = fx32_to_f32(sim.buildings.rally_point_xz[i].z);
        const u16 tot     = sim.buildings.build_total_ticks[i];
        bi.progress       = (sim.buildings.completed[i] != 0u || tot == 0u)
                          ? 1.0f
                          : std::clamp(static_cast<float>(sim.buildings.build_progress_ticks[i]) / static_cast<float>(tot), 0.0f, 1.0f);
        bi.train_queue_count = sim.buildings.train_queue_count[i];
        bi.train_arch        = (bi.train_queue_count > 0u) ? static_cast<u8>(sim.buildings.train_queue[i][0]) : 0u;
        if (bi.train_queue_count > 0u) {
            const u16 t_tot = resolve_unit_train_spec(sim.buildings.train_queue[i][0], game_db_).train_ticks;
            const u16 t_rem = sim.buildings.train_ticks_left[i];
            bi.train_progress = (t_tot > 0u && t_rem <= t_tot)
                              ? std::clamp(1.0f - static_cast<float>(t_rem) / static_cast<float>(t_tot), 0.0f, 1.0f)
                              : 0.0f;
        } else {
            bi.train_progress = 0.0f;
        }
        bi.hp             = static_cast<u16>(std::clamp(sim.buildings.hp[i], 0, 65535));
        bi.max_hp         = static_cast<u16>(std::clamp(sim.buildings.max_hp[i], 0, 65535));
        bi.player_id      = sim.buildings.player_id[i];
        bi.type_id        = static_cast<u8>(sim.buildings.type_id[i]);
        bi.garrison_count     = sim.buildings.garrison_count[i];
        bi.completed          = sim.buildings.completed[i];
        bi.wonder_type        = sim.buildings.wonder_type[i];
        bi.is_capital         = sim.buildings.is_capital[i];
        bi.assimilation_ticks = sim.buildings.assimilation_ticks[i];
        bi.city_tier          = sim.buildings.city_tier[i];
        bi.scholar_count      = sim.buildings.scholar_count[i];
    }
    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        const PlayerEconState& pe = sim.players[pid];
        for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
            dst.player_resources[pid][r]       = pe.stockpile.milli[r] / ECON_MILLI_UNIT;
            dst.player_income_pm[pid][r]       = pe.income_per_min.milli[r] / ECON_MILLI_UNIT;
            dst.player_commerce_cap_pm[pid][r] = pe.commerce_cap_per_min.milli[r] / ECON_MILLI_UNIT;
            dst.player_gatherers[pid][r]       = 0u;
        }
        dst.player_cities_owned[pid]      = pe.cities_owned;
        dst.player_city_limit[pid]        = compute_city_limit(sim.buildings, sim.techs[pid], static_cast<u8>(pid));
        dst.player_capital_countdown[pid] = pe.capital_countdown_ticks;
        dst.player_pop_used[pid]          = pe.population_used;
        dst.player_pop_cap[pid]         = pe.population_cap;
        dst.player_territory_cells[pid] = pe.territory_cells;
        dst.player_age[pid]               = pe.current_age;
        dst.player_tech_mask[pid]         = sim.techs[pid].unlocked_mask;
        dst.player_alive[pid]             = pe.alive;
        dst.player_government[pid]        = pe.government_type;
        dst.player_nation[pid]            = pe.nation_id;
        dst.player_town_alarm[pid]        = pe.town_alarm_active;
        dst.player_wonders[pid]           = pe.wonder_count;
        dst.player_wonder_points[pid]     = sim.buildings.player_wonder_points[pid];
        dst.player_patriot_respawn[pid]   = sim.buildings.patriot_respawn_sec[pid];
        dst.player_gov_mask[pid]          = sim.buildings.gov_tier_mask[pid];
        dst.player_rare_mask[pid]         = pe.rare_res_mask;
        dst.player_future_mask[pid]       = pe.future_tech_mask;
        dst.player_score[pid]             = pe.score_total;
        dst.player_under_attack_tick[pid] = pe.under_attack_tick;
        dst.player_under_attack_x[pid]    = pe.under_attack_x;
        dst.player_under_attack_z[pid]    = pe.under_attack_z;
        dst.diplomacy_row[pid]            = sim.strategic.diplomacy_row[pid];
        dst.player_idle_citizens[pid]     = 0u;
        for (u32 m = 0u; m < 4u; ++m) dst.player_market_price[pid][m] = pe.market_price[m];
    }
    dst.weather_type              = sim.battlefield.weather;
    dst.day_phase                 = sim.battlefield.day_phase;
    dst.crater_count              = sim.battlefield.crater_count;
    dst.victory_reason            = sim.strategic.victory_reason;
    dst.wonder_victory_player     = sim.strategic.wonder_victory_player;
    dst.wonder_countdown_ticks    = sim.strategic.wonder_countdown_ticks;
    for (u32 w = 0u; w < 16u; ++w) dst.wonder_owner[w] = sim.buildings.wonder_owner[w];
    dst.territory_leader          = sim.strategic.territory_leader;
    dst.territory_countdown_ticks = sim.strategic.territory_countdown_ticks;
    // Tally gatherers per resource (Buildings + University Scholars + Citizens + Caravans + Merchants)
    for (u32 b = 0u; b < sim.buildings.active_count; ++b) {
        if (sim.buildings.completed[b] == 0u) continue;
        const u8 bpid = sim.buildings.player_id[b];
        if (bpid >= MAX_PLAYERS) continue;
        const auto bt = static_cast<BuildingType>(sim.buildings.type_id[b]);
        if (bt == BuildingType::Farm) dst.player_gatherers[bpid][0]++;
        else if (bt == BuildingType::LumberCamp) dst.player_gatherers[bpid][1]++;
        else if (bt == BuildingType::Mine) dst.player_gatherers[bpid][2]++;
        else if (bt == BuildingType::OilWell) dst.player_gatherers[bpid][3]++;
        else if (bt == BuildingType::University) dst.player_gatherers[bpid][5] = static_cast<u16>(dst.player_gatherers[bpid][5] + sim.buildings.scholar_count[b]);
    }
    for (u32 d = 0u; d < es.active_count; ++d) {
        if ((es.flags[d] & EntityFlags::Alive) == 0u) continue;
        const u8 epid = es.player_id[d];
        if (epid >= MAX_PLAYERS) continue;
        if (es.archetype_id[d] == ARCHETYPE_CARAVAN || es.archetype_id[d] == ARCHETYPE_MERCHANT) {
            dst.player_gatherers[epid][4]++;
        } else if (es.archetype_id[d] == ARCHETYPE_FISHING_BOAT) {
            dst.player_gatherers[epid][0]++;
        } else if (es.archetype_id[d] == ARCHETYPE_CITIZEN) {
            if (es.current_order[d] == static_cast<u8>(OrderType::Idle) &&
                (es.flags[d] & (EntityFlags::Garrisoned | EntityFlags::Gathering)) == 0u) {
                dst.player_idle_citizens[epid]++;
            } else if ((es.flags[d] & EntityFlags::Gathering) != 0u) {
                dst.player_gatherers[epid][1]++;
            }
        }
    }

    // Transfer pending events into the published snapshot and reset pending ring
    dst.events.count   = pending_events_.count;
    dst.events.dropped = pending_events_.dropped;
    if (pending_events_.count > 0u) {
        std::memcpy(dst.events.events, pending_events_.events,
                    static_cast<usize>(pending_events_.count) * sizeof(SimEvent));
    }
    pending_events_.clear();

    // Atomic release publish: render thread now sees complete back buffer as front
    front_idx_.store(back_idx, std::memory_order_release);
    publish_count_.fetch_add(1u, std::memory_order_release);
}

Result<void> SimBridge::submit_command(SimWorld& world, const SimCommand& cmd) noexcept {
    if (cmd.player_id > GAIA_PLAYER_ID) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }
    return world.command_bus().enqueue(cmd);
}

u32 SimBridge::translate_events_to_vfx(
    const SimEventRing& ring,
    render::ParticleSpawn* out_spawns,
    u32 max_out) noexcept
{
    if (!out_spawns || max_out == 0u) return 0u;

    u32 written = 0u;
    const u32 n = (ring.count <= BRIDGE_MAX_EVENTS) ? ring.count : BRIDGE_MAX_EVENTS;

    for (u32 i = 0u; i < n && written < max_out; ++i) {
        const SimEvent& ev = ring.events[i];
        const float mag = (ev.magnitude > 0.1f) ? ev.magnitude : 1.0f;

        switch (ev.type) {
            case SimEventType::Explosion: {
                if (mag >= 5.0f) {
                    // Age VIII Nuclear Mushroom Cloud: incandescent core + towering mushroom cap + shockwave ring + fallout plume
                    out_spawns[written++] = render::make_particle_spawn(
                        ev.pos[0], ev.pos[1] + 4.0f, ev.pos[2],
                        0.0f, 12.0f, 0.0f,
                        4.8f,
                        5.5f, 2.2f, 0.45f, 1.0f,
                        8.0f, 38.0f,
                        0.4f, render::VFX_EFF_NUKE_MUSHROOM, 1u, 0u);
                    if (written < max_out) {
                        out_spawns[written++] = render::make_particle_spawn(
                            ev.pos[0], ev.pos[1] + 1.5f, ev.pos[2],
                            0.0f, 0.5f, 0.0f,
                            1.6f,
                            4.8f, 3.2f, 1.4f, 0.95f,
                            6.0f, 52.0f,
                            0.0f, render::VFX_EFF_SHOCKWAVE_RING, 1u, 0u);
                    }
                    if (written < max_out) {
                        out_spawns[written++] = render::make_particle_spawn(
                            ev.pos[0], ev.pos[1] + 2.0f, ev.pos[2],
                            0.0f, 8.5f, 0.0f,
                            2.4f,
                            6.0f, 2.6f, 0.5f, 1.0f,
                            5.0f, 24.0f,
                            -1.0f, render::VFX_EFF_FIRE_EXPLOSION, 1u, 0u);
                    }
                    if (written < max_out) {
                        out_spawns[written++] = render::make_particle_spawn(
                            ev.pos[0], ev.pos[1] + 10.0f, ev.pos[2],
                            0.0f, 7.0f, 0.0f,
                            6.2f,
                            0.24f, 0.22f, 0.20f, 0.92f,
                            10.0f, 44.0f,
                            0.3f, render::VFX_EFF_SMOKE_PUFF, 0u, 0u);
                    }
                } else {
                    // Bright additive fireburst core
                    out_spawns[written++] = render::make_particle_spawn(
                        ev.pos[0], ev.pos[1] + 0.5f, ev.pos[2],
                        0.0f, 3.0f, 0.0f,
                        0.65f,
                        4.0f * mag, 1.4f * mag, 0.25f * mag, 1.0f,
                        1.2f * mag, 4.0f * mag,
                        -2.0f, render::VFX_EFF_FIRE_EXPLOSION, 1u, 0u);
                    // Trailing dark smoke plume if room
                    if (written < max_out) {
                        out_spawns[written++] = render::make_particle_spawn(
                            ev.pos[0], ev.pos[1] + 1.0f, ev.pos[2],
                            0.0f, 2.2f, 0.0f,
                            1.8f,
                            0.22f, 0.20f, 0.18f, 0.85f,
                            1.5f * mag, 5.5f * mag,
                            0.4f, render::VFX_EFF_SMOKE_PUFF, 0u, 0u);
                    }
                    if (mag >= 2.5f && written < max_out) {
                        out_spawns[written++] = render::make_particle_spawn(
                            ev.pos[0], ev.pos[1] + 0.4f, ev.pos[2],
                            0.0f, 0.2f, 0.0f,
                            0.55f,
                            3.0f, 2.1f, 0.8f, 0.85f,
                            1.0f * mag, 6.0f * mag,
                            0.0f, render::VFX_EFF_SHOCKWAVE_RING, 1u, 0u);
                    }
                }
                break;
            }
            case SimEventType::WeaponFired: {
                const bool is_gun = (mag >= 1.6f);
                out_spawns[written++] = render::make_particle_spawn(
                    ev.pos[0], ev.pos[1] + (is_gun ? 0.0f : 0.85f), ev.pos[2], 0.0f, is_gun ? 0.4f : 0.85f, 0.0f, is_gun ? 0.18f : 1.05f,
                    is_gun ? 3.2f : 0.78f, is_gun ? 2.1f : 0.68f, is_gun ? 0.6f : 0.50f, is_gun ? 0.90f : 0.76f,
                    is_gun ? 0.5f * mag : 3.80f, is_gun ? 1.2f * mag : 7.80f,
                    0.0f, is_gun ? render::VFX_EFF_MUZZLE_FLASH : render::VFX_EFF_DUST_CLOUD, is_gun ? 1u : 0u, is_gun ? 1u : 0u);
                break;
            }
            case SimEventType::HitImpact: {
                const bool is_heavy = (mag >= 1.8f);
                out_spawns[written++] = render::make_particle_spawn(
                    ev.pos[0], ev.pos[1] + (is_heavy ? 0.2f : 0.95f), ev.pos[2], 0.0f, is_heavy ? 3.5f : 1.05f, 0.0f, is_heavy ? 0.45f : 1.25f,
                    is_heavy ? 2.6f : 0.80f, is_heavy ? 1.7f : 0.69f, is_heavy ? 0.6f : 0.52f, is_heavy ? 0.85f : 0.86f,
                    is_heavy ? 0.7f * mag : 4.40f, is_heavy ? 2.2f * mag : 9.00f,
                    is_heavy ? -6.0f : 0.12f, is_heavy ? render::VFX_EFF_SPARK_BURST : render::VFX_EFF_DUST_CLOUD, is_heavy ? 1u : 0u, 0u);
                break;
            }
            case SimEventType::CraterCreated: {
                // Ejected earth dust cloud + debris chunks
                out_spawns[written++] = render::make_particle_spawn(
                    ev.pos[0], ev.pos[1] + 0.6f, ev.pos[2],
                    0.0f, 4.0f, 0.0f,
                    1.4f,
                    0.42f, 0.36f, 0.28f, 0.82f,
                    1.8f * mag, 6.2f * mag,
                    -1.2f, render::VFX_EFF_DUST_CLOUD, 0u, 0u);
                if (written < max_out) {
                    out_spawns[written++] = render::make_particle_spawn(
                        ev.pos[0], ev.pos[1] + 1.0f, ev.pos[2],
                        0.0f, 7.5f, 0.0f,
                        0.95f,
                        0.32f, 0.28f, 0.24f, 0.90f,
                        0.9f * mag, 2.4f * mag,
                        -12.0f, render::VFX_EFF_DEBRIS_CHUNKS, 0u, 0u);
                }
                break;
            }
            case SimEventType::None:
            case SimEventType::UnitSpawned:
            case SimEventType::UnitDestroyed:
            case SimEventType::OrderAck:
            case SimEventType::AgeAdvanced:
            case SimEventType::AlertUnderAttack:
            case SimEventType::TownAlarm:
            case SimEventType::WonderBuilt:
            case SimEventType::DiplomacyChanged:
            case SimEventType::SpyAction:
                break;
        }
    }

    return written;
}

u32 SimBridge::emit_projectile_tracers(
    const RenderSnapshot& snap,
    render::ParticleSpawn* out_spawns,
    u32 max_out) noexcept
{
    if (!out_spawns || max_out == 0u) return 0u;
    u32 written = 0u;
    const u32 n = (snap.projectile_count <= BRIDGE_MAX_PROJECTILES) ? snap.projectile_count : BRIDGE_MAX_PROJECTILES;

    for (u32 i = 0u; i < n && written < max_out; ++i) {
        const RenderProjectile& rp = snap.projectiles[i];
        const auto kind = static_cast<ProjectileKind>(rp.kind);
        const u8 owner_age = (rp.player_id < MAX_PLAYERS) ? snap.player_age[rp.player_id] : 0u;
        const bool is_modern_missile = (kind == ProjectileKind::NuclearIcbm || kind == ProjectileKind::CruiseMissile ||
            (kind == ProjectileKind::Atgm && owner_age >= 6u));
        if (is_modern_missile) {
            // Rocket/missile bright exhaust + white contrail
            out_spawns[written++] = render::make_particle_spawn(
                rp.pos_curr[0], rp.pos_curr[1], rp.pos_curr[2],
                0.0f, 0.3f, 0.0f,
                0.45f,
                4.5f, 2.2f, 0.45f, 0.95f,
                0.55f, 1.45f,
                0.0f, render::VFX_EFF_FIRE_LOOP, 1u, 0u);
            if (written < max_out) {
                out_spawns[written++] = render::make_particle_spawn(
                    rp.pos_prev[0], rp.pos_prev[1], rp.pos_prev[2],
                    0.0f, 0.5f, 0.0f,
                    0.95f,
                    0.80f, 0.80f, 0.82f, 0.48f,
                    0.75f, 2.4f,
                    0.15f, render::VFX_EFF_SMOKE_PUFF, 0u, 0u);
            }
        } else {
            const float dx = rp.pos_curr[0] - rp.pos_prev[0], dz = rp.pos_curr[2] - rp.pos_prev[2];
            if (rp.pos_curr[1] < 1.0f || dx * dx + dz * dz < 0.04f) continue;
            const bool is_shell = (kind == ProjectileKind::TankShell || kind == ProjectileKind::Artillery);
            out_spawns[written++] = render::make_particle_spawn(
                rp.pos_curr[0], rp.pos_curr[1], rp.pos_curr[2], 0.0f, is_shell ? 0.18f : 0.01f, 0.0f, is_shell ? 0.06f : 0.02f,
                is_shell ? 0.52f : 0.32f, is_shell ? 0.48f : 0.28f, is_shell ? 0.42f : 0.22f,
                is_shell ? 0.04f : 0.004f, is_shell ? 0.10f : 0.015f, is_shell ? 0.22f : 0.02f,
                0.0f, render::VFX_EFF_SMOKE_PUFF, 0u, 0u);
        }
    }
    return written;
}

u32 SimBridge::emit_world_life_vfx(
    const RenderSnapshot& snap,
    float time_s,
    render::ParticleSpawn* out_spawns,
    u32 max_out) noexcept
{
    if (!out_spawns || max_out == 0u) return 0u;
    u32 written = 0u;

    // 1. Buildings: construction dust & sparks (incomplete), dark smoke & ember fire (HP < 50%)
    const u32 bc = (snap.building_count <= BRIDGE_MAX_BUILDINGS) ? snap.building_count : BRIDGE_MAX_BUILDINGS;
    for (u32 bi = 0u; bi < bc && written < max_out; ++bi) {
        const RenderBuildingInfo& b = snap.buildings[bi];
        const float phase = time_s * 3.0f + static_cast<float>(bi) * 1.37f;
        if (b.completed == 0u) {
            out_spawns[written++] = render::make_particle_spawn(
                b.x + std::sin(phase) * 3.2f, 1.2f, b.z + std::cos(phase * 0.85f) * 3.2f,
                0.0f, 1.7f, 0.0f, 0.90f, 0.72f, 0.65f, 0.52f, 0.48f, 1.0f, 2.9f, 0.1f, render::VFX_EFF_DUST_CLOUD, 0u, 0u);
            if (written < max_out && ((bi + static_cast<u32>(snap.tick)) & 1u) == 0u) {
                out_spawns[written++] = render::make_particle_spawn(
                    b.x + std::cos(phase * 1.4f) * 2.4f, 2.0f, b.z + std::sin(phase * 1.2f) * 2.4f,
                    0.0f, 3.2f, 0.0f, 0.32f, 3.8f, 2.4f, 0.7f, 0.95f, 0.35f, 0.85f, -7.5f, render::VFX_EFF_SPARK_BURST, 1u, 0u);
            }
        } else if (b.max_hp > 0u) {
            const float hpr = static_cast<float>(b.hp) / static_cast<float>(b.max_hp);
            if (hpr < 0.65f) {
                out_spawns[written++] = render::make_particle_spawn(
                    b.x + std::sin(phase * 0.7f) * 1.5f, 4.5f, b.z + std::cos(phase * 0.6f) * 1.5f,
                    0.35f, 2.8f, 0.20f, 1.55f, 0.16f, 0.16f, 0.18f, 0.72f, 1.3f, 4.2f, 0.25f, render::VFX_EFF_SMOKE_LOOP, 0u, 0u);
                if (written < max_out && (hpr < 0.35f || ((bi + static_cast<u32>(snap.tick)) & 1u) == 0u)) {
                    out_spawns[written++] = render::make_particle_spawn(
                        b.x + std::sin(time_s * 6.5f + static_cast<float>(bi)) * 2.1f, 3.0f,
                        b.z + std::cos(time_s * 5.8f + static_cast<float>(bi)) * 2.1f,
                        0.0f, 3.3f, 0.0f, 0.60f, 3.8f, 1.25f, 0.18f, 0.95f, 0.9f, 2.4f, -0.4f, render::VFX_EFF_FIRE_LOOP, 1u, 0u);
                }
            } else if (b.type_id == 0u || (b.type_id == 7u && (((bi + static_cast<u32>(snap.tick)) & 1u) == 0u))) {
                out_spawns[written++] = render::make_particle_spawn(
                    b.x + std::sin(phase * 0.3f) * 2.0f, (b.type_id == 0u) ? 18.5f : 13.0f, b.z + std::cos(phase * 0.3f) * 2.0f,
                    0.42f, 1.8f, 0.22f, 2.4f, 0.94f, 0.92f, 0.88f, 0.88f, 4.60f, 9.20f, 0.08f, render::VFX_EFF_SMOKE_LOOP, 0u, 0u);
            }
        }
    }

    // 2. Naval wakes & marching ground dust
    const u32 ec = (snap.entity_count <= MAX_ENTITIES) ? snap.entity_count : MAX_ENTITIES;
    for (u32 i = 0u; i < ec && written < max_out; ++i) {
        const render::EntityInstance& inst = snap.entities[i];
        const u32 arch = inst.model();
        if ((arch == ARCHETYPE_WARSHIP || arch == ARCHETYPE_SUBMARINE) && inst.clip == 1u) {
            out_spawns[written++] = render::make_particle_spawn(
                inst.pos_curr[0] - std::sin(inst.yaw_curr) * 3.0f, 0.25f, inst.pos_curr[2] - std::cos(inst.yaw_curr) * 3.0f,
                0.0f, 0.2f, 0.0f, 1.25f, 0.82f, 0.92f, 0.98f, 0.55f, 1.4f, 4.6f, 0.0f,
                render::VFX_EFF_DUST_CLOUD, 0u, static_cast<u8>(render::VFX_FLAG_OCEAN_FADE));
        } else if (inst.clip == 1u && ((i + static_cast<u32>(snap.tick)) % 4u) == 0u &&
                   (arch == ARCHETYPE_CAVALRY || arch == ARCHETYPE_INFANTRY || arch == ARCHETYPE_MBT)) {
            out_spawns[written++] = render::make_particle_spawn(
                inst.pos_curr[0] - std::sin(inst.yaw_curr) * 0.9f, 0.35f, inst.pos_curr[2] - std::cos(inst.yaw_curr) * 0.9f,
                0.0f, 0.45f, 0.0f, 0.76f, 0.67f, 0.50f, 0.48f, 0.54f, 2.40f, 4.80f, 0.0f, render::VFX_EFF_DUST_CLOUD, 0u, 0u);
        }
    }

    return written;
}

} // namespace ron::bridge
