#include "buildings_internal.hpp"
#include "flowfield.hpp"
#include "game_db.hpp"
#include <cstring>

namespace ron {

namespace {

const AgeSpec K_AGES[NUM_AGES] = {
    { 0u, "Ancient Age",       ResourceBundle::from_units(0,   0,   0,   0,   0,   0),   150,  0u,   fx32::from_int(0)   },
    { 1u, "Classical Age",     ResourceBundle::from_units(150, 150, 50,  0,   50,  40),  250,  25u,  fx32::from_int(20)  },
    { 2u, "Medieval Age",      ResourceBundle::from_units(250, 200, 120, 0,   120, 80),  350,  50u,  fx32::from_int(40)  },
    { 3u, "Gunpowder Age",     ResourceBundle::from_units(350, 250, 200, 0,   200, 140), 500,  75u,  fx32::from_int(60)  },
    { 4u, "Enlightenment Age", ResourceBundle::from_units(450, 300, 250, 0,   300, 220), 650,  100u, fx32::from_int(80)  },
    { 5u, "Industrial Age",    ResourceBundle::from_units(550, 350, 350, 100, 400, 300), 850,  125u, fx32::from_int(100) },
    { 6u, "Modern Age",        ResourceBundle::from_units(650, 400, 450, 250, 550, 420), 1100, 150u, fx32::from_int(120) },
    { 7u, "Information Age",   ResourceBundle::from_units(800, 450, 600, 400, 750, 600), 1500, 200u, fx32::from_int(150) },
};

const BuildingSpec K_BUILDINGS[static_cast<u32>(BuildingType::Count)] = {
    // type, min_age, cost(F,T,M,O,W,K), income_pm(F,T,M,O,W,K), hp, ticks, rad, border_rad, pop_bonus
    { BuildingType::CityCenter,   0u, ResourceBundle::from_units(0, 150, 50, 0, 100, 0),   ResourceBundle::from_units(25, 25, 10, 0, 20, 10), 2500, 160u, fx32::from_int(12), fx32::from_int(220), 50u },
    { BuildingType::Farm,         0u, ResourceBundle::from_units(0, 50,  0,  0, 0,   0),   ResourceBundle::from_units(45, 0,  0,  0, 0,  0),  400,  60u,  fx32::from_int(6),  fx32::zero(),        0u  },
    { BuildingType::LumberCamp,   0u, ResourceBundle::from_units(0, 40,  0,  0, 0,   0),   ResourceBundle::from_units(0,  45, 0,  0, 0,  0),  450,  60u,  fx32::from_int(6),  fx32::zero(),        0u  },
    { BuildingType::Mine,         0u, ResourceBundle::from_units(0, 60,  0,  0, 0,   0),   ResourceBundle::from_units(0,  0,  40, 0, 0,  0),  500,  70u,  fx32::from_int(6),  fx32::zero(),        0u  },
    { BuildingType::OilWell,      5u, ResourceBundle::from_units(0, 80,  80, 0, 50,  0),   ResourceBundle::from_units(0,  0,  0,  45,0,  0),  600,  90u,  fx32::from_int(7),  fx32::zero(),        0u  },
    { BuildingType::Market,       0u, ResourceBundle::from_units(0, 80,  20, 0, 0,   0),   ResourceBundle::from_units(0,  0,  0,  0, 50, 0),  600,  80u,  fx32::from_int(7),  fx32::zero(),        0u  },
    { BuildingType::University,   1u, ResourceBundle::from_units(0, 100, 40, 0, 50,  0),   ResourceBundle::from_units(0,  0,  0,  0, 0,  45), 700,  100u, fx32::from_int(8),  fx32::zero(),        0u  },
    { BuildingType::Barracks,     0u, ResourceBundle::from_units(0, 80,  20, 0, 0,   0),   ResourceBundle{},                                  1000, 80u,  fx32::from_int(8),  fx32::zero(),        10u },
    { BuildingType::ArmorFactory, 5u, ResourceBundle::from_units(0, 100, 120,0, 80,  0),   ResourceBundle{},                                  1400, 110u, fx32::from_int(10), fx32::zero(),        15u },
    { BuildingType::Airbase,      6u, ResourceBundle::from_units(0, 120, 150,50,100, 0),   ResourceBundle{},                                  1500, 120u, fx32::from_int(12), fx32::zero(),        15u },
    { BuildingType::Fort,         2u, ResourceBundle::from_units(0, 120, 100,0, 50,  0),   ResourceBundle{},                                  2000, 120u, fx32::from_int(9),  fx32::from_int(150), 10u },
    { BuildingType::MissileSilo,  6u, ResourceBundle::from_units(0, 150, 300,150,250,100), ResourceBundle{},                                  1800, 180u, fx32::from_int(10), fx32::from_int(80),  0u  },
    { BuildingType::Senate,       1u, ResourceBundle::from_units(0, 140, 60, 0,  80,  0),  ResourceBundle::from_units(0,  0,  0,  0,  25, 25), 1400, 110u, fx32::from_int(9),  fx32::from_int(60),  15u },
    { BuildingType::Wonder,       3u, ResourceBundle::from_units(0, 350, 250,0,  300, 150),ResourceBundle::from_units(30, 30, 30, 0,  60, 60), 3200, 260u, fx32::from_int(13), fx32::from_int(120), 35u },
    { BuildingType::Dock,         0u, ResourceBundle::from_units(0, 90,  20, 0,  20,  0),  ResourceBundle::from_units(35, 0,  0,  0,  20, 0),  900,  85u,  fx32::from_int(9),  fx32::zero(),        10u },
    { BuildingType::Granary,      0u, ResourceBundle::from_units(0, 75,  0,  0,  25,  0),  ResourceBundle::from_units(15, 0,  0,  0,  0,  0),  650,  70u,  fx32::from_int(7),  fx32::zero(),        0u  },
    { BuildingType::LumberMill,   0u, ResourceBundle::from_units(0, 75,  15, 0,  25,  0),  ResourceBundle::from_units(0,  15, 0,  0,  0,  0),  700,  70u,  fx32::from_int(7),  fx32::zero(),        0u  },
    { BuildingType::Smelter,      1u, ResourceBundle::from_units(0, 80,  30, 0,  40,  0),  ResourceBundle::from_units(0,  0,  15, 0,  0,  0),  750,  75u,  fx32::from_int(7),  fx32::zero(),        0u  },
    { BuildingType::Temple,       0u, ResourceBundle::from_units(0, 90,  25, 0,  45,  0),  ResourceBundle::from_units(0,  0,  0,  0,  15, 10), 850,  85u,  fx32::from_int(8),  fx32::from_int(24),  0u  },
    { BuildingType::Refinery,     5u, ResourceBundle::from_units(0, 120, 100,0,  120, 0),  ResourceBundle::from_units(0,  0,  0,  25, 0,  0),  950,  110u, fx32::from_int(9),  fx32::zero(),        0u  },
};

// Unit archetypes 0..17: Infantry, Cavalry, MBT, SHORAD, UCAV, FPV, Supply Wagon, Fighter, Citizen, Caravan, General,
// Patriot, Spy, Scout, Warship, Submarine, Bomber, Nation Unique Unit
constexpr u32 K_NUM_UNIT_SPECS = ARCHETYPE_COUNT;
const UnitTrainSpec K_UNITS[K_NUM_UNIT_SPECS] = {
    // 0: Infantry Rifle Squad (Age I)
    { 0u, 0u, 0ull, ResourceBundle::from_units(40, 20, 10, 0,  0,  0), 40u, MovementDomain::Land_Infantry,        100, fx32::from_int(7),  fx32::one(),         0u, 0   },
    // 1: Cavalry / Mechanized Armor (Age I Light Cav -> Heavy Cav -> Early Tank)
    { 1u, 0u, 0ull, ResourceBundle::from_units(50, 20, 20, 0,  0,  0), 50u, MovementDomain::Land_Heavy,           150, fx32::from_int(12), fx32::from_int(2),   0u, 0   },
    // 2: Main Battle Tank w/ Hard-Kill APS (Age VI)
    { 2u, 5u, 0ull, ResourceBundle::from_units(20, 0,  120,40, 60, 0), 80u, MovementDomain::Land_Heavy,           450, fx32::from_int(9),  fx32::from_int(2),   4u, 0   },
    // 3: Laser SHORAD / C-RAM (Age VII)
    { 3u, 6u, 0ull, ResourceBundle::from_units(20, 0,  110,30, 90, 20),80u, MovementDomain::Land_Heavy,           280, fx32::from_int(8),  fx32::from_int(2),   2u, 100 },
    // 4: UCAV Strike Drone (Age VII, capacitor = fuel)
    { 4u, 6u, 0ull, ResourceBundle::from_units(0,  0,  80, 40, 80, 30),70u, MovementDomain::Air_Low_Rotary_Swarm, 140, fx32::from_int(18), fx32::from_int(2),   0u, AIRCRAFT_MAX_FUEL },
    // 5: FPV Loitering Drone (Age VII)
    { 5u, 6u, 0ull, ResourceBundle::from_units(0,  0,  30, 10, 30, 10),30u, MovementDomain::Air_Low_Rotary_Swarm, 40,  fx32::from_int(22), fx32::one(),         0u, AIRCRAFT_MAX_FUEL },
    // 6: Supply Wagon / Supply UGV (Age I logistics escort, 48 m anti-attrition & heal aura)
    { 6u, 0u, 0ull, ResourceBundle::from_units(20, 60, 20, 0,  0,  0), 50u, MovementDomain::Land_Heavy,           180, fx32::from_int(9),  fx32::from_int(2),   0u, 0   },
    // 7: Stealth Air-Superiority Fighter (Age VIII, capacitor = fuel)
    { 7u, 7u, (1ull << TechBit::Science4), ResourceBundle::from_units(0, 0, 180, 80, 160, 80), 100u, MovementDomain::Air_High_Sortie, 320, fx32::from_int(30), fx32::from_int(3), 0u, AIRCRAFT_MAX_FUEL },
    // 8: Citizen Builder / Gatherer (Age I, trained at CityCenter)
    { 8u, 0u, 0ull, ResourceBundle::from_units(50, 0, 0, 0, 0, 0), 35u, MovementDomain::Land_Infantry, 60, fx32::from_int(8), fx32::one(), 0u, 0 },
    // 9: Trade Caravan (Age I, auto-spawned by Market)
    { 9u, 0u, 0ull, ResourceBundle::from_units(30, 40, 0, 0, 0, 0), 40u, MovementDomain::Land_Heavy, 120, fx32::from_int(9), fx32::from_int(2), 0u, 0 },
    // 10: General (Age I command hero: 38 m golden aura + Craft + Forced March/Entrench/Ambush/Decoy)
    { 10u, 0u, 0ull, ResourceBundle::from_units(60, 0, 0, 0, 80, 0), 55u, MovementDomain::Land_Infantry, 220, fx32::from_int(10), fx32::one(), 0u, GENERAL_MAX_CRAFT },
    // 11: Patriot (Senate Government Hero: 44 m morale/damage aura)
    { 11u, 1u, 0ull, ResourceBundle::from_units(80, 0, 0, 0, 100, 0), 60u, MovementDomain::Land_Infantry, 260, fx32::from_int(10), fx32::one(), 0u, GENERAL_MAX_CRAFT },
    // 12: Spy (Age II stealth agent: Cloak, Bribe, Informer, Sabotage)
    { 12u, 1u, 0ull, ResourceBundle::from_units(40, 0, 0, 0, 90, 20), 50u, MovementDomain::Land_Infantry, 90,  fx32::from_int(11), fx32::one(), 0u, GENERAL_MAX_CRAFT },
    // 13: Scout (Age I fast recon & stealth detector)
    { 13u, 0u, 0ull, ResourceBundle::from_units(45, 0, 0, 0, 20, 0),  35u, MovementDomain::Land_Infantry, 85,  fx32::from_int(13), fx32::one(), 0u, 0 },
    // 14: Warship / Frigate (Age I+ naval surface combatant from Dock)
    { 14u, 0u, 0ull, ResourceBundle::from_units(40, 100, 60, 0, 40, 0), 75u, MovementDomain::Naval_Deep, 380, fx32::from_int(10), fx32::from_int(3), 0u, 0 },
    // 15: Submarine (Age VI+ stealth naval hunter from Dock)
    { 15u, 5u, 0ull, ResourceBundle::from_units(30, 0, 120, 50, 80, 0), 85u, MovementDomain::Naval_Deep, 260, fx32::from_int(9), fx32::from_int(2), 0u, 0 },
    // 16: Strategic Bomber (Age VI+ heavy air strike, capacitor = fuel)
    { 16u, 5u, 0ull, ResourceBundle::from_units(0, 0, 140, 70, 120, 40), 95u, MovementDomain::Air_High_Sortie, 280, fx32::from_int(24), fx32::from_int(3), 0u, AIRCRAFT_MAX_FUEL },
    // 17: Nation Unique Unit (Legionary / Panzer / Marine / Samurai)
    { 17u, 1u, 0ull, ResourceBundle::from_units(60, 20, 40, 0, 30, 0), 48u, MovementDomain::Land_Infantry, 185, fx32::from_int(9), fx32::one(), 0u, 0 },
    // 18: Merchant (Age I, trained at Market -> unpacks on Rare Resource into trading post)
    { 18u, 0u, 0ull, ResourceBundle::from_units(40, 20, 0,  0, 50, 0), 45u, MovementDomain::Land_Infantry, 90,  fx32::from_int(9), fx32::one(), 0u, 0 },
    // 19: Fishing Boat (Age I, trained at Dock -> gathers Food from coastal fish shoals)
    { 19u, 0u, 0ull, ResourceBundle::from_units(0,  75, 0,  0, 25, 0), 45u, MovementDomain::Naval_Deep,    140, fx32::from_int(9), fx32::from_int(2), 0u, 0 },
    // 20: Naval Transport (Age I, trained at Dock -> embarks up to 8 ground units)
    { 20u, 0u, 0ull, ResourceBundle::from_units(20, 90, 20, 0, 30, 0), 55u, MovementDomain::Naval_Deep,    260, fx32::from_int(10),fx32::from_int(3), 0u, 0 },
    // 21: University Scholar (Age II, garrisons inside University up to 7 -> +10 Knowledge/min each)
    { 21u, 1u, 0ull, ResourceBundle::from_units(20, 0,  0,  0, 50, 0), 40u, MovementDomain::Land_Infantry, 50,  fx32::from_int(7), fx32::one(),      0u, 0 },
};

// Sprint 6: 14 Authentic Rise-of-Nations National Wonders (Ages II - VIII)
const WonderSpec K_WONDERS[static_cast<u32>(WonderType::Count)] = {
    { WonderType::None,            0u, 0u, 0u, 200u, 0u, ResourceBundle::from_units(0,   0,   0,   0,   0,   0),   "None" },
    { WonderType::Pyramids,        1u, 1u, 0u, 200u, 0u, ResourceBundle::from_units(150, 250, 100, 0,   150, 0),   "Pyramids" },
    { WonderType::Colossus,        1u, 1u, 1u, 200u, 0u, ResourceBundle::from_units(100, 200, 200, 0,   200, 0),   "Colossus" },
    { WonderType::HangingGardens,  1u, 1u, 2u, 200u, 0u, ResourceBundle::from_units(200, 200, 100, 0,   150, 50),  "Hanging Gardens" },
    { WonderType::TerraCottaArmy,  2u, 2u, 0u, 220u, 0u, ResourceBundle::from_units(200, 200, 200, 0,   200, 50),  "Terra Cotta Army" },
    { WonderType::PorcelainTower,  2u, 2u, 2u, 220u, 0u, ResourceBundle::from_units(150, 250, 150, 0,   250, 100), "Porcelain Tower" },
    { WonderType::Versailles,      3u, 2u, 3u, 240u, 0u, ResourceBundle::from_units(150, 300, 200, 0,   300, 150), "Versailles" },
    { WonderType::AngkorWat,       3u, 2u, 1u, 240u, 0u, ResourceBundle::from_units(200, 300, 250, 0,   200, 100), "Angkor Wat" },
    { WonderType::TajMahal,        4u, 3u, 3u, 260u, 0u, ResourceBundle::from_units(150, 300, 300, 0,   350, 150), "Taj Mahal" },
    { WonderType::StatueOfLiberty, 5u, 3u, 1u, 280u, 0u, ResourceBundle::from_units(150, 250, 350, 100, 400, 200), "Statue of Liberty" },
    { WonderType::EiffelTower,     5u, 3u, 4u, 280u, 0u, ResourceBundle::from_units(100, 200, 450, 150, 350, 200), "Eiffel Tower" },
    { WonderType::Kremlin,         6u, 4u, 5u, 300u, 0u, ResourceBundle::from_units(200, 300, 400, 150, 400, 250), "Kremlin" },
    { WonderType::Pentagon,        6u, 4u, 5u, 300u, 0u, ResourceBundle::from_units(150, 250, 450, 200, 400, 250), "Pentagon" },
    { WonderType::SpaceProgram,    7u, 5u, 6u, 320u, 0u, ResourceBundle::from_units(100, 200, 500, 300, 500, 400), "Space Program" },
    { WonderType::SuperCollider,   7u, 5u, 6u, 320u, 0u, ResourceBundle::from_units(100, 200, 500, 250, 550, 500), "Super Collider" },
};

const TechSpec K_TECHS[NUM_TECHS] = {
    // Civic track (0..3)
    { TechBit::Civic1,    0u, 0u, 0ull,                         ResourceBundle::from_units(50,  50,  0,   0,  40,  30)  },
    { TechBit::Civic2,    2u, 0u, (1ull << TechBit::Civic1),    ResourceBundle::from_units(100, 100, 40,  0,  80,  60)  },
    { TechBit::Civic3,    4u, 0u, (1ull << TechBit::Civic2),    ResourceBundle::from_units(150, 150, 80,  0,  140, 120) },
    { TechBit::Civic4,    6u, 0u, (1ull << TechBit::Civic3),    ResourceBundle::from_units(200, 200, 150, 50, 220, 200) },
    // Military track (4..7)
    { TechBit::Military1, 0u, 1u, 0ull,                         ResourceBundle::from_units(60,  40,  40,  0,  30,  30)  },
    { TechBit::Military2, 2u, 1u, (1ull << TechBit::Military1), ResourceBundle::from_units(120, 80,  80,  0,  80,  60)  },
    { TechBit::Military3, 4u, 1u, (1ull << TechBit::Military2), ResourceBundle::from_units(180, 100, 140, 40, 140, 120) },
    { TechBit::Military4, 6u, 1u, (1ull << TechBit::Military3), ResourceBundle::from_units(240, 120, 220, 80, 220, 200) },
    // Commerce track (8..11)
    { TechBit::Commerce1, 0u, 2u, 0ull,                         ResourceBundle::from_units(40,  60,  20,  0,  50,  30)  },
    { TechBit::Commerce2, 2u, 2u, (1ull << TechBit::Commerce1), ResourceBundle::from_units(80,  120, 60,  0,  100, 60)  },
    { TechBit::Commerce3, 4u, 2u, (1ull << TechBit::Commerce2), ResourceBundle::from_units(120, 180, 100, 30, 180, 120) },
    { TechBit::Commerce4, 6u, 2u, (1ull << TechBit::Commerce3), ResourceBundle::from_units(160, 240, 160, 60, 260, 200) },
    // Science track (12..15)
    { TechBit::Science1,  0u, 3u, 0ull,                         ResourceBundle::from_units(30,  30,  30,  0,  40,  60)  },
    { TechBit::Science2,  2u, 3u, (1ull << TechBit::Science1),  ResourceBundle::from_units(60,  60,  60,  0,  90,  120) },
    { TechBit::Science3,  4u, 3u, (1ull << TechBit::Science2),  ResourceBundle::from_units(100, 100, 100, 40, 160, 220) },
    { TechBit::Science4,  6u, 3u, (1ull << TechBit::Science3),  ResourceBundle::from_units(150, 150, 160, 80, 260, 360) },
    // Age VIII Future Techs (16..19)
    { TechBit::FutureAI,               7u, 4u, (1ull << TechBit::Military4), ResourceBundle::from_units(200, 200, 300, 150, 400, 500) },
    { TechBit::FutureGlobalProsperity, 7u, 4u, (1ull << TechBit::Commerce4), ResourceBundle::from_units(200, 200, 200, 150, 500, 500) },
    { TechBit::FutureMissileShield,    7u, 4u, (1ull << TechBit::Science4),  ResourceBundle::from_units(150, 150, 350, 200, 400, 550) },
    { TechBit::FutureWorldGovernment,  7u, 4u, (1ull << TechBit::Civic4),    ResourceBundle::from_units(250, 250, 250, 150, 500, 500) },
    // Sprint 18: Building Internal Economic Upgrades (track 5)
    { TechBit::CropRotation,           1u, 5u, 0ull,                         ResourceBundle::from_units(90,  80,  0,   0,   60,  30)  },
    { TechBit::Sawmill,                1u, 5u, 0ull,                         ResourceBundle::from_units(80,  90,  30,  0,   60,  30)  },
    { TechBit::BlastFurnace,           2u, 5u, 0ull,                         ResourceBundle::from_units(80,  100, 90,  0,   90,  50)  },
    { TechBit::CrackingTower,          5u, 5u, 0ull,                         ResourceBundle::from_units(100, 120, 140, 80,  150, 90)  },
};

} // namespace

static constexpr NationUniqueUnitSpec NATION_UU_SPECS[12] = {
    {  0u, 125u, 115u, 100u,  0, 0u, "ROMAN LEGIONARY",   "TESTUDO +25% HP / +15% DMG" },
    {  1u, 135u, 125u, 110u,  4, 0u, "GERMAN TIGER",      "88MM +35% HP / +25% DMG" },
    {  2u, 115u, 120u, 105u,  4, 1u, "AMERICAN MARINE",   "AUTO-ENTRENCH / +20% DMG" },
    {  3u, 115u, 135u, 115u,  0, 0u, "JAPANESE SAMURAI",  "BUSHIDO +35% DMG / +15% SPD" },
    {  4u, 120u, 115u, 120u,  0, 0u, "GREEK COMPANION",   "SHOCK CAV +20% HP / +20% SPD" },
    {  5u, 110u, 120u, 125u,  4, 0u, "EGYPTIAN CHARIOT",  "RAIDER +25% SPD / +20% DMG" },
    {  6u, 110u, 125u, 105u,  8, 0u, "CHINESE FIRE LANCE","VOLLEY +25% DMG / +8M RNG" },
    {  7u, 105u, 120u, 100u, 18, 0u, "BRITISH LONGBOWMAN","BODKIN +18M RNG / +20% DMG" },
    {  8u, 130u, 115u, 120u,  0, 0u, "FRENCH CHEVALIER",  "ARMORED +30% HP / +20% SPD" },
    {  9u, 115u, 130u, 115u, 12, 0u, "RUSSIAN KATYUSHA",  "BARRAGE +30% DMG / +12M RNG" },
    { 10u, 120u, 130u, 100u,  6, 0u, "TURKISH JANISSARY", "MATCHLOCK +30% DMG / +6M RNG" },
    { 11u, 160u, 130u,  90u,  0, 0u, "INDIAN WAR ELEPHANT","JUGGERNAUT +60% HP / +30% DMG" },
};

const NationUniqueUnitSpec& get_nation_unique_unit_spec(u8 nation_id) noexcept {
    return NATION_UU_SPECS[(nation_id < 12u) ? nation_id : 0u];
}

ResourceBundle compute_ramping_unit_cost(
    const EntityStore& entities,
    u8 player_id,
    u16 archetype_id,
    const ResourceBundle& base_cost) noexcept
{
    if (archetype_id == ARCHETYPE_CITIZEN || archetype_id == ARCHETYPE_CARAVAN ||
        archetype_id == ARCHETYPE_MERCHANT || archetype_id == ARCHETYPE_SCHOLAR ||
        archetype_id == ARCHETYPE_FISHING_BOAT) {
        return base_cost;
    }
    u32 existing = 0u;
    for (u32 d = 0u; d < entities.active_count; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
        if (entities.player_id[d] == player_id && entities.archetype_id[d] == archetype_id) {
            existing++;
        }
    }
    const i64 ramp_pct = 100LL + static_cast<i64>((existing < 20u ? existing : 20u) * 5u);
    ResourceBundle out = base_cost;
    for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
        out.milli[r] = (out.milli[r] * ramp_pct) / 100LL;
    }
    return out;
}

