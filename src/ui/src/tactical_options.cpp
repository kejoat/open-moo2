// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/tactical_options.hpp"

#include <algorithm>
#include <format>

#include "tactical_sprites.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kArchive = "COMBAT.LBX";
constexpr std::size_t kEntryBackground = 9, kEntryInfo = 10, kEntryLamp = 2, kEntryDestruct = 3;
// A click on a lamp's row: the whole width of the picture, 16 pixels from just above the lamp (hypothesis: the
// original's field sizes are not read yet).
constexpr std::int32_t kRowAbove = 4, kRowHeight = 16;
constexpr render::Point kInfoSize{68, 19}, kDestructSize{100, 20};

[[nodiscard]] bool inside(render::Point at, render::Point corner, render::Point size) noexcept {
    return at.x >= corner.x && at.y >= corner.y && at.x < corner.x + size.x && at.y < corner.y + size.y;
}

}  // namespace

void TacticalOptionsPanel::step() noexcept {
    if (y_ == target_) {
        return;
    }
    y_ = target_ < y_ ? std::max(target_, y_ - kOptionsStep) : std::min(target_, y_ + kOptionsStep);
}

TacticalOptionsHit TacticalOptionsPanel::hit(render::Point at) const noexcept {
    using What = TacticalOptionsHit::What;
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
        const std::int32_t y = kOptionsOpenY + kLampFirst + static_cast<std::int32_t>(k) * kLampRow - kRowAbove;
        if (inside(at, {kOptionsX, y}, {kOptionsPictureW, kRowHeight})) {
            return {What::flip, static_cast<TacticalSwitch>(k)};
        }
    }
    return {};
}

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

void draw_tactical_options(Surface& surface, const TacticalOptionsArt& art, const TacticalOptionsPanel& panel) {
    if (!panel.shown()) {
        return;
    }
    surface.clear_clip();
    const std::int32_t y = panel.y();
    if (art.background) {
        surface.draw(*art.background, {kOptionsX, y});
    }
    for (std::size_t k = 0; k < kTacticalSwitchCount; ++k) {
        const auto& lamp = art.lamp[panel.switches.on[k] ? 1 : 0];
        if (lamp) {
            surface.draw(*lamp, {kLampX, y + kLampFirst + static_cast<std::int32_t>(k) * kLampRow});
        }
    }
    if (panel.is_open()) {
        if (art.info[0]) {
            surface.draw(*art.info[0], kOptionsInfoAt);
        }
        if (art.destruct[0]) {
            surface.draw(*art.destruct[0], kOptionsDestructAt);
        }
    }
}

void draw_tactical_grid(Surface& surface) {
    constexpr std::int32_t kW = 640, kH = 351;
    for (std::int32_t x = 20; x < kW; x += 20) {
        for (std::int32_t y = 0; y < kH; ++y) {
            surface.pixels().put({x, y}, kGridColour);
        }
    }
    for (std::int32_t y = 20; y < kH; y += 20) {
        for (std::int32_t x = 0; x < kW; ++x) {
            surface.pixels().put({x, y}, kGridColour);
        }
    }
}

}  // namespace openmoo2::ui
