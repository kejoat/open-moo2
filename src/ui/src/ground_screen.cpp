// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/ground_screen.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <string_view>
#include <utility>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/ui/landing_screen.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kGroundArchive = "COLGCBT.LBX";
constexpr std::string_view kColonyArchive = "COLONY.LBX";
constexpr std::size_t kFrameEntry = 21;
constexpr std::size_t kExplosionEntry = 7;
constexpr std::size_t kTechNameBase = 83;  // the name of technology number t is entry 83 + t of the name list
constexpr std::int32_t kItemNameX = 9;
constexpr std::int32_t kItemValueRight = 255;
constexpr std::int32_t kTroopLineCombatY = 176;
constexpr std::int32_t kTroopLineHitsY = 167;
constexpr std::int32_t kTroopLineCountY = 158;
constexpr std::int32_t kColumnSpan = 0x105;
constexpr std::uint8_t kNoClass = 0xFF;
constexpr std::int32_t kWalkOffsets[11] = {1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0};

// COLGCBT.LBX entries of a unit class by state 1..5 (death, stand, fire, walk, hit): the attacker has one set, the
// defender's infantry its own and its armour one of two sets.
constexpr std::array<std::size_t, 5> kAttackerEntries{1, 4, 2, 0, 3};
constexpr std::array<std::size_t, 5> kDefenderInfantryEntries{7, 9, 8, 5, 6};
constexpr std::array<std::size_t, 5> kDefenderArmourEntries{0xB, 0xE, 0xC, 0xA, 0xD};
constexpr std::array<std::size_t, 5> kDefenderArmourAltEntries{0x10, 0x13, 0x11, 0xF, 0x12};

// The empire colour ramps the pictures' colour blocks are replaced by (full: 0xC0..0xC7, short: 0xE8..0xEB).
constexpr std::array<std::array<std::uint8_t, 8>, 8> kFullRamp{{
    {0x92, 0xEC, 0xED, 0xEE, 0xEF, 0x96, 0x97, 0x98},
    {0xDA, 0xDB, 0xDC, 0xD4, 0xDE, 0xDF, 0xE0, 0xE1},
    {0xC0, 0xC1, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7},
    {0x59, 0x5D, 0x61, 0x63, 0x65, 0x67, 0x69, 0x6C},
    {0x70, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x87},
    {0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7, 0xD8, 0xD9},
    {0x79, 0x7A, 0x7B, 0x7C, 0x7C, 0x7D, 0x7E, 0x7F},
    {0xB7, 0xB8, 0xB9, 0xBA, 0xBB, 0xBC, 0xBD, 0xBD},
}};
constexpr std::array<std::array<std::uint8_t, 4>, 8> kShortRamp{{
    {0xEC, 0xED, 0xEE, 0xEF},
    {0xDB, 0xDD, 0xDF, 0xE1},
    {0xE8, 0xE8, 0xEA, 0xEB},
    {0x56, 0x61, 0x67, 0x6B},
    {0x72, 0x74, 0x76, 0x77},
    {0xD3, 0xD5, 0xD6, 0xD8},
    {0x79, 0x7B, 0x7D, 0x7F},
    {0xB8, 0xB9, 0xBA, 0xBB},
}};

constexpr std::size_t kETitleFight = 0x2F;
constexpr std::size_t kETitleHeld = 0x3D;
constexpr std::size_t kETitleTaken = 0x3E;
constexpr std::size_t kEHeadingAttack = 0xBB;
constexpr std::size_t kEHeadingDefence = 0x100;
constexpr std::size_t kECombat = 0xD;
constexpr std::size_t kECount = 0xE;
constexpr std::size_t kEHitOne = 0x16;
constexpr std::size_t kEHitMany = 0x17;
constexpr std::size_t kEArmour = 0xC3;
constexpr std::size_t kEArmourAlt = 0x1F8;
constexpr std::size_t kEInfantry = 0x1AC;
constexpr std::size_t kEInfantryAlt = 0x14D;
constexpr std::size_t kEMilitia = 0x174;
constexpr std::size_t kERebels = 0x1BC;
constexpr std::size_t kERaceBonus = 0x1B5;
constexpr std::size_t kELowGravity = 0x16C;
constexpr std::size_t kESubterranean = 0x1F1;

