// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/battle_portrait.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <vector>

#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/ui/battle_access.hpp"
#include "tactical_sprites.hpp"

namespace openmoo2::ui {
namespace {

namespace sf = sim::sf;

constexpr std::string_view kArchive = "COMBAT.LBX";
constexpr std::array<std::size_t, 4> kEntryGaps{0x0E, 0x0F, 0x0C, 0x0D};
constexpr std::size_t kEntrySides = 0x10;
constexpr std::size_t kNameBuilding = 295;
constexpr int kPopulation = 0, kTanks = 1, kInfantry = 2, kImmobile = 0x47;
constexpr int kFacing = 0x23;

// One outline of a shield; `below`: the side loses it when it holds fewer points than this.
struct Ring {
    std::uint8_t colour = 0;
    int below = 0;
};

struct Shield {
    int gap = 0;  // transparent outlines between the ship and the shield
    std::vector<Ring> rings{};
};

// The outlines by a tenth of a side's full points, rounded up, 1..10.
Shield shield_of(int full) {
    switch (std::min((full + 19) / 10, 10)) {
        case 1:
        case 2:
            return {4, {{0x51, 1}, {0x52, 11}}};
        case 3:
        case 4:
            return {4, {{0x50, 1}, {0x52, 12}, {0x54, 22}, {0x56, 31}}};
        case 5:
        case 6:
            return {4, {{0x50, 1}, {0x51, 12}, {0x53, 22}, {0x54, 32}, {0x55, 42}, {0x56, 51}}};
        case 7:
        case 8:
            return {2, {{0x50, 1}, {0x51, 12}, {0x52, 22}, {0x53, 32}, {0x54, 42}, {0x55, 52}, {0x56, 62}, {0x57, 71}}};
        case 9:
        case 10:
            return {2,
                    {{0x50, 1},
                     {0x51, 12},
                     {0x52, 22},
                     {0x53, 42},
                     {0x53, 42},
                     {0x54, 62},
                     {0x54, 62},
                     {0x55, 72},
                     {0x56, 82},
                     {0x57, 91}}};
        default:
            return {};
    }
}

constexpr render::Size kCanvas{kPortraitSize, kPortraitSize};
constexpr std::uint8_t kGapA = 1, kGapB = 2;  // colours that are taken away at the end

// Where the ship lies in the 98 x 98 picture, by its facing.
render::Point ship_at(int facing) {
    const int quarter = std::max((facing - 1) / 4, 0);
    return {quarter == 1 || quarter == 2 ? 14 : 16, 11};
}

// The shield outlines: gap, rings, the part each side has lost cut away, the ship drawn again.
void draw_shield(render::Sprite& out, const BattlePortraitArt& art, const render::Sprite& ship,
                 const sim::RecordTable& ships, int index, int facing) {
    const Shield shield = shield_of(ships.i16(index, sf::shield_max));
    for (int k = 0; k < shield.gap; ++k) {
        out = render::make_outlined_sprite(out, {0, 0}, kCanvas, k % 2 == 0 ? kGapA : kGapB);
    }
    for (const Ring& ring : shield.rings) {
        out = render::make_outlined_sprite(out, {0, 0}, kCanvas, ring.colour);
    }
    const auto turn = static_cast<std::size_t>(facing % 4);
    // The masks are smaller than the canvas; `beyond` is what counts outside.
    const auto inside = [](const std::shared_ptr<const render::Sprite>& mask, std::size_t at, bool beyond) {
        const auto x = static_cast<std::int32_t>(at) % kPortraitSize;
        const auto y = static_cast<std::int32_t>(at) / kPortraitSize;
        if (!mask || x >= mask->size.w || y >= mask->size.h) {
            return beyond;
        }
        return mask->bytes[static_cast<std::size_t>(y * mask->size.w + x)] != 0;
    };
    for (int side = 0; side < 4; ++side) {
        const int left = ships.i16(index, sf::shield_facing + 2 * side);
        const auto& mask = art.sides[turn][static_cast<std::size_t>((4 - facing / 4 + side) % 4)];
        for (std::size_t k = 0; k < out.bytes.size(); ++k) {
            if (inside(mask, k, true) && std::ranges::any_of(shield.rings, [&](const Ring& ring) {
                    return ring.colour == out.bytes[k] && left < ring.below;
                })) {
                out.bytes[k] = kGapA;
            }
        }
    }
    for (std::size_t k = 0; k < out.bytes.size(); ++k) {
        if (inside(art.gaps[turn], k, false)) {
            out.bytes[k] = 0;
        }
    }
    const render::Sprite again = render::make_outlined_sprite(ship, ship_at(facing), kCanvas, 0);
    for (std::size_t k = 0; k < out.bytes.size(); ++k) {
        if (again.bytes[k] != 0) {
            out.bytes[k] = again.bytes[k];
        }
    }
}

// A text style with a shadow.
render::TextStyle text_style(std::size_t font, std::uint8_t first, std::uint8_t rest) {
    render::TextStyle s;
    s.font = font;
    s.colours.fill(rest);
    s.colours[0] = first;
    s.outline_style = 1;
    s.outline_colour = 0;
    s.outline_slot0 = std::uint8_t{1};
    return s;
}

}  // namespace

// Loads the fonts, texts and shield masks.
Expected<std::shared_ptr<const BattlePortraitArt>, std::string> load_battle_portrait_art(Assets& assets) {
    auto art = std::make_shared<BattlePortraitArt>();
    std::string error;
    const auto keep = [&error](auto& to, auto&& from) {
        if (from) {
            to = std::move(*from);
        } else if (error.empty()) {
            error = std::format("battle portrait: {}", from.error());
        }
    };
    keep(art->fonts, assets.fonts());
    keep(art->texts.names, assets.shown_tech_names());
    for (const int n : {kPopulation, kTanks, kInfantry, kImmobile}) {
        keep(art->texts.messages[n], assets.language_message("KENTEXT.LBX", static_cast<std::size_t>(n)));
    }
    for (std::size_t turn = 0; turn < 4; ++turn) {
        keep(art->gaps[turn], tactical_sprite(assets, kArchive, kEntryGaps[turn], 0, {}));
        for (std::size_t side = 0; side < 4; ++side) {
            keep(art->sides[turn][side], tactical_sprite(assets, kArchive, kEntrySides + 4 * turn + side, 0, {}));
        }
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const BattlePortraitArt>{std::move(art)};
}

// The planet with its troops and defences, or the ship with shield and the word for a ship that cannot move.
void draw_battle_portrait(Surface& surface, const BattlePortraitArt& art, const render::Sprite& picture,
                          const sim::RecordTable& ships, int index, const sim::PlanetGarrison* garrison,
                          render::Point at, std::optional<int> speed) {
    const auto print = [&](const render::TextStyle& s, std::int32_t x, std::int32_t y, std::string_view text) {
        render::draw_text(surface.pixels(), *art.fonts, s, {at.x + x, at.y + y}, text, nullptr);
    };
    if (garrison != nullptr) {
        constexpr std::int32_t kPlanetX = 16, kPlanetY = 15, kTextX = 2, kTroopsY = 0x48, kFirstY = 4, kRow = 7;
        surface.draw(picture, {at.x + kPlanetX, at.y + kPlanetY});
        if (!garrison->colony) {
            return;
        }
        render::TextStyle style = text_style(0, 0x81, 0x89);
        style.outline_style = 0;
        style.outline_slot0.reset();
        std::string troops = std::format("{}{}  ", art.texts.message(kPopulation), garrison->population);
        if (garrison->tanks > 0) {
            troops += std::format("{}{}  ", art.texts.message(kTanks), garrison->tanks);
        }
        if (garrison->infantry > 0) {
            troops += std::format("{}{}", art.texts.message(kInfantry), garrison->infantry);
        }
        print(style, kTextX, kTroopsY, troops);
        std::int32_t y = kFirstY;
        for (const int building : garrison->defences) {
            print(style, kTextX, y, art.texts.name(kNameBuilding + static_cast<std::size_t>(building)));
            y += kRow;
        }
        return;
    }
    const int facing = ships.u8(index, kFacing);
    render::Sprite out = render::make_outlined_sprite(picture, ship_at(facing), kCanvas, 0);
    if (ships.u8(index, sf::shield_type) != 0 && ships.i16(index, sf::shield_hp) > 0) {
        draw_shield(out, art, picture, ships, index, facing);
    }
    for (std::uint8_t& value : out.bytes) {  // the ship's own dark pixels too
        value = value == kGapA || value == kGapB ? std::uint8_t{0} : value;
    }
    surface.draw(out, at);
    if (speed.value_or(ships.i16(index, sf::speed)) < 1) {
        constexpr std::int32_t kMiddle = 0x2D, kImmobileY = 0x46;
        render::TextStyle style = text_style(1, 0x48, 0x4A);
        access_battle_text(surface, style, false, false);  // red: orange with `line_colours`
        const std::string text = art.texts.message(kImmobile);
        print(style, kMiddle - render::text_width(*art.fonts, style, text) / 2, kImmobileY, text);
    }
}

}  // namespace openmoo2::ui
