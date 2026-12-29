// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/tactical_options.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <format>
#include <string_view>

#include "openmoo2/render/pattern_line.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "tactical_sprites.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kArchive = "COMBAT.LBX";
constexpr std::size_t kEntryBackground = 9, kEntryInfo = 10, kEntryLamp = 2, kEntryDestruct = 3;
constexpr render::Point kInfoSize{68, 19}, kDestructSize{100, 20};

// Is the point inside the box.
[[nodiscard]] bool inside(render::Point at, render::Point corner, render::Point size) noexcept {
    return at.x >= corner.x && at.y >= corner.y && at.x < corner.x + size.x && at.y < corner.y + size.y;
}

}  // namespace

// One drawn page of the slide.
void TacticalOptionsPanel::step() noexcept {
    if (y_ == target_) {
        return;
    }
    y_ = target_ < y_ ? std::max(target_, y_ - kOptionsStep) : std::min(target_, y_ + kOptionsStep);
}

// What lies under a click on the open panel: a button, a lamp or nothing.
TacticalOptionsHit TacticalOptionsPanel::hit(render::Point at) const noexcept {
    using What = TacticalOptionsHit::What;
    at = {at.x - shift.x, at.y - shift.y};
    if (!is_open()) {
        return {};
    }
    if (inside(at, kOptionsInfoAt, kInfoSize)) {
        return {What::info};
    }
    if (inside(at, kOptionsDestructAt, kDestructSize)) {
        return {What::self_destruct};
    }
    for (std::size_t k = 0; k < kTacticalSwitchCount; ++k) {
        if (at.x >= kLampZoneX1 && at.x <= kLampZoneX2 && at.y >= kLampZoneY[k][0] && at.y <= kLampZoneY[k][1]) {
            return {What::flip, static_cast<TacticalSwitch>(k)};
        }
    }
    return {};
}