const WonderSpec& get_wonder_spec(WonderType type) noexcept {
    const u32 idx = static_cast<u32>(type);
    return K_WONDERS[(idx < static_cast<u32>(WonderType::Count)) ? idx : 0u];
}

bool player_owns_wonder(const BuildingStore& buildings, u8 player_id, WonderType wt) noexcept {
    const u32 idx = static_cast<u32>(wt);
    if (idx == 0u || idx >= static_cast<u32>(WonderType::Count) || player_id >= MAX_PLAYERS) return false;
    return buildings.wonder_owner[idx] == player_id;
}

bool player_has_government(
    const BuildingStore& buildings,
    const PlayerEconState& p,
    u8 player_id,
    GovernmentType gov) noexcept
{
    const u8 g = static_cast<u8>(gov);
    if (g < 1u || g > 6u || player_id >= MAX_PLAYERS) return false;
    const u8 bit = static_cast<u8>(1u << (g - 1u));
    if ((buildings.gov_tier_mask[player_id] & bit) != 0u) return true;
    return p.government_type == g;
}

const AgeSpec& get_age_spec(u8 age_index) noexcept {
    return K_AGES[(age_index < NUM_AGES) ? age_index : (NUM_AGES - 1u)];
}

const BuildingSpec& get_building_spec(BuildingType type) noexcept {
    const u32 idx = static_cast<u32>(type);
    return K_BUILDINGS[(idx < static_cast<u32>(BuildingType::Count)) ? idx : 0u];
}

