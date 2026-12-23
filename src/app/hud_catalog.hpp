#pragma once
// DOMINION 2026 — HUD Catalog, Theme Tokens & Transient Feedback (Ticket T0.5 / VS-04)
// Pure UI metadata, naming, icon mapping, cost formatting, nation specs, and toast/alert feeds.

#include "core/types.hpp"
#include "render/overlay_types.hpp"
#include "sim/buildings_tech.hpp"
#include "bridge/hud_audio.hpp"

#include <cstdio>

namespace ron::app {

// Atmospheric Elevation Design Tokens (#08090e obsidian canvas, 1px hairline borders, WCAG AA >= 4.5:1)
namespace ui_theme {
    inline constexpr render::Vec4 CANVAS      {0.031f, 0.035f, 0.055f, 0.96f}; // #08090e
    inline constexpr render::Vec4 SURFACE     {0.051f, 0.063f, 0.094f, 0.96f}; // #0d1018
    inline constexpr render::Vec4 ELEVATED    {0.078f, 0.098f, 0.145f, 0.95f}; // #141925
    inline constexpr render::Vec4 HOVER       {0.110f, 0.137f, 0.204f, 0.98f}; // #1c2334
    inline constexpr render::Vec4 BORDER      {1.000f, 1.000f, 1.000f, 0.12f}; // 1px subtle hairline
    inline constexpr render::Vec4 BORDER_HI   {1.000f, 1.000f, 1.000f, 0.22f};
    inline constexpr render::Vec4 ACCENT      {0.878f, 0.722f, 0.329f, 1.00f}; // #e0b854 restrained brass
    inline constexpr render::Vec4 ACCENT_DIM  {0.878f, 0.722f, 0.329f, 0.42f};
    inline constexpr render::Vec4 TEXT_PRI    {0.949f, 0.961f, 0.984f, 1.00f}; // #f2f5fb (>14:1 on #08090e)
    inline constexpr render::Vec4 TEXT_SEC    {0.706f, 0.749f, 0.824f, 1.00f}; // #b4bfd2 (>8:1)
    inline constexpr render::Vec4 TEXT_MUTED  {0.525f, 0.569f, 0.651f, 1.00f}; // #8691a6 (>5:1)
    inline constexpr render::Vec4 EMERALD     {0.204f, 0.827f, 0.478f, 1.00f}; // #34d37a
    inline constexpr render::Vec4 CYAN        {0.320f, 0.840f, 0.960f, 1.00f}; // #52d6f5
    inline constexpr render::Vec4 AMBER       {0.961f, 0.722f, 0.239f, 1.00f}; // #f5b83d
    inline constexpr render::Vec4 CRIMSON     {0.937f, 0.302f, 0.275f, 1.00f}; // #ef4d46
    inline constexpr render::Vec4 SCRIM       {0.015f, 0.020f, 0.035f, 0.68f};
} // namespace ui_theme

struct HudToast {
    char         text[128]{};
    float        ttl_sec{0.0f};
    render::Vec4 color{0.95f, 0.96f, 0.98f, 1.0f};

    void show(const char* msg,
              render::Vec4 col = render::Vec4{0.40f, 0.95f, 0.55f, 1.0f},
              float dur = 2.6f) noexcept {
        std::snprintf(text, sizeof(text), "%s", msg ? msg : "");
        color = col;
        ttl_sec = dur;
    }
};

struct OrderMarker {
    float wx{0.0f};
    float wz{0.0f};
    float ttl_sec{0.0f};
    bool  attack{false};
};

struct TacticalAlertItem {
    char         text[56]{};
    float        world_x{2048.0f};
    float        world_z{2048.0f};
    render::Vec4 color{1.0f, 0.85f, 0.35f, 1.0f};
    float        ttl{0.0f};
};

struct TacticalAlertFeed {
    static constexpr u32 CAP = 5u;
    TacticalAlertItem items[CAP]{};
    u32 count{0u};

    void push(const char* msg, float wx, float wz, render::Vec4 col, float ttl_sec = 12.0f) noexcept {
        if (!msg) return;
        const u32 shift = (count < CAP) ? count : (CAP - 1u);
        for (u32 i = shift; i > 0u; --i) items[i] = items[i - 1u];
        std::snprintf(items[0].text, sizeof(items[0].text), "%s", msg);
        items[0].world_x = wx;
        items[0].world_z = wz;
        items[0].color   = col;
        items[0].ttl     = ttl_sec;
        if (count < CAP) ++count;
    }

    void update(float dt) noexcept {
        u32 write = 0u;
        for (u32 i = 0u; i < count; ++i) {
            items[i].ttl -= dt;
            if (items[i].ttl > 0.0f) {
                if (write != i) items[write] = items[i];
                ++write;
            }
        }
        count = write;
    }
};

struct NationSpec {
    const char* name;
    const char* tag;
    const char* bonus_desc;
};

inline constexpr int K_NUM_NATIONS = 12;
extern const NationSpec K_NATIONS[K_NUM_NATIONS];
extern const char* const K_NATION_POWERS[K_NUM_NATIONS];

[[nodiscard]] const char*  building_short_name(BuildingType bt) noexcept;
[[nodiscard]] const char*  unit_counter_hint(u16 arch) noexcept;
[[nodiscard]] const char*  unit_archetype_name(u16 arch) noexcept;
[[nodiscard]] u32          unit_archetype_icon(u16 arch) noexcept;
[[nodiscard]] const char*  selection_context_header(bridge::SelectionContext ctx, u8 build_page) noexcept;
[[nodiscard]] u32          command_action_art_cell(bridge::CommandCardAction act) noexcept;
[[nodiscard]] const char*  tech_display_name(u8 tech_id) noexcept;
void                       format_bundle_cost(const ResourceBundle& b, char* buf, size_t cap) noexcept;
[[nodiscard]] const char*  wonder_bonus_short(WonderType wt) noexcept;
[[nodiscard]] render::Vec4 era_accent_color(u8 age) noexcept;

} // namespace ron::app
