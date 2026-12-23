#pragma once

#include "bridge/hud_audio.hpp"
#include "core/result.hpp"
#include "core/types.hpp"
#include <type_traits>

namespace ron::bridge {

inline constexpr u32 CTW_NUM_TERRITORIES     = 12u;
inline constexpr u32 CTW_VICTORY_TERRITORIES = 8u;
inline constexpr u32 CTW_MAGIC_CW26          = 0x36325743u; // 'CW26'

enum class CtwBonusCard : u8 {
    SupplyConvoy      = 0, // +400 Food & +400 Timber at match start
    MilitaryGarrison  = 1, // +300 Metal & +250 Food war chest
    GoldenAge         = 2, // +1 Starting Age advantage
    ScholarlyAcademy  = 3, // +350 Knowledge burst
    TradeEmpire       = 4, // +500 Wealth & +200 Timber
    FortifiedFrontier = 5, // +350 Timber & +350 Metal
    Count             = 6
};

struct CtwTerritorySpec {
    u8          id;
    u8          native_nation; // 0..11 NationId
    u8          map_type;      // 0=Continent, 1=Highlands, 2=Islands, 3=Mediterranean
    u8          bonus_card;    // CtwBonusCard
    u16         adj_mask;      // Bitmask of adjacent territory IDs (symmetric)
    float       map_x;         // Normalized strategic map X [0.06..0.94]
    float       map_y;         // Normalized strategic map Y [0.14..0.86]
    const char* name;
    const char* bonus_label;
};

struct CtwCampaignState {
    u32 magic{CTW_MAGIC_CW26};
    u32 version{1u};
    u8  player_nation{0u};
    u8  turn_number{1u};
    u8  campaign_over{0u};          // 0=Active, 1=Victory, 2=Defeat
    u8  active_target_territory{0xFFu};
    u8  owner[CTW_NUM_TERRITORIES]{};
    u8  strength[CTW_NUM_TERRITORIES]{};
    u8  is_capital[CTW_NUM_TERRITORIES]{};
    u16 battles_won{0u};
    u16 battles_lost{0u};
    u8  nuke_cooldown{0u};
    u8  armageddon_tension{0u};
    u8  spy_ops_used{0u};
    u8  raze_count{0u};
    u32 pad_ctw{0u};
    u64 rng_state{0xC7012026ull};
};

static_assert(std::is_trivially_copyable_v<CtwCampaignState>);

const CtwTerritorySpec& ctw_territory_spec(u8 territory_id) noexcept;
void ctw_init(CtwCampaignState& st, u8 player_nation, u64 seed = 0xC7012026ull) noexcept;
bool ctw_can_invade(const CtwCampaignState& st, u8 target_territory) noexcept;
u32  ctw_player_territory_count(const CtwCampaignState& st) noexcept;

void ctw_prepare_battle_config(
    const CtwCampaignState& st,
    u8 target_territory,
    SkirmishLobbyConfig& out_cfg) noexcept;

void ctw_apply_battle_bonuses(
    const CtwCampaignState& st,
    u8 target_territory,
    SimWorld& world) noexcept;

// Resolves player battle outcome, advances turn, runs 1 deterministic AI expansion, checks victory/defeat.
void ctw_resolve_battle(
    CtwCampaignState& st,
    u8 target_territory,
    bool player_won) noexcept;

// Sprint 17: Thrones & Patriots CTW Strategic Map Actions
bool ctw_spy_sabotage(CtwCampaignState& st, u8 target_territory) noexcept;
bool ctw_strategic_nuke(CtwCampaignState& st, u8 target_territory) noexcept;
void ctw_resolve_battle_mode(
    CtwCampaignState& st,
    u8 target_territory,
    bool player_won,
    bool raze_territory) noexcept;

Result<void> ctw_save_atomic(const CtwCampaignState& st, const char* filepath) noexcept;
Result<void> ctw_load_atomic(CtwCampaignState& st, const char* filepath) noexcept;

} // namespace ron::bridge