const UnitTrainSpec& get_unit_train_spec(u16 archetype_id) noexcept {
    return K_UNITS[(archetype_id < K_NUM_UNIT_SPECS) ? archetype_id : 0u];
}

const TechSpec& get_tech_spec(u8 tech_id) noexcept {
    return K_TECHS[(tech_id < NUM_TECHS) ? tech_id : 0u];
}

namespace {

} // namespace

ResourceBundle resource_bundle_from_db_cost(const u16 cost[7]) noexcept {
    return ResourceBundle::from_units(
        static_cast<i64>(cost[0]),
        static_cast<i64>(cost[1]),
        static_cast<i64>(cost[2]),
        static_cast<i64>(cost[5]),
        static_cast<i64>(cost[3]),
        static_cast<i64>(cost[4])
    );
}

namespace {

const char* db_building_id_for_type(BuildingType type) noexcept {
    switch (type) {
        case BuildingType::CityCenter:   return "city_center";
        case BuildingType::Farm:         return "farm";
        case BuildingType::LumberCamp:   return "lumber_camp";
        case BuildingType::Mine:         return "mining_camp";
        case BuildingType::Market:       return "market";
        case BuildingType::University:   return "university";
        case BuildingType::Barracks:     return "barracks";
        case BuildingType::ArmorFactory: return "factory";
        case BuildingType::Airbase:      return "airbase";
        case BuildingType::Fort:         return "fortress";
        case BuildingType::MissileSilo:  return "missile_silo";
        case BuildingType::Dock:         return "port";
        case BuildingType::OilWell:
        case BuildingType::Senate:
        case BuildingType::Wonder:
        case BuildingType::Granary:
        case BuildingType::LumberMill:
        case BuildingType::Smelter:
        case BuildingType::Temple:
        case BuildingType::Refinery:
        case BuildingType::Count:
            return nullptr;
    }
    return nullptr;
}

const char* db_unit_id_for_archetype(u16 archetype_id) noexcept {
    switch (archetype_id) {
        case ARCHETYPE_INFANTRY:     return "hoplite";
        case ARCHETYPE_CAVALRY:      return "scout_horse";
        case ARCHETYPE_MBT:          return "apfsds_mbt_aps";
        case ARCHETYPE_SHORAD:       return "laser_shorad";
        case ARCHETYPE_UCAV:         return "loyal_wingman_ucav";
        case ARCHETYPE_FPV:          return "fpv_swarm";
        case ARCHETYPE_SUPPLY_WAGON: return "supply_wagon";
        case ARCHETYPE_FIGHTER:      return "stealth_fighter_6g";
        case ARCHETYPE_CITIZEN:      return "citizen";
        case ARCHETYPE_CARAVAN:      return "trade_caravan";
        case ARCHETYPE_WARSHIP:      return "trireme";
        case ARCHETYPE_UNIQUE:       return "legionary";
        default:                     return nullptr;
    }
}

const char* db_tech_id_for_bit(u8 tech_id) noexcept {
    switch (tech_id) {
        case TechBit::Civic1:    return "civ_tribal_councils";
        case TechBit::Civic2:    return "civ_written_codex";
        case TechBit::Civic3:    return "civ_feudal_charters";
        case TechBit::Civic4:    return "civ_administrative_state";
        case TechBit::Military1: return "mil_weapons_bronze";
        case TechBit::Military2: return "mil_iron_forging";
        case TechBit::Military3: return "mil_steel_armor";
        case TechBit::Military4: return "mil_gunpowder_arts";
        case TechBit::Commerce1: return "com_barter_routes";
        case TechBit::Commerce2: return "com_currency_mints";
        case TechBit::Commerce3: return "com_merchant_guilds";
        case TechBit::Commerce4: return "com_joint_stock_charters";
        case TechBit::Science1:  return "sci_astronomy_basic";
        case TechBit::Science2:  return "sci_classical_geometry";
        case TechBit::Science3:  return "sci_scholasticism";
        case TechBit::Science4:  return "sci_scientific_method";
        default:                 return nullptr;
    }
}

} // namespace

