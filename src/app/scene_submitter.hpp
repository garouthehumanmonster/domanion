#pragma once
// DOMINION 2026 — World Scene Feed Submitter (Ticket T0.9 / VS-08)
// Transforms RenderSnapshot into EntityFeed instances (units, buildings, corpses,
// scaffolding, resource clusters, props, suburbs, projectiles) and minimap Blips.

#include "app/match_setup.hpp"
#include "bridge/sim_bridge.hpp"
#include "render/entity_feed.hpp"
#include "render/height_sampler.hpp"
#include "render/minimap_renderer.hpp"
#include "render/world_overlays.hpp"

#include <vector>

namespace ron::app {

void stamp_world_decals(render::WorldOverlays& overlays, const bridge::RenderSnapshot& snap);
void reveal_initial_capital(render::WorldOverlays& overlays, float cx, float cz);

void map_archetype_to_visual(u32 arch, u8 player_age, u32& out_model,
                             float& out_scale, u8 wonder_variant = 0u) noexcept;

void populate_scene_feed(
    render::EntityFeed& feed,
    std::vector<render::Blip>& blips,
    const bridge::RenderSnapshot& snap,
    const bridge::SimBridge& sim_bridge,
    const render::HeightSampler& sampler,
    const std::vector<WorldProp>& world_props,
    float time_sec,
    bool fog_enabled);

} // namespace ron::app