// Loads the panel's pictures.
Expected<std::shared_ptr<const TacticalOptionsArt>, std::string> load_tactical_options_art(Assets& assets) {
    auto art = std::make_shared<TacticalOptionsArt>();
    std::string error;
    const auto keep = [&error](auto& to, auto&& from) {
        if (from) {
            to = *from;
        } else if (error.empty()) {
            error = std::format("tactical options panel: {}", from.error());
        }
    };
    keep(art->background, assets.sprite(kArchive, kEntryBackground));
    for (std::size_t f = 0; f < 2; ++f) {
        keep(art->lamp[f], tactical_sprite(assets, kArchive, kEntryLamp, f, {}));
        keep(art->info[f], tactical_sprite(assets, kArchive, kEntryInfo, f, {}));
        keep(art->destruct[f], tactical_sprite(assets, kArchive, kEntryDestruct, f, {}));
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const TacticalOptionsArt>(std::move(art));
}

// The panel at its row with the lamps; the buttons once it is open.
void draw_tactical_options(Surface& surface, const TacticalOptionsArt& art, const TacticalOptionsPanel& panel) {
    if (!panel.shown()) {
        return;
    }
    surface.clear_clip();
    const auto [dx, dy] = options_shift({surface.width(), surface.height()});
    const std::int32_t y = panel.y() + dy;
    if (art.background) {
        surface.draw(*art.background, {kOptionsX + dx, y});
    }
    for (std::size_t k = 0; k < kTacticalSwitchCount; ++k) {
        const auto& lamp = art.lamp[panel.switches.on[k] ? 1 : 0];
        if (lamp) {
            const render::Point at{kLampX + dx, y + kLampFirst + static_cast<std::int32_t>(k) * kLampRow};
            surface.draw(*lamp, at);
            if (panel.switches.half_speed && static_cast<TacticalSwitch>(k) == TacticalSwitch::speed && art.lamp[1]) {
                const render::Size size = art.lamp[1]->size;
                surface.set_clip({at.x, at.y, at.x + size.w / 2 - 1, at.y + size.h - 1});
                surface.draw(*art.lamp[1], at);
                surface.clear_clip();
            }
        }
    }
    if (panel.is_open()) {
        if (art.info[0]) {
            surface.draw(*art.info[0], {kOptionsInfoAt.x + dx, kOptionsInfoAt.y + dy});
        }
        if (art.destruct[0]) {
            surface.draw(*art.destruct[0], {kOptionsDestructAt.x + dx, kOptionsDestructAt.y + dy});
        }
    }
}

// The four shield arc lines from the ship and their letters.
void draw_tactical_arcs(Surface& surface, const render::FontSet* fonts, render::Point middle, int facing,
                        int hull_class, unsigned language) {
    if (facing < 0 || facing > 15 || hull_class < 0 || hull_class > 5) {
        return;
    }
    render::LinePattern colour;
    colour.fill(0x54);
    const render::ClipRect map = tactical_map_clip(surface);
    // The far ends of the lines from the ship for the facings 0..3; four facings on they are the same lines again.
    constexpr std::int32_t kFar = 2000, kLong = 9239, kShort = 3827;  // 10000 times the cosine and sine of 67.5 degrees
    constexpr std::array<std::array<render::Point, 4>, 4> kEnds{{
        {{{kFar, kFar}, {-kFar, -kFar}, {kFar, -kFar}, {-kFar, kFar}}},
        {{{kShort, -kLong}, {-kLong, -kShort}, {-kShort, kLong}, {kLong, kShort}}},
        {{{0, kFar}, {-kFar, 0}, {0, -kFar}, {kFar, 0}}},
        {{{kLong, -kShort}, {-kShort, -kLong}, {-kLong, kShort}, {kShort, kLong}}},
    }};
    const auto rest = static_cast<std::size_t>(facing % 4);
    for (const render::Point& end : kEnds[rest]) {
        render::draw_pattern_line(surface.pixels(), middle, {middle.x + end.x, middle.y + end.y}, colour, 0, &map);
    }
    if (fonts == nullptr) {
        return;
    }
    // The letters: distance from the ship's middle by hull class; with the facing the next one comes to the same place.
    constexpr std::array<std::int32_t, 6> kDistance{15, 22, 25, 30, 33, 33};
    constexpr std::array<std::string_view, 4> kUsual{"F", "R", "B", "L"}, kItalian{"A", "D", "I", "S"};
    const std::array<std::string_view, 4>& letters = language == 4 ? kItalian : kUsual;
    const std::int32_t r = kDistance[static_cast<std::size_t>(hull_class)];
    const std::int32_t far = r * 23 / 25, near = r * 19 / 50;
    const std::array<render::Point, 4> first{{{r, 0}, {far, -near}, {r, -r}, {near, -far}}};
    render::TextStyle style;
    style.font = 0;
    style.colours = {0x81, 0x89, 0x89, 0x89, 0x89, 0x89, 0x89, 0x89};
    render::Point at = first[rest];
    for (int k = 0; k < 4; ++k) {
        const auto letter = static_cast<std::size_t>((facing / 4 + k) % 4);
        render::draw_text(surface.pixels(), *fonts, style, {middle.x + at.x - 2, middle.y + at.y - 3}, letters[letter],
                          &map);
        at = {-at.y, at.x};  // a quarter turn clockwise
    }
}

// A line every 20 pixels over the map.
void draw_tactical_grid(Surface& surface, const std::optional<render::ClipRect>& field) {
    const render::ClipRect f =
        field.value_or(render::ClipRect{0, 0, surface.width() - 1, tactical_map_height(surface.height()) - 1});
    for (std::int32_t x = f.x1; x <= f.x2; x += kTacticalCell) {
        for (std::int32_t y = f.y1; y <= f.y2; ++y) {
            surface.pixels().put({x, y}, kGridColour);
        }
    }
    for (std::int32_t y = f.y1; y <= f.y2; y += kTacticalCell) {
        for (std::int32_t x = f.x1; x <= f.x2; ++x) {
            surface.pixels().put({x, y}, kGridColour);
        }
    }
}

}  // namespace openmoo2::ui