std::string estring(const formats::StringTable& e, std::size_t number) {
    const auto s = e.at(number);
    return s ? std::string{*s} : std::string{};
}

int s8(std::uint8_t v) noexcept {
    return v < 0x80 ? v : static_cast<int>(v) - 0x100;
}

constexpr std::size_t kTitleFont = 3;  // the title: the colony screen's text colours, font 3 (width checked: 217 px)
constexpr std::size_t kTitleFontOver = 4;
constexpr std::size_t kHeadingFont = 2;  // "Attack Summary" is 90 px wide in this font, as in the capture
constexpr std::size_t kColumnFont = 1;

// After the fight the title is drawn in the next larger font (verified: 298 px for the longer text).
render::TextStyle title_style(bool fight_over) noexcept {
    render::TextStyle style = landing_text_style();
    style.font = fight_over ? kTitleFontOver : kTitleFont;
    return style;
}

// The three text colour slots of every empire colour (the colour styles the original sets with the player's colour
// byte; verified in captures for colours 0 and 7), drawn with a black shadow.
constexpr std::array<std::array<std::uint8_t, 3>, 8> kPlayerTextColours{{
    {0xEC, 0xEE, 0xED},
    {0xB7, 0xBB, 0xB9},
    {0xE8, 0xEA, 0xE9},
    {0x53, 0x66, 0x64},
    {0xF5, 0xFB, 0xF9},
    {0x9A, 0x9C, 0x9B},
    {0xF0, 0xF2, 0xF1},
    {0x9A, 0x9C, 0x9B},
}};

render::TextStyle player_text_style(std::uint8_t colour, std::size_t font) noexcept {
    render::TextStyle style = landing_text_style();
    style.font = font;
    const auto& slots = kPlayerTextColours[colour & 7U];
    style.colours = {slots[0], slots[1], slots[2], 0, 0, 0, 0, 0};
    style.outline_style = 1;  // the shadow is black (index 0): it only shows over the stars of the backdrop
    style.outline_colour = 0;
    return style;
}

render::Sprite recoloured(const render::Sprite& src, std::uint8_t colour) {
    if (colour == 2) {
        return src;  // the pictures' own colours are the ramp of colour 2
    }
    render::Sprite out = src;
    for (std::uint8_t& b : out.bytes) {
        if (b >= 0xC0 && b <= 0xC7) {
            b = kFullRamp[colour & 7U][static_cast<std::size_t>(b - 0xC0)];
        } else if (b >= 0xE8 && b <= 0xEB) {
            b = kShortRamp[colour & 7U][static_cast<std::size_t>(b - 0xE8)];
        }
    }
    return out;
}

// The darkened box background: every pixel through the first blend table (as the build screen's darkened queue box).
void darken(Surface& surface, const render::Rect& r) {
    const render::BlendTable* table = surface.blend_table();
    if (table == nullptr) {
        return;
    }
    for (std::int32_t y = r.y; y < r.y + r.h; ++y) {
        for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
            surface.pixels().put({x, y}, table->apply(0, surface.pixels().at({x, y})));
        }
    }
}

void line(Surface& surface, render::Point a, render::Point b, std::uint8_t colour) {
    std::int32_t dx = std::abs(b.x - a.x);
    std::int32_t dy = -std::abs(b.y - a.y);
    const std::int32_t sx = a.x < b.x ? 1 : -1;
    const std::int32_t sy = a.y < b.y ? 1 : -1;
    std::int32_t err = dx + dy;
    for (int guard = 0; guard < 2000; ++guard) {
        if (a.x >= 0 && a.x < 640 && a.y >= 0 && a.y < 480) {
            surface.pixels().put(a, colour);
        }
        if (a.x == b.x && a.y == b.y) {
            break;
        }
        const std::int32_t e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            a.x += sx;
        }
        if (e2 <= dx) {
            err += dx;
            a.y += sy;
        }
    }
}

std::int32_t centred_text(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style,
                          std::int32_t centre, std::int32_t y, const std::string& text) {
    const std::int32_t w = render::text_width(fonts, style, text);
    render::draw_text(surface.pixels(), fonts, style, {centre - w / 2, y}, text, nullptr);
    return w;
}

}  // namespace

