// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/tactical_options.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <format>

#include "tactical_sprites.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kArchive = "COMBAT.LBX";
constexpr std::size_t kEntryBackground = 9, kEntryInfo = 10, kEntryLamp = 2, kEntryDestruct = 3;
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
    at.x -= shift;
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
    const std::int32_t dx = (surface.width() - 640) / 2;  // a wide canvas: the panel stays in the middle
    if (art.background) {
        surface.draw(*art.background, {kOptionsX + dx, y});
    }
    for (std::size_t k = 0; k < kTacticalSwitchCount; ++k) {
        const auto& lamp = art.lamp[panel.switches.on[k] ? 1 : 0];
        if (lamp) {
            surface.draw(*lamp, {kLampX + dx, y + kLampFirst + static_cast<std::int32_t>(k) * kLampRow});
        }
    }
    if (panel.is_open()) {
        if (art.info[0]) {
            surface.draw(*art.info[0], {kOptionsInfoAt.x + dx, kOptionsInfoAt.y});
        }
        if (art.destruct[0]) {
            surface.draw(*art.destruct[0], {kOptionsDestructAt.x + dx, kOptionsDestructAt.y});
        }
    }
}

void draw_tactical_arcs(Surface& surface, render::Point middle, int facing) {
    constexpr std::int32_t kColour = 0x54, kBottom = 350;
    const std::int32_t kRight = surface.width() - 1;  // a wide canvas: to its edge
    // sin of 22.5 degrees times k, in thousandths, for k = 0..4 (the rest by symmetry)
    constexpr std::array<std::int32_t, 5> kSin{0, 383, 707, 924, 1000};
    const auto sine = [&kSin](int k) {
        k = ((k % 16) + 16) % 16;
        const std::int32_t v =
            kSin[static_cast<std::size_t>(k <= 4 ? k : (k <= 8 ? 8 - k : (k <= 12 ? k - 8 : 16 - k)))];
        return k < 8 ? v : -v;
    };
    for (int arc = 0; arc < 4; ++arc) {
        const int a = -facing + 2 + 4 * arc;                 // the line between two arcs, in 22.5 degree steps
        const std::int32_t dx = sine(a), dy = -sine(a + 4);  // clockwise from up
        const std::int32_t major = std::max(std::abs(dx), std::abs(dy));
        for (std::int32_t t = 0;; ++t) {
            const std::int32_t x = middle.x + (dx * t + (dx < 0 ? -major / 2 : major / 2)) / major;
            const std::int32_t y = middle.y + (dy * t + (dy < 0 ? -major / 2 : major / 2)) / major;
            if (x < 0 || x > kRight || y < 0 || y > kBottom) {
                break;
            }
            surface.pixels().put({x, y}, kColour);
        }
    }
}

void draw_tactical_grid(Surface& surface) {
    const std::int32_t kW = surface.width();  // a wide canvas: the whole map width
    constexpr std::int32_t kH = 351;
    for (std::int32_t x = 0; x < kW; x += 20) {
        for (std::int32_t y = 0; y < kH; ++y) {
            surface.pixels().put({x, y}, kGridColour);
        }
    }
    for (std::int32_t y = 0; y < kH; y += 20) {
        for (std::int32_t x = 0; x < kW; ++x) {
            surface.pixels().put({x, y}, kGridColour);
        }
    }
}

}  // namespace openmoo2::ui