BuildingSpec resolve_building_spec(BuildingType type, const db::GameDb* game_db_or_null) noexcept {
    BuildingSpec out = get_building_spec(type);
    if (game_db_or_null == nullptr || !game_db_or_null->is_valid()) return out;
    const char* id = db_building_id_for_type(type);
    if (id == nullptr) return out;
    const db::BuildingDef* bd = game_db_or_null->find_building(id);
    if (bd == nullptr) return out;
    out.cost = resource_bundle_from_db_cost(bd->cost);
    if (bd->max_hp > 0) out.max_hp = bd->max_hp;
    if (bd->build_ticks > 0u) out.build_ticks = bd->build_ticks;
    if (bd->pop_cap > 0u) out.pop_cap_bonus = static_cast<u32>(bd->pop_cap);
    if (bd->border_radius.raw > 0) out.border_radius_m = bd->border_radius;
    return out;
}

UnitTrainSpec resolve_unit_train_spec(u16 archetype_id, const db::GameDb* game_db_or_null) noexcept {
    UnitTrainSpec out = get_unit_train_spec(archetype_id);
    if (game_db_or_null == nullptr || !game_db_or_null->is_valid()) return out;
    const char* id = db_unit_id_for_archetype(archetype_id);
    if (id == nullptr) return out;
    const db::UnitDef* ud = game_db_or_null->find_unit(id);
    if (ud == nullptr) return out;
    out.cost = resource_bundle_from_db_cost(ud->cost);
    if (ud->max_hp > 0) out.max_hp = ud->max_hp;
    if (ud->move_speed.raw > 0) out.move_speed = ud->move_speed;
    if (ud->radius.raw > 0) out.radius_m = ud->radius;
    if (ud->train_ticks > 0u) out.train_ticks = ud->train_ticks;
    out.aps_charges = ud->aps_max_charges;
    return out;
}

