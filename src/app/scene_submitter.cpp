// DOMINION 2026 — World Scene Feed Submitter Implementation (Ticket T0.9 / VS-08)

#include "app/scene_submitter.hpp"
#include "render/entity_types.hpp"
#include "render/overlay_types.hpp"
#include "sim/sim_world.hpp"

#include <algorithm>
#include <cmath>

namespace ron::app {

using render::Blip;
using render::EntityFeed;
using render::EntityInstance;
using render::HeightSampler;
using render::Vec4;
using render::WorldOverlays;
using render::entity_pack_ids;
using render::overlay_palette;

void stamp_world_decals(WorldOverlays& overlays, const bridge::RenderSnapshot& snap) {
    for (u32 b = 0u; b < snap.building_count; ++b) {
        const auto& rb = snap.buildings[b];
        const auto bt = static_cast<BuildingType>(rb.type_id);
        if (bt == BuildingType::CityCenter) {
            overlays.stamp_city_plaza(rb.x, rb.z, 25.0f, 0.90f);
            auto stamp_rect_wheat = [&](float rx, float rz) {
                for (int gx = -1; gx <= 1; gx += 2) {
                    for (int gz = -1; gz <= 1; gz += 2) {
                        overlays.stamp_farm_plot(rx + static_cast<float>(gx) * 4.6f,
                                                 rz + static_cast<float>(gz) * 4.0f, 6.8f, 0.88f);
                    }
                }
            };
            const float f1x = rb.x - 30.0f, f1z = rb.z + 16.0f;
            const float f2x = rb.x - 32.0f, f2z = rb.z - 14.0f;
            stamp_rect_wheat(f1x, f1z);
            stamp_rect_wheat(f2x, f2z);
            overlays.stamp_road_segment(rb.x, rb.z, f1x, f1z, 3.6f, 0.48f);
            overlays.stamp_road_segment(rb.x, rb.z, f2x, f2z, 3.6f, 0.48f);
        } else if (bt == BuildingType::Market) {
            overlays.stamp_city_plaza(rb.x, rb.z, 18.0f, 0.88f);
        } else if (bt == BuildingType::Farm) {
            overlays.stamp_farm_plot(rb.x, rb.z, 18.0f, 0.94f);
        } else if (bt == BuildingType::Barracks || bt == BuildingType::Fort) {
            overlays.stamp_city_plaza(rb.x, rb.z, 14.0f, 0.80f);
        } else if (bt == BuildingType::Mine || bt == BuildingType::LumberCamp || bt == BuildingType::OilWell) {
            overlays.stamp_city_plaza(rb.x, rb.z, 10.5f, 0.52f);
        }
    }
    u32 oil_seq = 9000u;
    for (u32 r = 0u; r < snap.resource_node_count; ++r) {
        const auto& rn = snap.resource_nodes[r];
        if (rn.amount == 0u) continue;
        if (rn.kind == static_cast<u8>(ResourceNodeKind::OilField)) {
            overlays.stamp_city_plaza(rn.x, rn.z, 10.5f, 0.44f);
            (void)overlays.craters().enqueue(render::CraterSplat{
                rn.x, rn.z, 8.0f, 0.35f, 0.92f, 1.10f, oil_seq++, 0u });
        }
    }
    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        float cx = 0.0f, cz = 0.0f;
        bool has_city = false;
        for (u32 b = 0u; b < snap.building_count; ++b) {
            if (snap.buildings[b].player_id == pid && static_cast<BuildingType>(snap.buildings[b].type_id) == BuildingType::CityCenter) {
                cx = snap.buildings[b].x;
                cz = snap.buildings[b].z;
                has_city = true;
                break;
            }
        }
        if (!has_city) continue;
        for (u32 b = 0u; b < snap.building_count; ++b) {
            if (snap.buildings[b].player_id != pid) continue;
            const auto bt = static_cast<BuildingType>(snap.buildings[b].type_id);
            const float bx = snap.buildings[b].x;
            const float bz = snap.buildings[b].z;
            if (bt == BuildingType::Market || bt == BuildingType::Barracks || bt == BuildingType::University) {
                overlays.stamp_road_segment(cx, cz, bx, bz, 6.5f, 0.84f);
            } else if (bt == BuildingType::Mine || bt == BuildingType::LumberCamp || bt == BuildingType::OilWell) {
                overlays.stamp_road_segment(cx, cz, bx, bz, 5.2f, 0.54f);
            }
        }
        for (u32 r = 0u; r < snap.resource_node_count; ++r) {
            if (snap.resource_nodes[r].amount == 0u) continue;
            const float dx = snap.resource_nodes[r].x - cx;
            const float dz = snap.resource_nodes[r].z - cz;
            if (dx * dx + dz * dz <= 185.0f * 185.0f) {
                overlays.stamp_road_segment(cx, cz, snap.resource_nodes[r].x, snap.resource_nodes[r].z, 4.8f, 0.52f);
            }
        }
    }
}