GroundTexts ground_texts(const formats::StringTable& e, const GroundFacts& facts) {
    GroundTexts out;
    const std::array<FormatArg, 2> args{std::string_view{facts.planet_name}, std::string_view{facts.race}};
    out.title_fight = format_game_text(estring(e, kETitleFight), args);
    out.title_attacker_lost = format_game_text(estring(e, kETitleHeld), args);
    out.title_attacker_won = format_game_text(estring(e, kETitleTaken), args);
    out.heading = {estring(e, kEHeadingAttack), estring(e, kEHeadingDefence)};
    out.combat_format = estring(e, kECombat);
    out.count_format = estring(e, kECount);
    out.hit_one_format = estring(e, kEHitOne);
    out.hit_many_format = estring(e, kEHitMany);
    for (std::size_t side = 0; side < 2; ++side) {
        // The infantry name is verified for the default (byte not 3); the armour name's choice is a hypothesis.
        out.class_names[side] = {estring(e, facts.alt_armour_name[side] ? kEArmour : kEArmourAlt),
                                 estring(e, facts.alt_infantry_name[side] ? kEInfantry : kEInfantryAlt),
                                 estring(e, kEMilitia), estring(e, kERebels)};
    }
    return out;
}

Expected<std::shared_ptr<const GroundArt>, std::string> load_ground_art(Assets& assets,
                                                                        std::shared_ptr<const ColonyScreenArt> colony,
                                                                        const std::array<GroundSideArt, 2>& sides) {
    auto art = std::make_shared<GroundArt>();
    art->colony = std::move(colony);
    std::string error;
    const auto fail = [&](const std::string& what) {
        if (error.empty()) {
            error = std::format("ground combat screen: {}", what);
        }
    };
    if (auto fonts = assets.fonts()) {
        art->fonts = *fonts;
    } else {
        fail(fonts.error());
    }
    if (auto pic = assets.picture(kGroundArchive, kFrameEntry)) {
        art->frame_palette = (*pic)->palette;
        if (auto s = assets.sprite(kGroundArchive, kFrameEntry, 0)) {
            art->frame = *s;
        } else {
            fail(s.error());
        }
    } else {
        fail(pic.error());
    }
    const auto frames = [&](std::string_view archive, std::size_t entry, std::uint8_t colour) {
        std::vector<std::shared_ptr<const render::Sprite>> out;
        auto pic = assets.picture(archive, entry);
        if (!pic) {
            fail(pic.error());
            return out;
        }
        for (std::size_t f = 0; f < (*pic)->frame_count; ++f) {
            auto s = assets.sprite(archive, entry, f);
            if (!s) {
                fail(s.error());
                return out;
            }
            out.push_back(std::make_shared<const render::Sprite>(recoloured(**s, colour)));
        }
        return out;
    };
    for (std::size_t side = 0; side < 2; ++side) {
        art->colour[side] = sides[side].colour;
        for (std::size_t cls = 0; cls < 4; ++cls) {
            if (side == 0 && cls == 0) {
                continue;  // the attacker has no armour pictures (its armour is never drawn: no class 0 unit)
            }
            const auto& entries = side == 0 ? kAttackerEntries
                                  : cls == 0
                                      ? (sides[side].alt_armour ? kDefenderArmourAltEntries : kDefenderArmourEntries)
                                      : kDefenderInfantryEntries;
            for (std::size_t state = 0; state < 5; ++state) {
                // classes 1..3 of a side share the pictures of class 1
                if (cls >= 2) {
                    art->units[side][cls][state] = art->units[side][1][state];
                } else {
                    art->units[side][cls][state] = frames(kGroundArchive, entries[state], sides[side].colour);
                }
            }
        }
    }
    art->explosion = frames(kColonyArchive, kExplosionEntry, 2);
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const GroundArt>{std::move(art)};
}

std::int32_t ground_horizon_y(const ColonyScreenArt& colony) noexcept {
    constexpr std::array<std::int32_t, 4> kY{461, 430, 404, 381};
    const auto cell = [&](int index) {
        return colony.buildings[static_cast<std::size_t>(index / kGridSide)]
                               [static_cast<std::size_t>(index % kGridSide)] != nullptr;
    };
    int line_no = 3;
    if (cell(0) || cell(6) || cell(1) || cell(7)) {
        line_no = 1;
    } else if (cell(12) || cell(2) || cell(13) || cell(8) || cell(14)) {
        line_no = 2;
    }
    return kY[static_cast<std::size_t>(line_no)];
}