TechSpec resolve_tech_spec(u8 tech_id, const db::GameDb* game_db_or_null) noexcept {
    TechSpec out = get_tech_spec(tech_id);
    if (game_db_or_null == nullptr || !game_db_or_null->is_valid()) return out;
    const char* id = db_tech_id_for_bit(tech_id);
    if (id == nullptr) return out;
    const db::TechDef* td = game_db_or_null->find_tech(id);
    if (td == nullptr) return out;
    out.cost = resource_bundle_from_db_cost(td->cost);
    return out;
}

void BuildingStore::init() noexcept {
    std::memset(static_cast<void*>(this), 0, sizeof(BuildingStore));
    active_count = 0u;
    next_uid = 1u;
    territory_dirty = 0u;
    for (u32 w = 0u; w < 16u; ++w) {
        wonder_owner[w] = 0xFFu;
    }
}

u32 BuildingStore::find_by_uid(u32 building_uid) const noexcept {
    if (building_uid == 0u) return INVALID_DENSE_IDX;
    for (u32 i = 0u; i < active_count; ++i) {
        if (uid[i] == building_uid) return i;
    }
    return INVALID_DENSE_IDX;
}

void BuildingStore::remove_at_dense(u32 idx, EntityStore& entities) noexcept {
    if (idx >= active_count) return;
    if (!mirror_entity[idx].is_null()) {
        entities.mark_for_destroy(mirror_entity[idx]);
    }
    if (territory_radius[idx].raw > 0) {
        territory_dirty = 1u;
    }

    const u32 last = active_count - 1u;
    if (type_id[idx] == static_cast<u16>(BuildingType::Wonder) && completed[idx] != 0u) {
        const u8 wt = wonder_type[idx];
        if (wt > 0u && wt < 16u && wonder_owner[wt] == player_id[idx]) {
            wonder_owner[wt] = 0xFFu;
        }
    }
    if (idx != last) {
        uid[idx]                  = uid[last];
        wonder_type[idx]          = wonder_type[last];
        assimilation_ticks[idx]   = assimilation_ticks[last];
        city_tier[idx]            = city_tier[last];
        scholar_count[idx]        = scholar_count[last];
        original_owner[idx]       = original_owner[last];
        is_capital[idx]           = is_capital[last];
        type_id[idx]              = type_id[last];
        player_id[idx]            = player_id[last];
        completed[idx]            = completed[last];
        pos[idx]                  = pos[last];
        radius[idx]               = radius[last];
        territory_radius[idx]     = territory_radius[last];
        hp[idx]                   = hp[last];
        max_hp[idx]               = max_hp[last];
        build_progress_ticks[idx] = build_progress_ticks[last];
        build_total_ticks[idx]    = build_total_ticks[last];
        for (u32 q = 0u; q < BUILDING_QUEUE_CAP; ++q) {
            train_queue[idx][q] = train_queue[last][q];
        }
        train_queue_count[idx]    = train_queue_count[last];
        silo_missiles[idx]        = silo_missiles[last];
        train_ticks_left[idx]     = train_ticks_left[last];
        rally_point_xz[idx]       = rally_point_xz[last];
        mirror_entity[idx]        = mirror_entity[last];
        garrison_count[idx]       = garrison_count[last];
        for (u32 g = 0u; g < MAX_BUILDING_GARRISON; ++g) {
            garrison_archetype[idx][g] = garrison_archetype[last][g];
            garrison_hp[idx][g]        = garrison_hp[last][g];
        }
    }

    uid[last]                  = 0u;
    type_id[last]              = 0u;
    player_id[last]            = 0u;
    completed[last]            = 0u;
    pos[last]                  = {};
    radius[last]               = {};
    territory_radius[last]     = {};
    hp[last]                   = 0;
    max_hp[last]               = 0;
    build_progress_ticks[last] = 0u;
    build_total_ticks[last]    = 0u;
    for (u32 q = 0u; q < BUILDING_QUEUE_CAP; ++q) {
        train_queue[last][q] = 0u;
    }
    train_queue_count[last]    = 0u;
    silo_missiles[last]        = 0u;
    train_ticks_left[last]     = 0u;
    rally_point_xz[last]       = {};
    mirror_entity[last]        = NULL_ENTITY;
    wonder_type[last]          = 0u;
    garrison_count[last]       = 0u;
    for (u32 g = 0u; g < MAX_BUILDING_GARRISON; ++g) {
        garrison_archetype[last][g] = 0u;
        garrison_hp[last][g]        = 0u;
    }
    active_count = last;
}


