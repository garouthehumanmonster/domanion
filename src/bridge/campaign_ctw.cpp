#include "bridge/campaign_ctw.hpp"
#include "core/hash.hpp"
#include <cstdio>
#include <cstring>

namespace ron::bridge {

namespace {

// Bit helper for territory adjacency masks
constexpr u16 bit(u8 id) noexcept { return static_cast<u16>(1u << id); }

// 12-Territory World Map (matches NationId 0..11, strictly symmetric adjacency graph)
// 0:Italy(Romans)  1:Central Europe(Germans)  2:North America(Americans)  3:Japan(Japanese)
// 4:Britain        5:Nile Valley(Egyptians)   6:China                     7:Russia
// 8:Iberia(Spain)  9:Gaul(France)            10:Anatolia(Turks)          11:India
static constexpr CtwTerritorySpec CTW_SPECS[CTW_NUM_TERRITORIES] = {
    {  0u,  0u, 3u, 1u, bit(1u)|bit(5u)|bit(8u)|bit(9u)|bit(10u), 0.47f, 0.56f, "ITALY",           "+300 METAL, +250 FOOD" },
    {  1u,  1u, 1u, 5u, bit(0u)|bit(4u)|bit(7u)|bit(9u)|bit(10u), 0.50f, 0.24f, "CENTRAL EUROPE",  "+350 TIMBER, +350 METAL" },
    {  2u,  2u, 0u, 2u, bit(3u)|bit(4u)|bit(8u),                  0.10f, 0.34f, "NORTH AMERICA",   "+1 STARTING AGE" },
    {  3u,  3u, 2u, 1u, bit(2u)|bit(6u)|bit(7u),                  0.91f, 0.34f, "JAPAN",           "+300 METAL, +250 FOOD" },
    {  4u,  7u, 2u, 4u, bit(1u)|bit(2u)|bit(8u)|bit(9u),          0.30f, 0.16f, "BRITISH ISLES",   "+500 WEALTH, +200 TIMBER" },
    {  5u,  5u, 3u, 0u, bit(0u)|bit(8u)|bit(10u)|bit(11u),        0.47f, 0.84f, "NILE VALLEY",     "+400 FOOD, +400 TIMBER" },
    {  6u,  6u, 0u, 3u, bit(3u)|bit(7u)|bit(11u),                 0.76f, 0.50f, "MIDDLE KINGDOM",  "+350 KNOWLEDGE" },
    {  7u,  9u, 1u, 5u, bit(1u)|bit(3u)|bit(6u)|bit(10u),         0.72f, 0.18f, "EURASIAN STEPPE", "+350 TIMBER, +350 METAL" },
    {  8u,  4u, 3u, 4u, bit(0u)|bit(2u)|bit(4u)|bit(5u)|bit(9u),  0.55f, 0.70f, "GREECE",          "+500 WEALTH, +200 TIMBER" },
    {  9u,  8u, 0u, 0u, bit(0u)|bit(1u)|bit(4u)|bit(8u),          0.31f, 0.38f, "GAUL",            "+400 FOOD, +400 TIMBER" },
    { 10u, 10u, 1u, 1u, bit(0u)|bit(1u)|bit(5u)|bit(7u)|bit(11u), 0.62f, 0.56f, "ANATOLIA",        "+300 METAL, +250 FOOD" },
    { 11u, 11u, 0u, 3u, bit(5u)|bit(6u)|bit(10u),                 0.71f, 0.84f, "INDIA",           "+350 KNOWLEDGE" },
};

u64 next_rng(u64& s) noexcept {
    s ^= s >> 12u;
    s ^= s << 25u;
    s ^= s >> 27u;
    return s * 2685821657736338717ull;
}

struct CtwSaveEnvelope {
    CtwCampaignState state;
    u64              checksum_xxh64;
};

} // namespace

const CtwTerritorySpec& ctw_territory_spec(u8 territory_id) noexcept {
    return CTW_SPECS[(territory_id < CTW_NUM_TERRITORIES) ? territory_id : 0u];
}

void ctw_init(CtwCampaignState& st, u8 player_nation, u64 seed) noexcept {
    st = CtwCampaignState{};
    st.player_nation = static_cast<u8>(player_nation % CTW_NUM_TERRITORIES);
    st.turn_number   = 1u;
    st.campaign_over = 0u;
    st.active_target_territory = 0xFFu;
    st.rng_state     = (seed != 0ull) ? seed : 0xC7012026ull;

    for (u8 i = 0u; i < CTW_NUM_TERRITORIES; ++i) {
        st.owner[i]      = CTW_SPECS[i].native_nation;
        st.is_capital[i] = 1u;
        st.strength[i]   = static_cast<u8>(1u + (i % 4u));
    }
    st.strength[st.player_nation] = 3u;
}

bool ctw_can_invade(const CtwCampaignState& st, u8 target_territory) noexcept {
    if (st.campaign_over != 0u || target_territory >= CTW_NUM_TERRITORIES) return false;
    if (st.owner[target_territory] == st.player_nation) return false;
    const u16 adj = CTW_SPECS[target_territory].adj_mask;
    for (u8 i = 0u; i < CTW_NUM_TERRITORIES; ++i) {
        if (st.owner[i] == st.player_nation && ((adj & bit(i)) != 0u)) {
            return true;
        }
    }
    return false;
}

u32 ctw_player_territory_count(const CtwCampaignState& st) noexcept {
    u32 cnt = 0u;
    for (u8 i = 0u; i < CTW_NUM_TERRITORIES; ++i) {
        if (st.owner[i] == st.player_nation) ++cnt;
    }
    return cnt;
}

void ctw_prepare_battle_config(
    const CtwCampaignState& st,
    u8 target_territory,
    SkirmishLobbyConfig& out_cfg) noexcept
{
    const CtwTerritorySpec& spec = ctw_territory_spec(target_territory);
    out_cfg = SkirmishLobbyConfig{};
    out_cfg.player_nation = st.player_nation;
    out_cfg.player_count  = 2u;
    out_cfg.map_type      = spec.map_type;
    out_cfg.map_seed      = 0x20260000ull + static_cast<u64>(target_territory) * 997ull + static_cast<u64>(st.turn_number) * 31ull;
    const u8 str = (target_territory < CTW_NUM_TERRITORIES) ? st.strength[target_territory] : 2u;
    out_cfg.ai_difficulty = (str <= 1u) ? 0u : ((str == 2u) ? 1u : ((str == 3u) ? 2u : 3u));
    out_cfg.starting_age  = (st.turn_number >= 7u) ? 2u : ((st.turn_number >= 4u) ? 1u : 0u);
    out_cfg.victory_rules = 0u;
}

void ctw_apply_battle_bonuses(
    const CtwCampaignState& st,
    u8 target_territory,
    SimWorld& world) noexcept
{
    SimState& s = world.state();
    // Set opponent to the exact defending Nation owning the invaded territory
    if (target_territory < CTW_NUM_TERRITORIES) {
        s.players[1].nation_id = st.owner[target_territory];
    }

    // Apply bonus cards from up to 3 player-owned territories (capped so economy stays balanced)
    u32 applied = 0u;
    for (u8 i = 0u; i < CTW_NUM_TERRITORIES && applied < 3u; ++i) {
        if (st.owner[i] != st.player_nation) continue;
        ++applied;
        const auto card = static_cast<CtwBonusCard>(CTW_SPECS[i].bonus_card);
        auto& p0 = s.players[0];
        switch (card) {
            case CtwBonusCard::SupplyConvoy:
                p0.stockpile.milli[static_cast<u32>(ResourceType::Food)]   += 400LL * ECON_MILLI_UNIT;
                p0.stockpile.milli[static_cast<u32>(ResourceType::Timber)] += 400LL * ECON_MILLI_UNIT;
                break;
            case CtwBonusCard::MilitaryGarrison:
                p0.stockpile.milli[static_cast<u32>(ResourceType::Metal)]  += 300LL * ECON_MILLI_UNIT;
                p0.stockpile.milli[static_cast<u32>(ResourceType::Food)]   += 250LL * ECON_MILLI_UNIT;
                break;
            case CtwBonusCard::GoldenAge:
                if (p0.current_age < 7u) {
                    p0.current_age += 1u;
                    s.techs[0].current_age = p0.current_age;
                }
                break;
            case CtwBonusCard::ScholarlyAcademy:
                p0.stockpile.milli[static_cast<u32>(ResourceType::Knowledge)] += 350LL * ECON_MILLI_UNIT;
                break;
            case CtwBonusCard::TradeEmpire:
                p0.stockpile.milli[static_cast<u32>(ResourceType::Wealth)] += 500LL * ECON_MILLI_UNIT;
                p0.stockpile.milli[static_cast<u32>(ResourceType::Timber)] += 200LL * ECON_MILLI_UNIT;
                break;
            case CtwBonusCard::FortifiedFrontier:
                p0.stockpile.milli[static_cast<u32>(ResourceType::Timber)] += 350LL * ECON_MILLI_UNIT;
                p0.stockpile.milli[static_cast<u32>(ResourceType::Metal)]  += 350LL * ECON_MILLI_UNIT;
                break;
            default:
                break;
        }
    }
}

bool ctw_spy_sabotage(CtwCampaignState& st, u8 target_territory) noexcept {
    if (st.campaign_over != 0u || target_territory >= CTW_NUM_TERRITORIES) return false;
    if (st.owner[target_territory] == st.player_nation) return false;
    if (st.strength[target_territory] <= 1u) return false;
    st.strength[target_territory] = static_cast<u8>(st.strength[target_territory] - 1u);
    st.spy_ops_used = (st.spy_ops_used < 255u) ? static_cast<u8>(st.spy_ops_used + 1u) : 255u;
    st.turn_number = (st.turn_number < 250u) ? static_cast<u8>(st.turn_number + 1u) : 250u;
    if (st.nuke_cooldown > 0u) st.nuke_cooldown--;
    if (st.nuke_cooldown > 0u) st.nuke_cooldown--;
    return true;
}

bool ctw_strategic_nuke(CtwCampaignState& st, u8 target_territory) noexcept {
    if (st.campaign_over != 0u || target_territory >= CTW_NUM_TERRITORIES) return false;
    if (st.owner[target_territory] == st.player_nation) return false;
    if (st.turn_number < 4u || st.nuke_cooldown > 0u) return false;
    st.strength[target_territory] = (st.strength[target_territory] > 2u) ? static_cast<u8>(st.strength[target_territory] - 2u) : 1u;
    st.nuke_cooldown = 3u;
    st.armageddon_tension = (st.armageddon_tension < 12u) ? static_cast<u8>(st.armageddon_tension + 1u) : 12u;
    st.turn_number = (st.turn_number < 250u) ? static_cast<u8>(st.turn_number + 1u) : 250u;
    return true;
}

void ctw_resolve_battle_mode(
    CtwCampaignState& st,
    u8 target_territory,
    bool player_won,
    bool raze_territory) noexcept
{
    ctw_resolve_battle(st, target_territory, player_won);
    if (player_won && raze_territory && target_territory < CTW_NUM_TERRITORIES) {
        st.strength[target_territory] = 1u;
        st.raze_count = (st.raze_count < 255u) ? static_cast<u8>(st.raze_count + 1u) : 255u;
    }
}

void ctw_resolve_battle(
    CtwCampaignState& st,
    u8 target_territory,
    bool player_won) noexcept
{
    if (st.campaign_over != 0u || target_territory >= CTW_NUM_TERRITORIES) return;

    if (player_won) {
        st.owner[target_territory]    = st.player_nation;
        st.strength[target_territory] = (st.strength[target_territory] < 5u) ? static_cast<u8>(st.strength[target_territory] + 1u) : 5u;
        st.battles_won += 1u;
    } else {
        st.strength[target_territory] = (st.strength[target_territory] < 5u) ? static_cast<u8>(st.strength[target_territory] + 1u) : 5u;
        st.battles_lost += 1u;
    }

    st.active_target_territory = 0xFFu;
    st.turn_number = (st.turn_number < 250u) ? static_cast<u8>(st.turn_number + 1u) : 250u;

    // Check immediate player victory
    if (ctw_player_territory_count(st) >= CTW_VICTORY_TERRITORIES) {
        st.campaign_over = 1u;
        return;
    }

    // Deterministic AI vs AI expansion (1 border skirmish per turn between non-player nations)
    const u64 r = next_rng(st.rng_state);
    const u8 start_idx = static_cast<u8>(r % CTW_NUM_TERRITORIES);
    for (u8 step = 0u; step < CTW_NUM_TERRITORIES; ++step) {
        const u8 atk = static_cast<u8>((start_idx + step) % CTW_NUM_TERRITORIES);
        if (st.owner[atk] == st.player_nation) continue;
        const u16 adj = CTW_SPECS[atk].adj_mask;
        for (u8 def = 0u; def < CTW_NUM_TERRITORIES; ++def) {
            if (((adj & bit(def)) == 0u) || st.owner[def] == st.owner[atk] || st.owner[def] == st.player_nation) continue;
            if (st.strength[atk] >= st.strength[def]) {
                st.owner[def] = st.owner[atk];
                st.strength[def] = (st.strength[def] < 5u) ? static_cast<u8>(st.strength[def] + 1u) : 5u;
                step = CTW_NUM_TERRITORIES;
                break;
            }
        }
    }

    const u32 owned = ctw_player_territory_count(st);
    if (owned >= CTW_VICTORY_TERRITORIES) st.campaign_over = 1u;
    else if (owned == 0u) st.campaign_over = 2u;
}

Result<void> ctw_save_atomic(const CtwCampaignState& st, const char* filepath) noexcept {
    if (!filepath || filepath[0] == '\0') return Result<void>::err(ErrorCode::InvalidArgument);
    CtwSaveEnvelope env{};
    env.state = st;
    env.checksum_xxh64 = xxh64(std::span<const u8>{reinterpret_cast<const u8*>(&env.state), sizeof(env.state)}, 0xC7012026ull);

    char tmp_path[512]{};
    std::snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", filepath);
    FILE* f = std::fopen(tmp_path, "wb");
    if (!f) return Result<void>::err(ErrorCode::IoError);
    const usize written = std::fwrite(&env, 1u, sizeof(env), f);
    std::fclose(f);
    if (written != sizeof(env)) {
        std::remove(tmp_path);
        return Result<void>::err(ErrorCode::IoError);
    }
    std::remove(filepath);
    if (std::rename(tmp_path, filepath) != 0) {
        std::remove(tmp_path);
        return Result<void>::err(ErrorCode::IoError);
    }
    return Result<void>::ok();
}

Result<void> ctw_load_atomic(CtwCampaignState& st, const char* filepath) noexcept {
    if (!filepath || filepath[0] == '\0') return Result<void>::err(ErrorCode::InvalidArgument);
    FILE* f = std::fopen(filepath, "rb");
    if (!f) return Result<void>::err(ErrorCode::IoError);
    CtwSaveEnvelope env{};
    const usize n = std::fread(&env, 1u, sizeof(env), f);
    std::fclose(f);
    if (n != sizeof(env)) return Result<void>::err(ErrorCode::CorruptData);
    if (env.state.magic != CTW_MAGIC_CW26 || env.state.version != 1u) return Result<void>::err(ErrorCode::CorruptData);
    const u64 expected = xxh64(std::span<const u8>{reinterpret_cast<const u8*>(&env.state), sizeof(env.state)}, 0xC7012026ull);
    if (expected != env.checksum_xxh64) return Result<void>::err(ErrorCode::CorruptData);
    st = env.state;
    return Result<void>::ok();
}

} // namespace ron::bridge