std::vector<GroundLine> ground_item_lines(const sim::ground::Block& block, const std::vector<std::string>& tech_names,
                                          const formats::StringTable& e_strings) {
    std::vector<GroundLine> lines;
    const auto tech = [&](std::size_t number) {
        const std::size_t at = kTechNameBase + number;
        return at < tech_names.size() ? tech_names[at] : std::string{};
    };
    if (block[0x24] != 0) {
        lines.push_back({tech(9), s8(block[0x24])});
    }
    if (block[0x29] != 0) {
        lines.push_back({tech(block[0x29]), s8(block[0x2A])});
    }
    if (block[0x2B] != 0) {
        lines.push_back({tech(block[0x2B]), s8(block[0x2C])});
    }
    if (block[0x2D] != 0) {
        lines.push_back({tech(block[0x2D]), s8(block[0x2E])});
    }
    if (block[0x2F] != 0) {
        lines.push_back({estring(e_strings, kERaceBonus), s8(block[0x2F])});
    }
    if (block[0x31] != 0) {
        lines.push_back({estring(e_strings, kELowGravity), s8(block[0x31])});
    }
    if (block[0x32] != 0) {
        lines.push_back({estring(e_strings, kESubterranean), s8(block[0x32])});
    }
    return lines;
}

// ---- the model -------------------------------------------------------------------------------------------------

GroundModel::GroundModel(const sim::InvasionResult& replay, std::int32_t horizon)
    : fight_(replay.seed), anim_(replay.seed ^ 0x5A17C0DEU), horizon_(horizon) {
    blocks_ = {replay.attacker, replay.defender};
    for (int side = 0; side < 2; ++side) {
        int made = 0;
        for (std::uint8_t cls = 0; cls < 4 && made < kGroundStartUnits; ++cls) {
            const int count = sim::ground::word(blocks_[static_cast<std::size_t>(side)], 0xA + 2 * cls);
            for (int k = 0; k < count && made < kGroundStartUnits; ++k, ++made) {
                add_unit(side, cls, true);
            }
        }
        sort_units(side);
    }
    over_ = !(blocks_[0][0x16] < 4 && blocks_[1][0x16] < 4);
}

std::int32_t GroundModel::picture_height(int side, int cls) noexcept {
    return side == 1 && cls == 0 ? 33 : 27;
}

int GroundModel::troops_left(int side, int cls) const noexcept {
    return std::max(0, sim::ground::word(blocks_[static_cast<std::size_t>(side)], 0xA + 2 * cls));
}

int GroundModel::units_alive(int side, int cls) const noexcept {
    int n = 0;
    for (const GroundUnit& u : units_[static_cast<std::size_t>(side)]) {
        n += u.state >= 2 && u.cls == cls ? 1 : 0;
    }
    return n;
}

void GroundModel::add_unit(int side, std::uint8_t cls, bool initial) {
    auto& units = units_[static_cast<std::size_t>(side)];
    if (std::cmp_greater_equal(units.size(), kGroundMaxUnits)) {
        // reuse a free record
        const auto free = std::find_if(units.begin(), units.end(), [](const GroundUnit& u) { return u.state == 0; });
        if (free == units.end()) {
            return;
        }
        units.erase(free);
    }
    GroundUnit u;
    u.cls = cls;
    if (initial) {
        constexpr std::array<std::int32_t, 2> kCentre{50, 590};
        u.x = kCentre[static_cast<std::size_t>(side)] + static_cast<std::int32_t>(anim_.rnd(50)) - 20;
        u.y = std::min<std::int32_t>(0x168 + static_cast<std::int32_t>(anim_.rnd(85)), 0x1AE);
        u.dy = static_cast<std::int32_t>(anim_.rnd(3)) - 2;
        u.state = 2;
    } else {
        constexpr std::array<std::int32_t, 2> kEdge{-10, 640};
        u.x = kEdge[static_cast<std::size_t>(side)];
        u.y = 0x168 + static_cast<std::int32_t>(anim_.rnd(85));
        u.state = 4;
    }
    units.push_back(u);
}