u32 compute_city_limit(const BuildingStore& buildings, const TechState& tech, u8 player_id) noexcept {
    u32 limit = 2u + static_cast<u32>(tech.civic_level);
    if (player_owns_wonder(buildings, player_id, WonderType::Pyramids)) {
        limit += 1u;
    }
    return limit;
}

i32 compute_city_economic_radius_m(u8 city_tier, u8 nation_id) noexcept {
    i32 base_m = (city_tier >= 2u) ? 160 : ((city_tier == 1u) ? 128 : 96);
    if (nation_id == static_cast<u8>(NationId::Indians)) {
        base_m = (base_m * 115) / 100;
    }
    return base_m;
}

u32 count_city_farms(const BuildingStore& buildings, u32 city_idx) noexcept {
    if (city_idx >= buildings.active_count) return 0u;
    const u8 pid = buildings.player_id[city_idx];
    const i64 cx = static_cast<i64>(buildings.pos[city_idx].x.raw >> 16);
    const i64 cz = static_cast<i64>(buildings.pos[city_idx].z.raw >> 16);
    const i64 r_m = 170LL;
    u32 farms = 0u;
    for (u32 b = 0u; b < buildings.active_count; ++b) {
        if (buildings.player_id[b] != pid) continue;
        if (static_cast<BuildingType>(buildings.type_id[b]) != BuildingType::Farm) continue;
        const i64 dx = static_cast<i64>(buildings.pos[b].x.raw >> 16) - cx;
        const i64 dz = static_cast<i64>(buildings.pos[b].z.raw >> 16) - cz;
        if (dx * dx + dz * dz <= r_m * r_m) farms++;
    }
    return farms;
}