void reveal_initial_capital(WorldOverlays& overlays, float cx, float cz) {
    overlays.fog().begin_frame();
    overlays.fog().reveal_circle(cx, cz, 460.0f);
    overlays.fog().commit();
    overlays.fog_gpu().snap();
}

void map_archetype_to_visual(u32 arch, u8 player_age, u32& out_model,
                             float& out_scale, u8 wonder_variant) noexcept {
    const bridge::VisualModelMapping m = bridge::map_archetype_era_visual(arch, player_age, wonder_variant);
    out_model = m.model_id;
    out_scale = m.scale;
}

void populate_scene_feed(
    EntityFeed& feed,
    std::vector<Blip>& blips,
    const bridge::RenderSnapshot& snap,
    const bridge::SimBridge& sim_bridge,
    const HeightSampler& sampler,
    const std::vector<WorldProp>& world_props,
    float time_sec,
    bool fog_enabled)
{
    feed.clear();
    blips.clear();

    for (u32 i = 0u; i < snap.entity_count; ++i) {
        EntityInstance inst = snap.entities[i];
        const u32 arch  = inst.model();
        const u32 owner = inst.owner();
        const u32 flg   = inst.flags();
        u32 vis_model = 4u;
        float vis_scale = 1.0f;
        const u8 owner_age = (owner < MAX_PLAYERS) ? snap.player_age[owner] : 0u;
        u8 wonder_var = 0u;
        if (arch == 113u) {
            for (u32 bi = 0u; bi < snap.building_count; ++bi) {
                if (snap.buildings[bi].mirror_handle == snap.entity_handles[i]) {
                    const u8 wt = snap.buildings[bi].wonder_type;
                    if (wt > 0u && wt < static_cast<u8>(WonderType::Count)) {
                        wonder_var = get_wonder_spec(static_cast<WonderType>(wt)).visual_variant;
                    }
                    break;
                }
            }
        }
        map_archetype_to_visual(arch, owner_age, vis_model, vis_scale, wonder_var);
        inst.ids   = entity_pack_ids(vis_model, owner, flg);
        inst.scale = vis_scale;
        if (arch >= 100u) {
            const float r_fp = (arch == 100u) ? 11.0f : 8.0f;
            float gy = sample_building_ground_y(sampler, inst.pos_curr[0], inst.pos_curr[2], r_fp, 1.4f);
            for (u32 bi = 0u; bi < snap.building_count; ++bi) {
                if (snap.buildings[bi].mirror_handle == snap.entity_handles[i]) {
                    if (snap.buildings[bi].completed == 0u) {
                        const float prog = std::clamp(snap.buildings[bi].progress, 0.10f, 1.0f);
                        gy -= (1.0f - prog) * 3.6f;
                        inst.scale = vis_scale * (0.72f + 0.28f * prog);
                    }
                    break;
                }
            }
            inst.pos_prev[1] = gy;
            inst.pos_curr[1] = gy;
        } else if (arch == ARCHETYPE_FIGHTER || arch == ARCHETYPE_BOMBER || arch == ARCHETYPE_UCAV || arch == ARCHETYPE_FPV) {
            const float g_prev = std::max(0.0f, sampler.height_m(inst.pos_prev[0], inst.pos_prev[2]));
            const float g_curr = std::max(0.0f, sampler.height_m(inst.pos_curr[0], inst.pos_curr[2]));
            const float cruise = (arch == ARCHETYPE_FPV) ? 14.0f : ((arch == ARCHETYPE_BOMBER) ? 26.0f : 21.0f);
            const float bob = std::sin(time_sec * 2.1f + static_cast<float>(i) * 0.73f) * 0.65f;
            inst.pos_prev[1] = g_prev + cruise + bob;
            inst.pos_curr[1] = g_curr + cruise + bob;
        } else if (arch == ARCHETYPE_WARSHIP || arch == ARCHETYPE_SUBMARINE || arch == ARCHETYPE_FISHING_BOAT || arch == ARCHETYPE_NAVAL_TRANSPORT) {
            const float w_prev = std::max(0.0f, sampler.height_m(inst.pos_prev[0], inst.pos_prev[2]));
            const float w_curr = std::max(0.0f, sampler.height_m(inst.pos_curr[0], inst.pos_curr[2]));
            const float sub_off = (arch == ARCHETYPE_SUBMARINE) ? -0.35f : 0.18f;
            const float wave = std::sin(time_sec * 1.7f + static_cast<float>(i) * 1.11f) * 0.14f;
            inst.pos_prev[1] = w_prev + sub_off + wave;
            inst.pos_curr[1] = w_curr + sub_off + wave;
        } else {
            inst.pos_prev[1] = sampler.height_m(inst.pos_prev[0], inst.pos_prev[2]);
            inst.pos_curr[1] = sampler.height_m(inst.pos_curr[0], inst.pos_curr[2]);
        }
        feed.add(inst);

        if (blips.size() < 1024u) {
            bool show_blip = (owner == 0u || !fog_enabled);
            if (!show_blip) {
                const u32 fx_c = static_cast<u32>(std::clamp(static_cast<int>(inst.pos_curr[0] * (512.0f / 4096.0f)), 0, 511));
                const u32 fz_c = static_cast<u32>(std::clamp(static_cast<int>(inst.pos_curr[2] * (512.0f / 4096.0f)), 0, 511));
                const u8 fv = snap.fog_vis[fz_c * 512u + fx_c];
                show_blip = (arch >= 100u) ? (fv >= 128u) : (fv >= 255u);
            }
            if (show_blip) {
                const Vec4 c = overlay_palette(static_cast<u8>(owner + 1u));
                const u32 shape_a = (arch == 100u) ? 254u : 255u;
                const u32 rgba = (shape_a << 24)
                               | (static_cast<u32>(std::clamp(c.z * 255.0f, 0.0f, 255.0f)) << 16)
                               | (static_cast<u32>(std::clamp(c.y * 255.0f, 0.0f, 255.0f)) << 8)
                               |  static_cast<u32>(std::clamp(c.x * 255.0f, 0.0f, 255.0f));
                const float rad = (arch == 100u) ? 6.5f : ((arch >= 100u) ? 4.0f : 2.2f);
                blips.push_back(Blip{ inst.pos_curr[0], inst.pos_curr[2], rgba, rad });
            }
        }
    }

    // Dying unit corpses playing full 12-frame Die fall animation
    if (sim_bridge.dying_corpse_count() > 0u) {
        bridge::DyingCorpse corpse_buf[64]{};
        const u32 cn = sim_bridge.copy_dying_corpses(corpse_buf, 64u);
        for (u32 ci = 0u; ci < cn; ++ci) {
            EntityInstance inst = corpse_buf[ci].instance;
            u32 vis_model = 4u;
            float vis_scale = 1.0f;
            const u8 owner_age = (corpse_buf[ci].player_id < MAX_PLAYERS)
                               ? snap.player_age[corpse_buf[ci].player_id] : 0u;
            map_archetype_to_visual(corpse_buf[ci].archetype_id, owner_age, vis_model, vis_scale);
            inst.ids   = entity_pack_ids(vis_model, corpse_buf[ci].player_id & 0x0Fu, 0u);
            inst.scale = vis_scale;
            const float gy = sampler.height_m(inst.pos_curr[0], inst.pos_curr[2]);
            const float sink = std::max(0.0f, inst.anim_t - 0.75f) * 1.4f;
            inst.pos_prev[1] = gy - sink;
            inst.pos_curr[1] = gy - sink;
            feed.add(inst);
        }
    }

    // Rising construction scaffolding around incomplete buildings
    {
        EntityInstance scaff_buf[64]{};
        const u32 sn = bridge::SimBridge::emit_construction_scaffolding(snap, scaff_buf, 64u);
        for (u32 si = 0u; si < sn; ++si) {
            const float gy = sample_building_ground_y(sampler, scaff_buf[si].pos_curr[0], scaff_buf[si].pos_curr[2], 8.0f, 0.8f);
            scaff_buf[si].pos_prev[1] = gy;
            scaff_buf[si].pos_curr[1] = gy;
            feed.add(scaff_buf[si]);
        }
    }

    // Rich 3D Resource Clusters & Cartographic Minimap Markers
    auto near_city_plaza = [&](float px, float pz) -> bool {
        for (u32 b = 0u; b < snap.building_count; ++b) {
            if (snap.buildings[b].type_id == 0u) {
                const float dx = px - snap.buildings[b].x;
                const float dz = pz - snap.buildings[b].z;
                if (dx * dx + dz * dz < 28.0f * 28.0f) return true;
            }
        }
        return false;
    };
    auto near_active_unit = [&](float px, float pz) -> bool {
        constexpr float CLEAR_R2 = 5.5f * 5.5f;
        for (u32 i = 0u; i < snap.entity_count; ++i) {
            const auto& ei = snap.entities[i];
            if (ei.hp <= 0.0f) continue;
            const float dx = px - ei.pos_curr[0];
            const float dz = pz - ei.pos_curr[2];
            if (dx * dx + dz * dz < CLEAR_R2) return true;
        }
        return false;
    };
    auto push_prop = [&](u32 model_id, float px, float pz, float sc, float yaw) {
        EntityInstance pi{};
        const float py = sampler.height_m(px, pz);
        pi.pos_prev[0] = pi.pos_curr[0] = px;
        pi.pos_prev[1] = pi.pos_curr[1] = py;
        pi.pos_prev[2] = pi.pos_curr[2] = pz;
        pi.yaw_prev = pi.yaw_curr = yaw;
        pi.scale = sc;
        pi.hp = 1.0f;
        pi.ids = entity_pack_ids(model_id, 0u, render::FLAG_NEUTRAL_PROP);
        feed.add(pi);
    };

    for (u32 r = 0u; r < snap.resource_node_count; ++r) {
        const auto& rn = snap.resource_nodes[r];
        if (rn.amount == 0u) continue;
        const u32 h0 = (r + 1u) * 2654435761u;

        if (rn.kind == 0u) {
            const u32 tree_count = 12u + (r % 5u);
            for (u32 t = 0u; t < tree_count; ++t) {
                const u32 ht = h0 ^ (t * 2246822519u);
                const float ang = static_cast<float>(t) * (6.28318f / static_cast<float>(tree_count))
                                + static_cast<float>(ht & 255u) * (0.45f / 255.0f);
                const float ring = (t < 4u) ? (3.5f + static_cast<float>((ht >> 8) & 255u) * (4.5f / 255.0f))
                                            : (9.0f + static_cast<float>((ht >> 8) & 255u) * (9.5f / 255.0f));
                const float tx = rn.x + std::cos(ang) * ring;
                const float tz = rn.z + std::sin(ang) * ring;
                if (near_city_plaza(tx, tz) || near_active_unit(tx, tz)) continue;
                const u32 tree_mid = ((t % 3u) == 0u) ? 54u : 55u;
                const float h01 = static_cast<float>((ht >> 20) & 255u) / 255.0f;
                const float tsc = 0.90f + 0.52f * h01;
                const float tyaw = static_cast<float>((ht >> 12) & 255u) * (6.28318f / 255.0f);
                push_prop(tree_mid, tx, tz, tsc, tyaw);
            }
            for (u32 u = 0u; u < 4u; ++u) {
                const float ang = static_cast<float>(u) * 1.5708f + 0.52f;
                const float bx = rn.x + std::cos(ang) * (5.5f + static_cast<float>(u) * 1.6f);
                const float bz = rn.z + std::sin(ang) * (5.5f + static_cast<float>(u) * 1.6f);
                if (!near_city_plaza(bx, bz) && !near_active_unit(bx, bz)) {
                    push_prop((u < 3u) ? 58u : 57u, bx, bz, (u < 3u) ? 1.05f : 0.60f, ang);
                }
            }
        } else if (rn.kind == 1u) {
            push_prop(61u, rn.x,         rn.z,         2.05f, 0.30f);
            push_prop(61u, rn.x - 4.2f,  rn.z + 2.8f,  1.45f, 2.15f);
            push_prop(61u, rn.x + 3.6f,  rn.z - 3.4f,  1.25f, 4.40f);
            push_prop(57u, rn.x + 5.2f,  rn.z + 2.4f,  1.65f, 1.90f);
            push_prop(57u, rn.x - 5.0f,  rn.z - 3.8f,  1.35f, 3.55f);
            push_prop(57u, rn.x + 1.0f,  rn.z + 5.4f,  1.05f, 0.85f);
            push_prop(60u, rn.x + 2.4f,  rn.z + 1.2f,  0.82f, 1.10f);
            push_prop(60u, rn.x - 2.6f,  rn.z - 1.5f,  0.68f, 3.80f);
        } else if (rn.kind == 2u) {
            push_prop(62u, rn.x,        rn.z,        1.55f, 0.0f);
            push_prop(57u, rn.x + 5.2f, rn.z + 3.4f, 0.72f, 0.6f);
            push_prop(57u, rn.x - 5.0f, rn.z + 3.8f, 0.68f, 2.2f);
            push_prop(57u, rn.x + 4.4f, rn.z - 4.5f, 0.64f, 3.9f);
            push_prop(57u, rn.x - 4.6f, rn.z - 4.2f, 0.70f, 5.1f);
        } else if (rn.kind == 3u) {
            push_prop(64u, rn.x,        rn.z,        2.35f, 0.5f);
            push_prop(64u, rn.x + 5.8f, rn.z - 2.6f, 1.15f, 1.4f);
            push_prop(64u, rn.x - 5.4f, rn.z + 3.2f, 1.08f, 2.8f);
            push_prop(57u, rn.x + 3.6f, rn.z + 5.2f, 1.05f, 0.7f);
            push_prop(57u, rn.x - 4.2f, rn.z - 4.8f, 0.96f, 4.1f);
        } else if (rn.kind == 4u) {
            push_prop(56u, rn.x - 3.5f, rn.z - 2.5f, 0.92f, 0.4f);
            push_prop(58u, rn.x + 3.2f, rn.z + 2.0f, 1.35f, 1.6f);
            push_prop(58u, rn.x - 2.8f, rn.z + 3.4f, 1.20f, 3.1f);
            push_prop(60u, rn.x + 1.2f, rn.z - 1.8f, 1.15f, 0.8f);
        } else if (rn.kind == 5u) {
            push_prop(58u, rn.x,        rn.z,        1.50f, 0.2f);
            push_prop(58u, rn.x + 4.0f, rn.z - 2.5f, 1.30f, 1.8f);
            push_prop(58u, rn.x - 3.8f, rn.z + 2.8f, 1.25f, 3.4f);
            push_prop(60u, rn.x + 2.2f, rn.z + 3.2f, 1.10f, 2.4f);
            push_prop(60u, rn.x - 2.5f, rn.z - 3.0f, 0.95f, 4.7f);
        } else if (rn.kind == 6u) {
            push_prop(63u, rn.x,        rn.z,        1.85f, 0.5f);
            push_prop(63u, rn.x + 3.6f, rn.z - 2.4f, 1.30f, 2.1f);
            push_prop(63u, rn.x - 3.2f, rn.z + 2.8f, 1.20f, 4.0f);
            push_prop(57u, rn.x + 4.8f, rn.z + 3.0f, 1.15f, 1.1f);
            push_prop(61u, rn.x - 4.4f, rn.z - 2.8f, 1.10f, 3.3f);
        } else {
            push_prop(63u, rn.x,        rn.z,        1.90f, 0.9f);
            push_prop(63u, rn.x - 3.4f, rn.z - 2.2f, 1.35f, 2.6f);
            push_prop(60u, rn.x + 3.5f, rn.z + 1.8f, 1.25f, 1.4f);
            push_prop(60u, rn.x - 1.5f, rn.z + 3.6f, 1.05f, 4.2f);
            push_prop(57u, rn.x + 4.2f, rn.z - 3.2f, 1.00f, 5.0f);
        }

        if (blips.size() < 1180u) {
            bool show_rn = !fog_enabled;
            if (!show_rn) {
                const u32 fx_c = static_cast<u32>(std::clamp(static_cast<int>(rn.x * (512.0f / 4096.0f)), 0, 511));
                const u32 fz_c = static_cast<u32>(std::clamp(static_cast<int>(rn.z * (512.0f / 4096.0f)), 0, 511));
                show_rn = (snap.fog_vis[fz_c * 512u + fx_c] >= 128u);
            }
            if (show_rn) {
                u32 rgba = 0xFF40D050u;
                float rad = 2.6f;
                if (rn.kind == 1u) { rgba = 0xFFD8D8E8u; rad = 2.8f; }
                else if (rn.kind == 2u) { rgba = 0xFFE88830u; rad = 2.8f; }
                else if (rn.kind == 3u) { rgba = 0xFD30E0FFu; rad = 4.2f; }
                else if (rn.kind == 4u) { rgba = 0xFDEB8FF5u; rad = 4.6f; }
                else if (rn.kind == 5u) { rgba = 0xFD38A4FFu; rad = 4.6f; }
                else if (rn.kind == 6u) { rgba = 0xFD52FF7Au; rad = 4.6f; }
                else if (rn.kind >= 7u) { rgba = 0xFDFFF06Bu; rad = 4.6f; }
                blips.push_back(Blip{ rn.x, rn.z, rgba, rad });
            }
        }
    }

    // Decorative continent forests & highland boulders
    for (const WorldProp& wp : world_props) {
        EntityInstance pi{};
        pi.pos_prev[0] = pi.pos_curr[0] = wp.x;
        pi.pos_prev[1] = pi.pos_curr[1] = wp.y;
        pi.pos_prev[2] = pi.pos_curr[2] = wp.z;
        pi.yaw_prev = pi.yaw_curr = wp.yaw;
        pi.scale = wp.scale;
        pi.hp = 1.0f;
        pi.ids = entity_pack_ids(wp.model_id, 0u, render::FLAG_NEUTRAL_PROP);
        feed.add(pi);
    }

    // Living City Center suburb houses (grow with player Age)
    for (u32 b = 0u; b < snap.building_count; ++b) {
        const auto& bi = snap.buildings[b];
        if (bi.type_id != 0u || bi.completed == 0u) continue;
        const u32 p_age = (bi.player_id < MAX_PLAYERS) ? static_cast<u32>(snap.player_age[bi.player_id]) : 0u;
        const u32 houses = 2u + std::min(4u, p_age);
        for (u32 h = 0u; h < houses; ++h) {
            const float ang = static_cast<float>(h) * (6.28318f / static_cast<float>(houses)) + 0.45f;
            const float dist = 19.0f + static_cast<float>(h & 1u) * 5.0f;
            const float hx = std::clamp(bi.x + std::cos(ang) * dist, 16.0f, 4080.0f);
            const float hz = std::clamp(bi.z + std::sin(ang) * dist, 16.0f, 4080.0f);
            const float hy = sample_building_ground_y(sampler, hx, hz, 3.5f, 0.9f);
            if (hy < 0.5f) continue;
            EntityInstance hi{};
            hi.pos_prev[0] = hi.pos_curr[0] = hx;
            hi.pos_prev[1] = hi.pos_curr[1] = hy;
            hi.pos_prev[2] = hi.pos_curr[2] = hz;
            hi.yaw_prev = hi.yaw_curr = ang + 1.57f;
            hi.scale = 0.72f;
            hi.hp = 1.0f;
            const u8 h_age = (bi.player_id < MAX_PLAYERS) ? snap.player_age[bi.player_id] : 0u;
            const u32 house_model = (h_age >= 5u) ? 82u : ((h_age >= 3u) ? 81u : 39u);
            hi.ids = entity_pack_ids(house_model, bi.player_id, 0u);
            feed.add(hi);
        }
    }

    // 3D visible projectile meshes (arrows/shells/missiles)
    for (u32 pr = 0u; pr < snap.projectile_count; ++pr) {
        const auto& rp = snap.projectiles[pr];
        const float dx = rp.pos_curr[0] - rp.pos_prev[0];
        const float dz = rp.pos_curr[2] - rp.pos_prev[2];
        const float yaw = (dx * dx + dz * dz > 1e-6f) ? std::atan2(dx, dz) : 0.0f;
        u32 pmodel = 65u; float pscale = 0.45f;
        if (rp.kind == 1u || rp.kind == 3u) { pmodel = 66u; pscale = 0.65f; }
        else if (rp.kind == 2u || rp.kind == 4u || rp.kind == 5u) { pmodel = 68u; pscale = 0.95f; }
        const float g0 = sampler.height_m(rp.pos_prev[0], rp.pos_prev[2]);
        const float g1 = sampler.height_m(rp.pos_curr[0], rp.pos_curr[2]);
        EntityInstance pi{};
        pi.pos_prev[0] = rp.pos_prev[0]; pi.pos_prev[1] = g0 + rp.pos_prev[1] + 1.5f; pi.pos_prev[2] = rp.pos_prev[2];
        pi.pos_curr[0] = rp.pos_curr[0]; pi.pos_curr[1] = g1 + rp.pos_curr[1] + 1.5f; pi.pos_curr[2] = rp.pos_curr[2];
        pi.yaw_prev = pi.yaw_curr = yaw;
        pi.scale = pscale;
        pi.hp = 1.0f;
        pi.ids = entity_pack_ids(pmodel, rp.player_id, render::FLAG_NEUTRAL_PROP);
        feed.add(pi);
    }
}

} // namespace ron::app