void GroundModel::sort_units(int side) {
    auto& units = units_[static_cast<std::size_t>(side)];
    std::stable_sort(units.begin(), units.end(), [](const GroundUnit& a, const GroundUnit& b) {
        return a.y + (a.cls == kNoClass ? 0 : 27) < b.y + (b.cls == kNoClass ? 0 : 27);
    });
}

int GroundModel::pick_target(int side) {
    const auto& others = units_[static_cast<std::size_t>(1 - side)];
    std::vector<int> candidates;
    for (std::size_t i = 0; i < others.size(); ++i) {
        if ((others[i].state == 5 || others[i].state == 1) && !others[i].targeted) {
            candidates.push_back(static_cast<int>(i));
        }
    }
    if (candidates.empty()) {
        return -1;
    }
    return candidates.front();
}

void GroundModel::totals_check(int side) {
    auto& units = units_[static_cast<std::size_t>(side)];
    for (int cls = 0; cls < 4; ++cls) {
        int alive = units_alive(side, cls);
        const int left = troops_left(side, cls);
        for (GroundUnit& u : units) {
            if (alive <= left) {
                break;
            }
            if (u.state >= 2 && u.cls == cls) {
                u.state = 1;
                u.frame = 0;
                --alive;
            }
        }
    }
}

void GroundModel::next_action(int side, int index) {
    GroundUnit& u = units_[static_cast<std::size_t>(side)][static_cast<std::size_t>(index)];
    u.frame = 0;
    const bool both = blocks_[0][0x16] < 4 && blocks_[1][0x16] < 4;
    switch (u.state) {
        case 1:
            u.state = 0;
            u.cls = kNoClass;
            break;
        case 2:
            u.state = both && anim_.rnd(2) == 1 ? 3 : 4;
            break;
        case 3:
            u.state = anim_.rnd(2) == 1 ? 4 : 2;
            break;
        case 4: {
            const auto pick = anim_.rnd(4);
            u.state = pick == 1 ? 3 : pick == 2 ? 2 : 4;
            u.dy = static_cast<std::int32_t>(anim_.rnd(3)) - 2;
            break;
        }
        default:
            u.state = 2;
            break;
    }
    u.target = u.state == 3 ? pick_target(side) : -1;
}

void GroundModel::unit_turn(int side, int index) {
    auto& units = units_[static_cast<std::size_t>(side)];
    GroundUnit& u = units[static_cast<std::size_t>(index)];
    if (u.state == 0) {
        return;
    }
    auto& block = blocks_[static_cast<std::size_t>(side)];
    if (u.state != 1 && block[0x19] == u.cls) {
        u.state = 1;
        u.frame = 0;
        block[0x19] = 0xFF;
        summary_changed_ = true;
    } else if (u.state >= 2 && u.state != 5 && block[0x18] == u.cls) {
        const int n = units_alive(side, u.cls);
        if (n > 0 && anim_.rnd(static_cast<std::uint32_t>(n)) <= 1) {
            u.state = 5;
            u.frame = 0;
        }
        block[0x18] = 0xFF;
    }
    if (counter_ % 2 == 0) {
        // frame counts are those of the pictures: death 17, stand 1, fire 12, walk 11, hit 16 (attacker); the model
        // keeps its own per-state limits so it needs no pictures
        constexpr std::array<std::array<int, 6>, 2> kFrames{{{0, 17, 1, 12, 11, 16}, {0, 17, 1, 12, 11, 18}}};
        const int last = kFrames[static_cast<std::size_t>(side)][u.state] - 1;
        if (u.state == 4) {
            u.x += 1 - 2 * side;
            u.y += kWalkOffsets[u.frame % 11] * (u.dy < 0 ? -1 : 1);
            const bool limit = side == 0 ? u.x > 242 : u.x < 391;
            if (limit || u.y + picture_height(side, u.cls) < horizon_ - 30 || u.y > 450) {
                u.x -= 1 - 2 * side;
                u.state = 2;
                u.frame = 0;
                return;
            }
        }
        if (u.frame >= last) {
            next_action(side, index);
        } else {
            ++u.frame;
        }
    }
}

void GroundModel::round() {
    sim::ground::fight_round(fight_, blocks_[0], blocks_[1]);
    ++rounds_;
    summary_changed_ = true;
    over_ = !(blocks_[0][0x16] < 4 && blocks_[1][0x16] < 4);
}