ResourceBundle compute_escalated_building_cost(
    const BuildingStore& buildings,
    u8 player_id,
    BuildingType type,
    const db::GameDb* game_db_or_null) noexcept
{
    const BuildingSpec spec = resolve_building_spec(type, game_db_or_null);
    u32 existing = 0u;
    const u16 tid = static_cast<u16>(type);
    for (u32 i = 0u; i < buildings.active_count; ++i) {
        if (buildings.player_id[i] == player_id && buildings.type_id[i] == tid) {
            existing++;
        }
    }
    if (existing == 0u) return spec.cost;
    // Rise of Nations escalating duplicate cost: +10% per existing building of same type (capped at +200%)
    u32 pct = 100u + existing * 10u;
    if (pct > 300u) pct = 300u;
    ResourceBundle out = spec.cost;
    for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
        out.milli[r] = (out.milli[r] * static_cast<i64>(pct)) / 100LL;
    }
    return out;
}

u8 compute_city_tier(
    const BuildingStore& buildings,
    u32 city_idx,
    u8 player_age) noexcept
{
    if (city_idx >= buildings.active_count) return 0u;
    const u8 pid = buildings.player_id[city_idx];
    const i64 cx = static_cast<i64>(buildings.pos[city_idx].x.raw >> 16);
    const i64 cz = static_cast<i64>(buildings.pos[city_idx].z.raw >> 16);
    u32 nearby = 0u;
    for (u32 i = 0u; i < buildings.active_count; ++i) {
        if (i == city_idx || buildings.player_id[i] != pid || buildings.completed[i] == 0u) continue;
        const i64 dx = static_cast<i64>(buildings.pos[i].x.raw >> 16) - cx;
        const i64 dz = static_cast<i64>(buildings.pos[i].z.raw >> 16) - cz;
        if (dx * dx + dz * dz <= 160LL * 160LL) nearby++;
    }
    if (nearby >= 8u || player_age >= 5u) return 2u; // Major City
    if (nearby >= 4u || player_age >= 3u) return 1u; // Large City
    return 0u; // Small City
}


} // namespace ron