void GroundModel::pass() {
    ++counter_;
    for (int side = 0; side < 2; ++side) {
        totals_check(side);
        auto& units = units_[static_cast<std::size_t>(side)];
        for (std::size_t i = 0; i < units.size(); ++i) {
            unit_turn(side, static_cast<int>(i));
        }
        // reinforcements: a record for every troop without one, at most 10 a pass
        int added = 0;
        for (std::uint8_t cls = 0; cls < 4 && added < 10; ++cls) {
            while (units_alive(side, cls) < troops_left(side, cls) && added < 10 &&
                   std::cmp_less(units.size(), kGroundMaxUnits)) {
                add_unit(side, cls, false);
                ++added;
            }
        }
        std::erase_if(units, [](const GroundUnit& u) { return u.state == 0 && u.cls == kNoClass; });
        sort_units(side);
    }
    if (fast_) {
        while (!over_) {
            round();
        }
    } else if (!over_ && counter_ % kGroundPassesPerRound == 0) {
        round();
    }
}

// ---- drawing ---------------------------------------------------------------------------------------------------

void draw_ground_scene(Surface& surface, const GroundArt& art, const GroundTexts& texts, const GroundModel& model,
                       const std::array<std::vector<GroundLine>, 2>& lines) {
    draw_colony_backdrop(surface, *art.colony);
    if (art.frame_palette) {
        surface.apply(*art.frame_palette);
    }
    for (std::size_t side = 0; side < 2; ++side) {
        const std::int32_t x0 = kGroundBoxX[side];
        // the original's rectangles: (2,41)-(259,184) and (379,41)-(637,184)
        darken(surface,
               side == 0 ? render::Rect{2, kGroundBoxY + 1, 258, 144} : render::Rect{379, kGroundBoxY + 1, 259, 144});
        if (art.frame) {
            surface.draw(*art.frame, {x0, kGroundBoxY});
        }
    }
    // The original draws no buildings here (the capture shows three grey rocks only): open, see the docs.
    if (!art.fonts) {
        return;
    }
    const render::FontSet& fonts = *art.fonts;
    const render::TextStyle title_text = title_style(model.fight_over());
    const bool over = model.fight_over();
    const std::string& title = !over                      ? texts.title_fight
                               : model.block(0)[0x16] < 4 ? texts.title_attacker_won
                                                          : texts.title_attacker_lost;
    centred_text(surface, fonts, title_text, kGroundTitleCentreX, kGroundTitleY, title);
    for (std::size_t side = 0; side < 2; ++side) {
        const render::TextStyle style = player_text_style(art.colour[side], kHeadingFont);
        // The troop columns of both boxes are drawn in the attacker's colour (verified: the defence box's columns are
        // red for a red attacker against an orange defender; whether it is the attacker's or the human's is open).
        const render::TextStyle small = player_text_style(art.colour[0], kColumnFont);
        const std::int32_t x0 = kGroundBoxX[side];
        centred_text(surface, fonts, style, side == 0 ? 130 : 508, kGroundHeadingY, texts.heading[side]);
        std::int32_t y = kGroundHeadingY + kGroundItemPitch;
        for (const GroundLine& l : lines[side]) {
            render::draw_text(surface.pixels(), fonts, style, {x0 + kItemNameX, y}, l.name, nullptr);
            const std::string value = std::format("{:+d}", l.value);
            const std::int32_t w = render::text_width(fonts, style, value);
            render::draw_text(surface.pixels(), fonts, style, {x0 + kItemValueRight - w, y}, value, nullptr);
            y += kGroundItemPitch;
        }
        // the troop columns: one for every class with troops left
        const auto& block = model.block(static_cast<int>(side));
        std::array<int, 4> present{};
        int columns = 0;
        for (int cls = 0; cls < 4; ++cls) {
            if (sim::ground::word(block, 0xA + 2 * cls) > 0) {
                present[static_cast<std::size_t>(columns++)] = cls;
            }
        }
        for (int c = 0; c < columns; ++c) {
            const int cls = present[static_cast<std::size_t>(c)];
            const std::int32_t centre = x0 + kColumnSpan / (columns + 1) * (c + 1);
            const int count = sim::ground::word(block, 0xA + 2 * cls);
            const int hits = block[static_cast<std::size_t>(0x12 + cls)];
            const int strength =
                static_cast<int>(static_cast<std::int16_t>(sim::ground::word(block, 2 + 2 * cls))) - s8(block[0x33]);
            centred_text(surface, fonts, small, centre, kTroopLineCombatY,
                         format_game_text(texts.combat_format, std::array<FormatArg, 1>{strength}));
            centred_text(surface, fonts, small, centre, kTroopLineHitsY,
                         format_game_text(hits == 1 ? texts.hit_one_format : texts.hit_many_format,
                                          std::array<FormatArg, 1>{hits}));
            centred_text(
                surface, fonts, small, centre, kTroopLineCountY,
                format_game_text(texts.count_format,
                                 std::array<FormatArg, 2>{
                                     count, std::string_view{texts.class_names[side][static_cast<std::size_t>(cls)]}}));
        }
    }
}

namespace {

void draw_troops(Surface& surface, const GroundArt& art, const GroundModel& model) {
    surface.set_clip({0, 0, 639, 479});
    struct Item {
        std::int32_t sort;
        int side;
        const GroundUnit* unit;
    };
    std::vector<Item> items;
    for (int side = 0; side < 2; ++side) {
        for (const GroundUnit& u : model.units(side)) {
            if (u.state != 0 && u.cls < 4) {
                items.push_back({u.y + (side == 1 && u.cls == 0 ? 33 : 27), side, &u});
            }
        }
    }
    std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.sort < b.sort; });
    for (const Item& it : items) {
        const GroundUnit& u = *it.unit;
        const auto& frames = art.units[static_cast<std::size_t>(it.side)][u.cls][static_cast<std::size_t>(u.state - 1)];
        if (frames.empty()) {
            continue;
        }
        const auto frame = std::min<std::size_t>(static_cast<std::size_t>(u.frame), frames.size() - 1);
        const render::Size size = frames[frame]->size;
        surface.draw(*frames[frame], {u.x - size.w / 2, u.y});
        if (u.state == 3 && u.target >= 0 && u.frame >= 2 && u.frame <= 5) {
            const auto& others = model.units(1 - it.side);
            if (std::cmp_less(u.target, others.size())) {
                const GroundUnit& t = others[static_cast<std::size_t>(u.target)];
                line(surface, {u.x + (it.side == 0 ? 6 : -6), u.y + 10}, {t.x, t.y + 14},
                     kFullRamp[art.colour[static_cast<std::size_t>(it.side)] & 7U][3]);
            }
        }
    }
    surface.clear_clip();
}

}  // namespace

// ---- the screen ------------------------------------------------------------------------------------------------

GroundScreen::GroundScreen(std::shared_ptr<const GroundArt> art, GroundTexts texts,
                           std::array<std::vector<GroundLine>, 2> lines, const sim::InvasionResult& replay, Done done)
    : art_(std::move(art)),
      texts_(std::move(texts)),
      lines_(std::move(lines)),
      model_(replay, ground_horizon_y(*art_->colony)),
      done_(std::move(done)) {}

Transition GroundScreen::handle(const InputEvent& event) {
    const bool press = event.type == InputEvent::Type::mouse_down || event.type == InputEvent::Type::key_down;
    if (!press || finished_) {
        return Transition::stay();
    }
    // The first input while the fight runs fast-forwards it; the next one (or one after the fight) ends the screen.
    if (!model_.fast() && !model_.fight_over()) {
        model_.fast_forward();
        return Transition::stay();
    }
    finished_ = true;
    return done_ ? done_() : Transition::pop();
}

Transition GroundScreen::tick() {
    ++ticks_;
    // 18.2 passes a second of the original's timer against the 60 ticks of the screen clock
    const std::int64_t due = ticks_ * kTimerTicksPer100Seconds / (kScreenTicksPerSecond * 100);
    while (passes_done_ < due) {
        model_.pass();
        ++passes_done_;
    }
    return Transition::stay();
}

void GroundScreen::draw(Surface& surface) {
    draw_ground_scene(surface, *art_, texts_, model_, lines_);
    draw_troops(surface, *art_, model_);
}

}  // namespace openmoo2::ui
